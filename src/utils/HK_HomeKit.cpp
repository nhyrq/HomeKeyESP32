#include <HK_HomeKit.h>
#include "CommonCryptoUtils.h"
#include "homekey/HapTags.h"
#include "TLV8.hpp"
#include "DDKLogging.h"
#include "ddk/store/ReaderIdentity.h"
#include "ddk/store/Issuer.h"
#include "mbedtls_compat.h"
#include <vector>

std::mutex HK_HomeKit::provision_mutex;

namespace {
// Match the DigitalDoorKey/HomeKey-ESP32 NFCAccessControlPoint response
// wire format exactly. Reader-Key WRITE returns one 0x07 item containing a
// 0x02 status TLV. Reader-Key READ returns two repeated 0x07 items: first the
// 0x01 Group Identifier TLV, then the 0x02 status TLV. They are deliberately
// not combined into one inner container.
std::vector<uint8_t> makeReaderKeyWriteResponse(uint8_t status) {
  TLV8 statusTlv;
  statusTlv.add(kReader_Res_Status, status);
  TLV8 response;
  response.add(kReader_Res_Reader_Key_Response, statusTlv.get());
  return response.get();
}

std::vector<uint8_t> makeReaderKeyReadResponse(const std::vector<uint8_t>& groupIdentifier) {
  TLV8 response;
  TLV8 identifierTlv;
  identifierTlv.add(kReader_Res_Key_Identifier, groupIdentifier);
  response.add(kReader_Res_Reader_Key_Response, identifierTlv.get());
  TLV8 statusTlv;
  statusTlv.add(kReader_Res_Status, static_cast<uint8_t>(SUCCESS));
  response.add(kReader_Res_Reader_Key_Response, statusTlv.get());
  return response.get();
}
} // namespace

HK_HomeKit::HK_HomeKit(ddk::CredentialStore& store, std::function<void()> remove_key_cb, std::vector<uint8_t>& tlvData) : store(store), tlvData(tlvData), remove_key_cb(remove_key_cb) { }

std::vector<uint8_t> HK_HomeKit::processResult() {
  std::lock_guard<std::mutex> lock(provision_mutex);

  if (tlvData.empty()) {
    LOG(E, "NFCAccessControlPoint write contained no TLV data");
    return std::vector<uint8_t>();
  }

  TLV8 rxTlv;
  rxTlv.parse(tlvData.data(), tlvData.size());
  if (!rxTlv.ok()) {
    LOG(E, "Failed to parse incoming TLV data");
    return std::vector<uint8_t>();
  }

  tlv_it operation = rxTlv.find(kReader_Operation);
  tlv_it RKR = rxTlv.find(kReader_Reader_Key_Request);
  tlv_it DCR = rxTlv.find(kReader_Device_Credential_Request);

  if (operation != rxTlv.end() && operation->length() > 0) {
    uint8_t op = *operation->data();
    LOG(I, "TLV OPERATION: %d", op);

    if (op == kReader_Operation_Read) {
      if (RKR != rxTlv.end() && RKR->tag == kReader_Reader_Key_Request) {
        LOG(I, "GET READER KEY REQUEST");
        const auto& identity = store.reader_identity();
        if (identity.private_key.size() == 32 && identity.group_identifier.size() == 8) {
          auto tlvRes = makeReaderKeyReadResponse(identity.group_identifier);
          LOG(D, "Reader Key read request completed; Group ID length=%u",
              static_cast<unsigned>(identity.group_identifier.size()));
          return tlvRes;
        }
        LOG(W, "Reader Key read requested before a valid Reader Key was provisioned");
        // The reference HomeKey reader answers an unprovisioned READ with an
        // empty response TLV. Do not synthesize a NOT_SUPPORTED status here:
        // Apple Home uses this state while discovering whether a Reader Key
        // has already been configured.
        return {};
      }
    } else if (op == kReader_Operation_Write) {
      if (RKR != rxTlv.end()) {
        LOG(I, "TLV RKR: %u", static_cast<unsigned>(RKR->length()));
        LOG(I, "SET READER KEY REQUEST");
        const int ret = set_reader_key(RKR->value);
        if (ret == 0) {
          const auto& identity = store.reader_identity();
          LOG(I, "Reader Key staged for persistence; private key=%u bytes, Group ID=%u bytes, sub-ID=%u bytes",
              static_cast<unsigned>(identity.private_key.size()),
              static_cast<unsigned>(identity.group_identifier.size()),
              static_cast<unsigned>(identity.sub_identifier.size()));
          return makeReaderKeyWriteResponse(SUCCESS);
        }
        LOG(E, "Reader Key provisioning failed; returning NOT_SUPPORTED status");
        return makeReaderKeyWriteResponse(NOT_SUPPORTED);
      } else if (DCR != rxTlv.end()) {
        LOG(I, "TLV DCR: %u", static_cast<unsigned>(DCR->length()));
        LOG(D, "PROVISION DEVICE CREDENTIAL REQUEST");
        auto state = provision_device_cred(DCR->value);
        TLV8 dcrResSubTlv;
        if (!std::get<std::vector<uint8_t>>(state).empty()) {
          dcrResSubTlv.add(kDevice_Res_Issuer_Key_Identifier, std::get<0>(state).size(), std::get<0>(state).data());
        }
        dcrResSubTlv.add(kDevice_Res_Status, std::get<int>(state));
        std::vector<uint8_t> packedRes = dcrResSubTlv.get();
        LOG(D, "SUB-TLV: %d", (int)packedRes.size());
        LOG(D, "%s", redactHex("SUB-TLV", packedRes).c_str());
        TLV8 dcrResTlv;
        dcrResTlv.add(kDevice_Credential_Response, packedRes);
        return dcrResTlv.get();
      }
    } else if (op == kReader_Operation_Remove) {
      if (RKR != rxTlv.end()) {
        LOG(I, "REMOVE READER KEY REQUEST");
        remove_key_cb();
        return std::vector<uint8_t>{ 0x7, 0x3, 0x2, 0x1, 0x0 };
      } else if (DCR != rxTlv.end()) {
        LOG(I, "TLV DCR: %u", static_cast<unsigned>(DCR->length()));
        LOG(D, "REMOVE DEVICE CREDENTIAL REQUEST");
        auto state = remove_device_cred(DCR->value);
        const auto& issuerId = std::get<0>(state);
        int status = std::get<1>(state);
        TLV8 dcrResSubTlv;
        if (!issuerId.empty()) {
          dcrResSubTlv.add(kDevice_Res_Issuer_Key_Identifier, issuerId.size(), issuerId.data());
        }
        dcrResSubTlv.add(kDevice_Res_Status, status);
        std::vector<uint8_t> packedRes = dcrResSubTlv.get();
        LOG(D, "SUB-TLV: %d", (int)packedRes.size());
        LOG(D, "%s", redactHex("SUB-TLV", packedRes).c_str());
        TLV8 dcrResTlv;
        dcrResTlv.add(kDevice_Credential_Response, packedRes);
        return dcrResTlv.get();
      }
    }
  }

  return std::vector<uint8_t>();
}

std::tuple<std::vector<uint8_t>, int> HK_HomeKit::provision_device_cred(const std::vector<uint8_t> &buf) {
  LOG(D, "DCReq Add length: %d (data redacted)", (int)buf.size());
  TLV8 dcrTlv;
  dcrTlv.parse(buf.data(), buf.size());
  if (!dcrTlv.ok()) {
    LOG(E, "DCReq TLV parse error");
    return {std::vector<uint8_t>{}, DOES_NOT_EXIST};
  }
  ddk::Issuer* foundIssuer = nullptr;
  const tlv_t* tlvIssuerId = dcrTlv.expect(kDevice_Req_Issuer_Key_Identifier);
  if (tlvIssuerId == nullptr) {
    LOG(E, "Issuer Key Identifier missing from DCR");
    return {std::vector<uint8_t>{}, DOES_NOT_EXIST};
  }
  std::vector<uint8_t> issuerIdentifier = tlvIssuerId->value;
  if (issuerIdentifier.size() > 0) {
    for (auto& issuer : store.issuers()) {
      if (CommonCryptoUtils::constant_time_compare(issuer.id, issuerIdentifier)) {
        LOG_HEX(D, "Found issuer - ID", issuer.id);
        foundIssuer = &issuer;
      }
    }
    if (foundIssuer != nullptr) {
      ddk::Endpoint* foundEndpoint = nullptr;
      const tlv_t* tlvDevicePubKey = dcrTlv.expect(kDevice_Req_Public_Key);
      if (tlvDevicePubKey == nullptr) {
        LOG(E, "Device Public Key missing from DCR");
        return std::make_tuple(issuerIdentifier, DOES_NOT_EXIST);
      }
      std::vector<uint8_t> devicePubKey = tlvDevicePubKey->value;
      devicePubKey.insert(devicePubKey.begin(), 0x04);
      std::vector<uint8_t> hash = CommonCryptoUtils::hash_identifier_sha1(devicePubKey);
      std::vector<uint8_t> endpointId(hash.begin(), hash.begin() + 6);
      for (auto& endpoint : foundIssuer->endpoints) {
        if (CommonCryptoUtils::constant_time_compare(endpoint.id, endpointId)) {
          LOG_HEX(D, "Found endpoint - ID", endpoint.id);
          foundEndpoint = &endpoint;
        }
      }
      if (foundEndpoint == nullptr) {
        LOG(D, "Adding new endpoint - ID: %s , %s", redactHex("", endpointId.data(), endpointId.size()).c_str(), redactHex("PK", devicePubKey.data(), devicePubKey.size()).c_str());
        ddk::Endpoint endpoint;
        std::vector<uint8_t> x_coordinate = CommonCryptoUtils::get_x(devicePubKey);
        const tlv_t* tlvKeyType = dcrTlv.expect(kDevice_Req_Key_Type);
        if (tlvKeyType == nullptr || tlvKeyType->value.empty()) {
          LOG(E, "Key Type missing from DCR");
          return std::make_tuple(issuerIdentifier, DOES_NOT_EXIST);
        }
        std::vector<uint8_t> keyType = tlvKeyType->value;
        endpoint.counter = 0;
        endpoint.key_type = static_cast<ddk::KeyType>(*keyType.data());
        if (hash.size() >= 6) {
          endpoint.id = endpointId;
        }
        endpoint.public_key = devicePubKey;
        endpoint.public_key_x = x_coordinate;
        foundIssuer->endpoints.emplace_back(endpoint);
        auto identity = store.reader_identity();
        LOG(D, "identity sizes: sk=%zu pk=%zu pkx=%zu gid=%zu sub=%zu cert=%d",
            identity.private_key.size(),
            identity.public_key.size(),
            identity.public_key_x.size(),
            identity.group_identifier.size(),
            identity.sub_identifier.size(),
            identity.certificate.has_value());

        LOG(D, "issuers count: %zu", store.issuers().size());
        for (size_t i = 0; i < store.issuers().size(); ++i) {
            auto& iss = store.issuers()[i];
            LOG(D, "issuer[%zu] id=%zu pk=%zu pkx=%zu endpoints=%zu",
                i, iss.id.size(), iss.public_key.size(),
                iss.public_key_x.size(), iss.endpoints.size());
        }
        store.save();
        return std::make_tuple(foundIssuer->id, SUCCESS);
      }
      else {
        LOG_HEX(D, "Endpoint already exists - ID", foundEndpoint->id);
        return std::make_tuple(issuerIdentifier, DUPLICATE);
      }
    }
    else {
      LOG_HEX(D, "Issuer does not exist - ID", issuerIdentifier);
      return std::make_tuple(issuerIdentifier, DOES_NOT_EXIST);
    }
  }
  return {std::vector<uint8_t>{}, DOES_NOT_EXIST};
}

std::tuple<std::vector<uint8_t>, int> HK_HomeKit::remove_device_cred(const std::vector<uint8_t> &buf) {
  LOG(D, "DCReq Remove Buffer length: %d (data redacted)", (int)buf.size());
  TLV8 dcrTlv;
  dcrTlv.parse(buf.data(), buf.size());
  if(!dcrTlv.ok()){
    LOG(E, "DCReq TLV parse error");
    return {std::vector<uint8_t>{}, DOES_NOT_EXIST};
  }

  const tlv_t* tlvIssuerId = dcrTlv.expect(kDevice_Req_Issuer_Key_Identifier);
  const tlv_t* tlvKeyId = dcrTlv.expect(kDevice_Req_Key_Identifier);
  const tlv_t* tlvDevicePubKey = dcrTlv.expect(kDevice_Req_Public_Key);

  std::vector<uint8_t> issuerIdentifier;
  if (tlvIssuerId != nullptr && !tlvIssuerId->value.empty()) {
    issuerIdentifier = tlvIssuerId->value;
  }

  std::vector<uint8_t> keyIdentifier;
  if (tlvKeyId != nullptr && !tlvKeyId->value.empty()) {
    keyIdentifier = tlvKeyId->value;
  }

  std::vector<uint8_t> devicePubKey;
  if (tlvDevicePubKey != nullptr && !tlvDevicePubKey->value.empty()) {
    devicePubKey = tlvDevicePubKey->value;
    if (devicePubKey.size() == 64) {
      devicePubKey.insert(devicePubKey.begin(), 0x04);
    }
  }

  if (keyIdentifier.empty() && !devicePubKey.empty()) {
    std::vector<uint8_t> hash = CommonCryptoUtils::hash_identifier_sha1(devicePubKey);
    if (hash.size() >= 6) {
      keyIdentifier = std::vector<uint8_t>(hash.begin(), hash.begin() + 6);
    }
  }

  if (!issuerIdentifier.empty()) {
    ddk::Issuer* foundIssuer = nullptr;
    for (auto& issuer : store.issuers()) {
      if (CommonCryptoUtils::constant_time_compare(issuer.id, issuerIdentifier)) {
        LOG_HEX(D, "Found issuer - ID", issuer.id);
        foundIssuer = &issuer;
        break;
      }
    }

    if (foundIssuer == nullptr) {
      LOG_HEX(D, "Issuer does not exist - ID", issuerIdentifier);
      return std::make_tuple(issuerIdentifier, DOES_NOT_EXIST);
    }

    if (!keyIdentifier.empty() || !devicePubKey.empty()) {
      bool removed = false;
      for (auto it = foundIssuer->endpoints.begin(); it != foundIssuer->endpoints.end(); ++it) {
        bool match = false;
        if (!keyIdentifier.empty()) {
          if (CommonCryptoUtils::constant_time_compare(it->id, keyIdentifier)) {
            match = true;
          }
        }
        if (!match && !devicePubKey.empty()) {
          if (CommonCryptoUtils::constant_time_compare(it->public_key, devicePubKey)) {
            match = true;
          }
        }
        if (match) {
          LOG_HEX(D, "Removing endpoint - ID", it->id);
          foundIssuer->endpoints.erase(it);
          removed = true;
          break;
        }
      }

      if (removed) {
        store.save();
        return std::make_tuple(issuerIdentifier, SUCCESS);
      } else {
        LOG(D, "Endpoint does not exist in specified issuer");
        return std::make_tuple(issuerIdentifier, DOES_NOT_EXIST);
      }
    } else {
      LOG_HEX(D, "Removing all endpoints for issuer - ID", issuerIdentifier);
      foundIssuer->endpoints.clear();
      store.save();
      return std::make_tuple(issuerIdentifier, SUCCESS);
    }
  }

  if (!keyIdentifier.empty() || !devicePubKey.empty()) {
    for (auto& issuer : store.issuers()) {
      for (auto it = issuer.endpoints.begin(); it != issuer.endpoints.end(); ++it) {
        bool match = false;
        if (!keyIdentifier.empty()) {
          if (CommonCryptoUtils::constant_time_compare(it->id, keyIdentifier)) {
            match = true;
          }
        }
        if (!match && !devicePubKey.empty()) {
          if (CommonCryptoUtils::constant_time_compare(it->public_key, devicePubKey)) {
            match = true;
          }
        }
        if (match) {
          LOG_HEX(D, "Removing endpoint - ID", it->id);
          std::vector<uint8_t> matchedIssuerId = issuer.id;
          issuer.endpoints.erase(it);
          store.save();
          return std::make_tuple(matchedIssuerId, SUCCESS);
        }
      }
    }
    LOG(D, "Endpoint missing across all issuers");
    return {std::vector<uint8_t>{}, DOES_NOT_EXIST};
  }

  LOG(E, "Invalid remove DCR: missing issuer ID, key ID, and public key");
  return {std::vector<uint8_t>{}, DOES_NOT_EXIST};
}

int HK_HomeKit::set_reader_key(const std::vector<uint8_t>& buf) {
  LOG(D, "Processing Reader Key request (%u bytes; key material redacted)",
      static_cast<unsigned>(buf.size()));
  if (buf.empty()) {
    LOG(E, "Reader Key request is empty");
    return -1;
  }

  TLV8 request;
  request.parse(buf.data(), buf.size());
  if (!request.ok()) {
    LOG(E, "Reader Key request TLV parse failed");
    return -1;
  }

  const tlv_t* privateKeyTlv = request.expect(kReader_Req_Reader_Private_Key);
  const tlv_t* identifierTlv = request.expect(kReader_Req_Identifier);
  if (privateKeyTlv == nullptr || identifierTlv == nullptr) {
    LOG(E, "Reader Key request is missing private-key or identifier field");
    return -1;
  }

  const std::vector<uint8_t>& readerKey = privateKeyTlv->value;
  const std::vector<uint8_t>& uniqueIdentifier = identifierTlv->value;
  // HomeKey Reader Keys are P-256 private scalars. Refuse truncated or oversized
  // material before asking Mbed TLS to derive a public key.
  if (readerKey.size() != 32 || uniqueIdentifier.empty()) {
    LOG(E, "Reader Key request has invalid field lengths (private=%u, identifier=%u)",
        static_cast<unsigned>(readerKey.size()),
        static_cast<unsigned>(uniqueIdentifier.size()));
    return -1;
  }

  std::vector<uint8_t> publicKey = CommonCryptoUtils::derive_public_key(readerKey);
  if (publicKey.size() != 65 || publicKey[0] != 0x04) {
    LOG(E, "Failed to derive a valid uncompressed P-256 Reader public key");
    return -1;
  }

  std::vector<uint8_t> xCoordinate = CommonCryptoUtils::get_x(publicKey);
  if (xCoordinate.size() != 32) {
    LOG(E, "Derived Reader public key has an invalid X-coordinate length");
    return -1;
  }

  const std::vector<uint8_t> groupHash = CommonCryptoUtils::hash_identifier_sha256(readerKey);
  if (groupHash.size() < 8) {
    LOG(E, "Failed to derive the 8-byte Reader Group ID");
    return -1;
  }

  ddk::ReaderIdentity identity;
  identity.private_key = readerKey;
  identity.public_key = std::move(publicKey);
  identity.public_key_x = std::move(xCoordinate);
  identity.sub_identifier = uniqueIdentifier;
  identity.group_identifier.assign(groupHash.begin(), groupHash.begin() + 8);

  store.provision_identity(identity);

  // CredentialStore::provision_identity() deliberately does not overwrite an
  // already-valid Reader Key. Verify the accepted state so a rejected re-key
  // request cannot be acknowledged as successful to HomeKit.
  const auto& savedIdentity = store.reader_identity();
  if (savedIdentity.private_key != identity.private_key ||
      savedIdentity.group_identifier != identity.group_identifier ||
      savedIdentity.sub_identifier != identity.sub_identifier ||
      savedIdentity.public_key.size() != 65 ||
      savedIdentity.public_key_x.size() != 32) {
    LOG(E, "Credential store did not accept the requested Reader Key identity");
    return -1;
  }

  store.save();
  LOG(I, "Reader Key identity validated; Group ID length=%u, sub-ID length=%u",
      static_cast<unsigned>(savedIdentity.group_identifier.size()),
      static_cast<unsigned>(savedIdentity.sub_identifier.size()));
  return 0;
}
