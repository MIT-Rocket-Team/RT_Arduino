#include <Wire.h>
#include "BQ76952.h"
#include "motor.h"

// CL86Y driver nets from the antenna pointer schematic.
constexpr uint8_t MOTOR1_PU = PB3;
constexpr uint8_t MOTOR1_DR = PB4;
constexpr uint8_t MOTOR1_MF = PB5;
constexpr uint8_t MOTOR1_ALM = PB0;
constexpr uint8_t MOTOR1_PEND = PB1;
constexpr uint8_t MOTOR2_PU = PA2;
constexpr uint8_t MOTOR2_DR = PA3;
constexpr uint8_t MOTOR2_MF = PA4;
constexpr uint8_t MOTOR2_ALM = PA5;
constexpr uint8_t MOTOR2_PEND = PA6;
constexpr uint16_t STEPS_PER_SWEEP = 400;
constexpr uint16_t STEP_INTERVAL_MS = 5;
constexpr uint8_t ENABLED_PROTECTIONS_SC_UV = 0x84;

Uart antennaSer(PA1, PC14);
BQ76952 bms(&Wire, BQ76952_DEFAULT_ADDR);
Motor antennaMotor1(MOTOR1_PU, MOTOR1_DR, MOTOR1_MF, MOTOR1_ALM, MOTOR1_PEND);
Motor antennaMotor2(MOTOR2_PU, MOTOR2_DR, MOTOR2_MF, MOTOR2_ALM, MOTOR2_PEND);

void reportMotorStatus(const char *phase, uint16_t stepNumber) {
  antennaSer.print(phase);
  antennaSer.print(" step=");
  antennaSer.print(stepNumber);
  antennaSer.print(" M1[PU=");
  antennaSer.print(digitalRead(MOTOR1_PU));
  antennaSer.print(" ALM=");
  antennaSer.print(antennaMotor1.alarmActive() ? "ACTIVE" : "clear");
  antennaSer.print(" PEND=");
  antennaSer.print(antennaMotor1.positionDone() ? "done]" : "moving]");
  antennaSer.print(" M2[PU=");
  antennaSer.print(digitalRead(MOTOR2_PU));
  antennaSer.print(" ALM=");
  antennaSer.print(antennaMotor2.alarmActive() ? "ACTIVE" : "clear");
  antennaSer.print(" PEND=");
  antennaSer.println(antennaMotor2.positionDone() ? "done]" : "moving]");
  antennaSer.print("BMS safety status A=0x");
  antennaSer.print(bms.safetyStatusA(), HEX);
  antennaSer.print(" enabled protections A=0x");
  antennaSer.println(bms.enabledProtectionsA(), HEX);
}

void rotateAndMonitor(bool clockwise, const char *phase) {
  antennaSer.print("Starting ");
  antennaSer.println(phase);
  antennaMotor1.setDirection(clockwise);
  antennaMotor2.setDirection(clockwise);

  for (uint16_t i = 0; i < STEPS_PER_SWEEP; ++i) {
    if (antennaMotor1.alarmActive() || antennaMotor2.alarmActive() ||
        bms.safetyStatusA() != 0) {
      antennaMotor1.disable();
      antennaMotor2.disable();
      antennaSer.println("CL86Y ALARM: both motor currents disabled; stopping sweep");
      reportMotorStatus(phase, i);
      return;
    }

    antennaMotor1.step(clockwise);
    antennaMotor2.step(clockwise);
    if ((i % 50) == 0 || antennaMotor1.positionDone() ||
        antennaMotor2.positionDone()) {
      reportMotorStatus(phase, i + 1);
    }
    delay(STEP_INTERVAL_MS);
  }
  reportMotorStatus(phase, STEPS_PER_SWEEP);
}

void setup() {
  antennaSer.begin(115200);
  delay(100);
  antennaSer.println("Antenna pointer CL86Y test");

  // Preserve the existing antenna_pointer transistor_on BMS setup.
  Wire.setSCL(PB6);
  Wire.setSDA(PB7);
  bms.begin();
  antennaSer.println("Entering config mode");
  bms.enterConfigMode();
  antennaSer.println("Configuring 12-cell BMS and SC/UV protection");
  bms.cellConfig(12);
  bms.cellSC20mV();
  bms.minCellVoltage(3.3);
  bms.cellUVandSC();
  antennaSer.println("Configuring DFETOFF");
  bms.dfetoffConfig();
  antennaSer.println("Enabling FETs and charge pump");
  bms.enableFet();
  bms.chargePumpEnable();
  bms.exitConfigMode();
  antennaSer.println("BMS transistor and SC/UV protection setup complete");

  antennaMotor1.begin();
  antennaMotor2.begin();
  antennaMotor1.enable();
  antennaMotor2.enable();
  antennaSer.println("Both CL86Y motor currents enabled");
  antennaSer.print("BMS FET status: 0x");
  antennaSer.println(bms.fetStatus(), HEX);
}

void loop() {
  rotateAndMonitor(true, "CW");
  delay(1000);
  rotateAndMonitor(false, "CCW");
  delay(1000);
}
