#include "HomeKeyESP32.h"

#include <SPI.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <vector>

#include "nfc/HomeKeyPN532.h"
#include "nfc/TagRemovalGuard.h"
#include <ddk/homekey/ProfileFactory.h>
#include <ddk/session/Session.h>
#include <ddk/transport/NfcChannel.h>

namespace HomeKeyESP32NS {
namespace {
constexpr uint8_t kSelectHomeKeyApplet[] = {
    0x00, 0xA4, 0x04, 0x00, 0x07, 0xA0, 0x00, 0x00, 0x08, 0x58, 0x01, 0x01, 0x00
};

bool containsText(const char* text, const char* needle) {
    return text && needle && std::strstr(text, needle) != nullptr;
}
} // namespace

class HomeKeyESP32::Impl {
public:
    explicit Impl(PreferencesCredentialStore& store)
        : store_(store), reader_(SPI) {}

    void setConfig(const Config& config) { config_ = config; }
    void setPins(const Pins& pins) { config_.pins = pins; }
    bool beginConfigured() { return begin(config_); }
    void requestControllerSync() {
        // HomeSpan invokes ControllerCallback from its HAP controller-save path,
        // which may run outside the Arduino sketch loop. Only set an atomic
        // request flag here; all NVS reconciliation stays in HomeKeyESP32::loop().
        controllerSyncRequested_.store(true, std::memory_order_release);
    }
    void reportError(Error error, const char* message) { report_(error, message); }

    bool begin(const Config& config) {
        config_ = config;
        ready_ = false;
        provisionNoticePrinted_ = false;

        if (!store_.isReady()) {
            report_(Error::PreferencesInitFailed,
                    "PreferencesCredentialStore.begin() must succeed before HomeKeyESP32.begin()");
            return false;
        }
        if (config_.pins.sck < 0 || config_.pins.miso < 0 ||
            config_.pins.mosi < 0 || config_.pins.ss < 0) {
            report_(Error::InternalError,
                    "PN532 SPI pin configuration contains a negative GPIO number");
            return false;
        }

        HomeKey::PN532Pins pnPins;
        pnPins.cs = config_.pins.ss;
        pnPins.sck = config_.pins.sck;
        pnPins.miso = config_.pins.miso;
        pnPins.mosi = config_.pins.mosi;
        pnPins.reset = config_.pins.reset;
        reader_.setPins(pnPins);

        // HomeKeyPN532 uses the bundled Seeed PN532 1.1.0 SPI transport adapter. It handles the
        // zero-payload SAMConfiguration reply without calling the driver's
        // false-negative high-level SAMConfig() wrapper.
        if (!reader_.begin()) {
            const char* detail = reader_.lastError();
            const Error error = containsText(detail, "SAMConfiguration")
                                    ? Error::Pn532SamConfigFailed
                                    : Error::Pn532NotFound;
            report_(error, detail && detail[0] ? detail : "PN532 initialization failed");
            return false;
        }

        if (!reader_.configureHomeKeyRf()) {
            report_(Error::Pn532RfConfigFailed,
                    reader_.lastError() && reader_.lastError()[0]
                        ? reader_.lastError()
                        : "PN532 RFConfiguration sequence failed");
            return false;
        }

        ready_ = true;
        if (readyCallback_) readyCallback_();

        if (store_.hasReaderKey()) {
            const auto& identity = store_.reader_identity();
            Serial.printf("[HomeKey] Reader Key present; GID bytes=%u; ECP polling enabled.\n",
                          static_cast<unsigned>(identity.group_identifier.size()));
        } else {
            Serial.println("[HomeKey] Reader Key not provisioned; ECP polling is paused until NFCAccess provisioning completes.");
        }
        return true;
    }

    void loop() {
        // HomeSpan owns HAP pairing storage. Reconcile its restored controller
        // list here, after the sketch has called homeSpan.poll(), rather than
        // requiring every sketch to maintain its own retry/timing globals.
        serviceControllerSync_();
        if (!ready_) return;

        // After processing a target, do not start another SELECT/AUTH flow
        // until the RF field has been clear for several consecutive probes.
        // iPhones and Apple Watches can remain in the field after a successful
        // transaction; immediately re-running ECP + Type-A discovery can start
        // a second HomeKey session against an applet that is still winding down.
        if (tagRemovalGuard_.waitingForRemoval()) {
            HomeKey::PN532Target presence;
            const bool targetStillPresent =
                reader_.inListPassiveTarget(presence, kTagRemovalProbeTimeoutMs);
            if (targetStillPresent) {
                tagRemovalGuard_.observe(true);
                (void)reader_.inRelease(presence.targetNumber);
            } else if (tagRemovalGuard_.observe(false)) {
                Serial.println("[NFC] Target removed; reader re-armed.");
            }
            delay(10);
            return;
        }

        const auto& identity = store_.reader_identity();
        if (!store_.hasReaderKey() || identity.group_identifier.size() != 8) {
            if (!provisionNoticePrinted_) {
                Serial.println("[HomeKey] No valid Reader Key / 8-byte Group ID. Configure the NFCAccess service in Apple Home before tapping a Home Key.");
                provisionNoticePrinted_ = true;
            }
            return;
        }
        provisionNoticePrinted_ = false;

        HomeKey::PN532Target target;
        const bool targetFound = config_.sendEcpPolling
            ? reader_.pollHomeKeyTarget(identity.group_identifier.data(),
                                        identity.group_identifier.size(),
                                        target, config_.pollTimeoutMs)
            : reader_.inListPassiveTarget(target, config_.pollTimeoutMs);
        if (!targetFound) {
            // No ECP response while the RF field is empty is the normal idle
            // polling case. Keep the low-level detail in reader_.lastError(),
            // but do not print it on every loop; actual APDU failures are logged
            // once at the transaction boundary with their command and length.
            return;
        }

        if (tagCallback_) {
            tagCallback_(target.uid.data(), target.uid.size());
        }

        processTag_(target);
        (void)reader_.inRelease(target.targetNumber);
        tagRemovalGuard_.arm();
        delay(80);
    }

    bool readerReady() const { return ready_; }
    void onReaderReady(ReadyCallback cb) { readyCallback_ = std::move(cb); }
    void onAuthenticated(AuthCallback cb) { successCallback_ = std::move(cb); }
    void onAuthenticationFailed(AuthCallback cb) { failureCallback_ = std::move(cb); }
    void onTagDetected(TagCallback cb) { tagCallback_ = std::move(cb); }
    void onError(ErrorCallback cb) { errorCallback_ = std::move(cb); }

private:
    static constexpr uint16_t kTagRemovalProbeTimeoutMs = 120;

    void serviceControllerSync_() {
        if (controllerSyncRequested_.exchange(false, std::memory_order_acq_rel)) {
            controllerSyncPending_ = true;
            controllerSyncRetryAtMs_ = 0;
        }
        if (!controllerSyncPending_) return;

        const uint32_t now = millis();
        if (controllerSyncRetryAtMs_ != 0 &&
            static_cast<int32_t>(now - controllerSyncRetryAtMs_) < 0) {
            return;
        }

        controllerSyncPending_ = false;
        if (!store_.isReady() || !syncHomeSpanControllers(store_)) {
            Serial.println("[HomeKey] HomeSpan issuer synchronization failed; retrying in 5 seconds.");
            controllerSyncPending_ = true;
            controllerSyncRetryAtMs_ = now + 5000;
            return;
        }

        controllerSyncRetryAtMs_ = 0;
        Serial.printf("[HomeKey] Paired controller issuer records: %u\n",
                      static_cast<unsigned>(store_.issuers().size()));
    }

    void report_(Error error, const char* message) {
        if (errorCallback_) errorCallback_(error, message);
        else Serial.printf("[HomeKeyESP32] error %u: %s\n",
                           static_cast<unsigned>(error), message ? message : "unknown");
    }

    bool exchangeApdu_(uint8_t targetNumber,
                       const std::vector<uint8_t>& command,
                       std::vector<uint8_t>& response) {
        if (command.empty() || command.size() > 252) return false;
        if (!reader_.inDataExchange(targetNumber, command.data(), command.size(), response)) {
            const uint8_t ins = command.size() > 1 ? command[1] : 0x00;
            Serial.printf("[NFC] APDU transport failed (INS=0x%02X, command=%u bytes): %s\n",
                          static_cast<unsigned>(ins),
                          static_cast<unsigned>(command.size()),
                          reader_.lastError() && reader_.lastError()[0]
                              ? reader_.lastError() : "unspecified PN532 transport error");
            return false;
        }
        return true;
    }

    void processTag_(const HomeKey::PN532Target& target) {
        const uint8_t targetNumber = target.targetNumber;

        if (!store_.hasReaderKey()) {
            report_(Error::ReaderNotProvisioned,
                    "No valid HomeKey Reader Key is provisioned; configure NFCAccess in Apple Home first");
            return;
        }

        std::vector<uint8_t> selectCommand(std::begin(kSelectHomeKeyApplet),
                                           std::end(kSelectHomeKeyApplet));
        std::vector<uint8_t> selectResponse;
        if (!exchangeApdu_(targetNumber, selectCommand, selectResponse)) {
            report_(Error::ApduTransportFailed,
                    reader_.lastError() && reader_.lastError()[0]
                        ? reader_.lastError()
                        : "PN532 APDU SELECT exchange failed");
            return;
        }
        if (selectResponse.size() < 2 ||
            selectResponse[selectResponse.size() - 2] != 0x90 ||
            selectResponse[selectResponse.size() - 1] != 0x00) {
            report_(Error::HomeKeySelectRejected,
                    "Card did not select the Apple HomeKey applet (SW1/SW2 not 9000)");
            return;
        }

        auto channel = std::make_shared<ddk::NfcChannel>(
            [this, targetNumber](std::vector<uint8_t>& command,
                                 std::vector<uint8_t>& response) {
                return exchangeApdu_(targetNumber, command, response);
            });
        ddk::SessionConfig sessionConfig;
        sessionConfig.target_flow = config_.targetFlow;
        sessionConfig.authentication_policy = config_.authenticationPolicy;
        ddk::Session session(channel, store_, sessionConfig);
        auto profile = ddk::homekey::make_profile();
        if (!profile) {
            report_(Error::InternalError, "DDK HomeKey profile factory returned null");
            return;
        }

        const ddk::FailureReason validation = profile->validate_select(session, selectResponse);
        if (validation != ddk::FailureReason::None) {
            ddk::AuthOutcome rejected;
            rejected.state = ddk::FlowState::Failed;
            rejected.reason = validation;
            if (failureCallback_) failureCallback_(rejected);
            else report_(Error::SelectResponseInvalid,
                        "HomeKey SELECT response failed DDK validation");
            return;
        }

        ddk::FlowState state = ddk::FlowState::Selected;
        uint8_t guard = 0;
        while (state != ddk::FlowState::Done &&
               state != ddk::FlowState::Failed && guard++ < 8) {
            state = profile->step(session, state);
        }
        if (guard >= 8 && state != ddk::FlowState::Done &&
            state != ddk::FlowState::Failed) {
            report_(Error::InternalError,
                    "DDK HomeKey profile exceeded state transition guard");
            return;
        }

        // DDK HomeKey Profile::step() owns the protocol Control Flow APDU:
        // it sends the success/failure status on the relevant protocol paths
        // (ATTESTATION sends its own status inside AttestationAuth). Sending
        // another 0x3C here duplicates the card command and can fail after the
        // card has already closed or advanced its session.
        ddk::AuthOutcome outcome = profile->finalize(session);
        if (outcome) {
            if (successCallback_) successCallback_(outcome);
        } else {
            if (failureCallback_) failureCallback_(outcome);
            else report_(Error::AuthenticationFailed, "HomeKey authentication failed");
        }
    }

    PreferencesCredentialStore& store_;
    Config config_{};
    HomeKey::HomeKeyPN532 reader_;
    bool ready_ = false;
    bool provisionNoticePrinted_ = false;
    std::atomic<bool> controllerSyncRequested_{false};
    bool controllerSyncPending_ = false;
    uint32_t controllerSyncRetryAtMs_ = 0;
    HomeKey::TagRemovalGuard tagRemovalGuard_;
    ReadyCallback readyCallback_;
    AuthCallback successCallback_;
    AuthCallback failureCallback_;
    TagCallback tagCallback_;
    ErrorCallback errorCallback_;
};

uint8_t HomeKeyESP32::instanceCount_ = 0;
HomeKeyESP32* HomeKeyESP32::controllerCallbackOwner_ = nullptr;

HomeKeyESP32::HomeKeyESP32(PreferencesCredentialStore& store)
    : store_(store), impl_(std::make_unique<Impl>(store)) {
    if (instanceCount_ < 0xFF) ++instanceCount_;
}

HomeKeyESP32::~HomeKeyESP32() {
    if (controllerCallbackOwner_ == this) controllerCallbackOwner_ = nullptr;
    if (instanceCount_ > 0) --instanceCount_;
}

uint8_t HomeKeyESP32::instanceCount() { return instanceCount_; }

HomeKeyESP32& HomeKeyESP32::config(const Config& config) {
    if (impl_) impl_->setConfig(config);
    return *this;
}

HomeKeyESP32& HomeKeyESP32::config(const Pins& pins,
                                        uint16_t pollTimeoutMs,
                                        bool sendEcpPolling) {
    Config next;
    next.pins = pins;
    next.pollTimeoutMs = pollTimeoutMs;
    next.sendEcpPolling = sendEcpPolling;
    return config(next);
}

HomeKeyESP32& HomeKeyESP32::pinConfig(const Pins& pins) {
    if (impl_) impl_->setPins(pins);
    return *this;
}

bool HomeKeyESP32::setCardFinish(WalletKeyColor color) {
    if (instanceCount_ != 1) {
        if (impl_) impl_->reportError(Error::MultipleInstances,
            "HomeKeyESP32 requires exactly one live object per ESP32 application");
        return false;
    }
    if (cardFinishAdded_) {
        Serial.println("[HomeKey] HardwareFinish is already attached; refusing to add a duplicate characteristic.");
        return false;
    }

    const TLV8 finish = makeWalletKeyHardwareFinish(color);
    new Characteristic::HardwareFinish(finish);
    cardFinishAdded_ = true;
    return true;
}

HomeKeyNFCAccessService* HomeKeyESP32::addNFCAccessService() {
    if (instanceCount_ != 1) {
        if (impl_) impl_->reportError(Error::MultipleInstances,
            "HomeKeyESP32 requires exactly one live object per ESP32 application");
        return nullptr;
    }
    if (!store_.isReady()) {
        Serial.println("[HomeKey] Call PreferencesCredentialStore.begin() before addNFCAccessService().");
        return nullptr;
    }
    if (!nfcAccessService_) nfcAccessService_ = new HomeKeyNFCAccessService(store_);
    return nfcAccessService_;
}

HomeKeyESP32::ControllerCallback HomeKeyESP32::setController() {
    if (instanceCount_ != 1) {
        if (impl_) impl_->reportError(Error::MultipleInstances,
            "HomeKeyESP32 requires exactly one live object per ESP32 application");
        return nullptr;
    }
    controllerCallbackOwner_ = this;
    if (impl_) impl_->requestControllerSync();
    return &HomeKeyESP32::controllerCallbackThunk_;
}

void HomeKeyESP32::controllerCallbackThunk_() {
    if (instanceCount_ == 1 && controllerCallbackOwner_ && controllerCallbackOwner_->impl_) {
        controllerCallbackOwner_->impl_->requestControllerSync();
    }
}

bool HomeKeyESP32::begin() {
    if (!impl_) return false;
    if (instanceCount_ != 1) {
        impl_->reportError(Error::MultipleInstances,
            "Only one HomeKeyESP32 object may be alive; remove duplicate instances before begin()");
        return false;
    }
    return impl_->beginConfigured();
}

bool HomeKeyESP32::begin(const Config& config) {
    if (!impl_) return false;
    if (instanceCount_ != 1) {
        impl_->reportError(Error::MultipleInstances,
            "Only one HomeKeyESP32 object may be alive; remove duplicate instances before begin()");
        return false;
    }
    return impl_->begin(config);
}

void HomeKeyESP32::loop() { if (impl_ && instanceCount_ == 1) impl_->loop(); }
bool HomeKeyESP32::readerReady() const { return impl_ && impl_->readerReady(); }
void HomeKeyESP32::onReaderReady(ReadyCallback callback) { if (impl_) impl_->onReaderReady(std::move(callback)); }
void HomeKeyESP32::onAuthenticated(AuthCallback callback) { if (impl_) impl_->onAuthenticated(std::move(callback)); }
void HomeKeyESP32::onAuthenticationFailed(AuthCallback callback) { if (impl_) impl_->onAuthenticationFailed(std::move(callback)); }
void HomeKeyESP32::onTagDetected(TagCallback callback) { if (impl_) impl_->onTagDetected(std::move(callback)); }
void HomeKeyESP32::onError(ErrorCallback callback) { if (impl_) impl_->onError(std::move(callback)); }

} // namespace HomeKeyESP32NS
