// openTIT - Level start-up helpers: applying a level definition's camera
// settings and loading its director scripts.
#include "ape/level/ApeLevelScene.h"
#include "ape/world/ApeRenderPasses.h"

#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "ape/world/ApeDef.h"
#include "agl/AglTexture.h"
#include "ape/world/ApeTags.h"
#include "ape/memory/ApeTFreeList.h"
#include "agl/AglShaderClass.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/level/ApeLevelDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeScene.h"
#include "ape/world/ApeSceneSetup.h"
#include "ape/world/ApeVisibility.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeWorldHooks.h"
#include "ape/core/ApeSystem.h"
#include "ape/core/ApeString.h"
#include "agl/AglPostProc.h"
#include "agl/AglColors.h"
#include "agl/AglDisplay.h"
#include "agl/AglShadowMap.h"
#include "agl/AglStencilShadow.h"

#include <cmath>

// The pass frame counters (sly/frame/FrameServices.h; 0x005AC634 sits
// with the world render passes on the console).
namespace sly {
void ResetFrameCounters();
}

namespace ape {

// Copies the level's camera settings (field of view, clip planes, clear
// colour) to the render target, when the level has a Camera element or when
// `force` is set.
// @func 0x004F0394 ApplyLevelCamera
void ApplyLevelCamera(const ApeLevelDef& level, agl::AglRenderTarget& target, bool force)
{
    if (!force && !level.hasCamera)
        return;
    target.SetFov(level.cameraFov);
    target.SetNear(level.cameraNearZ);
    target.SetFar(level.cameraFarZ);
    agl::AglRenderSurface* surface = target.surface;
    surface->clearColor[0] = level.cameraColor.r;
    surface->clearColor[1] = level.cameraColor.g;
    surface->clearColor[2] = level.cameraColor.b;
    surface->clearColor[3] = level.cameraColor.a;
}

// Loads every DirectorFile of the level into the default script library.
// @func 0x004F0448 LoadLevelDirectorFiles
void LoadLevelDirectorFiles(const ApeLevelDef& level)
{
    for (const std::string& path : level.directorFiles)
        ApeAnimScriptLibrary::Get(0)->LoadFile(path.c_str());
}

// @func 0x004F04D4 LoadLevelSceneFiles
void LoadLevelSceneFiles(world::ApeScene* scene, const ApeLevelDef& level)
{
    for (const LevelSceneFile& file : level.sceneFiles) {
        // Root instances of the file are moved by its offset.
        world::g_levelInstanceOffset = file.worldOffset;
        world::LoadSceneFile(scene, file.name.c_str(), false);
    }
}

// @func 0x004F2FC0 FinishLevelScene
void FinishLevelScene(world::ApeScene* scene)
{
    world::FinishSceneLoad(scene);
    world::BuildLevelCullBoxes();
}

namespace {

// Camera definition a level's cameras start from. NOTE: name unknown.
constexpr uint32_t kLevelCameraDef = ape::NameHash("Camera_Game");
constexpr float kDefaultCameraFov = 55.0f;

// Light distance settings of a level: its Light element, else the engine
// configuration (fade 300/50 when the configuration leaves them at zero).
void ApplyLevelLightDistances(const ApeLevelDef& level)
{
    using namespace world;
    if (level.hasLight) {
        g_defaultLightFadeDist = level.defaultFadeDist;
        g_defaultLightFadeRange = level.defaultFadeRange;
        g_lightNoRescanDist = level.noRescanDist;
        g_lightNoUpdateDist = level.noUpdateDist;
    } else {
        const EngineConfig& config = g_engineConfig;
        g_defaultLightFadeDist = std::fabs(config.field_088) < 1e-5f ? 300.0f : config.field_088;
        g_defaultLightFadeRange = std::fabs(config.field_08C) < 1e-5f ? 50.0f : config.field_08C;
        g_lightNoRescanDist = config.lightNoRescanDist;
        g_lightNoUpdateDist = config.lightNoUpdateDist;
    }
    g_lightNoRescanDistSq = g_lightNoRescanDist * g_lightNoRescanDist;
    g_lightNoUpdateDistSq = g_lightNoUpdateDist * g_lightNoUpdateDist;
}

// The level's cameras look down -z from (0, 0, 7) when the level has no
// camera definition.
Matrix34 DefaultCameraTransform()
{
    const Vec3 eye = { 0.0f, 0.0f, 7.0f, 0.0f };
    const Vec3 target = { 0.0f, 0.0f, 0.0f, 0.0f };
    const Vec3 up = { 0.0f, 1.0f, 0.0f, 0.0f };
    Matrix34 m{};
    m.zAxis = { eye.x - target.x, eye.y - target.y, eye.z - target.z, 0.0f };
    Vec3Normalize(m.zAxis);
    Vec3Cross(m.xAxis, up, m.zAxis);
    Vec3Normalize(m.xAxis);
    Vec3Cross(m.yAxis, m.zAxis, m.xAxis);
    m.translation = eye;
    return m;
}

// Level look objects: geometry instances whose tags override the level's
// settings (names and tag sets known by hash only).
constexpr uint32_t kEnvObject = ape::NameHash("STATIC_EnvProps");  // camera, fog, bloom, shadows, sun
constexpr uint32_t kEnvTagSet = ape::NameHash("EnvProps");
constexpr uint32_t kBloomNoiseObject = ape::NameHash("STATIC_BloomNoise");
constexpr uint32_t kBloomNoiseTagSet = ape::NameHash("BloomNoise");
constexpr uint32_t kGodRaysObject = ape::NameHash("STATIC_LightRays");  // also the sun's position and size
constexpr uint32_t kGodRaysTagSet = ape::NameHash("GodRays");

constexpr float kByteToUnit = 1.0f / 255.0f;
constexpr float kDegToRad = 0.0174532924f;

// The six colours the level look object may override (engine configuration
// +0x0E0..+0x13C; defaults set on every level start). NOTE: their reader is
// not identified.
constexpr float kDefaultLevelColors[6][4] = {
    { 0.18f, 0.13f, 0.03f, 1.0f }, { 0.27f, 0.13f, 0.17f, 1.0f }, { 0.13f, 0.09f, 0.03f, 1.0f },
    { 0.22f, 0.2f, 0.17f, 1.0f },  { 0.21f, 0.18f, 0.15f, 1.0f }, { 0.21f, 0.18f, 0.15f, 1.0f },
};
// The engine colour the defaults start from (white, 0x01164CA0).
void DefaultColor(uint8_t out[4])
{
    const uint8_t* color = agl::kColorWhite;
    for (int i = 0; i < 4; ++i)
        out[i] = color[i];
}

float Clamp(float value, float low, float high)
{
    return value < low ? low : (value > high ? high : value);
}

void ColorToUnit(const uint8_t color[4], float* out, int count)
{
    for (int i = 0; i < count; ++i)
        out[i] = float(color[i]) * kByteToUnit;
}

void SetFogLayer(agl::AglFog& fog, bool enable, float start, float end, const uint8_t color[4])
{
    fog.enable = enable;
    fog.start = start;
    fog.end = end;
    for (int i = 0; i < 4; ++i)
        fog.color[i] = color[i];
    ColorToUnit(color, fog.field_10, 4);
}

// The level's post effects, each when 'force' is set or the level has its
// element.
void ApplyLevelPostEffects(const ApeLevelDef& level, agl::AglRenderTarget& target, bool force)
{
    agl::AglPostProcEffect* const* effects = target.postProc->effects;
    using Chain = agl::AglPostProcChain;
    if (force || level.hasFog) {
        for (int i = 0; i < ApeLevelDef::kFogGroups; ++i) {
            const ApeLevelDef::FogGroup& group = level.fog[i];
            const uint8_t color[4] = { group.color.r, group.color.g, group.color.b, group.color.a };
            SetFogLayer(target.fog[i], group.enable, group.nearZ, group.farZ, color);
            const uint8_t planes = uint8_t(group.numPlanes);
            target.fog[i].field_1 = planes > 0 ? planes : 1;
        }
    }
    if (force || level.hasBloom) {
        auto* bloom = static_cast<agl::AglBloomBase*>(effects[Chain::kBloom]);
        bloom->SetEnabled(level.bloomEnable);
        bloom->intensity = level.bloomIntensity;
        const uint8_t threshold[4] = { level.bloomThreshold.r, level.bloomThreshold.g, level.bloomThreshold.b, 0 };
        ColorToUnit(threshold, bloom->threshold, 3);
    }
    if (force || level.hasDof) {
        auto* dof = static_cast<agl::AglDofBase*>(effects[Chain::kDoF]);
        dof->SetEnabled(level.dofEnable);
        dof->focusDistance = level.dofStartingDistance;
        dof->focusRange = Clamp(level.dofRange, 0.01f, 999.0f);
        dof->intensity = level.dofIntensity;
        dof->quality = uint8_t(level.dofPasses < 1 ? 1 : (level.dofPasses > 4 ? 4 : level.dofPasses));
    }
    if (force || level.hasDesaturation) {
        auto* desat = static_cast<agl::AglDesaturationBase*>(effects[Chain::kDesaturation]);
        desat->SetEnabled(level.desatEnable);
        desat->amount = Clamp(level.desatIntensity, 0.0f, 1.0f);
        desat->color[0] = float(level.desatTint.r);
        desat->color[1] = float(level.desatTint.g);
        desat->color[2] = float(level.desatTint.b);
        desat->blendModeB = uint32_t(level.desatBlendMode);
        desat->blendModeA = uint32_t(level.desatType);
    }
    if (force || level.hasRadialBlur) {
        auto* radial = static_cast<agl::AglRadialBlurBase*>(effects[Chain::kRadialBlur]);
        radial->SetEnabled(level.radialBlurEnable);
        radial->times = level.radialBlurTimes;
        // NOTE: the level's UV increment is not passed on (console behaviour).
        radial->alphaStart = Clamp(level.radialBlurAlphaStart, 0.0f, 1.0f);
    }
    if (force || level.hasBlur) {
        auto* blur = static_cast<agl::AglBlurBase*>(effects[Chain::kBlur]);
        blur->SetEnabled(level.blurEnable);
        blur->quality = uint8_t(level.blurPasses < 1 ? 1 : (level.blurPasses > 5 ? 5 : level.blurPasses));
        blur->amount = Clamp(level.blurIntensity, 0.0f, 1.0f);
    }
    if (force || level.hasWarpScreen) {
        auto* warp = static_cast<agl::AglScreenWarpEffect*>(effects[Chain::kScreenWarp]);
        warp->SetEnabled(level.warpEnable);
        warp->SetGridSize(uint8_t(level.warpGridDimX), uint8_t(level.warpGridDimY));
        warp->amplitude[0] = level.warpAmplitudeX;
        warp->amplitude[1] = level.warpAmplitudeY;
        warp->strength[0] = level.warpFrequencyX;
        warp->strength[1] = level.warpFrequencyY;
        warp->color[0] = level.warpTint.r;
        warp->color[1] = level.warpTint.g;
        warp->color[2] = level.warpTint.b;
        warp->color[3] = level.warpTint.a;
    }
    if (force || level.hasShadow) {
        agl::SetStencilShadowIntensity(level.shadowIntensity);
        agl::SetRenderSettingInt(level.shadowAlgorithm);
        agl::SetStencilShadowConeAngle(level.shadowAngleDeviation);
        ape::Vec4& direction = agl::GetStencilShadowSettings().direction;
        direction.x = level.shadowVector.x;
        direction.y = level.shadowVector.y;
        direction.z = level.shadowVector.z;
        agl::SetRenderSettingFloat(level.shadowFarZCull);
    }
}

// Sun light settings of the level (the render hook, when it is installed).
struct SunHookSettings {
    bool enabled = true;           // g_renderHookEnabled
    uint8_t color[4] = {};         // the hook's sun colour
    float range = 75.0f;           // hook slot 6
    float field_58 = 5.0f;
    bool softShadows = false;      // keeps the two filter offsets
    float field_50 = 0.0f;
    float field_4C = 0.0f;
};

// Reads the level look object's tag set: camera, the two fog layers,
// bloom, sun light settings, stencil shadows and the six colours.
void ApplyEnvObject(const world::ApeTagBlock* tags, int set, agl::AglRenderTarget& target, SunHookSettings& sun)
{
    using world::ReadTagByte;
    using world::ReadTagColor;
    using world::ReadTagFloat;
    float fov = 55.0f;
    float zNear = 0.1f;
    float zFar = 5000.0f;
    float fogNear = 10.0f;
    float fogFar = 100.0f;
    float bloomIntensity = 0.0f;
    float field44 = 1.0f;
    float field48 = 1.0f;
    float shadowIntensity = 0.1f;
    float shadowFar = 50.0f;
    uint8_t fogEnable = 0;
    uint8_t fogColor[4];
    uint8_t bloomThreshold[4];
    DefaultColor(fogColor);
    DefaultColor(bloomThreshold);

    ReadTagFloat(tags, set, ape::NameHash("CameraFOV"), &fov);
    ReadTagFloat(tags, set, ape::NameHash("cameraNearZ"), &zNear);
    ReadTagFloat(tags, set, ape::NameHash("cameraFarZ"), &zFar);
    ReadTagFloat(tags, set, 0xB2FDE8CFu, &bloomIntensity);
    ReadTagColor(tags, set, ape::NameHash("bloomThreshold"), bloomThreshold);
    ReadTagFloat(tags, set, 0xDAE2F143u, &field44);
    ReadTagFloat(tags, set, 0x9D43770Au, &field48);
    ReadTagFloat(tags, set, ape::NameHash("shadowIntensity"), &shadowIntensity);
    ReadTagFloat(tags, set, ape::NameHash("shadowFarZCull"), &shadowFar);
    target.SetFov(fov);
    target.SetNear(zNear);
    target.SetFar(zFar);
    target.field_44 = field44;
    target.field_48 = field48;

    // Fog layer 1, then layer 0 (which starts from layer 1's values).
    ReadTagByte(tags, set, 0x2781B8B0u, &fogEnable);
    ReadTagFloat(tags, set, 0xCE12C35Du, &fogNear);
    ReadTagFloat(tags, set, 0x37BFDA70u, &fogFar);
    ReadTagColor(tags, set, 0xBBDF536Cu, fogColor);
    SetFogLayer(target.fog[1], fogEnable != 0, fogNear, fogFar, fogColor);
    ReadTagByte(tags, set, 0x2781B8AFu, &fogEnable);
    ReadTagFloat(tags, set, 0xCE12C35Cu, &fogNear);
    ReadTagFloat(tags, set, 0x37BFDA6Fu, &fogFar);
    ReadTagColor(tags, set, 0xBBDF536Bu, fogColor);
    SetFogLayer(target.fog[0], fogEnable != 0, fogNear, fogFar, fogColor);

    auto* bloom = static_cast<agl::AglBloomBase*>(target.postProc->effects[agl::AglPostProcChain::kBloom]);
    bloom->SetEnabled(bloomIntensity != 0.0f);
    bloom->intensity = bloomIntensity;
    ColorToUnit(bloomThreshold, bloom->threshold, 3);

    uint8_t enabled = sun.enabled ? 1 : 0;
    uint8_t soft = 0;
    ReadTagByte(tags, set, 0x355DBC9Fu, &enabled);
    ReadTagColor(tags, set, 0xD010C0A7u, sun.color);
    ReadTagFloat(tags, set, 0x9B5C8A5Fu, &sun.range);
    ReadTagFloat(tags, set, 0x393B5785u, &sun.field_58);
    ReadTagByte(tags, set, 0xB7ECF27Du, &soft);
    ReadTagFloat(tags, set, 0xA15AD520u, &sun.field_50);
    ReadTagFloat(tags, set, 0x8AC160E3u, &sun.field_4C);
    sun.enabled = enabled != 0;
    sun.softShadows = soft != 0;
    if (!sun.softShadows) {
        sun.field_50 = 0.0f;
        sun.field_4C = 0.0f;
    }
    agl::SetStencilShadowIntensity(shadowIntensity);
    agl::SetRenderSettingFloat(shadowFar);

    for (int i = 0; i < 6; ++i) {
        uint8_t color[4];
        if (ReadTagColor(tags, set, 0xED882BD8u + uint32_t(i), color))
            ColorToUnit(color, g_engineConfig.levelColors[i], 4);
    }
}

// The bloom noise object's tag set: textures, colours and three layers of
// six values (the fifth an angle in degrees). True when it switches the
// noise on.
bool ApplyBloomNoiseObject(const world::ApeTagBlock* tags, int set, agl::AglBloomNoiseBase& noise)
{
    using world::ReadTagByte;
    using world::ReadTagColor;
    using world::ReadTagFloat;
    using world::ReadTagUInt;
    uint8_t enabled = 0;
    uint32_t textureName = 0;
    uint32_t texture2Name = 0;
    uint8_t color5C[4] = {};
    uint8_t color90[4] = {};
    float field60 = 0.0f;
    float field64 = 0.0f;
    float layers[3][6] = {};
    float field7C = 0.0f, field6C = 0.0f, field74 = 0.0f, field80 = 0.0f, field70 = 0.0f, field78 = 0.0f;
    float fieldA0 = 0.0f;

    ReadTagByte(tags, set, ape::NameHash("enable"), &enabled);
    ReadTagUInt(tags, set, 0x25516ECCu, &textureName);
    ReadTagColor(tags, set, 0xD7D53304u, color5C);
    ReadTagFloat(tags, set, 0x455A96B4u, &field60);
    ReadTagFloat(tags, set, 0x21C75A08u, &field64);
    static constexpr uint32_t kLayerKeys[6] = { 0x8DE7B96Bu, 0x8F9C920Au, 0x28218D44u,
                                                0x5D07C885u, 0x173CFAB8u, 0x79A87C7Eu };
    for (uint32_t layer = 0; layer < 3; ++layer) {
        for (int v = 0; v < 6; ++v)
            ReadTagFloat(tags, set, kLayerKeys[v] + layer, &layers[layer][v]);
    }
    ReadTagUInt(tags, set, 0xD664939Au, &texture2Name);
    ReadTagFloat(tags, set, 0xB522519Au, &field7C);
    ReadTagFloat(tags, set, 0xA3633574u, &field6C);
    ReadTagFloat(tags, set, 0x52EE6E4Bu, &field74);
    ReadTagFloat(tags, set, 0xB522519Bu, &field80);
    ReadTagFloat(tags, set, 0xA3633575u, &field70);
    ReadTagFloat(tags, set, 0x52EE6E4Cu, &field78);
    ReadTagFloat(tags, set, 0xB2FDE8CFu, &fieldA0);
    ReadTagColor(tags, set, ape::NameHash("bloomThreshold"), color90);
    for (float* layer : layers)
        layer[4] *= kDegToRad;

    agl::AglTexture* texture = agl::FindTexture(textureName);
    agl::AglTexture* texture2 = agl::FindTexture(texture2Name);
    if (!texture)
        texture = agl::GetDefaultTexture(0);
    if (!texture2)
        texture2 = agl::GetDefaultTexture(0);
    noise.noiseTexture = texture;
    for (int i = 0; i < 4; ++i)
        noise.field_5C[i] = color5C[i];
    noise.field_60 = field60;
    noise.field_64 = field64;
    for (int layer = 0; layer < 3; ++layer) {
        for (int v = 0; v < 6; ++v)
            noise.layers[layer].values[v] = layers[layer][v];
    }
    noise.noiseTexture2 = texture2;
    noise.field_7C = field7C;
    noise.field_6C = field6C;
    noise.field_74 = field74;
    noise.field_80 = field80;
    noise.field_70 = field70;
    noise.field_78 = field78;
    noise.field_A0 = fieldA0;
    noise.field_90 = float(color90[0]) * kByteToUnit;
    noise.field_94 = float(color90[1]) * kByteToUnit;
    noise.field_98 = float(color90[2]) * kByteToUnit;
    return enabled != 0;
}

// The god rays object's tag set: ray colour and scatter values; the
// object's position and definition radius make the sun.
void ApplyGodRaysObject(world::ApeGeomInstance& object, int set, agl::AglGodRaysBase& rays)
{
    const world::ApeTagBlock* tags = object.GetTags();
    uint8_t color[4];
    DefaultColor(color);
    float scatter[4] = { 0.172f, 0.159f, 0.94f, 0.42f };
    world::ReadTagColor(tags, set, ape::NameHash("ColorTint"), color);
    world::ReadTagFloat(tags, set, ape::NameHash("density"), &scatter[0]);
    world::ReadTagFloat(tags, set, ape::NameHash("weight"), &scatter[1]);
    world::ReadTagFloat(tags, set, ape::NameHash("Decay"), &scatter[2]);
    world::ReadTagFloat(tags, set, ape::NameHash("Exposure"), &scatter[3]);
    for (int i = 0; i < 4; ++i) {
        rays.color[i] = color[i];
        rays.scatter[i] = scatter[i];
    }
    const Vec3 position = object.GetWorldPosition();
    rays.sun[0] = position.x;
    rays.sun[1] = position.y;
    rays.sun[2] = position.z;
    rays.sun[3] = object.GetDef()->GetSphere().w;
    object.UpdateWorld(false, false);
    world::SetGodRayRegions(object.m_regionMask);
}

// @func 0x004F05A8 LevelWorld::CreateLevelObjects
// Applies a level (or atmosphere) definition to the world and the view:
// atmospheres ('own' false) load their scene and director files; then the
// camera, the post effects and shadows ('first' forces every element), the
// default level colours and LOD weight, and finally the tag overrides of
// the level look objects (camera, fog, bloom, sun light, shadows, colours),
// the bloom noise and the god rays.
void CreateLevelObjects(ApeLevelWorld& world, const ApeLevelDef& level, void* arg, bool first, bool own)
{
    auto& target = *static_cast<agl::AglRenderTarget*>(arg);
    if (!own) {
        LoadLevelSceneFiles(world.scene, level);
        LoadLevelDirectorFiles(level);
    }
    ApplyLevelCamera(level, target, first);
    ApplyLevelPostEffects(level, target, first);

    for (int i = 0; i < 6; ++i) {
        for (int c = 0; c < 4; ++c)
            g_engineConfig.levelColors[i][c] = kDefaultLevelColors[i][c];
    }
    g_engineConfig.lodYInfluence = level.lodYInfluence;

    SunHookSettings sun;
    ColorToRGBA8(sun.color, Vec4{ 0.0f, 0.0f, 0.05f, 0.5f });
    sun.range = 75.0f;
    sun.field_58 = 5.0f;
    if (world::ApeGeomInstance* env = world::FindAnyGeomInstance(kEnvObject); env && env->GetTags()) {
        const int set = world::FindTagSet(env->GetTags(), kEnvTagSet);
        if (set >= 0)
            ApplyEnvObject(env->GetTags(), set, target, sun);
    }
    agl::SetRenderHookEnabled(sun.enabled);
    if (auto* hook = dynamic_cast<agl::AglShadowSettings*>(agl::GetRenderHook())) {
        ColorToUnit(sun.color, hook->sunColor, 4);
        hook->SetRange(sun.range);
        hook->field_58 = sun.field_58;
        hook->field_50 = sun.field_50;
        hook->field_4C = sun.field_4C;
    }

    agl::AglPostProcEffect* const* effects = target.postProc->effects;
    if (auto* noise = static_cast<agl::AglBloomNoiseBase*>(effects[agl::AglPostProcChain::kBloomNoise])) {
        bool on = false;
        if (world::ApeGeomInstance* object = world::FindAnyGeomInstance(kBloomNoiseObject); object && object->GetTags()) {
            const int set = world::FindTagSet(object->GetTags(), kBloomNoiseTagSet);
            if (set >= 0)
                on = ApplyBloomNoiseObject(object->GetTags(), set, *noise);
        }
        noise->SetEnabled(on);
    }
    if (auto* rays = static_cast<agl::AglGodRaysBase*>(effects[agl::AglPostProcChain::kGodRays])) {
        bool on = false;
        if (world::ApeGeomInstance* object = world::FindAnyGeomInstance(kGodRaysObject); object && object->GetTags()) {
            const int set = world::FindTagSet(object->GetTags(), kGodRaysTagSet);
            if (set >= 0) {
                ApplyGodRaysObject(*object, set, *rays);
                on = true;
            }
        }
        rays->SetEnabled(on);
    }
}

// Gives every material layer of a definition's LOD meshes that shows the
// texture 'oldHash' the texture 'replacement' instead.
void SwapDefTexture(world::ApeGeomDef& def, uint32_t oldHash, agl::AglTexture* replacement)
{
    for (uint8_t lod = 0; lod < def.m_lodCount; ++lod) {
        const auto* topology = reinterpret_cast<const agl::AglTopology*>(def.m_lods[lod].mesh);
        if (!topology)
            continue;
        for (uint16_t i = 0; i < topology->meshCount; ++i) {
            agl::AglMaterial* material = topology->meshes[i].material;
            if (!material)
                continue;
            for (int layer = 0; layer < material->textureCount; ++layer) {
                const agl::AglTexture* texture = material->textures[layer];
                if (texture && texture->nameHash == oldHash)
                    material->SetTexture(replacement, layer);
            }
        }
    }
}

// In key order, as the console's explicit-stack walk of the swap tree.
void ApplyTextureSwaps(world::ApeGeomDef& def, const AVL<uint32_t, uint32_t>::Node* node)
{
    if (!node)
        return;
    ApplyTextureSwaps(def, node->left);
    if (agl::AglTexture* replacement = agl::FindTexture(node->item))
        SwapDefTexture(def, node->key, replacement);
    ApplyTextureSwaps(def, node->right);
}

// @func 0x004F0000 LevelWorld::CloneGeomTemplates
// Each geometry template becomes a copy of its base object's definition
// with the template's texture swaps applied, named after the template.
// A template whose base object is unknown ends the walk.
void CloneGeomTemplates(ApeLevelWorld& world, const ApeLevelDef& level)
{
    (void)world;
    ApeTSortedMap<world::ApeDef*>& defs = world::GetDefMap(world::kObjType_GeomDef);
    for (const std::unique_ptr<LevelGeomTemplate>& geomTemplate : level.geomTemplates) {
        world::ApeDef** found = defs.Find(geomTemplate->baseObjHash);
        if (!found || !*found)
            return;
        world::ApeGeomDef* copy = static_cast<world::ApeGeomDef*>(*found)->Clone();
        if (!copy)
            continue;
        ApplyTextureSwaps(*copy, geomTemplate->textureSwaps.Root());
        copy->SetName(geomTemplate->name, true);
    }
}

// What the instance passes of the level draw: the level scene's per-view
// draw (the console stores the scene itself, whose slot 14 is DrawView).
class LevelScenePassSource : public world::ApeRenderPassSource {
public:
    world::ApeScene* scene = nullptr;
    void DrawPass() override
    {
        if (scene)
            scene->DrawView();
    }
};
LevelScenePassSource s_levelPassSource;

// Tag table of an object that asks for a planar reflection pass, and the
// shader class of the reflective material it is drawn with.
constexpr uint32_t kReflectionTagTable = ape::NameHash("Mirror");
constexpr uint32_t kReflectionShaderClass = ape::NameHash("SlyMirror");

// The first material of a geometry definition's LOD meshes drawn with a
// shader class, or null.
agl::AglMaterial* FindLodMaterial(const world::ApeGeomDef& def, uint32_t shaderClassHash)
{
    for (uint8_t lod = 0; lod < def.m_lodCount; ++lod) {
        const auto* topology = reinterpret_cast<const agl::AglTopology*>(def.m_lods[lod].mesh);
        if (!topology)
            continue;
        for (uint16_t i = 0; i < topology->meshCount; ++i) {
            agl::AglMaterial* material = topology->meshes[i].material;
            if (material && material->shaderClass && material->shaderClass->GetNameHash() == shaderClassHash)
                return material;
        }
    }
    return nullptr;
}

// @func 0x004F23C4 LevelWorld::SetupInstancePasses
// After the pass frame counters are reset, every geometry instance whose
// tags hold the reflection table and whose definition is drawn with the
// reflective material gets a reflection pass drawn by the level scene.
void SetupInstancePasses(ApeLevelWorld& world, const ApeLevelDef& level, void* arg)
{
    (void)level;
    (void)arg;
    sly::ResetFrameCounters();
    s_levelPassSource.scene = world.scene;
    ApeTListAllocator<world::ApeGeomInstance>::GetAllocator().ForEach([](world::ApeGeomInstance* instance) {
        const world::ApeTagBlock* tags = instance->GetTags();
        if (!tags)
            return;
        const world::ApeTagData* table = nullptr;
        for (int i = 0; i < world::ApeTagBlock::kMaxEntries && tags->entries[i]; ++i) {
            if (tags->entries[i]->id == kReflectionTagTable) {
                table = tags->entries[i];
                break;
            }
        }
        if (!table)
            return;
        const auto* def = static_cast<const world::ApeGeomDef*>(instance->GetDef());
        if (!def)
            return;
        if (agl::AglMaterial* material = FindLodMaterial(*def, kReflectionShaderClass))
            world::CreateInstancePass(0, &s_levelPassSource, instance, material, table);
    });
}
// The camera list and the instance render pass table of the world module.
void ClearWorldPassTables()
{
    world::ClearCameraInstanceList();
    world::ClearRenderPasses();
}

} // namespace

// @func 0x004EFEF4 ApeLevelWorld::ApeLevelWorld
ApeLevelWorld::ApeLevelWorld() = default;

// @func 0x004EFFC8 ApeLevelWorld::CreateScene
void ApeLevelWorld::CreateScene()
{
    scene = world::CreateScene(world::kSceneCreate_OwnsRegions);
}

// @func 0x004F2678 ApeLevelWorld::LoadLevel
void ApeLevelWorld::LoadLevel(const ApeLevelDef& level, void* arg)
{
    if (!scene)
        return;
    ApplyLevelLightDistances(level);
    for (uint32_t included : level.includedLevels) {
        if (const ApeLevelDef* sub = FindLevelDef(included))
            LoadLevel(*sub, arg);
    }
    for (const LevelSceneFile& file : level.sceneFiles) {
        world::g_levelInstanceOffset = file.worldOffset;
        world::LoadSceneFile(scene, file.name.c_str(), false);
    }
    for (const std::string& path : level.directorFiles)
        ApeAnimScriptLibrary::Get(0)->LoadFile(path.c_str());

    if (!cameraB)
        cameraB = world::CreateCameraInstance(nullptr);
    if (!cameraA)
        cameraA = world::CreateCameraInstance(nullptr);
    world::ApeCameraDef* def = world::ApeTDefList<world::ApeCameraDef>::Find(kLevelCameraDef);
    if (!def) {
        // Any camera definition will do.
        auto& pool = ApeTListAllocator<world::ApeCameraDef>::GetAllocator();
        def = static_cast<world::ApeCameraDef*>(pool.NodeData(pool.First()));
    }
    if (!def) {
        const Matrix34 transform = DefaultCameraTransform();
        for (world::ApeCameraInstance* camera : { cameraB, cameraA }) {
            camera->SetLocal(transform);
            camera->MarkDirty();
        }
        cameraB->m_fov = kDefaultCameraFov;
        cameraA->m_fov = kDefaultCameraFov;
    } else {
        cameraB->SetDef(def);
        cameraA->SetDef(def);
    }

    SetupInstancePasses(*this, level, arg);
    // Atmospheres are levels of their own; the first one (or the level
    // itself when it has none) is created as the primary one.
    for (size_t i = 0; i < level.atmospherics.size(); ++i) {
        if (const ApeLevelDef* atmosphere = FindLevelDef(HashNameNoCase(level.atmospherics[i].c_str())))
            CreateLevelObjects(*this, *atmosphere, arg, i == 0, false);
    }
    CreateLevelObjects(*this, level, arg, level.atmospherics.empty(), true);
    CloneGeomTemplates(*this, level);
}

// @func 0x004F303C ApeLevelWorld::Update
void ApeLevelWorld::Update(float dt, agl::AglRenderTarget* view)
{
    if (view && cameraB)
        cameraB->ApplyToView(*view);
    world::UpdateWorld(dt);
}

// @func 0x004F2FF4 ApeLevelWorld::RenderScene
void ApeLevelWorld::RenderScene()
{
    if (scene)
        scene->DrawView();
}

// @func 0x004EFF08 ApeLevelWorld::Destroy
void ApeLevelWorld::Destroy()
{
    ClearWorldPassTables();
    if (cameraB) {
        cameraB->Release();
        cameraB = nullptr;
    }
    if (cameraA) {
        cameraA->Release();
        cameraA = nullptr;
    }
    if (scene) {
        world::DestroyScene(scene);
        scene = nullptr;
    }
}

} // namespace ape
