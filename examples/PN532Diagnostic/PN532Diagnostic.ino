#include <nfc/HomeKeyPN532.h>

// Standalone PN532 hardware diagnostic. This does not implement HomeKey
// authentication; it checks the bundled SPI transport, Type-A discovery,
// and a diagnostic SELECT APDU using the same adapter as the library.

static constexpr int PIN_SCK = 18;
static constexpr int PIN_MISO = 19;
static constexpr int PIN_MOSI = 23;
static constexpr int PIN_SS = 5;

HomeKey::PN532Pins readerPins;
HomeKey::HomeKeyPN532 reader(SPI, readerPins);

void printHex(const uint8_t* data, size_t length) {
  for (size_t i = 0; i < length; ++i) Serial.printf("%02X ", data[i]);
  Serial.println();
}

void setup() {
  Serial.begin(115200);
  delay(300);

  readerPins.cs = PIN_SS;
  readerPins.sck = PIN_SCK;
  readerPins.miso = PIN_MISO;
  readerPins.mosi = PIN_MOSI;
  reader.setPins(readerPins);

  if (!reader.begin()) {
    Serial.printf("PN532 initialization failed: %s\n", reader.lastError());
    return;
  }

  HomeKey::PN532Firmware firmware;
  if (!reader.getFirmwareVersion(firmware)) {
    Serial.printf("Could not read PN532 firmware: %s\n", reader.lastError());
    return;
  }
  Serial.printf("PN532 detected; IC=0x%02X firmware=%u.%u support=0x%02X\n",
                firmware.ic, firmware.version, firmware.revision, firmware.support);

  if (!reader.configureHomeKeyRf()) {
    Serial.printf("RFConfiguration failed: %s\n", reader.lastError());
    return;
  }
  Serial.println("PN532 SPI transport and RF configuration ready.");
}

void loop() {
  HomeKey::PN532Target target;
  if (!reader.inListPassiveTarget(target, 100)) return;

  Serial.printf("Type-A target found; UID length=%u (diagnostic only).\n",
                static_cast<unsigned>(target.uid.size()));

  // SELECT is a diagnostic probe only. A response does not prove HomeKey
  // authentication; the complete DDK protocol is exercised by HomeKeyESP32.
  const uint8_t selectHomeKey[] = {
    0x00, 0xA4, 0x04, 0x00, 0x07, 0xA0, 0x00, 0x00, 0x08, 0x58, 0x01, 0x01, 0x00
  };
  std::vector<uint8_t> response;
  if (reader.inDataExchange(target.targetNumber, selectHomeKey,
                            sizeof(selectHomeKey), response)) {
    Serial.print("SELECT APDU response: ");
    printHex(response.data(), response.size());
  } else {
    Serial.printf("APDU exchange failed: %s\n", reader.lastError());
  }

  (void)reader.inRelease(target.targetNumber);
  delay(250);
}
