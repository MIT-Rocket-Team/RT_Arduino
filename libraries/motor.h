#pragma once

#include <Arduino.h>

// Basic pulse/direction interface for a CL86Y stepper driver.
// The optocoupler inputs are driven as single-ended signals (signal+ driven,
// signal- tied to the board's common), as in the antenna pointer schematic.
class Motor {
 public:
  Motor(uint8_t pulsePin, uint8_t directionPin, uint8_t enablePin,
        uint8_t alarmPin, uint8_t positionDonePin);

  void begin();
  void enable();
  void disable();
  bool isEnabled() const;

  // Direction polarity is application-specific; default CW is HIGH.
  void setClockwiseLevel(uint8_t level);
  void setDirection(bool clockwise);
  void step(bool clockwise, uint16_t pulseWidthUs = 5);

  // CL86Y MF input is active HIGH to disable motor current. These methods
  // provide an explicit current enable/disable independent of pulse output.
  void setCurrentEnabled(bool enabled);
  bool alarmActive() const;
  bool positionDone() const;

 private:
  uint8_t _pulsePin;
  uint8_t _directionPin;
  uint8_t _enablePin;
  uint8_t _alarmPin;
  uint8_t _positionDonePin;
  uint8_t _clockwiseLevel;
  bool _enabled;
};
