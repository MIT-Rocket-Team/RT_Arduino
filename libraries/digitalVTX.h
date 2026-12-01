// Digital VTX (Walksnail Avatar / HDZero / DJI O3) OSD driver over MSP DisplayPort.
//
// The VTX expects to talk to a flight controller over MSP v1 at 115200 8N1.
// This class acts as that flight controller: it answers the VTX's polls the
// same way Betaflight does, and pushes OSD text using MSP_DISPLAYPORT (182).
//
// https://betaflight.com/docs/development/API/DisplayPort
// https://github.com/betaflight/betaflight/blob/master/src/main/io/displayport_msp.c
// https://github.com/betaflight/betaflight/blob/master/src/main/msp/msp.c
#pragma once
#include "Arduino.h"

// MSP v1 command IDs
#define MSP_API_VERSION     1
#define MSP_FC_VARIANT      2
#define MSP_FC_VERSION      3
#define MSP_NAME            10
#define MSP_STATUS          101
#define MSP_STATUS_EX       150
#define MSP_DISPLAYPORT     182
#define MSP_SET_OSD_CANVAS  188
#define MSP_OSD_CANVAS      189

// MSP_DISPLAYPORT sub-commands
#define MSP_DP_HEARTBEAT    0
#define MSP_DP_RELEASE      1
#define MSP_DP_CLEAR_SCREEN 2
#define MSP_DP_WRITE_STRING 3
#define MSP_DP_DRAW_SCREEN  4
#define MSP_DP_OPTIONS      5

// MSP_DP_WRITE_STRING attribute bits
#define MSP_DP_ATTR_FONTPAGE_MASK 0x03
#define MSP_DP_ATTR_BLINK         0x40

#define MSP_DP_MAX_STRING_LENGTH  30    // per WRITE_STRING frame (Betaflight limit)
#define MSP_RX_MAX_PAYLOAD        64
#define DIGITALVTX_HEARTBEAT_MS   500
#define DIGITALVTX_LINK_TIMEOUT_MS 1000
#define DIGITALVTX_NAME_MAX       16

class digitalVTX {
    public:
        digitalVTX(Uart* ser);
        void begin();

        // Call every loop. Answers VTX requests and sends the heartbeat. Non-blocking on RX.
        void update();

        // OSD drawing. Build a frame with clear() -> writeString()... -> draw().
        void clear();
        void writeString(uint8_t row, uint8_t col, const char* str, bool blink = false, uint8_t fontPage = 0);
        void draw();
        void release();                                   // hand the screen back to the VTX
        void setOptions(uint8_t fontIndex, uint8_t resolution); // optional; 0=SD 30x16, 1=HD 50x18, 3=60x22

        // Arm flag reported in MSP_STATUS. Walksnail leaves standby and starts DVR recording when armed.
        void setArmed(bool armed);
        bool getArmed();

        // Craft name returned for MSP_NAME (max 16 chars).
        void setName(const char* name);

        // Canvas size reported by the VTX via MSP_SET_OSD_CANVAS. Defaults to 53x20 until it reports.
        uint8_t getCanvasCols();
        uint8_t getCanvasRows();

        // True if the VTX has sent a valid request within the last second.
        bool isConnected();

    private:
        Uart* _ser;

        bool _armed;
        char _name[DIGITALVTX_NAME_MAX + 1];
        uint8_t _canvasCols;
        uint8_t _canvasRows;
        uint32_t _lastHeartbeat;
        uint32_t _lastRequest;
        bool _heardFromVtx;

        // MSP v1 request parser
        enum RxState { RX_IDLE, RX_HEADER_M, RX_HEADER_DIR, RX_SIZE, RX_CMD, RX_PAYLOAD, RX_CHECKSUM };
        RxState _rxState;
        uint8_t _rxSize;
        uint8_t _rxCmd;
        uint8_t _rxIndex;
        uint8_t _rxChecksum;
        uint8_t _rxBuf[MSP_RX_MAX_PAYLOAD];

        void _parseByte(uint8_t c);
        void _handleRequest(uint8_t cmd, uint8_t* payload, uint8_t len);
        void _sendFrame(char direction, uint8_t cmd, const uint8_t* data, uint8_t len);
        void _sendStatus(uint8_t cmd);
        void _sendSubcmd(uint8_t subcmd);
};
