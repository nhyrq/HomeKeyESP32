#pragma once

#include <Arduino.h>
#include <SPI.h>
#include <vector>

#include "../third_party/SeeedPN532/PN532_SPI.h"

namespace HomeKey {

struct PN532Pins {
    int8_t cs = 5;
    int8_t sck = 18;
    int8_t miso = 19;
    int8_t mosi = 23;
    int8_t reset = -1;
};

struct PN532Firmware {
    uint8_t ic = 0;
    uint8_t version = 0;
    uint8_t revision = 0;
    uint8_t support = 0;
};

struct PN532Target {
    uint8_t targetNumber = 0;
    uint16_t atqa = 0;
    uint8_t sak = 0;
    // Diagnostic metadata only. This value is never used as HomeKey authorization.
    std::vector<uint8_t> uid;
};

// HomeKey-specific PN532 adapter using the vendored Seeed-Studio/PN532 1.1.0
// SPI transport. HomeKey commands are issued through the transport interface;
// InDataExchange has a local parser for standard and extended response frames.
class HomeKeyPN532 {
public:
    explicit HomeKeyPN532(SPIClass& spi = SPI, const PN532Pins& pins = PN532Pins());
    ~HomeKeyPN532();

    HomeKeyPN532(const HomeKeyPN532&) = delete;
    HomeKeyPN532& operator=(const HomeKeyPN532&) = delete;

    // Pins must be set before begin(). On Arduino-ESP32 the Seeed backend
    // currently applies SPI_CLOCK_DIV8 (2 MHz); its public API has no clock setter.
    void setPins(const PN532Pins& pins);
    bool begin(uint32_t spiClockHz = 1000000, uint32_t timeoutMs = 1000);
    bool getFirmwareVersion(PN532Firmware& firmware, uint32_t timeoutMs = 1000);
    bool samConfiguration(uint32_t timeoutMs = 1000);
    bool configureHomeKeyRf(uint32_t timeoutMs = 1000);

    // Raw Type-A transceive used for Enhanced Contactless Polling (ECP).
    bool inCommunicateThru(const uint8_t* data, size_t length,
                           std::vector<uint8_t>& response, uint32_t timeoutMs = 1000);
    bool inListPassiveTarget(PN532Target& target, uint32_t timeoutMs = 300);
    bool pollHomeKeyTarget(const uint8_t* groupId, size_t groupIdLength,
                           PN532Target& target, uint32_t timeoutMs = 300);
    bool inDataExchange(uint8_t targetNumber, const uint8_t* apdu, size_t apduLength,
                        std::vector<uint8_t>& response, uint32_t timeoutMs = 1000);
    bool inRelease(uint8_t targetNumber, uint32_t timeoutMs = 500);

    static bool buildHomeKeyEcp(const uint8_t* groupId, size_t groupIdLength,
                                uint8_t out[18]);
    static uint16_t crc16A(const uint8_t* data, size_t length);

    const PN532Pins& pins() const { return pins_; }
    bool isReady() const { return ready_; }
    uint32_t spiClockHz() const { return spiClockHz_; }
    // This backend owns status polling internally; no raw SPI status is exposed.
    const char* backendName() const { return "Seeed-compatible PN532 SPI backend"; }
    const char* lastError() const { return lastError_; }

private:
    bool runRfConfiguration(const uint8_t* params, size_t length, uint32_t timeoutMs);
    bool readInDataExchangeResponse(std::vector<uint8_t>& response, uint32_t timeoutMs);
    bool initializeSamConfiguration(uint32_t timeoutMs);
    uint16_t boundedTimeout(uint32_t timeoutMs) const;
    void setError(const char* message) { lastError_ = message; }
    void releaseObjects();

    SPIClass& spi_;
    PN532Pins pins_;
    PN532_SPI* interface_ = nullptr;
    uint32_t spiClockHz_ = 2000000;
    bool ready_ = false;
    uint8_t lastTargetNumber_ = 0;
    const char* lastError_ = "Not initialized";
};

} // namespace HomeKey
