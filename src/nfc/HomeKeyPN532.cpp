#include "HomeKeyPN532.h"

#include <algorithm>
#include <cstdio>
#include <new>

namespace HomeKey {
namespace {
constexpr uint8_t kPn532CommandRfConfiguration = 0x32;
constexpr uint8_t kIso14443a106Kbps = 0x00;
constexpr size_t kPn532BufferSize = 255;
constexpr uint8_t kPn532StatusRead = 0x02;
constexpr uint8_t kPn532DataRead = 0x03;
constexpr uint8_t kPn532ControllerToHost = 0xD5;
constexpr uint8_t kPn532InDataExchange = 0x40;
constexpr uint8_t kPn532InDataExchangeResponse = 0x41;
constexpr size_t kMaxExtendedFrameDataLength = 8192;
}

HomeKeyPN532::HomeKeyPN532(SPIClass& spi, const PN532Pins& pins)
    : spi_(spi), pins_(pins) {}

HomeKeyPN532::~HomeKeyPN532() {
    releaseObjects();
}

void HomeKeyPN532::releaseObjects() {
    delete interface_;
    interface_ = nullptr;
}

void HomeKeyPN532::setPins(const PN532Pins& pins) {
    if (ready_) {
        setError("PN532 pins cannot be changed after successful begin(); construct a new reader");
        return;
    }
    // A failed begin may be retried after changing pins. Drop the old wrapper
    // objects first; the ESP32 SPI bus itself remains owned by SPIClass.
    releaseObjects();
    pins_ = pins;
}

uint16_t HomeKeyPN532::boundedTimeout(uint32_t timeoutMs) const {
    if (timeoutMs == 0) return 1;
    return static_cast<uint16_t>(std::min<uint32_t>(timeoutMs, 65535));
}

bool HomeKeyPN532::begin(uint32_t spiClockHz, uint32_t timeoutMs) {
    (void)timeoutMs; // The Seeed driver applies its own ACK and response timeouts.
    ready_ = false;
    lastTargetNumber_ = 0;
    releaseObjects();

    // On Arduino-ESP32, Seeed PN532_SPI applies SPI_CLOCK_DIV8 (2 MHz).
    // Its public API does not expose a configurable clock argument.
    spiClockHz_ = 2000000;
    (void)spiClockHz; // Compatibility parameter; frequency is controlled by the upstream driver.
    setError("Initializing Seeed PN532 backend");

    if (pins_.cs < 0 || pins_.sck < 0 || pins_.miso < 0 || pins_.mosi < 0) {
        setError("Invalid PN532 SPI pin configuration");
        return false;
    }

    if (pins_.reset >= 0) {
        pinMode(pins_.reset, OUTPUT);
        digitalWrite(pins_.reset, HIGH);
        delay(10);
        digitalWrite(pins_.reset, LOW);
        delay(10);
        digitalWrite(pins_.reset, HIGH);
        delay(100);
    }

    pinMode(pins_.cs, OUTPUT);
    digitalWrite(pins_.cs, HIGH);

    // Preconfigure the global/custom SPIClass with ESP32 pin routing. The Seeed
    // PN532_SPI::begin() calls SPI.begin() again; Arduino-ESP32 keeps an already
    // initialized bus and therefore preserves this pin routing.
    if (!spi_.begin(pins_.sck, pins_.miso, pins_.mosi, pins_.cs)) {
        setError("Arduino-ESP32 SPIClass::begin failed for the configured PN532 pins");
        return false;
    }

    interface_ = new (std::nothrow) PN532_SPI(spi_, static_cast<uint8_t>(pins_.cs));
    if (!interface_) {
        setError("Could not allocate Seeed PN532 SPI interface");
        return false;
    }
    // The vendored Seeed SPI interface is the transport implementation. The
    // HomeKey adapter issues only the PN532 commands it needs through this API.
    // A soft ESP32 restart does not necessarily power-cycle an externally
    // powered PN532. Give its RF/firmware state time to settle before the first
    // command; some warm-restart paths need a second wake/ACK attempt.
    interface_->begin();
    interface_->wakeup();
    delay(100);

    // SAMConfiguration returns D5 15 with no payload. Handle the zero-length
    // response explicitly, and retry startup because an ESP32-only restart may
    // leave an externally powered PN532 completing its previous RF/command state.
    if (!initializeSamConfiguration(timeoutMs)) {
        return false;
    }

    PN532Firmware firmware;
    if (!getFirmwareVersion(firmware)) {
        return false;
    }

    ready_ = true;
    setError("");
    return true;
}

bool HomeKeyPN532::getFirmwareVersion(PN532Firmware& firmware, uint32_t timeoutMs) {
    if (!interface_) {
        setError("PN532 SPI transport has not been constructed");
        return false;
    }

    // PN532 GetFirmwareVersion (0x02), response payload: IC, version, revision, support.
    constexpr uint8_t kGetFirmwareVersionCommand = 0x02;
    if (interface_->writeCommand(&kGetFirmwareVersionCommand, 1) != 0) {
        setError("Seeed PN532 SPI transport failed to send GetFirmwareVersion");
        return false;
    }

    uint8_t response[4] = {0};
    const int16_t responseLength = interface_->readResponse(
        response, sizeof(response), boundedTimeout(timeoutMs));
    if (responseLength < static_cast<int16_t>(sizeof(response))) {
        setError("PN532 returned an incomplete GetFirmwareVersion response");
        return false;
    }

    firmware.ic = response[0];
    firmware.version = response[1];
    firmware.revision = response[2];
    firmware.support = response[3];
    setError("");
    return true;
}

bool HomeKeyPN532::initializeSamConfiguration(uint32_t timeoutMs) {
    constexpr uint8_t kMaxAttempts = 3;
    for (uint8_t attempt = 0; attempt < kMaxAttempts; ++attempt) {
        if (attempt > 0) {
            Serial.printf("[NFC] Recovering PN532 SPI link before SAMConfiguration retry %u/%u.\n",
                          static_cast<unsigned>(attempt + 1),
                          static_cast<unsigned>(kMaxAttempts));
            // Reinitialize SPI settings/CS and repeat the Seeed wake-up pulse.
            // If RSTPD_N is connected, pulse the hardware reset as well.
            if (pins_.reset >= 0) {
                digitalWrite(pins_.reset, HIGH);
                delay(5);
                digitalWrite(pins_.reset, LOW);
                delay(10);
                digitalWrite(pins_.reset, HIGH);
                delay(100);
            }
            interface_->begin();
            interface_->wakeup();
            delay(100);
        }

        if (samConfiguration(timeoutMs)) {
            if (attempt > 0) {
                Serial.printf("[NFC] PN532 SAMConfiguration recovered on attempt %u.\n",
                              static_cast<unsigned>(attempt + 1));
            }
            return true;
        }

        Serial.printf("[NFC] PN532 SAMConfiguration attempt %u/%u failed: %s\n",
                      static_cast<unsigned>(attempt + 1),
                      static_cast<unsigned>(kMaxAttempts),
                      lastError_ ? lastError_ : "unknown transport error");
    }

    return false;
}

bool HomeKeyPN532::samConfiguration(uint32_t timeoutMs) {
    if (!interface_) {
        setError("PN532 driver/interface has not been constructed");
        return false;
    }

    // All SPI framing, ACK handling and short response-frame parsing remain in
    // the vendored Seeed transport. SAMConfiguration's D5 15 response has no
    // payload, so a zero-length read is accepted as success.
    constexpr uint8_t kSamConfigurationCommand = 0x14;
    const uint8_t parameters[] = {0x01, 0x14, 0x01}; // normal mode, 1 s, IRQ enabled

    const int8_t writeResult = interface_->writeCommand(
        &kSamConfigurationCommand, 1, parameters, sizeof(parameters));
    if (writeResult != 0) {
        if (writeResult == PN532_TIMEOUT) {
            setError("PN532 did not assert READY before the Seeed SPI ACK timeout");
        } else if (writeResult == PN532_INVALID_ACK) {
            setError("PN532 returned an invalid SPI ACK frame for SAMConfiguration");
        } else {
            setError("Seeed PN532 SPI writeCommand failed during SAMConfiguration");
        }
        return false;
    }

    uint8_t response[1] = {0};
    const int16_t responseLength = interface_->readResponse(
        response, sizeof(response), boundedTimeout(timeoutMs));
    if (responseLength < 0) {
        setError("Seeed PN532 SPI backend failed while reading SAMConfiguration response");
        return false;
    }
    if (responseLength != 0) {
        setError("SAMConfiguration returned an unexpected response payload");
        return false;
    }

    setError("");
    return true;
}

bool HomeKeyPN532::runRfConfiguration(const uint8_t* params, size_t length,
                                      uint32_t timeoutMs) {
    if (!interface_ || !params || length == 0 || length > 254) {
        setError("Invalid RFConfiguration parameters or PN532 interface");
        return false;
    }
    const uint8_t command = kPn532CommandRfConfiguration;
    if (interface_->writeCommand(&command, 1, params, static_cast<uint8_t>(length)) != 0) {
        setError("Seeed PN532 driver failed to write RFConfiguration command/ACK");
        return false;
    }

    // RFConfiguration also returns D5 33 with no response payload. A return
    // value of zero is success; only negative values indicate transport errors.
    uint8_t response[1] = {0};
    const int16_t result = interface_->readResponse(
        response, sizeof(response), boundedTimeout(timeoutMs));
    if (result < 0) {
        setError("Seeed PN532 driver failed while reading RFConfiguration response");
        return false;
    }
    return true;
}

bool HomeKeyPN532::configureHomeKeyRf(uint32_t timeoutMs) {
    if (!interface_) {
        setError("PN532 SPI interface has not been initialized");
        return false;
    }

    // Parameter sets used by the reference HomeKey-ESP32 PN532 reader.
    const uint8_t rfField[] = {0x01, 0x03};
    const uint8_t retries[] = {0x05, 0xFF, 0x01, 0x00};
    const uint8_t timing[] = {0x02, 0x00, 0x0B, 0x10};
    const uint8_t analog[] = {0x04, 0xFF};

    if (!runRfConfiguration(rfField, sizeof(rfField), timeoutMs)) return false;
    if (!runRfConfiguration(retries, sizeof(retries), timeoutMs)) return false;
    if (!runRfConfiguration(timing, sizeof(timing), timeoutMs)) return false;
    if (!runRfConfiguration(analog, sizeof(analog), timeoutMs)) return false;
    setError("");
    return true;
}

bool HomeKeyPN532::inCommunicateThru(const uint8_t* data, size_t length,
                                     std::vector<uint8_t>& response, uint32_t timeoutMs) {
    response.clear();
    if (!interface_ || !data || length == 0 || length > 255) {
        setError("Invalid InCommunicateThru payload or uninitialized PN532");
        return false;
    }
    // InCommunicateThru (0x42) is issued through the Seeed SPI transport.
    // Its response begins with the PN532 RF status byte, followed by RF data.
    const uint8_t command = 0x42; // PN532_COMMAND_INCOMMUNICATETHRU
    if (!interface_ || interface_->writeCommand(&command, 1, data,
                                                  static_cast<uint8_t>(length)) != 0) {
        setError("PN532 SPI backend failed to send InCommunicateThru command/ACK");
        return false;
    }

    uint8_t rx[kPn532BufferSize] = {0};
    const int16_t rxLength = interface_->readResponse(
        rx, sizeof(rx), boundedTimeout(timeoutMs));
    if (rxLength < 1) {
        setError("PN532 SPI backend returned no InCommunicateThru status byte");
        return false;
    }
    if (rx[0] != 0x00) {
        setError("PN532 InCommunicateThru returned a non-zero RF status");
        return false;
    }
    response.assign(rx + 1, rx + rxLength);
    setError("");
    return true;
}

bool HomeKeyPN532::inListPassiveTarget(PN532Target& target, uint32_t timeoutMs) {
    if (!interface_) {
        setError("PN532 SPI transport has not been constructed");
        return false;
    }

    // InListPassiveTarget (0x4A): one ISO14443-A target at 106 kbit/s.
    constexpr uint8_t kInListPassiveTargetCommand = 0x4A;
    const uint8_t parameters[] = {0x01, kIso14443a106Kbps};
    if (interface_->writeCommand(&kInListPassiveTargetCommand, 1,
                                 parameters, sizeof(parameters)) != 0) {
        lastTargetNumber_ = 0;
        setError("PN532 SPI transport failed to send InListPassiveTarget");
        return false;
    }

    uint8_t response[255] = {0};
    const int16_t responseLength = interface_->readResponse(
        response, sizeof(response), boundedTimeout(timeoutMs));
    if (responseLength < 0) {
        lastTargetNumber_ = 0;
        setError("PN532 SPI transport failed to read InListPassiveTarget response");
        return false;
    }
    if (responseLength == 0 || response[0] == 0) {
        lastTargetNumber_ = 0;
        return false; // No Type-A target is currently present.
    }
    if (response[0] != 1 || responseLength < 6) {
        lastTargetNumber_ = 0;
        setError("PN532 returned an incomplete InListPassiveTarget response");
        return false;
    }

    const uint8_t uidLength = response[5];
    if (responseLength < static_cast<int16_t>(6 + uidLength)) {
        lastTargetNumber_ = 0;
        setError("PN532 returned a truncated Type-A UID response");
        return false;
    }

    target.targetNumber = response[1];
    target.atqa = static_cast<uint16_t>((static_cast<uint16_t>(response[2]) << 8) | response[3]);
    target.sak = response[4];
    target.uid.assign(response + 6, response + 6 + uidLength);
    lastTargetNumber_ = target.targetNumber;
    setError("");
    return true;
}

bool HomeKeyPN532::pollHomeKeyTarget(const uint8_t* groupId, size_t groupIdLength,
                                     PN532Target& target, uint32_t timeoutMs) {
    uint8_t ecp[18];
    if (!buildHomeKeyEcp(groupId, groupIdLength, ecp)) {
        setError("HomeKey ECP requires the provisioned 8-byte Reader Group ID");
        return false;
    }

    std::vector<uint8_t> response;
    // Match the reference PN532 reader sequence: emit ECP with a short
    // transceive window, then perform InListPassiveTarget even when the
    // phone does not answer the ECP frame. A missing ECP response is not by
    // itself proof that the Type-A discovery command should be skipped.
    const bool ecpTransceiveOk = inCommunicateThru(ecp, sizeof(ecp), response, 50);
    const char* ecpError = lastError_;

    if (inListPassiveTarget(target, timeoutMs)) {
        setError("");
        return true;
    }

    // No card is an ordinary polling result. Retain an ECP transport failure
    // only when it actually occurred, so the application can emit a throttled
    // diagnostic without flooding the serial log on every empty poll.
    if (!ecpTransceiveOk) {
        setError(ecpError);
    } else {
        setError("");
    }
    return false;
}

bool HomeKeyPN532::readInDataExchangeResponse(std::vector<uint8_t>& response,
                                                   uint32_t timeoutMs) {
    response.clear();
    if (pins_.cs < 0) {
        setError("PN532 chip-select pin is not configured");
        return false;
    }

    const SPISettings settings(spiClockHz_, LSBFIRST, SPI_MODE0);
    const uint32_t started = millis();
    bool ready = false;

    // Poll the PN532 STATUS_READ register exactly as Seeed's SPI interface does.
    // This is intentionally kept separate from DATA_READ so the extended frame
    // parser can consume the complete response without the uint8_t size limit in
    // Seeed PN532_SPI::readResponse().
    do {
        spi_.beginTransaction(settings);
        digitalWrite(pins_.cs, LOW);
        (void)spi_.transfer(kPn532StatusRead);
        const uint8_t status = spi_.transfer(0x00);
        digitalWrite(pins_.cs, HIGH);
        spi_.endTransaction();

        if ((status & 0x01U) != 0) {
            ready = true;
            break;
        }
        delay(1);
    } while (static_cast<uint32_t>(millis() - started) < timeoutMs);

    if (!ready) {
        setError("PN532 timed out waiting for the InDataExchange response frame");
        return false;
    }

    spi_.beginTransaction(settings);
    digitalWrite(pins_.cs, LOW);
    delay(1);
    (void)spi_.transfer(kPn532DataRead);

    auto readByte = [this]() -> uint8_t { return spi_.transfer(0x00); };
    auto finishRead = [this]() {
        digitalWrite(pins_.cs, HIGH);
        spi_.endTransaction();
    };

    // The PN532 may emit a few leading bytes before the frame preamble. Search
    // a bounded window, matching the reference PN532 C++ parser behavior.
    uint8_t p0 = 0;
    uint8_t p1 = 0;
    uint8_t p2 = 0;
    bool foundPreamble = false;
    for (size_t i = 0; i < 12; ++i) {
        p0 = p1;
        p1 = p2;
        p2 = readByte();
        if (p0 == 0x00 && p1 == 0x00 && p2 == 0xFF) {
            foundPreamble = true;
            break;
        }
    }
    if (!foundPreamble) {
        finishRead();
        setError("PN532 InDataExchange response has no valid frame preamble");
        return false;
    }

    const uint8_t lengthByte = readByte();
    const uint8_t lengthChecksum = readByte();
    uint32_t frameDataLength = 0;
    if (lengthByte == 0xFF && lengthChecksum == 0xFF) {
        const uint8_t lengthMsb = readByte();
        const uint8_t lengthLsb = readByte();
        const uint8_t extendedChecksum = readByte();
        if (static_cast<uint8_t>(lengthMsb + lengthLsb + extendedChecksum) != 0x00) {
            finishRead();
            setError("PN532 InDataExchange extended-frame length checksum is invalid");
            return false;
        }
        frameDataLength = (static_cast<uint32_t>(lengthMsb) << 8) | lengthLsb;
    } else {
        if (static_cast<uint8_t>(lengthByte + lengthChecksum) != 0x00) {
            finishRead();
            setError("PN532 InDataExchange standard-frame length checksum is invalid");
            return false;
        }
        frameDataLength = lengthByte;
    }

    if (frameDataLength < 3) {
        // Consume DCS and postamble before releasing the bus.
        (void)readByte();
        (void)readByte();
        finishRead();
        setError("PN532 InDataExchange response frame is too short");
        return false;
    }

    if (frameDataLength > kMaxExtendedFrameDataLength) {
        // Drain the frame so the next PN532 command starts at a clean boundary.
        for (uint32_t i = 0; i < frameDataLength + 2U; ++i) (void)readByte();
        finishRead();
        setError("PN532 InDataExchange extended response exceeds the 8192-byte safety limit");
        return false;
    }

    std::vector<uint8_t> frameData(frameDataLength);
    uint8_t dataSum = 0;
    for (uint32_t i = 0; i < frameDataLength; ++i) {
        frameData[i] = readByte();
        dataSum = static_cast<uint8_t>(dataSum + frameData[i]);
    }
    const uint8_t dataChecksum = readByte();
    const uint8_t postamble = readByte();
    finishRead();

    if (static_cast<uint8_t>(dataSum + dataChecksum) != 0x00) {
        setError("PN532 InDataExchange response data checksum is invalid");
        return false;
    }
    if (postamble != 0x00) {
        setError("PN532 InDataExchange response postamble is invalid");
        return false;
    }
    if (frameData[0] != kPn532ControllerToHost ||
        frameData[1] != kPn532InDataExchangeResponse) {
        setError("PN532 returned an unexpected InDataExchange response code");
        return false;
    }
    const uint8_t rfStatus = static_cast<uint8_t>(frameData[2] & 0x3FU);
    if (rfStatus != 0) {
        static char rfStatusError[96];
        std::snprintf(rfStatusError, sizeof(rfStatusError),
                      "PN532 InDataExchange response reports RF status 0x%02X",
                      static_cast<unsigned>(rfStatus));
        setError(rfStatusError);
        return false;
    }

    // frameData = D5 41 <PN532 status> <ISO14443-4 APDU response...>
    // Match Seeed PN532::inDataExchange() semantics by stripping its status byte.
    response.assign(frameData.begin() + 3, frameData.end());
    setError("");
    return true;
}

bool HomeKeyPN532::inDataExchange(uint8_t targetNumber, const uint8_t* apdu,
                                  size_t apduLength, std::vector<uint8_t>& response,
                                  uint32_t timeoutMs) {
    response.clear();
    if (!interface_ || !apdu || apduLength == 0 || apduLength > 252) {
        setError("Invalid APDU length or uninitialized PN532");
        return false;
    }
    if (lastTargetNumber_ == 0 || targetNumber != lastTargetNumber_) {
        setError("Target number does not match the currently in-listed PN532 target");
        return false;
    }

    // Send InDataExchange through the Seeed transport so its SPI write framing
    // and ACK handling remain in use. The local response parser also supports
    // 16-bit-length extended frames used by larger HomeKey authentication data.
    const uint8_t commandHeader[] = {kPn532InDataExchange, targetNumber};
    if (interface_->writeCommand(commandHeader, sizeof(commandHeader), apdu,
                                 static_cast<uint8_t>(apduLength)) != 0) {
        setError("Seeed PN532 SPI backend failed to send InDataExchange command or receive ACK");
        return false;
    }

    return readInDataExchangeResponse(response, boundedTimeout(timeoutMs));
}

bool HomeKeyPN532::inRelease(uint8_t targetNumber, uint32_t timeoutMs) {
    if (!interface_) {
        setError("PN532 SPI transport has not been constructed");
        return false;
    }
    if (lastTargetNumber_ != 0 && targetNumber != lastTargetNumber_) {
        setError("Target number does not match the currently in-listed PN532 target");
        return false;
    }

    // InRelease (0x52). A zero-length response payload is a valid success.
    const uint8_t command[] = {0x52, targetNumber};
    if (interface_->writeCommand(command, sizeof(command)) != 0) {
        setError("Seeed PN532 SPI transport failed to send InRelease");
        return false;
    }
    uint8_t response[1] = {0};
    const int16_t responseLength = interface_->readResponse(
        response, sizeof(response), boundedTimeout(timeoutMs));
    if (responseLength < 0) {
        setError("Seeed PN532 SPI transport failed to read InRelease response");
        return false;
    }

    lastTargetNumber_ = 0;
    setError("");
    return true;
}

uint16_t HomeKeyPN532::crc16A(const uint8_t* data, size_t length) {
    uint16_t crc = 0x6363;
    for (size_t i = 0; i < length; ++i) {
        uint8_t byte = data[i] ^ static_cast<uint8_t>(crc & 0x00FF);
        byte ^= static_cast<uint8_t>(byte << 4);
        crc = static_cast<uint16_t>((crc >> 8) ^ (static_cast<uint16_t>(byte) << 8) ^
                                    (static_cast<uint16_t>(byte) << 3) ^ (byte >> 4));
    }
    return crc;
}

bool HomeKeyPN532::buildHomeKeyEcp(const uint8_t* groupId, size_t groupIdLength,
                                  uint8_t out[18]) {
    if (!groupId || groupIdLength != 8 || !out) return false;
    const uint8_t header[8] = {0x6A, 0x02, 0xCB, 0x02, 0x06, 0x02, 0x11, 0x00};
    std::copy(header, header + sizeof(header), out);
    std::copy(groupId, groupId + 8, out + 8);
    const uint16_t crc = crc16A(out, 16);
    out[16] = static_cast<uint8_t>(crc & 0xFF);
    out[17] = static_cast<uint8_t>(crc >> 8);
    return true;
}

} // namespace HomeKey
