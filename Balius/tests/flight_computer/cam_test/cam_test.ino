// RunCam analog camera test: asks the camera what it supports, then draws text on its video.
// Protocol: https://support.runcam.com/hc/en-us/articles/360014537794-RunCam-Device-Protocol
#include <cam.h>

// Same UARTs as flight_computer.ino
Uart debugSer(PC7, PC6);
Uart CAM0_SER(PE7, PE8);

cam cam0(&CAM0_SER);

const char* featureNames[] = {
  "power button", "wifi/mode button", "change mode", "5-key OSD remote",
  "settings access", "DISPLAYPORT (text overlay)", "start recording", "stop recording",
  "(bit 8)", "FC attitude"
};

uint32_t bootTime = 0;
uint32_t lastFrame = 0;
uint8_t spinnerIndex = 0;

uint8_t crc8_dvb_s2(uint8_t crc, uint8_t a) {
  crc ^= a;
  for (int i = 0; i < 8; i++) {
    crc = (crc & 0x80) ? (crc << 1) ^ 0xD5 : (crc << 1);
  }
  return crc;
}

// Sends GET_DEVICE_INFO and prints the reply: CC <protocol version> <features lo> <features hi> <crc>
void checkCamera() {
  while (CAM0_SER.available()) CAM0_SER.read();   // drop anything left over
  cam0.getInfo();

  uint8_t reply[5];
  uint8_t n = 0;
  uint32_t start = millis();
  while (n < 5 && millis() - start < 500) {
    if (CAM0_SER.available()) reply[n++] = CAM0_SER.read();
  }

  debugSer.print("Analog camera: ");
  if (n == 0) {
    debugSer.println("no reply (check wiring, TX/RX crossed, camera powered)");
    return;
  }

  debugSer.print("reply");
  for (uint8_t i = 0; i < n; i++) {
    debugSer.print(reply[i] < 0x10 ? " 0" : " ");
    debugSer.print(reply[i], HEX);
  }
  debugSer.println();

  if (n < 5 || reply[0] != 0xCC) {
    debugSer.println("  incomplete or bad header");
    return;
  }

  uint8_t crc = 0;
  for (uint8_t i = 0; i < 4; i++) crc = crc8_dvb_s2(crc, reply[i]);
  if (crc != reply[4]) {
    debugSer.println("  CRC mismatch");
    return;
  }

  uint16_t features = reply[2] | (reply[3] << 8);   // assumed little-endian, as in Betaflight
  debugSer.print("  protocol version ");
  debugSer.print(reply[1]);
  debugSer.print(", features 0x");
  debugSer.println(features, HEX);
  for (uint8_t bit = 0; bit < 10; bit++) {
    if (features & (1 << bit)) {
      debugSer.print("    - ");
      debugSer.println(featureNames[bit]);
    }
  }
  if (!(features & (1 << 5))) {
    debugSer.println("  WARNING: no DisplayPort bit, this camera may ignore text");
  }
}

void setup() {
  debugSer.begin(115200);
  delay(100);
  debugSer.println("RunCam analog camera test starting");

  cam0.begin();

  // 1) Ask which character sets the camera has (READ_SETTING_DETAIL on setting 0)
  const uint8_t readCharset[] = {0xCC, 0x11, 0x00, 0x00, 0x90};
  while (CAM0_SER.available()) CAM0_SER.read();
  CAM0_SER.write(readCharset, sizeof(readCharset));
  delay(300);
  debugSer.print("charset detail:");
  while (CAM0_SER.available()) {
    uint8_t b = CAM0_SER.read();
    debugSer.print(' '); debugSer.print(b, HEX);
    if (b >= 0x20 && b < 0x7F) { debugSer.print('('); debugSer.print((char) b); debugSer.print(')'); }
  }
  debugSer.println();

  // 2) Switch to charset 0 (the Betaflight font, per Betaflight's RunCam code)
  const uint8_t setCharset0[] = {0xCC, 0x13, 0x00, 0x01, 0x96};
  while (CAM0_SER.available()) CAM0_SER.read();
  CAM0_SER.write(setCharset0, sizeof(setCharset0));
  delay(300);
  debugSer.print("set charset reply:");
  while (CAM0_SER.available()) { debugSer.print(' '); debugSer.print(CAM0_SER.read(), HEX); }
  debugSer.println();

  delay(2000);   // give the camera time to boot

  checkCamera();

  // Label is written once; text stays on screen until overwritten.
  char label[] = "CAM TEST";
  cam0.writeString(label, strlen(label), 1, 1);

  bootTime = millis();
}

void loop() {
  // // Update the timer and spinner at 5 Hz
  // if (millis() - lastFrame >= 200) {
  //   lastFrame = millis();

  //   // Fixed-width timer so each write fully overwrites the last one
  //   char line[16];
  //   uint32_t t = millis() - bootTime;
  //   snprintf(line, sizeof(line), "T+%04lu.%lu", (unsigned long) (t / 1000), (unsigned long) ((t / 100) % 10));
  //   cam0.writeString(line, strlen(line), 1, 2);

  //   // Single-character spinner tests writeChar
  //   const char spinner[] = "|/-\\";
  //   cam0.writeChar(spinner[spinnerIndex], 1, 3);
  //   spinnerIndex = (spinnerIndex + 1) % 4;
  // }
}
