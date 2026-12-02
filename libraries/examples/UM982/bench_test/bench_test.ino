#include <UM982.h>

// UM982 on a hardware UART. Pins copied from the GPS example: change them to
// match your board.
Uart UM982_SER(PA1, PA0);
UM982 gnss(&UM982_SER);

unsigned long last;

void setup() {
  Serial.begin(115200);   // USB serial, for printing
  gnss.begin();           // sends the setup commands, receiver should ack 4
}

void loop() {
  gnss.update();          // call as often as possible, it never blocks

  if (millis() - last > 1000) {
    last = millis();

    // 1) Link health. good should climb every second, bad should stay 0.
    //    acks should reach 4 shortly after boot (one per setup command).
    Serial.print("good: ");      Serial.print(gnss.getGoodSentences());
    Serial.print("  bad: ");     Serial.print(gnss.getBadChecksums());
    Serial.print("  overflow: ");Serial.print(gnss.getOverflows());
    Serial.print("  acks: ");    Serial.println(gnss.getCommandAcks());

    // 2) Position (GGA). fix 1 = single, 4 = RTK fixed, 5 = RTK float.
    Serial.print("fix: ");   Serial.print(gnss.getFix());
    Serial.print("  sats: ");Serial.print(gnss.getNumSV());
    Serial.print("  lat: "); Serial.print(gnss.getLat(), 8);
    Serial.print("  lon: "); Serial.print(gnss.getLon(), 8);
    Serial.print("  alt: "); Serial.print(gnss.getAltMSL(), 2);
    Serial.print("  age ms: ");
    Serial.println(millis() - gnss.position().rxMillis);

    // 3) Heading (UNIHEADINGA). Compare baseline to your tape measure.
    Serial.print("heading: "); Serial.print(gnss.getHeading(), 2);
    Serial.print("  pitch: "); Serial.print(gnss.getPitch(), 2);
    Serial.print("  baseline: "); Serial.print(gnss.getBaseline(), 3);
    Serial.print("  type: ");  Serial.print(gnss.getHeadingType());
    Serial.print("  valid: "); Serial.println(gnss.headingValid());
    Serial.println();
  }
}
