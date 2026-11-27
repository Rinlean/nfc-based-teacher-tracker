#include "si512_reader.h"

Si512Reader reader;

void setup() {
  Serial.begin(115200);
  reader.begin();
  Serial.println("Tap a 13.56 MHz Type A test tag");
}

void loop() {
  bool cardAnswered;
  const auto status = reader.selectCard(&cardAnswered);
  if (status != MFRC522::STATUS_OK) {
    static unsigned long lastReport = 0;
    if (millis() - lastReport >= 3000 || cardAnswered) {
      Serial.print(cardAnswered ? "UID selection: " : "Type A request: ");
      Serial.println(reader.GetStatusCodeName(status));
      lastReport = millis();
    }
    delay(30);
    return;
  }
  Serial.print("Tag UID: ");
  for (byte i = 0; i < reader.uid.size; ++i) {
    Serial.printf("%02X", reader.uid.uidByte[i]);
  }
  Serial.println();
  reader.PICC_HaltA();
}
