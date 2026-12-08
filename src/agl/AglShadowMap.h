// openTIT - Agl shadow maps: cascade settings and the shadow map object.
#pragma once

#include "agl/AglStencilShadow.h"

#include <atomic>
#include <cstdint>

namespace agl {

class AglRenderTarget;
class AglShadowMap;

// Shadow settings: the cascades of the sun's shadow map and the light that
// casts them. On the console this is also the renderer's hook object
// (agl::AglRenderHook): the world creates the derived class
// AglSunShadowSettings (vtable 0x00B24228) with its two cascades and
// installs it as the render hook. A static instance of the vtable 0x00B23D50
// class serves as global default settings.
class AglShadowSettings : public AglRenderHook {
public:
    static constexpr int kMaxCascades = 4;

    enum Flags : uint8_t {
        kFlag_Dirty   = 0x20,   // settings changed (the level's sun light sets it)
        kFlag_40      = 0x40,   // NOTE: skips the cascade pass of the frame hook
        kFlag_Enabled = 0x80,   // NOTE: name inferred: the frame hook does nothing without it
    };

    AglShadowSettings();
    // NOTE: on the console this is the abstract base (vtable 0x00B23CF8) of two
    // settings classes (0x00B24158, 0x00B23D50) whose own destructors
    // (0x0079E9A4/0x007A3AD8, 0x0079E9E4/0x007A2390) add nothing.
    // @func 0x007A22D4 AglShadowSettings::~AglShadowSettings
    // @func 0x007A22E4 AglShadowSettings::~AglShadowSettings (deleting)
    // Copies in the derived settings classes (a third one, vtable
    // 0x00B24228, has the same empty destructor):
    // @func 0x0079E9A4 AglShadowSettings::~AglShadowSettings (subclass 0x00B24158)
    // @func 0x0079E9E4 AglShadowSettings::~AglShadowSettings (subclass 0x00B23D50)
    // @func 0x007A342C AglShadowSettings::~AglShadowSettings (subclass 0x00B24228)
    // @func 0x007A3AD8 AglShadowSettings::~AglShadowSettings (deleting, subclass 0x00B24158)
    // @func 0x007A2390 AglShadowSettings::~AglShadowSettings (deleting, subclass 0x00B23D50)
    // @func 0x007A3CB8 AglShadowSettings::~AglShadowSettings (deleting, subclass 0x00B24228)
    ~AglShadowSettings() override = default;

    // Slot 3 (hook installed): sets up the position-only vertex layout of
    // the shadow casters and lets every cascade create its surfaces.
    void OnInstall() override;

    // Slots 6/7: the shadow range (distance covered by the cascades).
    // @func 0x007A2330 AglShadowSettings::SetRange
    virtual void SetRange(float value) { range = value; }
    // @func 0x007A2328 AglShadowSettings::Range
    virtual float Range() const { return range; }

    // Installs the cascades (at most four).
    void SetCascades(AglShadowMap* const* maps, uint8_t count);
    // Deferred shadow fragment program variant (index into the
    // ShadowMap_DeferredShadow* table) for a cascade.
    int GetDeferredVariant(uint32_t flags, int cascade) const;

    enum VariantFlags : uint32_t {
        kVariant_Soft     = 1,   // fewer taps, "_OFRF" programs
        kVariant_NoFilter = 2,   // "_ONF" program
    };

    AglShadowMap* cascades[kMaxCascades] = {};   // 0x04
    uint8_t cascadeCount = 0;                    // 0x14
    uint32_t field_18 = 0;
    AglRenderTarget* renderTarget = nullptr;     // 0x1C: the depth target the cascades share
    // 0x20 sunDirection (default straight down) and 0x30 sunColor: AglRenderHook.
    float field_40 = 1.0f;
    // NOTE: the game's sun animation calls this the light intensity; the
    // small default reads more like a depth bias.
    float intensity = 0.0015f;                   // 0x44
    float field_48 = 2.0f;
    float field_4C = 0.0f;
    float field_50 = 0.0f;
    float range = 50.0f;                         // 0x54
    float field_58 = 5.0f;
    int32_t mode = 1;                            // 0x5C shadow mode (the game uses 0 and 1)
    uint8_t flags = kFlag_Dirty;                 // 0x60
    std::atomic<uint32_t> field_80{0};
    // Written by the game's sun light presets. NOTE: past the end of the
    // 0x100-byte console object; their meaning is unknown.
    float value100 = 0.0f;
    float value108 = 0.0f;
    float value10C = 0.0f;
};

// The settings object the world creates with its shadow maps (vtable
// 0x00B24228); the level's sun light (levels::SunLightSettings) is this
// object, reached through the render hook.
class AglSunShadowSettings : public AglShadowSettings {
public:
    AglSunShadowSettings() = default;
    ~AglSunShadowSettings() override = default;
};

AglShadowSettings& GetShadowSettings();
// Vertex layout of the shadow casters (float3 position, set up when the
// shadow settings are installed as the render hook).
const AglVertexDecl* GetShadowCasterVertexDecl();
void InitShadowSettings();

// Abstract root of the shadow map classes (vtable 0x00B23CD0): slot 3 latches the frame (0x0052AA48), slots 4 and 7 are
// empty hooks. NOTE: the meaning of slots 4-7 is unknown.
class AglShadowCaster {
public:
    AglShadowCaster() = default;
    virtual ~AglShadowCaster();
    // Slot 2: creates the cascade's surfaces inside the settings' depth
    // target (called when the settings are installed as the render hook).
    virtual void Install(AglShadowSettings& settings) = 0;
    virtual void Slot4();
    virtual void Slot5() = 0;
    virtual void Slot7();
};

// Base of the shadow map object (vtable 0x00B24130); the shadow map class
// (vtable 0x00B23D28) adds the render pass.
class AglShadowMapBase : public AglShadowCaster {
public:
    AglShadowMapBase();
    ~AglShadowMapBase() override = default;
    void Install(AglShadowSettings& settings) override;
    void Slot5() override;

    void ToggleDebugView();
    // Starts a new frame of shadow casters.
    void Reset();

    // Part of the shadow range this cascade covers (0..1).
    float splitStart = 0.0f;         // 0x04
    float splitEnd = 0.0f;           // 0x08
    uint8_t field_0C[8] = {};
    // Depth range of the light's projection around the view.
    float depthMin = 0.0f;           // 0x14
    float depthMax = 0.0f;           // 0x18
    // Viewport of the cascade inside the shared depth target: x, y, width, height.
    uint16_t viewport[4] = {};       // 0x1C
    uint8_t field_24[0x1A0 - 0x24] = {};
    uint32_t field_1A0 = 0;          // copied to field_200 by Reset
    uint8_t field_1A4[0x200 - 0x1A4] = {};
    uint32_t field_200 = 0;
    uint8_t field_204[0x284 - 0x204] = {};
    uint32_t field_284 = 0;
    uint32_t field_288 = 0;
    bool debugView = false;          // 0x28C
    uint32_t casterCounts[4] = {};   // 0x300, 0x380, 0x400, 0x480
};

class AglShadowMap : public AglShadowMapBase {
public:
    AglShadowMap();
    // @func 0x0079E9B4 AglShadowMap::~AglShadowMap
    // @func 0x007A2338 AglShadowMap::~AglShadowMap (deleting)
    ~AglShadowMap() override = default;

    float field_600 = 1.0f;
};

} // namespace agl
