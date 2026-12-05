#pragma once

#include <Arduino.h>
#include <functional>
#include <memory>
#include "PreferencesCredentialStore.h"
#include "homespan/HomeKeyNFCAccess.h"
#include "homespan/HomeKeyHardwareFinish.h"
#include <ddk/session/AuthOutcome.h>
#include <ddk/session/Flow.h>

namespace HomeKeyESP32NS {

struct Pins {
    int8_t sck = 18;
    int8_t miso = 19;
    int8_t mosi = 23;
    int8_t ss = 5;
    // Optional active-low PN532 RSTPD_N connection. Leave -1 when not wired.
    int8_t reset = -1;
};

struct Config {
    Pins pins{};
    uint16_t pollTimeoutMs = 500;
    ddk::Flow targetFlow = ddk::Flow::Fast;
    uint8_t authenticationPolicy = 0x01;
    bool sendEcpPolling = true;
};

enum class Error : uint8_t {
    None,
    PreferencesInitFailed,
    Pn532NotFound,
    Pn532SamConfigFailed,
    Pn532RfConfigFailed,
    ReaderNotProvisioned,
    ApduTransportFailed,
    HomeKeySelectRejected,
    SelectResponseInvalid,
    AuthenticationFailed,
    InternalError,
    MultipleInstances
};

class HomeKeyESP32 {
public:
    using ErrorCallback = std::function<void(Error, const char*)>;
    using AuthCallback = std::function<void(const ddk::AuthOutcome&)>;
    using TagCallback = std::function<void(const uint8_t* uid, size_t uidLength)>;
    using ReadyCallback = std::function<void()>;

    using ControllerCallback = void (*)();

    explicit HomeKeyESP32(PreferencesCredentialStore& store);
    ~HomeKeyESP32();
    HomeKeyESP32(const HomeKeyESP32&) = delete;
    HomeKeyESP32& operator=(const HomeKeyESP32&) = delete;

    /** Configure pins and the NFC polling parameters before begin(). */
    HomeKeyESP32& config(const Config& config);
    HomeKeyESP32& config(const Pins& pins,
                           uint16_t pollTimeoutMs = 500,
                           bool sendEcpPolling = true);
    HomeKeyESP32& pinConfig(const Pins& pins);

    /** Attach the selected Wallet card finish to the current AccessoryInformation service.
     *  Call immediately after creating Service::AccessoryInformation().
     */
    bool setCardFinish(WalletKeyColor color);

    /** Add the Apple Home NFCAccess service to the current accessory. */
    HomeKeyNFCAccessService* addNFCAccessService();

    /** Return a HomeSpan-compatible callback. Call after homeSpan.begin().
     *  HomeKeyESP32::loop() performs the actual issuer reconciliation after
     *  homeSpan.poll() has restored the persisted controller list.
     */
    ControllerCallback setController();

    static uint8_t instanceCount();

    bool begin();
    bool begin(const Config& config);
    void loop();
    bool readerReady() const;

    void onReaderReady(ReadyCallback callback);
    void onAuthenticated(AuthCallback callback);
    void onAuthenticationFailed(AuthCallback callback);
    void onTagDetected(TagCallback callback);
    void onError(ErrorCallback callback);

private:
    class Impl;
    PreferencesCredentialStore& store_;
    std::unique_ptr<Impl> impl_;
    bool cardFinishAdded_ = false;
    HomeKeyNFCAccessService* nfcAccessService_ = nullptr;

    static uint8_t instanceCount_;
    static HomeKeyESP32* controllerCallbackOwner_;
    static void controllerCallbackThunk_();
};

} // namespace HomeKeyESP32NS

// Short aliases keep sketch code ergonomic while avoiding collision with Arduino symbols.
using HomeKeyESP32 = HomeKeyESP32NS::HomeKeyESP32;
using HomeKeyConfig = HomeKeyESP32NS::Config;
using HomeKeyPins = HomeKeyESP32NS::Pins;
using HomeKeyError = HomeKeyESP32NS::Error;
using HomeKeyWalletColor = HomeKeyESP32NS::WalletKeyColor;
using HomeKeyESP32NS::Tan;
using HomeKeyESP32NS::Gold;
using HomeKeyESP32NS::Silver;
using HomeKeyESP32NS::Black;
