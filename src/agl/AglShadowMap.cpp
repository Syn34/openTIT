// openTIT - Agl shadow maps: cascade settings and the shadow map object.
#include "agl/AglShadowMap.h"

#include <algorithm>

namespace agl {

namespace {
AglShadowSettings* g_shadowSettings = nullptr;

// Vertex layout of the shadow casters: a float3 position (0x010DD500,
// stream table 0x00F66F98).
AglVertexDecl g_shadowCasterDecl;
const AglVertexStream kShadowCasterStreams[] = {
    { 0, static_cast<uint8_t>(gpu::VertexAttribType::Float), 3, 0, 0, false },
    { 0, 0, 0, 0, 0, false },
};
constexpr uint32_t kShadowCasterStride = 12;
} // namespace

const AglVertexDecl* GetShadowCasterVertexDecl()
{
    return &g_shadowCasterDecl;
}

// @func 0x0052CB34 AglShadowSettings::OnInstall
void AglShadowSettings::OnInstall()
{
    VertexDeclInit(&g_shadowCasterDecl, kShadowCasterStreams, kShadowCasterStride);
    for (uint8_t i = 0; i < cascadeCount; ++i)
        cascades[i]->Install(*this);
}

// @func 0x0052DA10 AglShadowSettings::AglShadowSettings
// The light points straight down by default.
// NOTE: the console initialises the four floats at 0x30 (the hook's sun
// colour) to 0, 0, 0.05, 0.5.
AglShadowSettings::AglShadowSettings()
{
    sunDirection.x = 0.0f;
    sunDirection.y = -1.0f;
    sunDirection.z = 0.0f;
    sunColor[0] = 0.0f;
    sunColor[1] = 0.0f;
    sunColor[2] = 0.05f;
    sunColor[3] = 0.5f;
}

AglShadowSettings& GetShadowSettings()
{
    if (!g_shadowSettings)
        InitShadowSettings();
    return *g_shadowSettings;
}

// @func 0x0052DACC InitShadowSettings
void InitShadowSettings()
{
    static AglShadowSettings settings;
    g_shadowSettings = &settings;
}

// @func 0x0052D018 AglShadowSettings::SetCascades
void AglShadowSettings::SetCascades(AglShadowMap* const* maps, uint8_t count)
{
    cascadeCount = count;
    for (uint8_t i = 0; i < count && i < kMaxCascades; ++i)
        cascades[i] = maps[i];
}

// @func 0x0052DAEC AglShadowSettings::GetDeferredVariant
int AglShadowSettings::GetDeferredVariant(uint32_t variantFlags, int cascade) const
{
    const bool soft = (variantFlags & kVariant_Soft) != 0;
    const int taps = soft ? 2 : 4;
    // Later cascades use fewer filter taps.
    // (The console's unsigned divide yields 0 for a zero split count.)
    const int step = cascadeCount ? static_cast<int>((taps + 1u) / cascadeCount) : 0;
    const int reduced = taps - cascade * step;
    int variant = std::max(reduced, soft ? 1 : 0);
    if (variantFlags & kVariant_NoFilter)
        variant = 10;
    else if (soft)
        variant += 5;
    return variant;
}

// @func 0x007A2278 AglShadowCaster::~AglShadowCaster
// @func 0x007A2288 AglShadowCaster::~AglShadowCaster (deleting)
AglShadowCaster::~AglShadowCaster() = default;

// @func 0x007A22CC AglShadowCaster::Slot4
void AglShadowCaster::Slot4()
{
}

// @func 0x007A22D0 AglShadowCaster::Slot7
void AglShadowCaster::Slot7()
{
}

// TODO(0x00549160 AglShadowMapBase::Install) creates the cascade's colour
// and depth views inside the settings' depth target (viewport at 0x1C) and
// the matching texture images.
void AglShadowMapBase::Install(AglShadowSettings& settings)
{
    (void)settings;
}

// @func 0x007A3AD4 AglShadowMapBase::Slot5
void AglShadowMapBase::Slot5()
{
}

// @func 0x00548D14 AglShadowMapBase::AglShadowMapBase
AglShadowMapBase::AglShadowMapBase()
{
    for (uint16_t& v : viewport)
        v = 0;
    field_284 = 0;
    field_288 = 0;
    debugView = false;
}

// @func 0x005493F4 AglShadowMapBase::ToggleDebugView
void AglShadowMapBase::ToggleDebugView()
{
    debugView = !debugView;
}

namespace {
// @func 0x0052AA48 AglShadowMapBase::LatchFrame
void LatchFrame(AglShadowMapBase* map)
{
    map->field_200 = map->field_1A0;
}
}

// @func 0x005493B0 AglShadowMapBase::Reset
void AglShadowMapBase::Reset()
{
    LatchFrame(this);
    for (uint32_t& count : casterCounts)
        count = 0;
}

// @func 0x0052D08C AglShadowMap::AglShadowMap
AglShadowMap::AglShadowMap() = default;

} // namespace agl
