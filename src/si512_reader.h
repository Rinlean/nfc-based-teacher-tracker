#pragma once

#include <Arduino.h>
#include <SPI.h>
#include <MFRC522.h>

class Si512Reader : public MFRC522 {
 public:
  static constexpr uint8_t RST_PIN = 22;

  Si512Reader() : MFRC522(27, MFRC522::UNUSED_PIN) {}

  void begin() {
    // Hardware-reset readers that wire RST to GPIO22 (e.g. RC522); harmless if RST is unconnected.
    pinMode(RST_PIN, OUTPUT);
    digitalWrite(RST_PIN, LOW);
    delay(5);
    digitalWrite(RST_PIN, HIGH);
    delay(50);

    SPI.begin(18, 19, 23, 27);
    PCD_Init();
    PCD_WriteRegister(TxModeReg, 0);
    PCD_WriteRegister(RxModeReg, 0);
    PCD_WriteRegister(ModWidthReg, 0x26);
    Serial.printf("Reader VersionReg: 0x%02X\n", PCD_ReadRegister(VersionReg));
    // Si512 ControlReg bit 4 enables initiator mode for passive cards.
    PCD_SetRegisterBitMask(ControlReg, 0x10);
    delay(5);
    const byte control = PCD_ReadRegister(ControlReg);
    const byte tx = PCD_ReadRegister(TxControlReg);
    Serial.printf("Initiator bit: %u, antenna enable bits: %u\n", (control >> 4) & 1, tx & 3);
  }

  StatusCode selectCard(bool* cardAnswered = nullptr) {
    byte atqa[2];
    byte size = sizeof(atqa);
    const auto status = PICC_RequestA(atqa, &size);
    const bool answered = status == STATUS_OK || status == STATUS_COLLISION;
    if (cardAnswered) *cardAnswered = answered;
    return answered ? PICC_Select(&uid) : status;
  }
};
