// openTIT - Destructors and small overrides of the engine-side effect bases
// and the game's final effect classes (0x0079E428-0x007A3860).
#include "agl/AglPostProc.h"
#include "agl/AglRenderTarget.h"

namespace agl {

// --- engine bases --------------------------------------------------------------

// @func 0x007A1A90 AglFadingEffect::~AglFadingEffect
// @func 0x007A1AA0 AglFadingEffect::~AglFadingEffect (deleting)
AglFadingEffect::~AglFadingEffect() = default;
// @func 0x007A1AE4 AglFadingEffect::Apply
void AglFadingEffect::Apply() {}

// @func 0x007A1AE8 AglThermalVisionBase::~AglThermalVisionBase
// @func 0x007A1AF8 AglThermalVisionBase::~AglThermalVisionBase (deleting)
AglThermalVisionBase::~AglThermalVisionBase() = default;
// @func 0x007A1B3C AglThermalVisionBase::Apply
void AglThermalVisionBase::Apply() {}

// @func 0x007A1A3C AglGodRaysBase::~AglGodRaysBase
// @func 0x007A1A4C AglGodRaysBase::~AglGodRaysBase (deleting)
AglGodRaysBase::~AglGodRaysBase() = default;

// @func 0x0079E438 AglBlurBase::~AglBlurBase
// @func 0x007A1730 AglBlurBase::~AglBlurBase (deleting)
AglBlurBase::~AglBlurBase() = default;

// @func 0x0079E478 AglDofBase::~AglDofBase
// @func 0x007A17CC AglDofBase::~AglDofBase (deleting)
AglDofBase::~AglDofBase() = default;

// @func 0x0079E498 AglRadialBlurBase::~AglRadialBlurBase
// @func 0x007A1810 AglRadialBlurBase::~AglRadialBlurBase (deleting)
AglRadialBlurBase::~AglRadialBlurBase() = default;

// @func 0x0079E458 AglDesaturationBase::~AglDesaturationBase
// @func 0x007A1788 AglDesaturationBase::~AglDesaturationBase (deleting)
AglDesaturationBase::~AglDesaturationBase() = default;
// @func 0x007A1774 AglDesaturationBase::IsActive
bool AglDesaturationBase::IsActive() const { return enabled; }

// @func 0x007A16D8 AglBloomBase::~AglBloomBase
// @func 0x007A16E8 AglBloomBase::~AglBloomBase (deleting)
AglBloomBase::~AglBloomBase() = default;
// @func 0x007A172C AglBloomBase::Apply
void AglBloomBase::Apply() {}

// @func 0x00788264 AglBloomBase::CopyBloomSettings
void AglBloomBase::CopyBloomSettings(const AglBloomBase& other)
{
    enabled = other.enabled;
    for (int i = 0; i < 3; ++i)
        threshold[i] = other.threshold[i];
    intensity = other.intensity;
    passes = other.passes;
}

// @func 0x007A189C AglBloomNoiseBase::~AglBloomNoiseBase
// @func 0x007A18AC AglBloomNoiseBase::~AglBloomNoiseBase (deleting)
AglBloomNoiseBase::~AglBloomNoiseBase() = default;
// @func 0x007A18F0 AglBloomNoiseBase::Apply
void AglBloomNoiseBase::Apply() {}

// @func 0x007A18F4 AglBloomNoiseBase::CopyNoiseSettings
void AglBloomNoiseBase::CopyNoiseSettings(const AglBloomNoiseBase& other)
{
    enabled = other.enabled;
    for (int i = 0; i < 3; ++i)
        layers[i] = other.layers[i];
    for (int i = 0; i < 4; ++i)
        field_5C[i] = other.field_5C[i];
    field_60 = other.field_60;
    field_64 = other.field_64;
    noiseTexture = other.noiseTexture;
    field_6C = other.field_6C;
    field_70 = other.field_70;
    field_74 = other.field_74;
    field_78 = other.field_78;
    field_7C = other.field_7C;
    field_80 = other.field_80;
    noiseTexture2 = other.noiseTexture2;
    field_90 = other.field_90;
    field_94 = other.field_94;
    field_98 = other.field_98;
    field_A0 = other.field_A0;
}

// --- the game's effects ----------------------------------------------------------

// @func 0x0079E428 AglBloomEffect::~AglBloomEffect
// @func 0x007A3524 AglBloomEffect::~AglBloomEffect (deleting)
AglBloomEffect::~AglBloomEffect() = default;

// @func 0x0079E468 AglDesaturationEffect::~AglDesaturationEffect
// @func 0x007A35AC AglDesaturationEffect::~AglDesaturationEffect (deleting)
AglDesaturationEffect::~AglDesaturationEffect() = default;

// @func 0x0079E4A8 AglRadialBlurEffect::~AglRadialBlurEffect
// @func 0x007A1858 AglRadialBlurEffect::~AglRadialBlurEffect (deleting)
AglRadialBlurEffect::~AglRadialBlurEffect() = default;
// @func 0x007A1854 AglRadialBlurEffect::Apply
void AglRadialBlurEffect::Apply() {}

// @func 0x0079E7A0 AglThermalVisionEffect::~AglThermalVisionEffect
// @func 0x007A3860 AglThermalVisionEffect::~AglThermalVisionEffect (deleting)
AglThermalVisionEffect::~AglThermalVisionEffect() = default;

// @func 0x0079E6DC AglScreenWarpEffect::~AglScreenWarpEffect
// @func 0x007A3700 AglScreenWarpEffect::~AglScreenWarpEffect (deleting)
AglScreenWarpEffect::~AglScreenWarpEffect()
{
    for (int i = 2; i >= 0; --i)
        MemBlockFree(&blocks[i]);
}

// @func 0x007A1E4C AglViewPostProcChain::~AglViewPostProcChain
// @func 0x007A1FC0 AglViewPostProcChain::~AglViewPostProcChain (deleting)
AglViewPostProcChain::~AglViewPostProcChain() = default;

// @func 0x0053EC58 AglBlurEffect::Apply
void AglBlurEffect::Apply()
{
    if (amount < 0.01f)
        return;
    Init();
    Render();
}

// @func 0x00540D1C AglDofEffect::Apply
void AglDofEffect::Apply()
{
    if (const AglRenderTarget* view = GetRenderingView()) {
        viewNear = view->zNear;
        viewFar = view->zFar;
    }
    Init();
    Render();
}

// @func 0x00542598 AglBloomNoiseEffect::Apply
void AglBloomNoiseEffect::Apply()
{
    if (!IsActive())
        return;
    LoadTuning();
    Render();
}

} // namespace agl
