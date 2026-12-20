// Standalone SDK ABI verification consumer for ShadowsInTheDarkness.
// Compiled by target `ShadowsInTheDarkness.SDKCheck` with zero CommonLibSSE or internal src dependencies.

#define SITD_NO_WINDOWS_HELPER
#include "ShadowsInTheDarknessAPI.h"

namespace
{
  void SampleAmbushHandler(SITDAPI::AmbushContext* ctx, void*)
  {
    if (!ctx) return;
    // Example: keep default sneak attack active while adding +15 flat bonus damage.
    ctx->bonusDamage += 15.0f;
  }
}  // namespace

extern "C" void SITD_SDKCheck_Verify(SITDAPI::IVSITD_1* api)
{
  if (api) {
    SITDAPI::OpenStealthOptions opts{};
    opts.useDefaultDuration = false;
    opts.durationSeconds    = 10.0f;
    opts.source             = SITDAPI::TriggerSource::NativeAPI;
    (void)api->RequestStartOpenStealth(&opts);
    (void)api->IsOpenStealthActive();
    (void)api->GetRemainingDuration();
    (void)api->GetRemainingCooldown();
    (void)api->GetMaxThreatProgress();
    const auto handle = api->RegisterAmbushCallback(&SampleAmbushHandler, nullptr);
    api->UnregisterAmbushCallback(handle);
    api->RequestStopOpenStealth();
  }
}
