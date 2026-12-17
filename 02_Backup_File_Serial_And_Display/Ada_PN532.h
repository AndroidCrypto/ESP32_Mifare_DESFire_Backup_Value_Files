
#include <Wire.h>
#include <SPI.h>
#include <Adafruit_PN532.h>

#if defined(CONFIG_IDF_TARGET_ESP32) || (defined(ARDUINO_ARCH_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32S2) && !defined(CONFIG_IDF_TARGET_ESP32S3) && !defined(CONFIG_IDF_TARGET_ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32C5) && !defined(CONFIG_IDF_TARGET_ESP32C6) && !defined(CONFIG_IDF_TARGET_ESP32H2))
SPIClass nfcSPI(VSPI); // this is working with the TFT_eSPI library, VSPI = 3
#elif defined(CONFIG_IDF_TARGET_ESP32S3) || defined(__ESP32_S3__)
SPIClass nfcSPI(HSPI); // THis is working with LovyanGFX on an ESP32-S3 Board, HSPI = 1
#endif

Adafruit_PN532 nfc(NFC_SS, &nfcSPI);

uint32_t pn532VersionData = 0;

bool initNfc() {
  bool success = nfcSPI.begin(NFC_SCK, NFC_MISO, NFC_MOSI, NFC_SS);
  if (!success) {
    Serial.println("[PN532] Error. Failure in nfcSPI begin");
    return success;
  }

  success = nfc.begin();
  if (!success) {
    Serial.println("[PN532] Error. Failure in nfcSPI begin");
    return success;
  }

  pn532VersionData = nfc.getFirmwareVersion();
  if (!pn532VersionData) {
    Serial.print("[PN532] Error Didn't find PN53x board");
    return success;
  }
  // got data
  Serial.print("Found chip PN5");
  Serial.println((pn532VersionData >> 24) & 0xFF, HEX);
  Serial.print("Firmware ver. ");
  Serial.print((pn532VersionData >> 16) & 0xFF, DEC);
  Serial.print('.');
  Serial.println((pn532VersionData >> 8) & 0xFF, DEC);
  Serial.println("[PN532] NFC Reader is ready.");
  return true;
}

bool nfcSsetPassiveActivationRetries() {
/*
Wenn du nfc.setPassiveActivationRetries(0x10); in setup() setzt, wartet 
nfc.inListPassiveTarget() jeweils nur ca. 150 ms statt unendlich lange – 
dadurch springt das TFT-Display bei einem Druck auf den BOOT-Button 
praktisch ohne jede Verzögerung um!)
*/
    bool success = nfc.setPassiveActivationRetries(0x10);
  if (!success) {
    Serial.println("[PN532] Error. Failure in setPassiveActivationRetries");
    return success;
  } else {
    Serial.println("[PN532] NFC Reader setPassiveActivationRetries to 16.");
    return success;
  }
/*
  bool success = nfc.setPassiveActivationRetries(0xFF);
  if (!success) {
    Serial.println("[PN532] Error. Failure in setPassiveActivationRetries");
    return success;
  } else {
    Serial.println("[PN532] NFC Reader setPassiveActivationRetries to 255.");
    return success;
  }
*/  
}