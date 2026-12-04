#include "digitalVTX.h"

// Wire MCU TX -> VTX RX, MCU RX -> VTX TX, and share ground.
// Change these pins to the UART the VTX is connected to on your board.
Uart VTX_SER(PA3, PA2);   // (RX, TX)

digitalVTX vtx(&VTX_SER);

uint32_t lastFrame = 0;
uint32_t bootTime = 0;

void setup() {
  Serial.begin(115200);
  vtx.begin();
  vtx.setName("ROCKET");
  bootTime = millis();
}

void loop() {
  vtx.update();   // call every loop: answers VTX polls and sends heartbeats

  // Arm 10 s after boot so the goggles leave standby and start recording.
  vtx.setArmed(millis() - bootTime > 10000);

  // Redraw at 10 Hz
  if (millis() - lastFrame >= 100) {
    lastFrame = millis();

    char line[32];
    vtx.clear();
    uint32_t t = millis() - bootTime;
    snprintf(line, sizeof(line), "T+%lu.%lu", (unsigned long) (t / 1000), (unsigned long) ((t / 100) % 10));
    vtx.writeString(1, 2, line);
    vtx.writeString(2, 2, vtx.getArmed() ? "ARMED" : "SAFE", !vtx.getArmed());
    snprintf(line, sizeof(line), "CANVAS %ux%u", vtx.getCanvasCols(), vtx.getCanvasRows());
    vtx.writeString(3, 2, line);
    vtx.draw();
  }

  static uint32_t lastPrint = 0;
  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();
    Serial.println(vtx.isConnected() ? "VTX connected" : "no requests from VTX");
  }
}
