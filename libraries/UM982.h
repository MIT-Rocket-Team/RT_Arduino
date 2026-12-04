#pragma once
#include "Arduino.h"
#include <stdint.h>

/*
    UM982 driver (Unicore dual-antenna RTK GNSS)

    How it differs from GPS.cpp (u-blox):
    - The UM982 talks TEXT, not a packed binary struct. Every message is one
      line ending in "\r\n":
        $GNGGA,...*hh          NMEA:    '$' start, *hh = 8-bit XOR checksum
        #UNIHEADINGA,...;...*hhhhhhhh   Unicore ASCII: '#' start, CRC32
    - So instead of "wait for 94 bytes then memcpy", we collect characters
      one at a time into a line buffer (feed()), and when the line ends we
      check its checksum and split it on commas.

    Messages we use:
      GGA         -> position, altitude, fix quality, satellites, HDOP
      RMC         -> date, ground speed, course over ground
      UNIHEADINGA -> dual-antenna heading, pitch, baseline, accuracy
*/

// GGA "fix quality" field. RTK_FIXED is the cm-level one.
enum UM982FixQuality : uint8_t {
    FIX_INVALID   = 0,
    FIX_SINGLE    = 1,  // plain GNSS, ~1-2 m
    FIX_DGPS      = 2,  // SBAS / differential
    FIX_RTK_FIXED = 4,  // RTK integer fix, ~1-2 cm
    FIX_RTK_FLOAT = 5,  // RTK float, ~10-50 cm
    FIX_DEAD_RECK = 6
};

/*
    Dual-antenna heading solution type (UNIHEADING "pos type" field).
    Only *_INT (integer ambiguity fixed) gives the ~0.1 deg heading the chip
    is sold for; FLOAT can be off by degrees; NONE means no heading.
*/
enum UM982HeadingType : uint8_t {
    HEADING_NONE         = 0,
    HEADING_L1_FLOAT     = 32,
    HEADING_NARROW_FLOAT = 34,
    HEADING_L1_INT       = 48,
    HEADING_WIDE_INT     = 49,
    HEADING_NARROW_INT   = 50  // best case: what you want in flight
};

struct UM982Position {
    double  lat = 0;          // deg, + = North   (double: float is only ~0.4 m)
    double  lon = 0;          // deg, + = East
    float   altMSL = 0;       // m above mean sea level
    float   hdop = 0;
    uint8_t numSV = 0;
    UM982FixQuality fix = FIX_INVALID;
    uint8_t hour = 0, min = 0, sec = 0;
    uint16_t ms = 0;          // UTC time of the fix
    uint32_t rxMillis = 0;    // millis() when it arrived (0 = never)
};

struct UM982Velocity {
    bool    valid = false;    // RMC status 'A'
    float   speed = 0;        // m/s over ground (converted from knots)
    float   course = 0;       // deg true, direction of travel
    uint8_t day = 0, month = 0;
    uint16_t year = 0;
    uint32_t rxMillis = 0;
};

struct UM982Heading {
    UM982HeadingType type = HEADING_NONE;
    float   heading = 0;      // deg from TRUE north, 0..360, ANT1 -> ANT2
    float   pitch = 0;        // deg, -90..90, + = ANT2 higher
    float   baseline = 0;     // m between antennas (sanity check vs. tape measure)
    float   headingStdDev = 0;// deg, 1 sigma
    float   pitchStdDev = 0;  // deg, 1 sigma
    uint8_t numSV = 0;        // satellites used in the heading solution
    uint32_t rxMillis = 0;
};

class UM982 {
  public:
    UM982(Uart* ser);
    void begin(uint32_t baud = 115200);

    // Call as often as possible from loop(). Never blocks: it only drains
    // bytes that are already sitting in the UART buffer.
    void update();

    // The real parser. update() just calls this for each byte. It's public so
    // you can unit-test the parser on your laptop by feeding it a log file.
    void feed(char c);

    // ---- Position (GGA) ----
    double  getLat()       { return _pos.lat; }
    double  getLon()       { return _pos.lon; }
    float   getAltMSL()    { return _pos.altMSL; }
    float   getHeight()    { return _pos.altMSL - _heightOffset; } // relative to zeroAlt()
    float   getHDOP()      { return _pos.hdop; }
    uint8_t getNumSV()     { return _pos.numSV; }
    UM982FixQuality getFix() { return _pos.fix; }
    bool    hasFix()       { return _pos.fix != FIX_INVALID; }
    const UM982Position& position() { return _pos; }

    // ---- Velocity / date (RMC) ----
    float   getSpeed()     { return _vel.speed; }   // m/s
    float   getCourse()    { return _vel.course; }  // deg true
    const UM982Velocity& velocity() { return _vel; }

    // ---- Dual-antenna heading (UNIHEADINGA) ----
    float   getHeading()   { return _hdg.heading; }
    float   getPitch()     { return _hdg.pitch; }
    float   getBaseline()  { return _hdg.baseline; }
    float   getHeadingStdDev() { return _hdg.headingStdDev; }
    UM982HeadingType getHeadingType() { return _hdg.type; }
    // Gate on this before trusting heading in control code.
    bool    headingValid() { return _hdg.type == HEADING_NARROW_INT ||
                                    _hdg.type == HEADING_WIDE_INT ||
                                    _hdg.type == HEADING_L1_INT; }
    const UM982Heading& heading() { return _hdg; }

    // ---- PPS (pulse-per-second) output ----
    // The UM982 has a PPS pin that pulses in sync with GNSS time. It's how you
    // line up your own clock (millis/micros) with GPS time to well under 1 us.
    //
    // setPPSFrequency(10) -> one pulse every 100 ms. The receiver takes a
    // whole-millisecond PERIOD, so the rate is rounded to the nearest 1 ms.
    // widthUs = how long the pin stays active; 0 picks half the period.
    // risingEdge = true: the pulse is a high level and its rising edge marks
    // the time. Returns false (and sends nothing) if the numbers are invalid.
    bool setPPSFrequency(float hz, uint32_t widthUs = 0, bool risingEdge = true);
    bool setPPSPeriod(uint32_t periodMs, uint32_t widthUs = 0, bool risingEdge = true);
    void disablePPS();
    uint32_t getPPSPeriodMs() { return _ppsPeriodMs; }   // 0 = disabled/unknown

    // Send any raw Unicore command (no "\r\n" needed). Handy for testing
    // things from the manual before you write a proper function for them.
    void sendCommand(const char* cmd);

    // ---- Same altitude helpers as GPS.cpp ----
    void  zeroAlt();
    float getMaxAlt()      { return _maxAlt; }

    // ---- Debug counters: if badChecksums climbs, suspect wiring/baud/noise ----
    uint32_t getGoodSentences() { return _good; }
    uint32_t getBadChecksums()  { return _badCk; }
    uint32_t getOverflows()     { return _overflow; }
    uint32_t getCommandAcks()   { return _acks; }

  private:
    Uart* _ser;

    // Line assembly. The longest message we parse (UNIHEADINGA) is ~200 chars.
    static const uint16_t LINE_MAX = 256;
    char     _line[LINE_MAX];
    uint16_t _len = 0;
    bool     _inLine = false;

    UM982Position _pos;
    UM982Velocity _vel;
    UM982Heading  _hdg;

    float _maxAlt = 0;
    float _heightOffset = 0;

    uint32_t _good = 0, _badCk = 0, _overflow = 0, _acks = 0;
    uint32_t _ppsPeriodMs = 0;

    void _processLine();
    bool _checkNmea();
    bool _checkUnicore();
    uint8_t _split(char* s, char** fields, uint8_t maxFields);
    void _parseGGA(char** f, uint8_t n);
    void _parseRMC(char** f, uint8_t n);
    void _parseUniHeading(char** f, uint8_t n);
};
