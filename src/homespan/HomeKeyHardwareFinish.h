#pragma once

#include <HomeSpan.h>
#include <array>
#include <cstdint>

namespace HomeKeyESP32NS {

/**
 * Wallet artwork color for the Apple Home Key card.
 *
 * Hardware Finish is an optional HomeKit characteristic on the standard
 * AccessoryInformation service. The four values below are the currently
 * documented Home Key finishes found by protocol reverse engineering.
 */
enum class WalletKeyColor : uint8_t {
    Tan,
    Gold,
    Silver,
    Black
};

// Short, sketch-friendly color names: homeKey.setCardFinish(Tan).
inline constexpr WalletKeyColor Tan = WalletKeyColor::Tan;
inline constexpr WalletKeyColor Gold = WalletKeyColor::Gold;
inline constexpr WalletKeyColor Silver = WalletKeyColor::Silver;
inline constexpr WalletKeyColor Black = WalletKeyColor::Black;

/**
 * Build the TLV8 value expected by HardwareFinish (UUID 0000026C...).
 * Wire format: tag 0x01, length 0x04, then RGB + trailing 0x00.
 */
inline TLV8 makeWalletKeyHardwareFinish(WalletKeyColor color) {
    std::array<uint8_t, 4> value{};

    switch (color) {
        case WalletKeyColor::Tan:
            value = {0xCE, 0xD5, 0xDA, 0x00};
            break;
        case WalletKeyColor::Gold:
            value = {0xAA, 0xD6, 0xEC, 0x00};
            break;
        case WalletKeyColor::Silver:
            value = {0xE3, 0xE3, 0xE3, 0x00};
            break;
        case WalletKeyColor::Black:
            value = {0x00, 0x00, 0x00, 0x00};
            break;
        default:
            // Unknown enum values fall back to the documented default finish.
            value = {0xCE, 0xD5, 0xDA, 0x00};
            break;
    }

    TLV8 tlv;
    tlv.add(0x01, value.size(), value.data());
    return tlv;
}

} // namespace HomeKeyESP32NS

// Apple Home Key's optional HardwareFinish characteristic (UUID 0x026C).
// The HapChar metadata has one definition in HomeKeyHardwareFinish.cpp. Using
// an explicit extern declaration here avoids emitting a global CUSTOM_CHAR
// object from every translation unit that includes HomeKeyESP32.h.
extern HapChar _CUSTOM_HardwareFinish;

namespace Characteristic {
struct HardwareFinish : SpanCharacteristic {
    explicit HardwareFinish(TLV_ENC_t val = NULL_TLV, boolean nvsStore = false)
        : SpanCharacteristic{&_CUSTOM_HardwareFinish, true} {
        init<TLV_ENC_t>(val, nvsStore, NULL_TLV, NULL_TLV);
    }
};
} // namespace Characteristic
