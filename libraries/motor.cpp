#include "motor.h"

Motor::Motor(uint8_t pulsePin, uint8_t directionPin, uint8_t enablePin,
             uint8_t alarmPin, uint8_t positionDonePin)
    : _pulsePin(pulsePin),
      _directionPin(directionPin),
      _enablePin(enablePin),
      _alarmPin(alarmPin),
      _positionDonePin(positionDonePin),
      _clockwiseLevel(HIGH),
      _enabled(false) {}

void Motor::begin() {
  pinMode(_pulsePin, OUTPUT);
  pinMode(_directionPin, OUTPUT);
  pinMode(_enablePin, OUTPUT);
  pinMode(_alarmPin, INPUT);
  pinMode(_positionDonePin, INPUT);

  digitalWrite(_pulsePin, HIGH);
  digitalWrite(_directionPin, _clockwiseLevel);
  // MF high disables the motor current; start in the safe disabled state.
  digitalWrite(_enablePin, HIGH);
  _enabled = false;
}

void Motor::enable() {
  setCurrentEnabled(true);
}

void Motor::disable() {
  setCurrentEnabled(false);
}

bool Motor::isEnabled() const {
  return _enabled;
}

void Motor::setClockwiseLevel(uint8_t level) {
  _clockwiseLevel = level ? HIGH : LOW;
}

void Motor::setDirection(bool clockwise) {
  digitalWrite(_directionPin, clockwise ? _clockwiseLevel : !_clockwiseLevel);
}

void Motor::step(bool clockwise, uint16_t pulseWidthUs) {
  if (!_enabled) return;

  setDirection(clockwise);
  // CL86Y advances on PU's falling edge. Keep PU high while idle and hold the
  // low pulse for at least the 2.5 us minimum specified by the driver manual.
  // The manual also specifies 125 us from a DIR transition to the PU edge.
  delayMicroseconds(125);
  digitalWrite(_pulsePin, HIGH);
  delayMicroseconds(2);
  digitalWrite(_pulsePin, LOW);
  delayMicroseconds(pulseWidthUs);
  digitalWrite(_pulsePin, HIGH);
}

void Motor::setCurrentEnabled(bool enabled) {
  // MF high is documented as invalid/disable; low allows motor current.
  digitalWrite(_enablePin, enabled ? LOW : HIGH);
  _enabled = enabled;
}

bool Motor::alarmActive() const {
  // The schematic's 10 k pull-up makes an asserted optocoupler output LOW.
  return digitalRead(_alarmPin) == LOW;
}

bool Motor::positionDone() const {
  // PEND is asserted when the optocoupler conducts, which pulls the net low.
  return digitalRead(_positionDonePin) == LOW;
}
