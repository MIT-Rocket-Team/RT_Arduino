/*
  UM982 ground station test

  Prints link health, position, heading and the measured PPS rate over the
  debug UART once a second.

  !! CHECK THE PINS. The GNSS UART and PPS pin below are copied from the flight
  computer (gpsSer / GPS_PULSE in Balius/flight_computer). Change them if the
  UM982 is wired differently on the ground station.

  Want to poke at the receiver without flashing anything? Plug the UM982 into
  your laptop with a USB-serial adapter and use um982_serial.py in this folder.
*/
#include <UM982.h>

Uart debugSer(PC7, PC6);
Uart gnssSer(PB12, PB13);
#define PPS_PIN PA15

// Pulses per second to ask for. 1 is the classic "PPS"; 10 lines up with the
// 10 Hz message rate set in UM982::begin().
#define PPS_HZ 1

UM982 gnss(&gnssSer);

// PPS edge counter. 'volatile' because an interrupt changes it behind
// loop()'s back; without it the compiler may cache an old value.
volatile uint32_t ppsCount = 0;
volatile uint32_t lastPpsMicros = 0;

void onPps() {
  ppsCount++;
  lastPpsMicros = micros();   // timestamp of the GNSS-aligned edge
}

uint32_t lastPrint = 0;
uint32_t lastPpsCount = 0;

void setup() {
  debugSer.begin(115200);
  delay(100);
  debugSer.println("UM982 ground station test");

  gnss.begin();               // 115200 baud + GGA/RMC/UNIHEADINGA at 10 Hz

  if (!gnss.setPPSFrequency(PPS_HZ)) {
    debugSer.println("PPS settings rejected by the driver (check PPS_HZ)");
  }

  pinMode(PPS_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(PPS_PIN), onPps, RISING);
}

void loop() {
  gnss.update();              // never blocks, call it every pass

  if (millis() - lastPrint < 1000) return;
  lastPrint = millis();

  // Copy the ISR's variables with interrupts off so we don't read a
  // half-updated value.
  noInterrupts();
  uint32_t count = ppsCount;
  interrupts();
  uint32_t edges = count - lastPpsCount;
  lastPpsCount = count;

  // 1) Link health. good should climb, bad should stay 0, acks should reach
  //    5 (4 setup commands + the PPS command) shortly after boot.
  debugSer.print("good: ");       debugSer.print(gnss.getGoodSentences());
  debugSer.print("  bad: ");      debugSer.print(gnss.getBadChecksums());
  debugSer.print("  overflow: "); debugSer.print(gnss.getOverflows());
  debugSer.print("  acks: ");     debugSer.println(gnss.getCommandAcks());

  // 2) Position. fix 1 = single, 4 = RTK fixed, 5 = RTK float.
  debugSer.print("fix: ");    debugSer.print(gnss.getFix());
  debugSer.print("  sats: "); debugSer.print(gnss.getNumSV());
  debugSer.print("  lat: ");  debugSer.print(gnss.getLat(), 8);
  debugSer.print("  lon: ");  debugSer.print(gnss.getLon(), 8);
  debugSer.print("  alt: ");  debugSer.print(gnss.getAltMSL(), 2);
  debugSer.print("  age ms: ");
  debugSer.println(millis() - gnss.position().rxMillis);

  // 3) Heading. Compare baseline with your tape measure.
  debugSer.print("heading: ");   debugSer.print(gnss.getHeading(), 2);
  debugSer.print("  pitch: ");   debugSer.print(gnss.getPitch(), 2);
  debugSer.print("  baseline: ");debugSer.print(gnss.getBaseline(), 3);
  debugSer.print("  type: ");    debugSer.print(gnss.getHeadingType());
  debugSer.print("  valid: ");   debugSer.println(gnss.headingValid());

  // 4) PPS. Edges counted in the last ~1 s should equal PPS_HZ once the
  //    receiver has a fix (most receivers hold PPS off until then).
  debugSer.print("PPS edges/s: "); debugSer.print(edges);
  debugSer.print("  (asked for "); debugSer.print(PPS_HZ);
  debugSer.println(")");
  debugSer.println();
}
