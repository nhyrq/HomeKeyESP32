#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <ddk/store/CredentialStore.h>
#include <ddk/store/ReaderIdentity.h>
#include <ddk/store/Issuer.h>
#include <vector>

/**
 * ESP32 Preferences-backed implementation of DigitalDoorKey's CredentialStore.
 * The on-flash representation is versioned, length checked and CRC protected;
 * C++ objects are never persisted by memcpy.
 */
class PreferencesCredentialStore final : public ddk::CredentialStore {
public:
    PreferencesCredentialStore() = default;
    ~PreferencesCredentialStore() override;

    PreferencesCredentialStore(const PreferencesCredentialStore&) = delete;
    PreferencesCredentialStore& operator=(const PreferencesCredentialStore&) = delete;

    bool begin(const char* nameSpace = "homekey");
    bool isReady() const { return ready_; }
    bool lastSaveOk() const { return lastSaveOk_; }
    // Reset the result latch before processing a new HomeKit NFCAccess request.
    void resetSaveStatus() { lastSaveOk_ = ready_; }
    void rollbackUncommittedChanges(const ddk::ReaderIdentity& identity,
                                    const std::vector<ddk::Issuer>& issuers);
    bool hasReaderKey() const;

    const ddk::ReaderIdentity& reader_identity() const override;
    void provision_identity(const ddk::ReaderIdentity& identity) override;
    ddk::span<ddk::Issuer> issuers() override;
    void save() override;

    bool eraseReaderKey();
    bool deleteAllReaderData();
    bool addIssuerIfNotExists(const std::vector<uint8_t>& issuerId,
                              const uint8_t* publicKey);
    bool removeIssuerIfExists(const std::vector<uint8_t>& issuerId);

private:
    bool load_();
    bool encode_(std::vector<uint8_t>& blob) const;
    bool decode_(const uint8_t* data, size_t len);

    Preferences preferences_;
    ddk::ReaderIdentity identity_;
    std::vector<ddk::Issuer> issuers_;
    bool ready_ = false;
    bool lastSaveOk_ = true;
};
