#pragma once

#include <HomeSpan.h>
#include "../PreferencesCredentialStore.h"

namespace Service {
struct NFCAccess : SpanService {
    NFCAccess();
};
}

namespace HomeKeyESP32NS {

/** HomeKit NFCAccess service used to provision the Reader Key and device credentials. */
class HomeKeyNFCAccessService final : public Service::NFCAccess {
public:
    explicit HomeKeyNFCAccessService(PreferencesCredentialStore& store);
    boolean update() override;

private:
    PreferencesCredentialStore& store_;
    SpanCharacteristic* controlPoint_ = nullptr;
    SpanCharacteristic* configurationState_ = nullptr;
};

/**
 * Internal integration helper. HomeKeyESP32::loop() invokes this after the
 * sketch has called homeSpan.poll(), and retries failed persistence updates.
 * Sketches should normally use homeKey.setController() and homeKey.loop()
 * instead of calling this function directly.
 */
bool syncHomeSpanControllers(PreferencesCredentialStore& store);

} // namespace HomeKeyESP32NS
