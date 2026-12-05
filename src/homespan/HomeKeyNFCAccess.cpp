#if __has_include(<HomeSpan.h>)
#include "HomeKeyNFCAccess.h"
#include "../HK_HomeKit.h"
#include "../CommonCryptoUtils.h"
#include <algorithm>
#include <vector>

CUSTOM_CHAR(ConfigurationState, 263, PR+EV, UINT16, 0, 0, 1, true)
CUSTOM_CHAR(NFCAccessControlPoint, 264, PR+PW+WR, TLV_ENC, NULL_TLV, NULL_TLV, NULL_TLV, true)
CUSTOM_CHAR(NFCAccessSupportedConfiguration, 265, PR, TLV_ENC, NULL_TLV, NULL_TLV, NULL_TLV, true)

namespace Service {
NFCAccess::NFCAccess() : SpanService{"266", "NFCAccess", true} {
    req.push_back(&_CUSTOM_ConfigurationState);
    req.push_back(&_CUSTOM_NFCAccessControlPoint);
    req.push_back(&_CUSTOM_NFCAccessSupportedConfiguration);
}
}

namespace HomeKeyESP32NS {
HomeKeyNFCAccessService::HomeKeyNFCAccessService(PreferencesCredentialStore& store)
    : store_(store) {
    configurationState_ = new Characteristic::ConfigurationState(store_.hasReaderKey() ? 1 : 0);

    TLV8 supported;
    supported.add(0x01, 0x10);
    supported.add(0x02, 0x10);
    new Characteristic::NFCAccessSupportedConfiguration(supported);

    controlPoint_ = new Characteristic::NFCAccessControlPoint();
}

boolean HomeKeyNFCAccessService::update() {
    if (!controlPoint_ || !controlPoint_->updated()) return true;

    TLV8 controlData;
    const size_t encodedInputLength = controlPoint_->getNewTLV(controlData);
    const size_t requestSize = controlData.pack_size();
    if (encodedInputLength == 0 || requestSize == 0) {
        Serial.println("[NFCAccess] ControlPoint write received without TLV payload");
        return false;
    }

    std::vector<uint8_t> request(requestSize);
    // HomeSpan 2.1.8 TLV8::pack() is stateful: pack_init() must be called
    // before the two-argument streaming pack() overload. getNewTLV() fills
    // the records but does not initialize the packing cursor. Without this,
    // HomeSpan returns 0 bytes for otherwise valid 5-byte / 87-byte requests.
    controlData.pack_init();
    const size_t packedSize = controlData.pack(request.data(), request.size());
    if (packedSize != request.size()) {
        Serial.printf("[NFCAccess] Failed to serialize ControlPoint TLV (expected=%u, actual=%u)\n",
                      static_cast<unsigned>(request.size()),
                      static_cast<unsigned>(packedSize));
        return false;
    }

    Serial.printf("[NFCAccess] ControlPoint request received: %u bytes\n",
                  static_cast<unsigned>(request.size()));

    // Snapshot mutable credentials. If Preferences rejects the write, restore
    // the in-memory state as well; otherwise ECP could start with a key that is
    // not actually stored in NVS and would disappear after reboot.
    const ddk::ReaderIdentity previousIdentity = store_.reader_identity();
    std::vector<ddk::Issuer> previousIssuers;
    for (const auto& issuer : store_.issuers()) previousIssuers.push_back(issuer);

    // Reset the last-write latch so an earlier failure cannot poison this HAP
    // transaction.
    store_.resetSaveStatus();

    auto removeReaderKey = [this]() { (void)store_.eraseReaderKey(); };
    HK_HomeKit provisioning(store_, removeReaderKey, request);
    const std::vector<uint8_t> encodedResponse = provisioning.processResult();

    // CredentialStore::save() is void in the DDK interface. Our Preferences
    // adapter exposes its actual NVS write result; never publish success when
    // the serialized credential blob did not persist.
    if (!store_.lastSaveOk()) {
        store_.rollbackUncommittedChanges(previousIdentity, previousIssuers);
        Serial.println("[NFCAccess] Preferences persistence failed; rolled back in-memory credentials and refused acknowledgement");
        return false;
    }
    TLV8 response;
    if (!encodedResponse.empty()) {
        const int unpackStatus = response.unpack(
            const_cast<uint8_t*>(encodedResponse.data()), encodedResponse.size());
        if (unpackStatus != 0) {
            Serial.printf("[NFCAccess] DDK response TLV is incomplete (unpack status=%d)\n", unpackStatus);
            return false;
        }
    } else {
        // Empty response is intentional for the reference protocol's
        // Reader-Key READ-before-provisioning operation. Publish an empty TLV
        // rather than rejecting the HomeKit transaction.
        Serial.println("[NFCAccess] Empty Reader Key response (reader not provisioned yet)");
    }

    controlPoint_->setTLV(response, false);
    const bool readerKeyPresent = store_.hasReaderKey();
    if (configurationState_) configurationState_->setVal(readerKeyPresent ? 1 : 0, true);

    const auto& identity = store_.reader_identity();
    Serial.printf("[NFCAccess] ControlPoint response set; Reader Key=%s, GID bytes=%u, sub-ID bytes=%u, issuers=%u\n",
                  readerKeyPresent ? "present" : "missing",
                  static_cast<unsigned>(identity.group_identifier.size()),
                  static_cast<unsigned>(identity.sub_identifier.size()),
                  static_cast<unsigned>(store_.issuers().size()));
    return true;
}

bool syncHomeSpanControllers(PreferencesCredentialStore& store) {
    const ddk::ReaderIdentity previousIdentity = store.reader_identity();
    std::vector<ddk::Issuer> previousIssuers;
    for (const auto& issuer : store.issuers()) previousIssuers.push_back(issuer);

    std::vector<std::vector<uint8_t>> pairedIssuerIds;
    bool hasAdminController = false;
    bool changed = false;

    for (auto it = homeSpan.controllerListBegin(); it != homeSpan.controllerListEnd(); ++it) {
        if (it->isAdmin()) hasAdminController = true;
        std::vector<uint8_t> longTermPublicKey(it->getLTPK(), it->getLTPK() + 32);
        const auto digest = CommonCryptoUtils::hash_identifier_sha256(longTermPublicKey);
        if (digest.size() < 8) return false;
        std::vector<uint8_t> issuerId(digest.begin(), digest.begin() + 8);
        pairedIssuerIds.push_back(issuerId);
        changed = store.addIssuerIfNotExists(issuerId, it->getLTPK()) || changed;
    }

    if (!hasAdminController) {
        const bool deleted = store.deleteAllReaderData();
        if (!deleted) store.rollbackUncommittedChanges(previousIdentity, previousIssuers);
        return deleted;
    }

    const auto currentIssuers = store.issuers();
    std::vector<std::vector<uint8_t>> staleIds;
    for (const auto& issuer : currentIssuers) {
        const bool stillPaired = std::find(pairedIssuerIds.begin(), pairedIssuerIds.end(), issuer.id)
                                 != pairedIssuerIds.end();
        if (!stillPaired) staleIds.push_back(issuer.id);
    }
    for (const auto& id : staleIds) changed = store.removeIssuerIfExists(id) || changed;

    if (changed) {
        store.save();
        if (!store.lastSaveOk()) {
            store.rollbackUncommittedChanges(previousIdentity, previousIssuers);
            return false;
        }
    }
    return true;
}
} // namespace HomeKeyESP32NS
#endif // __has_include(<HomeSpan.h>)
