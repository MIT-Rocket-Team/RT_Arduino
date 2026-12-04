#include "Arduino.h"
#include "digitalVTX.h"

digitalVTX::digitalVTX(Uart* ser) {
    _ser = ser;
    _armed = false;
    _name[0] = '\0';
    _canvasCols = 53;
    _canvasRows = 20;
    _lastHeartbeat = 0;
    _lastRequest = 0;
    _heardFromVtx = false;
    _rxState = RX_IDLE;
    _rxSize = 0;
    _rxCmd = 0;
    _rxIndex = 0;
    _rxChecksum = 0;
}

void digitalVTX::begin() {
    _ser->begin(115200);
    _lastHeartbeat = millis();
}

void digitalVTX::update() {
    while (_ser->available() > 0) {
        _parseByte((uint8_t) _ser->read());
    }

    if (millis() - _lastHeartbeat >= DIGITALVTX_HEARTBEAT_MS) {
        _lastHeartbeat = millis();
        _sendSubcmd(MSP_DP_HEARTBEAT);
    }
}

// ---------------- OSD drawing ----------------

void digitalVTX::clear() {
    _sendSubcmd(MSP_DP_CLEAR_SCREEN);
}

void digitalVTX::draw() {
    _sendSubcmd(MSP_DP_DRAW_SCREEN);
}

void digitalVTX::release() {
    _sendSubcmd(MSP_DP_RELEASE);
}

void digitalVTX::writeString(uint8_t row, uint8_t col, const char* str, bool blink, uint8_t fontPage) {
    uint8_t attr = (fontPage & MSP_DP_ATTR_FONTPAGE_MASK) | (blink ? MSP_DP_ATTR_BLINK : 0);
    size_t remaining = strlen(str);

    // Betaflight caps each WRITE_STRING at 30 chars, so longer strings are split across frames.
    do {
        uint8_t n = remaining > MSP_DP_MAX_STRING_LENGTH ? MSP_DP_MAX_STRING_LENGTH : remaining;
        uint8_t buf[4 + MSP_DP_MAX_STRING_LENGTH];
        buf[0] = MSP_DP_WRITE_STRING;
        buf[1] = row;
        buf[2] = col;
        buf[3] = attr;
        memcpy(buf + 4, str, n);
        _sendFrame('>', MSP_DISPLAYPORT, buf, 4 + n);

        str += n;
        col += n;
        remaining -= n;
    } while (remaining > 0);
}

void digitalVTX::setOptions(uint8_t fontIndex, uint8_t resolution) {
    uint8_t buf[3] = { MSP_DP_OPTIONS, fontIndex, resolution };
    _sendFrame('>', MSP_DISPLAYPORT, buf, 3);
}

// ---------------- State ----------------

void digitalVTX::setArmed(bool armed) {
    _armed = armed;
}

bool digitalVTX::getArmed() {
    return _armed;
}

void digitalVTX::setName(const char* name) {
    strncpy(_name, name, DIGITALVTX_NAME_MAX);
    _name[DIGITALVTX_NAME_MAX] = '\0';
}

uint8_t digitalVTX::getCanvasCols() {
    return _canvasCols;
}

uint8_t digitalVTX::getCanvasRows() {
    return _canvasRows;
}

bool digitalVTX::isConnected() {
    return _heardFromVtx && (millis() - _lastRequest < DIGITALVTX_LINK_TIMEOUT_MS);
}

// ---------------- MSP v1 framing ----------------
// $ M <dir> <size> <cmd> <payload...> <checksum>, checksum = XOR of size, cmd and payload.
// Requests from the VTX use '<'. Replies and DisplayPort pushes use '>'. Errors use '!'.

void digitalVTX::_sendFrame(char direction, uint8_t cmd, const uint8_t* data, uint8_t len) {
    uint8_t frame[6 + MSP_RX_MAX_PAYLOAD];
    if (len > MSP_RX_MAX_PAYLOAD) {
        len = MSP_RX_MAX_PAYLOAD;
    }

    frame[0] = '$';
    frame[1] = 'M';
    frame[2] = direction;
    frame[3] = len;
    frame[4] = cmd;
    uint8_t checksum = len ^ cmd;
    for (uint8_t i = 0; i < len; i++) {
        frame[5 + i] = data[i];
        checksum ^= data[i];
    }
    frame[5 + len] = checksum;

    _ser->write(frame, 6 + len);
}

void digitalVTX::_sendSubcmd(uint8_t subcmd) {
    _sendFrame('>', MSP_DISPLAYPORT, &subcmd, 1);
}

void digitalVTX::_parseByte(uint8_t c) {
    switch (_rxState) {
        case RX_IDLE:
            if (c == '$') _rxState = RX_HEADER_M;
            break;
        case RX_HEADER_M:
            _rxState = (c == 'M') ? RX_HEADER_DIR : RX_IDLE;
            break;
        case RX_HEADER_DIR:
            _rxState = (c == '<') ? RX_SIZE : RX_IDLE;
            break;
        case RX_SIZE:
            if (c > MSP_RX_MAX_PAYLOAD) {
                _rxState = RX_IDLE;     // too big to buffer; drop it
                break;
            }
            _rxSize = c;
            _rxChecksum = c;
            _rxState = RX_CMD;
            break;
        case RX_CMD:
            _rxCmd = c;
            _rxChecksum ^= c;
            _rxIndex = 0;
            _rxState = (_rxSize > 0) ? RX_PAYLOAD : RX_CHECKSUM;
            break;
        case RX_PAYLOAD:
            _rxBuf[_rxIndex++] = c;
            _rxChecksum ^= c;
            if (_rxIndex >= _rxSize) _rxState = RX_CHECKSUM;
            break;
        case RX_CHECKSUM:
            if (c == _rxChecksum) {
                _lastRequest = millis();
                _heardFromVtx = true;
                _handleRequest(_rxCmd, _rxBuf, _rxSize);
            }
            _rxState = RX_IDLE;
            break;
    }
}

// Replies mirror Betaflight 4.5 so the VTX treats this board as a Betaflight FC.
void digitalVTX::_handleRequest(uint8_t cmd, uint8_t* payload, uint8_t len) {
    switch (cmd) {
        case MSP_API_VERSION: {
            uint8_t buf[3] = { 0, 1, 46 };          // MSP protocol 0, API 1.46
            _sendFrame('>', cmd, buf, 3);
            break;
        }
        case MSP_FC_VARIANT: {
            const uint8_t buf[4] = { 'B', 'T', 'F', 'L' };
            _sendFrame('>', cmd, buf, 4);
            break;
        }
        case MSP_FC_VERSION: {
            uint8_t buf[3] = { 4, 5, 0 };
            _sendFrame('>', cmd, buf, 3);
            break;
        }
        case MSP_NAME:
            _sendFrame('>', cmd, (const uint8_t*) _name, strlen(_name));
            break;
        case MSP_STATUS:
        case MSP_STATUS_EX:
            _sendStatus(cmd);
            break;
        case MSP_SET_OSD_CANVAS:
            if (len >= 2) {
                _canvasCols = payload[0];
                _canvasRows = payload[1];
            }
            _sendFrame('>', cmd, nullptr, 0);       // ack
            break;
        case MSP_OSD_CANVAS: {
            uint8_t buf[2] = { _canvasCols, _canvasRows };
            _sendFrame('>', cmd, buf, 2);
            break;
        }
        default:
            _sendFrame('!', cmd, nullptr, 0);       // unsupported, same as Betaflight
            break;
    }
}

// Same layout as Betaflight's MSP_STATUS / MSP_STATUS_EX reply. Only the ARM bit
// (bit 0 of the flight mode flags) matters to the VTX; the rest is filler.
void digitalVTX::_sendStatus(uint8_t cmd) {
    uint8_t buf[26];
    uint8_t i = 0;
    uint32_t modeFlags = _armed ? 1 : 0;

    buf[i++] = 125; buf[i++] = 0;                   // u16 PID cycle time (us)
    buf[i++] = 0;   buf[i++] = 0;                   // u16 i2c errors
    buf[i++] = 0x21; buf[i++] = 0;                  // u16 sensors: acc | gyro
    buf[i++] = modeFlags & 0xFF;                    // u32 flight mode flags (bit 0 = ARM)
    buf[i++] = (modeFlags >> 8) & 0xFF;
    buf[i++] = (modeFlags >> 16) & 0xFF;
    buf[i++] = (modeFlags >> 24) & 0xFF;
    buf[i++] = 0;                                   // u8 PID profile index
    buf[i++] = 0;   buf[i++] = 0;                   // u16 system load
    if (cmd == MSP_STATUS_EX) {
        buf[i++] = 4;                               // u8 PID profile count
        buf[i++] = 0;                               // u8 rate profile index
    } else {
        buf[i++] = 0; buf[i++] = 0;                 // u16 gyro cycle time
    }
    buf[i++] = 0;                                   // u8 extra flight mode flag bytes
    buf[i++] = 0;                                   // u8 arming disable flag count
    buf[i++] = 0; buf[i++] = 0; buf[i++] = 0; buf[i++] = 0; // u32 arming disable flags
    buf[i++] = 0;                                   // u8 config state (reboot required)
    buf[i++] = 0;   buf[i++] = 0;                   // u16 CPU temp
    buf[i++] = 4;                                   // u8 rate profile count

    _sendFrame('>', cmd, buf, i);
}
