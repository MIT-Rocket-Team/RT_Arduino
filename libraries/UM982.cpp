#include "Arduino.h"
#include "UM982.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/*
    Receiver setup commands (Unicore ASCII command set).
    !! VERIFY each one against the "Unicore Reference Commands Manual" for
    your firmware version, and try them by hand in a serial terminal first.
    The receiver answers each with "$command,<cmd>,response: OK*hh".
    Rates are in seconds, so 0.1 = 10 Hz.
*/
static const char* UM982_SETUP[] = {
    "UNLOG COM1",          // stop whatever it was already sending
    "GPGGA COM1 0.1",
    "GPRMC COM1 0.1",
    "UNIHEADINGA COM1 0.1",
};

UM982::UM982(Uart* ser) {
    _ser = ser;
}

void UM982::begin(uint32_t baud) {
    // UM982 ships at 115200. Unlike GPS.cpp we don't change baud blindly: if
    // that command is lost you're talking at the wrong speed with no way to know.
    _ser->begin(baud);
    for (uint8_t i = 0; i < sizeof(UM982_SETUP) / sizeof(UM982_SETUP[0]); i++) {
        sendCommand(UM982_SETUP[i]);
    }
    // Acks arrive later through update(); check getCommandAcks() == 4.
    // Add "SAVECONFIG" once you're happy so the settings survive power cycles.
}

void UM982::sendCommand(const char* cmd) {
    _ser->print(cmd);
    _ser->print("\r\n");
}

// ---------------------------------------------------------------------------
// PPS configuration
//
// Unicore syntax (check the CONFIG PPS section of the Reference Commands
// Manual for your firmware):
//   CONFIG PPS ENABLE GPS POSITIVE <width us> <period ms> <rf delay ns> <user delay ns>
// GPS      = which time system the pulse is aligned to
// POSITIVE = active-high pulse (NEGATIVE = active-low)
// The two delays let you compensate for antenna cable length; 0 is fine here.
// Not every period is allowed (receivers usually want it to divide evenly
// into 1 s or be whole seconds), so watch getCommandAcks() after calling.
// ---------------------------------------------------------------------------
bool UM982::setPPSPeriod(uint32_t periodMs, uint32_t widthUs, bool risingEdge) {
    if (periodMs == 0 || periodMs > 60000) return false;   // 1 ms .. 60 s
    if (widthUs == 0) widthUs = periodMs * 500;      // 50% duty cycle
    if (widthUs >= periodMs * 1000UL) return false;  // pulse can't outlast the period

    char cmd[80];
    snprintf(cmd, sizeof(cmd), "CONFIG PPS ENABLE GPS %s %lu %lu 0 0",
             risingEdge ? "POSITIVE" : "NEGATIVE",
             (unsigned long)widthUs, (unsigned long)periodMs);
    sendCommand(cmd);
    _ppsPeriodMs = periodMs;
    return true;
}

bool UM982::setPPSFrequency(float hz, uint32_t widthUs, bool risingEdge) {
    if (!(hz > 0) || hz > 1000) return false;        // also rejects NaN
    uint32_t periodMs = (uint32_t)(1000.0f / hz + 0.5f);
    return setPPSPeriod(periodMs, widthUs, risingEdge);
}

void UM982::disablePPS() {
    sendCommand("CONFIG PPS DISABLE");
    _ppsPeriodMs = 0;
}

void UM982::update() {
    // Drain everything that's waiting. Each byte is cheap to handle, so this
    // stays fast even if the buffer is full.
    while (_ser->available() > 0) {
        feed((char)_ser->read());
    }
}

// ---------------------------------------------------------------------------
// Byte-at-a-time framing: a tiny state machine with two states
// (waiting for a start char / inside a line).
// ---------------------------------------------------------------------------
void UM982::feed(char c) {
    if (c == '$' || c == '#') {
        // A start char always begins a new line, even mid-line. That way a
        // corrupted/truncated line can never "swallow" the next good one.
        _inLine = true;
        _len = 0;
        _line[_len++] = c;
        return;
    }
    if (!_inLine) return;              // garbage between messages: ignore

    if (c == '\r') return;
    if (c == '\n') {
        _line[_len] = '\0';
        _inLine = false;
        _processLine();
        return;
    }
    if (_len >= LINE_MAX - 1) {        // line too long: drop it, don't overrun
        _inLine = false;
        _overflow++;
        return;
    }
    _line[_len++] = c;
}

// ---------------------------------------------------------------------------
// Checksums
// ---------------------------------------------------------------------------
static int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// NMEA: XOR of every char between '$' and '*', sent as 2 hex digits.
bool UM982::_checkNmea() {
    char* star = strrchr(_line, '*');
    if (!star || strlen(star) < 3) return false;
    uint8_t x = 0;
    for (char* p = _line + 1; p < star; p++) x ^= (uint8_t)*p;
    int hi = hexVal(star[1]), lo = hexVal(star[2]);
    if (hi < 0 || lo < 0) return false;
    *star = '\0';                     // cut the checksum off before splitting
    return x == (uint8_t)((hi << 4) | lo);
}

// Unicore ASCII logs: CRC-32 (reflected poly 0xEDB88320, init 0, the same one
// NovAtel uses) over every char between '#' and '*', sent as 8 hex digits.
// Bit-by-bit version: slower than a 1 KB lookup table, but tiny and easy to read.
static uint32_t crc32(const char* p, const char* end) {
    uint32_t crc = 0;
    while (p < end) {
        crc ^= (uint8_t)*p++;
        for (uint8_t b = 0; b < 8; b++)
            crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320UL : (crc >> 1);
    }
    return crc;
}

bool UM982::_checkUnicore() {
    char* star = strrchr(_line, '*');
    if (!star || strlen(star) < 9) return false;
    uint32_t want = 0;
    for (uint8_t i = 1; i <= 8; i++) {
        int v = hexVal(star[i]);
        if (v < 0) return false;
        want = (want << 4) | v;
    }
    uint32_t got = crc32(_line + 1, star);
    *star = '\0';
    return got == want;
}

// Split in place on ',' : replaces each comma with '\0' and records where each
// field starts. Empty fields (",,") become "" which is how we spot missing data.
uint8_t UM982::_split(char* s, char** fields, uint8_t maxFields) {
    uint8_t n = 0;
    fields[n++] = s;
    for (char* p = s; *p && n < maxFields; p++) {
        if (*p == ',') { *p = '\0'; fields[n++] = p + 1; }
    }
    return n;
}

// ---------------------------------------------------------------------------
// Dispatch
// ---------------------------------------------------------------------------
void UM982::_processLine() {
    char* fields[32];

    if (_line[0] == '$') {
        if (!_checkNmea()) { _badCk++; return; }
        _good++;
        uint8_t n = _split(_line + 1, fields, 32);
        const char* id = fields[0];   // e.g. "GNGGA" / "GPGGA"

        // Talker ID (GP, GN, GB...) depends on constellations, so match the
        // last three letters only.
        if (strlen(id) == 5 && strcmp(id + 2, "GGA") == 0)      _parseGGA(fields, n);
        else if (strlen(id) == 5 && strcmp(id + 2, "RMC") == 0) _parseRMC(fields, n);
        else if (strcmp(id, "command") == 0 && n >= 3 &&
                 strstr(fields[2], "OK") != NULL)               _acks++;
    }
    else if (_line[0] == '#') {
        if (!_checkUnicore()) { _badCk++; return; }
        _good++;
        // Unicore ASCII = "#NAME,header,fields;body,fields". We only need the
        // log name from the header and then the body after ';'.
        char* semi = strchr(_line, ';');
        if (!semi) return;
        *semi = '\0';
        char* name = _line + 1;
        char* comma = strchr(name, ',');
        if (comma) *comma = '\0';
        if (strcmp(name, "UNIHEADINGA") == 0) {
            uint8_t n = _split(semi + 1, fields, 32);
            _parseUniHeading(fields, n);
        }
    }
}

// ---------------------------------------------------------------------------
// Message parsers
// ---------------------------------------------------------------------------

// NMEA lat/lon is "ddmm.mmmm" (lat) / "dddmm.mmmm" (lon), not decimal degrees!
static double nmeaToDeg(const char* s, const char* hemi) {
    double v = atof(s);
    int deg = (int)(v / 100);
    double d = deg + (v - deg * 100) / 60.0;
    if (hemi[0] == 'S' || hemi[0] == 'W') d = -d;
    return d;
}

static void parseTime(const char* s, uint8_t& h, uint8_t& m, uint8_t& sec, uint16_t& ms) {
    // "hhmmss.ss"
    if (strlen(s) < 6) return;
    h   = (s[0] - '0') * 10 + (s[1] - '0');
    m   = (s[2] - '0') * 10 + (s[3] - '0');
    sec = (s[4] - '0') * 10 + (s[5] - '0');
    ms  = (s[6] == '.') ? (uint16_t)(atof(s + 6) * 1000 + 0.5f) : 0;
}

// $GNGGA,time,lat,N,lon,E,quality,numSV,hdop,alt,M,geoidSep,M,age,station
//   0     1    2  3  4  5    6      7     8    9  10   11   12  13   14
void UM982::_parseGGA(char** f, uint8_t n) {
    if (n < 10) return;
    UM982Position p;
    p.fix = (UM982FixQuality)atoi(f[6]);
    parseTime(f[1], p.hour, p.min, p.sec, p.ms);
    p.numSV = atoi(f[7]);
    p.hdop  = atof(f[8]);
    if (p.fix != FIX_INVALID && f[2][0] && f[4][0]) {
        p.lat    = nmeaToDeg(f[2], f[3]);
        p.lon    = nmeaToDeg(f[4], f[5]);
        p.altMSL = atof(f[9]);
    } else {
        // No fix: keep the last good position rather than reporting 0,0.
        p.lat = _pos.lat; p.lon = _pos.lon; p.altMSL = _pos.altMSL;
    }
    p.rxMillis = millis();
    _pos = p;                         // copy at the end = never half-updated

    if (p.fix != FIX_INVALID && getHeight() > _maxAlt) _maxAlt = getHeight();
}

// $GNRMC,time,status,lat,N,lon,E,speedKn,course,ddmmyy,magVar,E/W,mode
//   0     1     2     3  4  5  6    7      8      9
void UM982::_parseRMC(char** f, uint8_t n) {
    if (n < 10) return;
    UM982Velocity v;
    v.valid  = (f[2][0] == 'A');
    v.speed  = atof(f[7]) * 0.514444f;   // knots -> m/s
    v.course = atof(f[8]);
    if (strlen(f[9]) == 6) {
        v.day   = (f[9][0] - '0') * 10 + (f[9][1] - '0');
        v.month = (f[9][2] - '0') * 10 + (f[9][3] - '0');
        v.year  = 2000 + (f[9][4] - '0') * 10 + (f[9][5] - '0');
    }
    v.rxMillis = millis();
    _vel = v;
}

static UM982HeadingType headingTypeFromString(const char* s) {
    if (strcmp(s, "NARROW_INT") == 0)   return HEADING_NARROW_INT;
    if (strcmp(s, "WIDE_INT") == 0)     return HEADING_WIDE_INT;
    if (strcmp(s, "L1_INT") == 0)       return HEADING_L1_INT;
    if (strcmp(s, "NARROW_FLOAT") == 0) return HEADING_NARROW_FLOAT;
    if (strcmp(s, "L1_FLOAT") == 0)     return HEADING_L1_FLOAT;
    return HEADING_NONE;
}

// UNIHEADINGA body (after ';'):
// solStat,posType,length,heading,pitch,reserved,hdgStdDev,pitchStdDev,stnId,
//    0       1      2      3      4      5         6          7         8
// #SVs,#solnSVs, ...
//   9     10
void UM982::_parseUniHeading(char** f, uint8_t n) {
    if (n < 11) return;
    UM982Heading h;
    // ASCII logs spell the type out ("NARROW_INT"); only trust it if the
    // solution status says it was actually computed.
    h.type = (strcmp(f[0], "SOL_COMPUTED") == 0) ? headingTypeFromString(f[1])
                                                  : HEADING_NONE;
    h.baseline      = atof(f[2]);
    h.heading       = atof(f[3]);
    h.pitch         = atof(f[4]);
    h.headingStdDev = atof(f[6]);
    h.pitchStdDev   = atof(f[7]);
    h.numSV         = atoi(f[10]);
    h.rxMillis      = millis();
    _hdg = h;
}

void UM982::zeroAlt() {
    _heightOffset = _pos.altMSL;
    _maxAlt = 0;
}
