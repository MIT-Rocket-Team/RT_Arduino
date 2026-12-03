#!/usr/bin/env python3
"""
Talk to a UM982 plugged straight into your computer (USB-serial adapter or the
module's own USB port), no ground station needed.

It does the same job as UM982.cpp, in Python, so you can check the receiver
and try commands before writing firmware for them.

Setup:
    pip install pyserial

Examples:
    python um982_serial.py --list                     # which ports exist?
    python um982_serial.py /dev/tty.usbserial-XXXX    # live status display
    python um982_serial.py PORT --setup               # send the same setup as UM982::begin()
    python um982_serial.py PORT --pps 10              # 10 pulses per second
    python um982_serial.py PORT --raw                 # print every line as it arrives
    python um982_serial.py PORT --cmd "VERSIONA"      # send any command, see the reply
    python um982_serial.py PORT --shell               # type commands interactively
    python um982_serial.py PORT --log flight.txt      # save every raw line to a file

Every line from the receiver is one message:
    $GNGGA,...*hh          NMEA, *hh = XOR checksum
    #UNIHEADINGA,...;...*hhhhhhhh   Unicore ASCII, CRC32
The UM982 replies to each command with "$command,<cmd>,response: OK*hh".

The command syntax here is the same as UM982.cpp; check it against the Unicore
Reference Commands Manual for your firmware version.
"""

import argparse
import sys
import threading
import time

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    sys.exit("pyserial is missing: run  pip install pyserial")

# Same as UM982_SETUP in UM982.cpp. Rates are seconds per message (0.1 = 10 Hz).
SETUP_COMMANDS = [
    "UNLOG COM1",
    "GPGGA COM1 0.1",
    "GPRMC COM1 0.1",
    "UNIHEADINGA COM1 0.1",
]

FIX_NAMES = {0: "INVALID", 1: "SINGLE", 2: "DGPS", 4: "RTK_FIXED",
             5: "RTK_FLOAT", 6: "DEAD_RECKONING"}
GOOD_HEADING = {"NARROW_INT", "WIDE_INT", "L1_INT"}


# --------------------------------------------------------------------------
# Checksums (identical maths to UM982.cpp)
# --------------------------------------------------------------------------
def nmea_checksum(body: str) -> int:
    """XOR of every character between '$' and '*'."""
    x = 0
    for ch in body:
        x ^= ord(ch)
    return x


def unicore_crc32(body: str) -> int:
    """CRC-32, reflected poly 0xEDB88320, init 0, no final XOR (NovAtel style).
    NOTE: this is NOT zlib.crc32, which starts at 0xFFFFFFFF and inverts."""
    crc = 0
    for b in body.encode("ascii", "replace"):
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xEDB88320 if crc & 1 else crc >> 1
    return crc


def check_line(line: str):
    """Return the line without its start char and checksum, or None if bad."""
    if "*" not in line or line[0] not in "$#":
        return None
    body, _, ck = line[1:].rpartition("*")
    try:
        want = int(ck.strip(), 16)
    except ValueError:
        return None
    got = nmea_checksum(body) if line[0] == "$" else unicore_crc32(body)
    return body if got == want else None


def make_nmea(body: str) -> str:
    """Build a valid NMEA line. Used by --selftest."""
    return f"${body}*{nmea_checksum(body):02X}"


def make_unicore(body: str) -> str:
    return f"#{body}*{unicore_crc32(body):08x}"


# --------------------------------------------------------------------------
# Parsing
# --------------------------------------------------------------------------
def nmea_to_deg(value: str, hemi: str) -> float:
    """NMEA lat/lon is ddmm.mmmm / dddmm.mmmm, not decimal degrees."""
    v = float(value)
    deg = int(v // 100)
    d = deg + (v - deg * 100) / 60.0
    return -d if hemi in ("S", "W") else d


class State:
    def __init__(self):
        self.good = 0
        self.bad = 0
        self.acks = 0
        self.pos = {}
        self.vel = {}
        self.hdg = {}
        self.replies = []  # command replies, newest last


def handle_line(state: State, line: str):
    body = check_line(line)
    if body is None:
        state.bad += 1
        return
    state.good += 1

    if line[0] == "$":
        f = body.split(",")
        tag = f[0]
        if tag == "command":
            state.replies.append(body)
            if "OK" in body:
                state.acks += 1
        elif len(tag) == 5 and tag[2:] == "GGA" and len(f) >= 10:
            fix = int(f[6] or 0)
            p = {"fix": fix, "sats": int(f[7] or 0), "hdop": float(f[8] or 0),
                 "time": f[1], "t": time.time()}
            if fix and f[2] and f[4]:
                p.update(lat=nmea_to_deg(f[2], f[3]),
                         lon=nmea_to_deg(f[4], f[5]), alt=float(f[9] or 0))
            state.pos = {**state.pos, **p}
        elif len(tag) == 5 and tag[2:] == "RMC" and len(f) >= 10:
            state.vel = {"valid": f[2] == "A",
                         "speed": float(f[7] or 0) * 0.514444,  # knots -> m/s
                         "course": float(f[8] or 0), "date": f[9],
                         "t": time.time()}
    else:
        header, _, data = body.partition(";")
        name = header.split(",")[0]
        if name == "UNIHEADINGA":
            f = data.split(",")
            if len(f) >= 11:
                state.hdg = {"computed": f[0] == "SOL_COMPUTED", "type": f[1],
                             "baseline": float(f[2] or 0),
                             "heading": float(f[3] or 0),
                             "pitch": float(f[4] or 0),
                             "hdg_sd": float(f[6] or 0),
                             "sats": int(f[10] or 0), "t": time.time()}


def status_text(s: State) -> str:
    now = time.time()
    out = [f"lines good {s.good}  bad {s.bad}  command OKs {s.acks}"]
    p = s.pos
    if p:
        fix = FIX_NAMES.get(p["fix"], str(p["fix"]))
        pos = (f"{p['lat']:.8f}, {p['lon']:.8f}  alt {p['alt']:.2f} m"
               if "lat" in p else "no position yet")
        out.append(f"fix {fix}  sats {p['sats']}  hdop {p['hdop']}  {pos}"
                   f"  ({now - p['t']:.1f}s ago)")
    else:
        out.append("no GGA yet")
    v = s.vel
    if v:
        out.append(f"speed {v['speed']:.2f} m/s  course {v['course']:.1f}"
                   f"  valid {v['valid']}")
    h = s.hdg
    if h:
        ok = h["computed"] and h["type"] in GOOD_HEADING
        out.append(f"heading {h['heading']:.2f}  pitch {h['pitch']:.2f}"
                   f"  baseline {h['baseline']:.3f} m  sd {h['hdg_sd']:.3f}"
                   f"  {h['type']}  {'VALID' if ok else 'not valid'}")
    else:
        out.append("no UNIHEADINGA yet")
    return "\n".join(out)


# --------------------------------------------------------------------------
# Serial I/O
# --------------------------------------------------------------------------
def send(ser, cmd: str):
    print(f">> {cmd}")
    ser.write((cmd + "\r\n").encode("ascii"))


def pps_command(hz: float, width_us: int = 0, rising: bool = True):
    """Same rules as UM982::setPPSFrequency()."""
    if hz == 0:
        return "CONFIG PPS DISABLE"
    if not 0 < hz <= 1000:
        raise ValueError("PPS rate must be between 0 and 1000 Hz")
    period_ms = round(1000 / hz)
    width_us = width_us or period_ms * 500
    if width_us >= period_ms * 1000:
        raise ValueError("pulse width must be shorter than the period")
    pol = "POSITIVE" if rising else "NEGATIVE"
    return f"CONFIG PPS ENABLE GPS {pol} {width_us} {period_ms} 0 0"


def reader(ser, state, args, log, stop):
    buf = b""
    while not stop.is_set():
        try:
            chunk = ser.read(ser.in_waiting or 1)
        except serial.SerialException as e:
            print(f"serial error: {e}")
            stop.set()
            return
        if not chunk:
            continue
        buf += chunk
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            line = raw.decode("ascii", "replace").strip()
            # Like feed() in UM982.cpp: start at the last '$' or '#'.
            start = max(line.rfind("$"), line.rfind("#"))
            if start < 0:
                continue
            line = line[start:]
            if log:
                log.write(line + "\n")
            if args.raw or line.startswith("$command"):
                print(line)
            handle_line(state, line)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port", nargs="?", help="serial port, e.g. /dev/tty.usbserial-1410 or COM5")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--list", action="store_true", help="list serial ports and exit")
    ap.add_argument("--setup", action="store_true", help="send the UM982::begin() setup commands")
    ap.add_argument("--pps", type=float, metavar="HZ", help="set PPS rate (0 disables)")
    ap.add_argument("--pps-width", type=int, default=0, metavar="US",
                    help="PPS pulse width in microseconds (default: half the period)")
    ap.add_argument("--cmd", action="append", default=[], metavar="TEXT",
                    help="send a raw command (repeatable)")
    ap.add_argument("--save", action="store_true", help="send SAVECONFIG at the end")
    ap.add_argument("--raw", action="store_true", help="print every line received")
    ap.add_argument("--shell", action="store_true", help="type commands interactively")
    ap.add_argument("--log", metavar="FILE", help="append every raw line to FILE")
    ap.add_argument("--selftest", action="store_true", help="test the parser, no hardware")
    args = ap.parse_args()

    if args.selftest:
        return selftest()
    if args.list:
        for p in serial.tools.list_ports.comports():
            print(f"{p.device:30s} {p.description}")
        return
    if not args.port:
        ap.error("give a port (use --list to find it)")

    ser = serial.Serial(args.port, args.baud, timeout=0.1)
    state = State()
    stop = threading.Event()
    log = open(args.log, "a") if args.log else None
    t = threading.Thread(target=reader, args=(ser, state, args, log, stop), daemon=True)
    t.start()

    cmds = list(SETUP_COMMANDS) if args.setup else []
    if args.pps is not None:
        cmds.append(pps_command(args.pps, args.pps_width))
    cmds += args.cmd
    if args.save:
        cmds.append("SAVECONFIG")
    for c in cmds:
        send(ser, c)
        time.sleep(0.2)  # give the receiver time to answer before the next one

    try:
        if args.shell:
            print("Type a command and press Enter ('status' shows the summary, Ctrl-C quits).")
            while not stop.is_set():
                c = input().strip()
                if c == "status":
                    print(status_text(state))
                elif c:
                    send(ser, c)
        else:
            while not stop.is_set():
                time.sleep(1)
                if not args.raw:
                    print(status_text(state) + "\n")
    except (KeyboardInterrupt, EOFError):
        pass
    finally:
        stop.set()
        ser.close()
        if log:
            log.close()


def selftest():
    s = State()
    # Public reference GGA sentence with a known-good checksum.
    handle_line(s, "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47")
    assert s.good == 1 and abs(s.pos["lat"] - 48.1173) < 1e-6, s.pos
    handle_line(s, make_nmea("GNRMC,183730.20,A,4221.6072134,N,07105.5555123,W,10.0,87.5,021226,,,D"))
    assert abs(s.vel["speed"] - 5.14444) < 1e-4
    handle_line(s, make_unicore("UNIHEADINGA,97,GPS,FINE,2190,365174000,0,0,18,12;"
                                "SOL_COMPUTED,NARROW_INT,0.9993,166.7834,-0.1563,0.0000,"
                                "0.2380,0.3832,\"999\",33,22,22,18,3,01,3,f3"))
    assert s.hdg["heading"] == 166.7834 and s.hdg["type"] == "NARROW_INT"
    handle_line(s, make_nmea("command,GPGGA COM1 0.1,response: OK"))
    assert s.acks == 1
    handle_line(s, "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*48")
    assert s.bad == 1
    assert pps_command(10) == "CONFIG PPS ENABLE GPS POSITIVE 50000 100 0 0"
    assert pps_command(1) == "CONFIG PPS ENABLE GPS POSITIVE 500000 1000 0 0"
    print(status_text(s))
    print("selftest OK")


if __name__ == "__main__":
    main()
