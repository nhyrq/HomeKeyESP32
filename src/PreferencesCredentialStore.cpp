#include "PreferencesCredentialStore.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <iterator>

namespace {
constexpr uint8_t kMagic[4] = {'H', 'K', 'A', 'R'};
constexpr uint16_t kStoreVersion = 1;
constexpr size_t kHeaderSize = 14;
constexpr size_t kMaxBlobSize = 16384;
constexpr size_t kMaxFieldSize = 2048;
constexpr size_t kMaxIssuers = 16;
constexpr size_t kMaxEndpointsPerIssuer = 32;

uint32_t crc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; ++bit) {
            const uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

struct Writer {
    std::vector<uint8_t> bytes;
    bool ok = true;

    void u8(uint8_t v) { bytes.push_back(v); }
    void u16(uint16_t v) {
        bytes.push_back(static_cast<uint8_t>(v));
        bytes.push_back(static_cast<uint8_t>(v >> 8));
    }
    void u32(uint32_t v) {
        for (uint8_t i = 0; i < 4; ++i) bytes.push_back(static_cast<uint8_t>(v >> (8 * i)));
    }
    void field(const std::vector<uint8_t>& v) {
        if (v.size() > kMaxFieldSize || v.size() > UINT16_MAX) { ok = false; return; }
        u16(static_cast<uint16_t>(v.size()));
        bytes.insert(bytes.end(), v.begin(), v.end());
    }
};

struct Reader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    bool ok = true;

    uint8_t u8() {
        if (!ok || pos + 1 > size) { ok = false; return 0; }
        return data[pos++];
    }
    uint16_t u16() {
        const uint16_t a = u8();
        const uint16_t b = u8();
        return static_cast<uint16_t>(a | (b << 8));
    }
    uint32_t u32() {
        uint32_t out = 0;
        for (uint8_t i = 0; i < 4; ++i) out |= static_cast<uint32_t>(u8()) << (8 * i);
        return out;
    }
    std::vector<uint8_t> field() {
        const uint16_t len = u16();
        if (!ok || len > kMaxFieldSize || pos + len > size) { ok = false; return {}; }
        std::vector<uint8_t> out(data + pos, data + pos + len);
        pos += len;
        return out;
    }
};

} // namespace

PreferencesCredentialStore::~PreferencesCredentialStore() {
    if (ready_) preferences_.end();
}

bool PreferencesCredentialStore::begin(const char* nameSpace) {
    if (ready_) preferences_.end();
    ready_ = preferences_.begin(nameSpace ? nameSpace : "homekey", false);
    lastSaveOk_ = ready_;
    if (!ready_) return false;
    if (!load_()) {
        preferences_.end();
        ready_ = false;
        lastSaveOk_ = false;
        return false;
    }
    return true;
}

bool PreferencesCredentialStore::hasReaderKey() const {
    return identity_.private_key.size() == 32 &&
           identity_.public_key.size() == 65 &&
           identity_.public_key_x.size() == 32 &&
           identity_.group_identifier.size() == 8 &&
           !identity_.sub_identifier.empty();
}

const ddk::ReaderIdentity& PreferencesCredentialStore::reader_identity() const {
    return identity_;
}

void PreferencesCredentialStore::provision_identity(const ddk::ReaderIdentity& identity) {
    // A valid provisioned Reader Key is immutable through this generic DDK API.
    // However, recover from an interrupted/partial previous write: an invalid
    // identity must not permanently block a fresh HomeKit Reader Key request.
    if (hasReaderKey()) return;
    identity_ = identity;
}

void PreferencesCredentialStore::rollbackUncommittedChanges(
    const ddk::ReaderIdentity& identity,
    const std::vector<ddk::Issuer>& issuers) {
    identity_ = identity;
    issuers_ = issuers;
    // Preserve the failed-write result for the caller; the next HomeKit
    // transaction explicitly resets this latch before processing.
    lastSaveOk_ = false;
}

ddk::span<ddk::Issuer> PreferencesCredentialStore::issuers() {
    return ddk::span<ddk::Issuer>(issuers_.data(), issuers_.size());
}

bool PreferencesCredentialStore::eraseReaderKey() {
    if (!ready_) return false;
    identity_ = ddk::ReaderIdentity{};
    save();
    return lastSaveOk_;
}

bool PreferencesCredentialStore::deleteAllReaderData() {
    if (!ready_) return false;
    identity_ = ddk::ReaderIdentity{};
    issuers_.clear();
    save();
    return lastSaveOk_;
}

bool PreferencesCredentialStore::addIssuerIfNotExists(
    const std::vector<uint8_t>& issuerId, const uint8_t* publicKey) {
    if (issuerId.empty() || issuerId.size() > kMaxFieldSize || !publicKey) return false;
    for (const auto& issuer : issuers_) {
        if (issuer.id == issuerId) return false;
    }
    if (issuers_.size() >= kMaxIssuers) return false;
    ddk::Issuer issuer;
    issuer.id = issuerId;
    issuer.public_key.assign(publicKey, publicKey + 32);
    issuers_.push_back(std::move(issuer));
    return true;
}

bool PreferencesCredentialStore::removeIssuerIfExists(const std::vector<uint8_t>& issuerId) {
    const auto it = std::find_if(issuers_.begin(), issuers_.end(),
        [&issuerId](const ddk::Issuer& issuer) { return issuer.id == issuerId; });
    if (it == issuers_.end()) return false;
    issuers_.erase(it);
    return true;
}

bool PreferencesCredentialStore::load_() {
    if (!ready_) return false;
    const size_t len = preferences_.getBytesLength("cred_v1");
    if (len == 0) {
        identity_ = ddk::ReaderIdentity{};
        issuers_.clear();
        return true;
    }
    if (len < kHeaderSize || len > kMaxBlobSize) return false;
    std::vector<uint8_t> blob(len);
    if (preferences_.getBytes("cred_v1", blob.data(), blob.size()) != blob.size()) return false;
    return decode_(blob.data(), blob.size());
}

bool PreferencesCredentialStore::encode_(std::vector<uint8_t>& blob) const {
    if (issuers_.size() > kMaxIssuers) return false;
    Writer payload;
    payload.field(identity_.private_key);
    payload.field(identity_.public_key);
    payload.field(identity_.public_key_x);
    payload.field(identity_.group_identifier);
    payload.field(identity_.sub_identifier);
    payload.u8(identity_.certificate.has_value() ? 1 : 0);
    payload.field(identity_.certificate ? *identity_.certificate : std::vector<uint8_t>{});
    payload.u8(static_cast<uint8_t>(issuers_.size()));

    for (const auto& issuer : issuers_) {
        if (issuer.endpoints.size() > kMaxEndpointsPerIssuer) return false;
        payload.field(issuer.id);
        payload.field(issuer.public_key);
        payload.field(issuer.public_key_x);
        payload.u8(static_cast<uint8_t>(issuer.endpoints.size()));
        for (const auto& endpoint : issuer.endpoints) {
            payload.field(endpoint.id);
            payload.field(endpoint.public_key);
            payload.field(endpoint.public_key_x);
            payload.field(endpoint.persistent_key);
            payload.u32(endpoint.used_at);
            payload.u8(endpoint.counter);
            payload.u8(static_cast<uint8_t>(endpoint.key_type));
        }
    }
    if (!payload.ok || payload.bytes.size() + kHeaderSize > kMaxBlobSize ||
        payload.bytes.size() > UINT32_MAX) return false;

    blob.clear();
    blob.insert(blob.end(), std::begin(kMagic), std::end(kMagic));
    blob.push_back(static_cast<uint8_t>(kStoreVersion));
    blob.push_back(static_cast<uint8_t>(kStoreVersion >> 8));
    const uint32_t payloadLen = static_cast<uint32_t>(payload.bytes.size());
    for (uint8_t i = 0; i < 4; ++i) blob.push_back(static_cast<uint8_t>(payloadLen >> (8 * i)));
    const uint32_t sum = crc32(payload.bytes.data(), payload.bytes.size());
    for (uint8_t i = 0; i < 4; ++i) blob.push_back(static_cast<uint8_t>(sum >> (8 * i)));
    blob.insert(blob.end(), payload.bytes.begin(), payload.bytes.end());
    return true;
}

bool PreferencesCredentialStore::decode_(const uint8_t* data, size_t len) {
    if (!data || len < kHeaderSize || len > kMaxBlobSize) return false;
    if (std::memcmp(data, kMagic, sizeof(kMagic)) != 0) return false;
    const uint16_t version = static_cast<uint16_t>(data[4] | (data[5] << 8));
    if (version != kStoreVersion) return false;
    const uint32_t payloadLen = static_cast<uint32_t>(data[6]) |
        (static_cast<uint32_t>(data[7]) << 8) |
        (static_cast<uint32_t>(data[8]) << 16) |
        (static_cast<uint32_t>(data[9]) << 24);
    const uint32_t expectedCrc = static_cast<uint32_t>(data[10]) |
        (static_cast<uint32_t>(data[11]) << 8) |
        (static_cast<uint32_t>(data[12]) << 16) |
        (static_cast<uint32_t>(data[13]) << 24);
    if (payloadLen != len - kHeaderSize || crc32(data + kHeaderSize, payloadLen) != expectedCrc) return false;

    Reader in{data + kHeaderSize, payloadLen};
    ddk::ReaderIdentity nextIdentity;
    nextIdentity.private_key = in.field();
    nextIdentity.public_key = in.field();
    nextIdentity.public_key_x = in.field();
    nextIdentity.group_identifier = in.field();
    nextIdentity.sub_identifier = in.field();
    const uint8_t hasCert = in.u8();
    auto cert = in.field();
    if (hasCert > 1) return false;
    if (hasCert) nextIdentity.certificate = std::move(cert);

    const uint8_t issuerCount = in.u8();
    if (!in.ok || issuerCount > kMaxIssuers) return false;
    std::vector<ddk::Issuer> nextIssuers;
    nextIssuers.reserve(issuerCount);
    for (uint8_t i = 0; i < issuerCount; ++i) {
        ddk::Issuer issuer;
        issuer.id = in.field();
        issuer.public_key = in.field();
        issuer.public_key_x = in.field();
        const uint8_t endpointCount = in.u8();
        if (!in.ok || endpointCount > kMaxEndpointsPerIssuer) return false;
        issuer.endpoints.reserve(endpointCount);
        for (uint8_t j = 0; j < endpointCount; ++j) {
            ddk::Endpoint endpoint;
            endpoint.id = in.field();
            endpoint.public_key = in.field();
            endpoint.public_key_x = in.field();
            endpoint.persistent_key = in.field();
            endpoint.used_at = in.u32();
            endpoint.counter = in.u8();
            endpoint.key_type = static_cast<ddk::KeyType>(in.u8());
            issuer.endpoints.push_back(std::move(endpoint));
        }
        nextIssuers.push_back(std::move(issuer));
    }
    if (!in.ok || in.pos != in.size) return false;
    identity_ = std::move(nextIdentity);
    issuers_ = std::move(nextIssuers);
    return true;
}

void PreferencesCredentialStore::save() {
    lastSaveOk_ = false;
    if (!ready_) return;
    std::vector<uint8_t> blob;
    if (!encode_(blob)) return;
    const size_t written = preferences_.putBytes("cred_v1", blob.data(), blob.size());
    lastSaveOk_ = written == blob.size();
}
