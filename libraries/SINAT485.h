#ifndef SINAT485_H
#define SINAT485_H

#include <Arduino.h>

class SINAT485 {
  public:
    SINAT485(HardwareSerial* incloSer);
    void begin();

    // Returns true if X and Y are read successfully
    bool readTilt(float& x, float& y);

  private:
    HardwareSerial* _incloSer;

    uint16_t calculateCRC(
        const uint8_t* data,
        size_t length
    );
};

#endif
