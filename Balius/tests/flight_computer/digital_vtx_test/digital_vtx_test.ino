#include <digitalVTX.h>

// Same UARTs as flight_computer.ino
Uart debugSer(PC7, PC6);
Uart digitalVTXSer(PB15, PB14);   // (RX, TX) -> Walksnail VTX TX, RX

digitalVTX dvtx(&digitalVTXSer);

uint32_t bootTime = 0;
uint32_t lastFrame = 0;
uint32_t lastPrint = 0;

void setup() {
  debugSer.begin(115200);
  delay(100);
  debugSer.println("Digital VTX OSD test starting");

  dvtx.begin();
  dvtx.setName("BALIUS");
  bootTime = millis();
}

void loop() {
  dvtx.update();   // answers VTX polls and sends heartbeats

  // Arm 10 s after boot so the goggles leave standby and start recording.
  dvtx.setArmed(millis() - bootTime > 10000);

  // Redraw at 10 Hz
  if (millis() - lastFrame >= 100) {
    lastFrame = millis();

    char line[32];
    uint32_t t = millis() - bootTime;
    dvtx.clear();
    snprintf(line, sizeof(line), "T+%lu.%lu", (unsigned long) (t / 1000), (unsigned long) ((t / 100) % 10));
    dvtx.writeString(1, 2, line);
    snprintf(line, sizeof(line), "CANVAS %uX%u", dvtx.getCanvasCols(), dvtx.getCanvasRows());
    dvtx.writeString(2, 2, line);
    dvtx.draw();
  }

  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();
    debugSer.print(dvtx.isConnected() ? "VTX connected" : "no requests from VTX");
    debugSer.print(dvtx.getArmed() ? ", armed" : ", safe");
    debugSer.print(", canvas ");
    debugSer.print(dvtx.getCanvasCols());
    debugSer.print("x");
    debugSer.println(dvtx.getCanvasRows());
  }
}
