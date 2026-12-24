// openTIT - The binocucom gadget component (see Binocucom.h).
#include "sly/components/Binocucom.h"

#include <algorithm>
#include <cmath>

#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"
#include "sly/components/ComponentHooks.h"
#include "sly/components/ComponentTuning.h"
#include "sly/components/TargetingComponent.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/GameScripts.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/entity/Character.h"
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/RadarComponent.h"
#include "sly/components/OffscreenMarker.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/PlayerAbilities.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/GameEvent.h"
#include "sly/game/GameShellHooks.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"
#include "ape/level/ApeGuiScript.h"

#include "agl/AglDisplay.h"
#include "agl/AglDrawList.h"
#include "agl/AglPostProc.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglPrimitives.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglTexture.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/level/ApeGui.h"
#include "ape/level/ApeGuiTypes.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSceneSetup.h"
#include "ape/world/ApeDrawObject.h"
#include "ape/world/ApeInstances.h"
#include "ape/sys/ApeCallBuffer.h"
#include "sly/frame/FrameServices.h"
#include "sly/objects/TypewriterLabel.h"
#include "agl/AglInit.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace sly {
namespace components {

namespace {

// Live binocucoms (0x00F64A58).
BinocucomComponent* g_firstBinocucom = nullptr;
// The photo GUI texture (0x00F64A5C), its render target (0x00F64A60) and the
// share of the target's height the photo covers (0x00F64A64).
ape::ApeGuiResource* g_photoResource = nullptr;
agl::AglTexture* g_photoTarget = nullptr;
float g_photoHeightScale = 1.0f;
// The HUD meter showing the photo power (0x00F64A68) and whether its idle
// clip was started last frame (0x010592F8).
hud::HudMeter* g_powerMeter = nullptr;
bool g_powerMeterShown = false;
// The running binocucom script (0x00F64A6C).
ape::ApeAnimScriptInstance* g_gadgetScript = nullptr;
// Pause count of every binocucom (0x010592E8), photo power and its maximum
// (0x010592EC / 0x010592F0) and the power rate (0x010592F4, per second:
// positive drains, otherwise charges by its opposite).
int32_t g_pauseCount = 0;
float g_power = 0.0f;
float g_powerMax = 0.0f;
float g_powerRate = 0.0f;

constexpr float kPowerEpsilon = 1e-5f;
// Usage names (0x00F64A70).
constexpr uint32_t kUsageNames[2] = {
    ape::NameHash("Photo"),
    ape::NameHash("shooting"),
};
constexpr uint32_t kGadgetLibrary = 0x7719A548u;
// States of the binocucom script.
// NOTE: the state names are unknown; they follow when the states are set.
constexpr uint32_t kScriptState_PowerEmpty = 0xCB2E45B1u;
constexpr uint32_t kScriptState_PowerCharging = 0x2BF3BEB4u;
constexpr uint32_t kScriptState_PowerFull = 0xF56FA63Du;
// Shader class of the vision draw materials.
constexpr uint32_t kVisionShaderClass = ape::NameHash("PostProc_ThermalObject");
// Smallest photo render target.
constexpr uint32_t kMinPhotoWidth = 720;
constexpr uint32_t kMinPhotoHeight = 480;
// GUI object types the binocucom asks for.
constexpr int32_t kGuiType_Image = 1;
constexpr int32_t kGuiType_Text = 3;
constexpr int32_t kGuiType_SpacingText = 100;
// Mode in which the photo render callback runs.
constexpr uint32_t kMode_Photo = 3;
constexpr uint32_t kModeAllowPauseFirst = 6;
constexpr uint32_t kModeAllowPauseLast = 9;
// Entity type bit 3 and the player team of the meter alert check.
constexpr uint32_t kTypeBit3 = 0x8u;
constexpr uint32_t kTeamPlayer = 1;
constexpr uint32_t kProjectileDefFlag = 0x2000u;
constexpr int32_t kBlipLod = 0xD;
// Seconds per character of the subtitle reveal.
constexpr float kRevealInterval = 0.08f;

const ape::xml::Color8 kNoColor(0, 0, 0, 0xFF);   // 0x01164CA8

ape::ApeGuiObject* FindGui(const char* path)
{
    return path ? ape::FindGuiObject(path, nullptr) : nullptr;
}

ape::ApeGuiObject* FindGuiOfType(const char* path, int32_t type)
{
    ape::ApeGuiObject* object = FindGui(path);
    return object && object->GetType() == type ? object : nullptr;
}

// A hidden, dynamically lit copy of the level's blip geometry `source`
// named `name` (0x00590FEC, 0x004A5C20 with LOD 0xD).
ape::world::ApeObj* CloneBlip(ape::world::ApeObj* source, uint32_t cloneFlags, const char* name)
{
    ape::world::ApeObj* blip = source->Clone(cloneFlags);
    if (!blip)
        return nullptr;
    ape::world::AddToDynamicObjects(blip, true);
    blip->SetName(name, true);
    SetHierarchyLod(blip, kBlipLod);
    return blip;
}

// The level's blip geometry of a tuning name, hidden (only geometry
// instances qualify).
ape::world::ApeObj* BlipSource(uint32_t name)
{
    if (name == 0)
        return nullptr;
    ape::world::ApeObj* source = ape::world::FindInstance(name, 0);
    if (!source || source->GetType() != ape::world::kObjType_GeomInstance)
        return nullptr;
    source->SetVisible(false, true);
    return source;
}

template <size_t N>
void CloneBlips(ape::world::ApeObj* (&blips)[N], uint32_t sourceName, uint32_t cloneFlags, const char* format)
{
    ape::world::ApeObj* source = BlipSource(sourceName);
    if (!source)
        return;
    for (size_t i = 0; i < N; ++i)
        blips[i] = CloneBlip(source, cloneFlags, ape::TempFormat(format, int(i + 1)));
}

template <size_t N>
void ReleaseObjects(ape::world::ApeObj* (&objects)[N])
{
    for (ape::world::ApeObj*& object : objects) {
        if (object)
            object->Release();
    }
}

void ReleaseObject(ape::world::ApeObj*& object)
{
    if (object) {
        object->Release();
        object = nullptr;
    }
}

template <size_t N>
void HideObjects(ape::world::ApeObj* const (&objects)[N])
{
    for (ape::world::ApeObj* object : objects) {
        if (object)
            object->SetVisible(false, true);
    }
}

// Lets a script instance finish on its own.
void ReleaseScript(ape::ApeAnimScriptInstance*& script)
{
    if (script) {
        script->SetRemoveWhenFinished(true);
        script = nullptr;
    }
}

// Binocucom script by name: the gadget library first, then the default one.
ape::ApeAnimScript* FindGadgetScript(uint32_t name)
{
    ape::ApeAnimScript* script = nullptr;
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(kGadgetLibrary))
        script = library->FindScript(name);
    if (!script) {
        if (ape::ApeAnimScriptLibrary* fallback = ape::ApeAnimScriptLibrary::Get(0))
            script = fallback->FindScript(name);
    }
    return script;
}

// Power went from empty to some, or to full: the binocucom script hears of it.
void NotifyPowerChange(float oldPower)
{
    if (g_powerMax <= 0.0f)
        return;
    if (std::fabs(g_power) < kPowerEpsilon) {
        // Drained: the "power drained" script runs and an open gadget leaves
        // its view.
        if (ape::ApeAnimScriptInstance* script =
                StartObjectScript(g_binocucomPhotoPowerDrainedScript.Get(), nullptr, 0, true))
            script->Update(0.0167f);
        if (g_firstBinocucom && g_firstBinocucom->Mode() != 0)
            g_firstBinocucom->flags |= BinocucomComponent::kFlag_Leaving;
        if (g_gadgetScript)
            g_gadgetScript->SetStateAndUpdate(kScriptState_PowerEmpty);
        return;
    }
    if (std::fabs(oldPower) < kPowerEpsilon && g_gadgetScript)
        g_gadgetScript->SetStateAndUpdate(kScriptState_PowerCharging);
    if (std::fabs(g_power - g_powerMax) < kPowerEpsilon && g_gadgetScript)
        g_gadgetScript->SetStateAndUpdate(kScriptState_PowerFull);
}

// The photo GUI texture: a GUI texture resource around the render target
// (console vtable 0x00B22618). It counts as loaded from the start: an image
// asks for that before it takes the texture and its reference.
class PhotoGuiTexture : public ape::ApeGuiTexture {
public:
    PhotoGuiTexture(const char* name, agl::AglTexture* target) : ape::ApeGuiTexture(name, name, nullptr)
    {
        texture = target;
        m_loadState = ape::kGuiLoad_Loaded;
    }
    // The texture is already there, so there is nothing to load or
    // unload on the PC.
    uint16_t Load() override { return ape::kGuiLoad_Loaded; }
    void Unload() override {}
};


// -- radar helpers (shared with the HUD radar 0x00382308) ------------------------------
constexpr float kTwoPi = 6.28318548f;
constexpr uint32_t kFirstRadarOrder = 500;
constexpr uint32_t kRadarOrderStep = 5;
constexpr uint32_t kMarkerKind_Follow = 7;
// Goal marker flag (+0x78 bit 24): not shown on the radar. NOTE: name from use.
constexpr uint32_t kMarkerFlag_NoRadar = 0x01000000u;
// Entity class bits that keep an entity off the radar (the top 27 of the
// console's 64-bit word). NOTE: names unknown.
constexpr uint64_t kClass_NoRadar = 0xFFFFFFE000000000ull;
constexpr uint32_t kRadarBottleGroup = ape::NameHash("SSpawnerGroup_Bottle");
constexpr uint32_t kRadarHideoutExit = ape::NameHash("Spawn_Safehouse");
constexpr uint32_t kRadarHideoutColor = ape::NameHash("SafeHouse");  // NOTE: the pause menu's safehouse button hash
constexpr uint32_t kAbility_SafeRadar = 2;             // NOTE: name from use
// NOTE: console 0x01164B50/60/70 (filled at start up), taken to be the unit axes.
const ape::Vec3 kRadarAxisX = {1.0f, 0.0f, 0.0f, 0.0f};
const ape::Vec3 kRadarAxisY = {0.0f, 1.0f, 0.0f, 0.0f};
const ape::Vec3 kRadarAxisZ = {0.0f, 0.0f, 1.0f, 0.0f};

void HideRadarObject(ape::world::ApeObj* blip)
{
    if (blip)
        blip->SetVisible(false, true);
}

void SetRadarColor(ape::world::ApeObj* blip, ape::xml::Color8 color)
{
    uint8_t* out = static_cast<ape::world::ApeRenderObj*>(blip)->m_color;
    out[0] = color.r;
    out[1] = color.g;
    out[2] = color.b;
    out[3] = color.a;
}

// @func 0x00760E54 RadarDefName
// The name of an entity's definition (definition slot 4).
uint32_t RadarDefName(const entity::Entity* e)
{
    return e->def->DefSlot4();
}

// @func 0x00760EA0 SetRadarAlpha
// @func 0x00760FD8 CopyPhotoMarker
// Copies a goal marker; of flags78 only the top 11 bits (the photo options)
// follow, the rest of the destination's word is kept.
void CopyPhotoMarker(goals::GoalMarker& to, const goals::GoalMarker& from)
{
    const uint32_t keep = to.flags78 & 0x001FFFFFu;
    to = from;
    to.flags78 = (from.flags78 & 0xFFE00000u) | keep;
}

// A blip's own opacity (0..1) on it and its children.
void SetRadarAlpha(ape::world::ApeObj* blip, float alpha, bool recurse = true)
{
    blip->SetOpacity(uint8_t(int(alpha * 255.0f)), recurse);
}

// @func 0x00760F30 SetColorAlpha
// NOTE: the console clamps to [0, 255] before scaling by 255.
void SetColorAlpha(ape::xml::Color8& color, float alpha)
{
    color.a = uint8_t(int(ape::Clamp(alpha, 0.0f, 255.0f) * 255.0f));
}

// A blip's turn about the radar's axis: the angle between `forward` and
// `direction`, negative when `direction` leans along `side`.
void TurnRadarBlip(ape::Matrix34& blip, const ape::Vec3& forward, const ape::Vec3& side, const ape::Vec3& direction)
{
    const float cosine = ape::Vec3Dot(forward, direction);
    const float lean = ape::Vec3Dot(side, direction);
    float angle = ape::SafeACos(ape::Clamp(cosine, -1.0f, 1.0f));
    if (lean > 0.0f)
        angle = -angle;
    ape::Matrix34 turn;
    ape::MatrixAxisAngleTranslation(angle, turn, kRadarAxisZ, ape::Vec3{});
    ape::Matrix34PreMultiply(blip, turn);
}

} // namespace

// @func 0x00258D44 BinocucomComponent::CreateVisionDrawMaterial
// Alpha blended, culled clockwise, with four default texture layers.
agl::AglMaterial* BinocucomComponent::CreateVisionDrawMaterial()
{
    agl::AglMaterial* material = agl::AglMaterial::CreateWithClass(agl::GetShaderClass(kVisionShaderClass));
    if (!material)
        return nullptr;
    material->blendEnable = true;
    material->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
    material->blendEquation = agl::gpu::BlendEquation::Add;
    material->blendDst = agl::gpu::BlendFactor::OneMinusSrcAlpha;
    material->depthTest = true;
    material->cullFrontFace = static_cast<uint16_t>(agl::gpu::FrontFace::CW);
    agl::AglTexture* texture = agl::GetDefaultTexture(0);
    for (int i = 0; i < 4; ++i)
        material->AddTexture(texture);
    return material;
}

// @func 0x00258E38 BinocucomComponent::BinocucomComponent
BinocucomComponent::BinocucomComponent(const BinocucomComponentDesc* desc)
    : EntityComponent(desc), scanObjects(sizeof(ScanObject))
{
        for (int i = 0; i < 6; ++i)
        anims[i] = (&desc->introAnim)[i];
    flags &= 0x3Fu;

    for (int i = 0; i < 2; ++i)
        visions[i] = desc->visions[i];
    for (int i = 0; i < 4; ++i)
        visionMaterials[i] = desc->visionMaterials[i];

    // The binocucom model with its controller and materials.
    geometry = ape::world::FindGeomInstance(desc->hash14);
    staticGeometry = ape::world::FindGeomInstance(desc->dbStatic);
    if (geometry) {
        geometryAnim = new anim::AnimController(geometry);
        meterMaterial = FindMaterialInHierarchy(geometry, desc->meterMaterial);
        reticleMaterial = FindMaterialInHierarchy(geometry, desc->reticleMaterial);
        compassMaterial = FindMaterialInHierarchy(geometry, desc->compassMaterial);
        modelSlots[0].material = FindMaterialInHierarchy(geometry, desc->igcActorLMaterial);
        modelSlots[1].material = FindMaterialInHierarchy(geometry, desc->igcActorRMaterial);
    }

    // The subtitle line of the screen format in use.
    const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
    const char* subtitlePath = display.height == 720 ? "InGame.Binoccucom01Subtitle.Subtitle720"
                               : display.widescreen  ? "InGame.Binoccucom01Subtitle.Subtitle480w"
                                                     : "InGame.Binoccucom01Subtitle.Subtitle480";
    subtitle = FindGui(subtitlePath);
    subtitleText = nullptr;
    if (subtitle) {
        if (subtitle->IsVisible())
            subtitle->SetVisible(false);
        subtitle->SetVisible(false);
        ape::ApeGuiObject* text = ape::FindGuiObject("Clip.Spacing.text", subtitle);
        if (text && text->GetType() == kGuiType_SpacingText)
            subtitleText = text;
    }

    showSound = audio::CreateSoundName(desc->showSFX, 0);
    hideSound = audio::CreateSoundName(desc->hideSFX, 0);
    ambientSound = audio::CreateSoundName(desc->ambientSFX, 0);
    zoomInSound = audio::CreateSoundName(desc->zoomInSFX, 0);
    zoomOutSound = audio::CreateSoundName(desc->zoomOutSFX, 0);
    photoSound = audio::CreateSoundName(desc->photoSFX, 0);
    photo3DAnimGeo = desc->photo3DAnimGeo;
    photo3DAnim = desc->photo3DAnim;
    photoGeometry = ape::world::FindGeomInstance(photo3DAnimGeo);
    if (photoGeometry)
        photoAnim = new anim::AnimController(photoGeometry);

    // GUI elements.
    uiParentGroup = FindGui(desc->uiParentGroup);
    ngReticle = FindGui(desc->ngReticle);
    partialReticle = FindGui(desc->partialReticle);
    fullReticle = FindGui(desc->fullReticle);
    photoParentGroup = FindGui(desc->photoParentGroup);
    if (ape::ApeGuiObject* image = FindGuiOfType(desc->photoImage, kGuiType_Image)) {
        photoImage = image;
        // NOTE: the console passes one shared constant pair (0x01164AFC) as
        // both UV corners; it is assumed to be the full texture.
        static const float kUvMin[2] = {0.0f, 0.0f};
        static const float kUvMax[2] = {1.0f, 1.0f};
        static_cast<ape::ApeGuiImage*>(image)->SetTexture(nullptr, kUvMin, kUvMax);
    }
    reticleTitle = FindGuiOfType(desc->reticleTitle, kGuiType_Text);
    photoTitle = FindGuiOfType(desc->photoTitle, kGuiType_Text);
    photoDate = FindGuiOfType(desc->photoDate, kGuiType_Text);
    targetText[0] = FindGuiOfType(desc->targetList, kGuiType_Text);
    checkBox[0] = FindGui(desc->checkBox);
    checkMark[0] = FindGui(desc->checkMark);
    photo2DStartAnim = desc->photo2DStartAnim;
    photo2DEndAnim = desc->photo2DEndAnim;
    photoDisplayTime = desc->photoDisplayTime;
    helpText = FindGuiOfType(desc->helpText, kGuiType_Text);
    helpTextSecondary = FindGuiOfType(desc->helpTextSecondary, kGuiType_Text);
    bicomText = FindInHierarchy(geometry, desc->bicomText);

    inGameShowScript = desc->inGameShowScript;
    cinematicShowScript = desc->cinematicShowScript;
    tutorialShowScript = desc->tutorialShowScript;
    inGameHideScript = desc->inGameHideScript;
    cinematicHideScript = desc->cinematicHideScript;
    tutorialHideScript = desc->tutorialHideScript;
    showLCharScript = desc->showLCharScript;
    showRCharScript = desc->showRCharScript;
    showStaticScript = desc->showStaticScript;
    staticScript = desc->staticScript;
    alertScript = desc->alertScript;
    fullReticleScript = desc->fullReticleScript;
    partialReticleScript = desc->partialReticleScript;
    centeredNGReticleScript = desc->centeredNGReticleScript;

    // Projectiles: only projectile definitions are taken.
    for (int i = 0; i < 8; ++i) {
        const BinocucomProjectile& source = desc->projectiles[i];
        if (source.def == 0)
            continue;
        entity::EntityDef* def = entity::FindEntityDef(source.def);
        if (!def || (def->classBits & kProjectileDefFlag) == 0) {
            ape::TempFormat("Binocucom '%s': projectile def '%s' is not a projectile.", ape::TempHexString(desc->name),
                            ape::TempHexString(source.def));
            continue;
        }
        projectiles[i].def = def;
        projectiles[i].reloadTime = source.reloadTime;
        projectiles[i].ability = source.ability;
        projectiles[i].icon = FindInHierarchy(geometry, source.iconId);
    }

    for (agl::AglMaterial*& material : visionDrawMaterials)
        material = CreateVisionDrawMaterial();

    field_A10 = desc->value130;
    field_A14 = desc->angle134;
    field_A18 = desc->angle138;

    // Radar blips, cloned from the level's blip geometry.
    CloneBlips(playerBlips, g_uiBinocucomRadarBlipPlayer.Get(), 7, "RadarBlipPlayer_%02d");
    CloneBlips(enemyBlips, g_uiBinocucomRadarBlipEnemy.Get(), 7, "RadarBlipEnemy_%02d");
    CloneBlips(goalBlips, g_uiBinocucomRadarBlipGoal.Get(), 7, "RadarBlipGoal_%02d");
    CloneBlips(goalEdgeBlips, g_uiBinocucomRadarBlipGoalEdge.Get(), 7, "RadarBlipGoalEdge_%02d");
    if (ape::world::ApeObj* source = BlipSource(g_uiBinocucomRadarBlipHideout.Get()))
        hideoutBlip = CloneBlip(source, 7, "RadarBlipHideout");
    if (ape::world::ApeObj* source = BlipSource(g_uiBinocucomRadarBlipVision.Get()))
        followBlip = CloneBlip(source, 7, "RadarBlipFollow");
    CloneBlips(bottleBlips, g_uiBinocucomRadarBlipBottle.Get(), 5, "RadarBlipBottle_%02d");
    if (ape::world::ApeObj* source = BlipSource(g_uiBinocucomRadarBlipSafe.Get()))
        safeBlip = CloneBlip(source, 5, "RadarBlipSafe_01");
}

// @func 0x002A32AC BinocucomComponent::~BinocucomComponent
// @func 0x002A3A70 BinocucomComponent::~BinocucomComponent (deleting)
BinocucomComponent::~BinocucomComponent()
{
    DequeueWorldCallback(8, reinterpret_cast<void*>(&RenderCallback8), this, nullptr);
    DequeueWorldCallback(6, reinterpret_cast<void*>(&RenderCallback6), this, nullptr);
    DequeueWorldCallback(11, reinterpret_cast<void*>(&PhotoRenderCallback), this, nullptr);
    if (const uint32_t mode = Mode()) {
        LeaveMode(mode);
        EnterMode(0);
        flags &= ~(0xFFu << kModeShift);
    }
    delete geometryAnim;
    geometryAnim = nullptr;
    delete photoAnim;
    photoAnim = nullptr;
    for (ape::ApeAnimScriptInstance*& script : scripts)
        ReleaseScript(script);
    if (subtitleText) {
        // NOTE: the console reads the text's position and sets it again.
        const ape::Vec3 position = subtitleText->GetPosition();
        subtitleText->SetPosition(position);
    }
    // The extra target list rows are owned copies (the first row is the
    // GUI file's).
    for (int i = 1; i < 16; ++i) {
        delete targetText[i];
        targetText[i] = nullptr;
        delete checkBox[i];
        checkBox[i] = nullptr;
        delete checkMark[i];
        checkMark[i] = nullptr;
    }
    audio::SoundNameRelease(showSound);
    audio::SoundNameRelease(hideSound);
    audio::SoundNameRelease(ambientSound);
    audio::SoundNameRelease(zoomInSound);
    audio::SoundNameRelease(zoomOutSound);
    audio::SoundNameRelease(photoSound);
    for (ScanObject& scan : scanObjects)
        scan.object->Release();
    scanObjects.Clear();
    for (agl::AglMaterial*& material : visionDrawMaterials) {
        if (material) {
            material->Release();
            material = nullptr;
        }
    }
    ReleaseObjects(playerBlips);
    ReleaseObjects(enemyBlips);
    ReleaseObjects(goalBlips);
    ReleaseObjects(goalEdgeBlips);
    ReleaseObjects(bottleBlips);
    ReleaseObject(hideoutBlip);
    ReleaseObject(followBlip);
    ReleaseObject(safeBlip);
    modelSlots[1].Clear();
    modelSlots[0].Clear();
}

// @func 0x0029A40C BinocucomComponent::IsPutAway
bool BinocucomComponent::IsPutAway() const { return Mode() == 0; }

// @func 0x002A6044 BinocucomComponent::IsVisible
bool BinocucomComponent::IsVisible() const
{
    return geometry && geometry->IsVisible();
}

void BinocucomComponent::ChangeMode(uint32_t mode)
{
    if (Mode() == mode)
        return;
    LeaveMode(Mode());
    EnterMode(mode);
    flags = (flags & ~(0xFFu << kModeShift)) | (mode << kModeShift);
}

// @func 0x002A8AE0 BinocucomComponent::Open
// A locked gadget only opens. The radar marks its targets for a refresh and
// the subtitle starts empty (revealed over 0.08 s per character). Opening
// goes to mode 3, or with `smooth` to mode 1 (every HUD element disabled
// first). Closing leaves the view at once, or with `smooth` lets it finish:
// the modes 1/2 leave at the next update, mode 3 goes on to 4 (opened with a
// view type) or 5.
void BinocucomComponent::Open(bool open, uint32_t viewType, bool smooth)
{
    if (!open && IsLocked())
        return;
    if (owner) {
        if (entity::EntityComponent* radar = owner->GetComponent(entity::kComp_Targeting)) {
            if (flags & kFlag_TargetingSet) {
                radar->SetOption((flags & kFlag_TargetingWas) != 0);
                flags &= ~uint32_t(kFlag_TargetingSet);
            }
            RadarRequestRefresh(radar);
        }
    }
    if (subtitle) {
        subtitle->SetVisible(true);
        // NOTE: the console looks up the style named 0; the fallback is
        // yellow (0x01164CC4).
        ape::xml::Color8 color(0xFF, 0xFF, 0x00, 0xFF);
        if (hud::HudBinocucomCharacter* style = static_cast<hud::HudBinocucomCharacter*>(*hud::Hud().defBuffers.Find(0)))
            color = ape::xml::Color8(style->colors[2][0], style->colors[2][1], style->colors[2][2], style->colors[2][3]);
        field_190 = 1.0f;
        if (subtitleText) {
            auto* text = static_cast<ape::ApeGuiLabel*>(subtitleText);
            text->SetColor(color);
            text->SetText("", true);
            field_190 = float(text->glyphCount) * kRevealInterval + 0.01f;
            text->revealInterval = kRevealInterval;
        }
    }

    const uint32_t mode = Mode();
    if (!open) {
        if (!smooth) {
            if (mode != 0) {
                LeaveMode(mode);
                EnterMode(0);
                flags &= ~(0xFFu << kModeShift);
            }
        } else if (mode == 1 || mode == 2) {
            flags |= kFlag_Leaving;
        } else if (mode == 3) {
            ChangeMode(viewType != 0 ? 4 : 5);
        }
        flags = (viewType << kViewTypeShift) | (flags & 0x0FFFFFFFu);
        if (owner) {
            if (entity::EntityComponent* marker = owner->GetComponent(entity::kComp_1E))
                marker->SetOption(false);
        }
        HideBlips();
        return;
    }
    flags = ((viewType & 0xFu) << kViewTypeShift) | (flags & 0x0FFFFFFFu);
    if (!smooth) {
        ChangeMode(3);
    } else {
        hud::SetAllEnabled(false, false);
        ChangeMode(1);
    }
}

// @func 0x002A8F18 BinocucomComponent::RemoveScanObject
void BinocucomComponent::RemoveScanObject(ape::ApeRefCounted* object)
{
    for (uint32_t i = 0; i < scanObjects.Count(); ++i) {
        if (scanObjects[i].object == object) {
            object->Release();
            scanObjects.RemoveAtSwap(i);
            return;
        }
    }
}

// @func 0x002A9004 BinocucomComponent::PruneScanObjects
// Objects only the binocucom still references are dropped.
void BinocucomComponent::PruneScanObjects()
{
    for (uint32_t i = 0; i < scanObjects.Count(); ++i) {
        ape::ApeRefCounted* object = scanObjects[i].object;
        if (object->GetRefCount() == 1)
            RemoveScanObject(object);
    }
}

// @func 0x002ACAB8 BinocucomComponent::AddScanObject
void BinocucomComponent::AddScanObject(ape::ApeRefCounted* object, uint32_t material)
{
    for (const ScanObject& scan : scanObjects) {
        if (scan.object == object)
            return;
    }
    uint32_t index = 0;
    if (material != 0) {
        while (index < 4 && visionMaterials[index].name != material)
            ++index;
        if (index == 4)
            return;
    }
    object->AddRef();
    ScanObject scan;
    scan.object = object;
    scan.material = material;
    scan.materialIndex = index;
    scanObjects.PushBack(scan);
}

// @func 0x002AA8A0 BinocucomComponent::UpdateAll
void BinocucomComponent::UpdateAll(float dt)
{
    for (BinocucomComponent* b = g_firstBinocucom; b; b = b->next) {
        b->UpdateView(dt);
        for (hud::HudModelSlot& slot : b->modelSlots)
            entity::EntityUpdateStep(slot.entity, dt);
    }
}

// @func 0x002AA938 BinocucomComponent::PostUpdateAll
void BinocucomComponent::PostUpdateAll(float dt)
{
    for (BinocucomComponent* b = g_firstBinocucom; b; b = b->next) {
        for (hud::HudModelSlot& slot : b->modelSlots)
            entity::EntityPostUpdateStep(slot.entity, dt);
    }
}

// @func 0x002AA9C8 BinocucomComponent::SetGadgetScript
void BinocucomComponent::SetGadgetScript(uint32_t name)
{
    ReleaseScript(g_gadgetScript);
    if (ape::ApeAnimScript* script = FindGadgetScript(name)) {
        g_gadgetScript = StartObjectScript(script, nullptr, 0, true);
        if (g_gadgetScript)
            g_gadgetScript->SetRemoveWhenFinished(false);
    }
}

// @func 0x002AAC48 BinocucomComponent::LevelInit
void BinocucomComponent::LevelInit()
{
    g_pauseCount = 0;
    g_powerMax = 0.0f;
    g_power = 0.0f;
    g_powerRate = 0.0f;
    SetGadgetScript(0);
    if (!g_photoTarget) {
        // Half the back buffer, at least 720x480.
        const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
        const uint32_t width = std::max<uint32_t>(display.width >> 1, kMinPhotoWidth);
        const uint32_t height = std::max<uint32_t>(display.height >> 1, kMinPhotoHeight);
        g_photoTarget = agl::TextureCreateColorTarget(uint16_t(width), uint16_t(height), 1, nullptr);
        if (g_photoTarget) {
            const float targetHeight = float(g_photoTarget->height);
            g_photoHeightScale = 1.0f - (targetHeight - float(height)) / targetHeight;
        }
    }
    if (g_photoResource)
        g_photoResource->Release();
    g_photoResource = nullptr;
    if (g_photoTarget) {
        auto* resource = new PhotoGuiTexture(g_photoTarget->GetName(), g_photoTarget);
        g_photoTarget->AddRef();
        g_photoResource = resource;
    }
}

// @func 0x002AAEA8 BinocucomComponent::ForgetPowerMeter
void BinocucomComponent::ForgetPowerMeter()
{
    g_powerMeter = nullptr;
}

void BinocucomComponent::SetPowerMeter(hud::HudMeter* meter)
{
    g_powerMeter = meter;
}

void BinocucomComponent::SetPowerRate(float rate)
{
    g_powerRate = rate;
}

// @func 0x002A3AD0 BinocucomComponent::UpdatePower
// Outside the camera modes (6..9) the power drains or charges; the power
// meter shows it (the second bar) and pulses while empty.
void BinocucomComponent::UpdatePower(float dt)
{
    bool meterShown = false;
    if (g_powerMeter)
        g_powerMeter->SetActive(false);
    if (std::fabs(g_powerMax) >= kPowerEpsilon && AllowPause()) {
        bool changed = false;
        const float oldPower = g_power;
        if (g_powerRate > 0.0f) {
            if (g_power > 0.0f) {
                g_power -= g_powerRate * dt;
                if (g_power <= 0.0f) {
                    changed = true;
                    g_power = 0.0f;
                    NotifyPowerChange(oldPower);
                }
            }
        } else if (g_power < g_powerMax) {
            g_power -= g_powerRate * dt;
            if (std::fabs(oldPower) < kPowerEpsilon && std::fabs(g_power) >= kPowerEpsilon) {
                if (g_gadgetScript)
                    g_gadgetScript->SetStateAndUpdate(kScriptState_PowerCharging);
                changed = true;
            }
            if (g_power >= g_powerMax) {
                if (g_gadgetScript)
                    g_gadgetScript->SetStateAndUpdate(kScriptState_PowerFull);
                g_power = g_powerMax;
            }
        }
        if (g_powerMeter && (hud::Hud().allEnabled || g_firstBinocucom)) {
            anim::AnimController* controller = g_powerMeter->animController;
            g_powerMeter->SetEnabled(true, false);
            g_powerMeter->SetSecondBarVisible(true);
            g_powerMeter->SetActive(true);
            g_powerMeter->SetSecondFill(g_power / g_powerMax);
            if ((g_powerMeter->animState >> 1) == 2) {
                if (changed || !g_powerMeterShown) {
                    const uint32_t clip = std::fabs(g_power) < kPowerEpsilon ? g_binocucomPowerMeterPulseAnimHash.Get()
                                                                              : g_binocucomPowerMeterIdleAnimHash.Get();
                    hud::PlayHudClip(controller, clip, 1.0f, true);
                }
                meterShown = true;
            }
        }
    }
    g_powerMeterShown = meterShown;
}

// @func 0x002A3EBC BinocucomComponent::UpdatePowerUnlessPaused
void BinocucomComponent::UpdatePowerUnlessPaused(float dt)
{
    if (g_pauseCount == 0)
        UpdatePower(dt);
}

// @func 0x002A3EF8 BinocucomComponent::UpdateInput
void BinocucomComponent::UpdateInput()
{
    if (!owner || int8_t(owner->flags >> 24) == -1 || !g_game)
        return;
    GamePlayer& player = g_game->Player(int8_t(owner->flags >> 24));
    const AppPlayer& pad = player.Pad();

    if (cameraMode) {
        // Zoom sounds run while the view zooms in or out.
        const bool zoomingIn = (cameraMode->zoomFlags & camera::BinocucomCameraMode::kZoom_In) != 0;
        const bool zoomingOut = (cameraMode->zoomFlags & camera::BinocucomCameraMode::kZoom_Out) != 0;
        if (zoomingIn && !(flags & kFlag_ZoomInSound))
            voice8FC = audio::PlaySound(zoomInSound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
        else if (!zoomingIn && (flags & kFlag_ZoomInSound))
            audio::StopVoice(voice8FC, true);
        if (zoomingOut && !(flags & kFlag_16))
            voice900 = audio::PlaySound(zoomOutSound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
        else if (!zoomingOut && (flags & kFlag_16))
            audio::StopVoice(voice900, true);
        flags = (flags & ~uint32_t(kFlag_ZoomInSound | kFlag_16)) | (zoomingIn ? kFlag_ZoomInSound : 0u) |
                (zoomingOut ? kFlag_16 : 0u);
    }

    if (!cameraMode || Mode() != 3 || ViewType() != 0)
        return;
    constexpr uint32_t kButton_Photo = 0x200;
    if (!(pad.inputFlags & pad.inputMask & kButton_Photo))
        return;

    if (!(flags & kFlag_PhotoReady)) {
        if (g_uiBinocucomUsePhotoError)
            ChangeMode(10);
        return;
    }

    // Take the photo.
    photoTimer = photoTime;
    photoTargetName = photoTarget ? photoTarget->nameHash : 0;
    if (photoTitle)
        photoTitle->SetText(photoMarker.texts[2], false);
    if (photoDate)
        photoDate->SetText("", false);
    if (entity::Entity* character = player.character) {
        // The radar ends its sweep and its paths stay hidden during the photo.
        if (auto* radar = static_cast<RadarComponent*>(entity::EntityTargeting(character))) {
            radar->ClearTargets();
            radar->SetPathsVisible(false);
        }
        constexpr uint32_t kTypeBit_Character = 3;
        if (character->HasTypeBit(kTypeBit_Character))
            static_cast<entity::Character*>(character)->StopScriptedAnimation();
    }
    g_game->PauseReturnTreasure(true);
    ReplaceObjectScript(scripts[2], "", "", WorldObjectScriptRef(geometry), 0, true);
    ReplaceObjectScript(scripts[3], "", "", WorldObjectScriptRef(geometry), 0, true);
    ReplaceObjectScript(scripts[4], "", "", WorldObjectScriptRef(geometry), 0, true);
    constexpr uint32_t kScriptState_Photo = ape::NameHash("onPhoto");
    if (g_gadgetScript)
        g_gadgetScript->SetStateAndUpdate(kScriptState_Photo);
    ChangeMode(6);
}

// @func 0x002A11D8 BinocucomComponent::AvailableProjectile
// The last projectile slot the owner may fire (its ability usable).
BinocucomComponent::Projectile* BinocucomComponent::AvailableProjectile()
{
    const entity::Character* character = nullptr;
    if (owner && (owner->typeBits[0] & kTypeBit3) != 0)
        character = static_cast<const entity::Character*>(owner);
    Projectile* found = nullptr;
    for (Projectile& projectile : projectiles) {
        if (!projectile.def)
            continue;
        if (projectile.ability >= 0 && (!character || !character->abilities.IsUsable(projectile.ability)))
            continue;
        found = &projectile;
    }
    return found;
}

// The help text shows `text` and fades in again (its alpha restarts at 0).
void BinocucomComponent::ShowHelpText(const char* text)
{
    helpTextFade = 0.0f;
    if (!helpText)
        return;
    if (text)
        helpText->SetText(text, false);
    const ape::xml::Color8 color = helpText->GetColor();
    helpText->SetColor(ape::xml::Color8(color.r, color.g, color.b, 0));
}

// @func 0x002A4D08 BinocucomComponent::SetReticleNone
void BinocucomComponent::SetReticleNone()
{
    reticle = kReticle_None;
    if (usage == 0)
        ShowHelpText(g_uiBinocucomCtrlHintZoomInStr.Get());
    ReplaceObjectScript(scripts[2], "", "", WorldObjectScriptRef(geometry), 0, true);
    ReplaceObjectScript(scripts[3], "", "", WorldObjectScriptRef(geometry), 0, true);
    ReplaceObjectScript(scripts[4], "", "", WorldObjectScriptRef(geometry), 0, true);
}

// @func 0x002A4E7C BinocucomComponent::SetReticleFull
void BinocucomComponent::SetReticleFull()
{
    reticle = kReticle_Full;
    if (usage == 0)
        ShowHelpText(g_uiBinocucomCtrlHintTakePhotoStr.Get());
    ReplaceObjectScript(scripts[2], fullReticleScript, 0, WorldObjectScriptRef(geometry), 0, true);
    ReplaceObjectScript(scripts[3], "", "", WorldObjectScriptRef(geometry), 0, true);
    ReplaceObjectScript(scripts[4], "", "", WorldObjectScriptRef(geometry), 0, true);
}

// @func 0x002A4FF0 BinocucomComponent::SetReticlePartial
// The help text asks to zoom in (flag bit 8) or out (bit 7).
void BinocucomComponent::SetReticlePartial()
{
    reticle = kReticle_Partial;
    if (usage == 0) {
        const char* text = nullptr;
        if (flags & kFlag_ZoomIn)
            text = g_uiBinocucomCtrlHintZoomInStr.Get();
        else if (flags & kFlag_ZoomOut)
            text = g_uiBinocucomCtrlHintZoomOutStr.Get();
        ShowHelpText(text);
    }
    ReplaceObjectScript(scripts[2], "", "", WorldObjectScriptRef(geometry), 0, true);
    ReplaceObjectScript(scripts[3], partialReticleScript, 0, WorldObjectScriptRef(geometry), 0, true);
    ReplaceObjectScript(scripts[4], "", "", WorldObjectScriptRef(geometry), 0, true);
}

// @func 0x002D6800 BinocucomComponent::VisitVisibility
bool BinocucomComponent::VisitVisibility(ape::world::ApeObj* object, void* arg)
{
    auto* walk = static_cast<VisibilityWalk*>(arg);
    if (!walk->owner)
        return true;
    ape::ApeTSortedMap<bool>& saved = walk->owner->savedVisibility;
    if (walk->record)
        saved.Add(object->GetNameHash(), object->IsVisible());
    else
        object->SetVisible(*saved.Find(object->GetNameHash()), false);
    return true;
}

// @func 0x002AAEBC BinocucomComponent::SetPaused
// The first pause hides the subtitle, the geometry (remembering what was
// shown) and every blip and stops the show script; the last resume puts the
// geometry and subtitle back.
void BinocucomComponent::SetPaused(bool paused)
{
    if (!paused) {
        if (pauseCount <= 0 || --pauseCount != 0)
            return;
        const bool wasVisible = (flags & kFlag_WasVisible) != 0;
        if (subtitleText) {
            SubtitleTextHold(subtitleText, false);
            subtitleText->SetVisible(wasVisible);
        }
        if (geometry && wasVisible) {
            VisibilityWalk walk{false, this};
            geometry->ForEachInHierarchy(&VisitVisibility, &walk, false);
            savedVisibility.Clear();
            geometry->SetVisible(wasVisible, false);
        }
        return;
    }
    if (pauseCount == 0) {
        if (subtitleText) {
            SubtitleTextHold(subtitleText, true);
            subtitleText->SetVisible(false);
        }
        if (geometry) {
            const bool visible = geometry->IsVisible();
            flags = visible ? (flags | kFlag_WasVisible) : (flags & ~uint32_t(kFlag_WasVisible));
            if (visible) {
                VisibilityWalk walk{true, this};
                geometry->ForEachInHierarchy(&VisitVisibility, &walk, false);
                geometry->SetVisible(false, true);
            }
        }
        ReplaceObjectScript(scripts[1], "", "", WorldObjectScriptRef(geometry), 0, true);
        HideObjects(playerBlips);
        HideObjects(enemyBlips);
        HideObjects(goalBlips);
        HideObjects(goalEdgeBlips);
        HideObjects(bottleBlips);
        if (hideoutBlip)
            hideoutBlip->SetVisible(false, true);
        if (followBlip)
            followBlip->SetVisible(false, true);
        if (safeBlip)
            safeBlip->SetVisible(false, true);
    }
    ++pauseCount;
}

// @func 0x002AB340 BinocucomComponent::SetAllPaused
void BinocucomComponent::SetAllPaused(bool paused)
{
    for (BinocucomComponent* b = g_firstBinocucom; b; b = b->next)
        b->SetPaused(paused);
    if (paused)
        ++g_pauseCount;
    else if (g_pauseCount != 0)
        --g_pauseCount;
}

// @func 0x002AB3E0 BinocucomComponent::AllowPause
bool BinocucomComponent::AllowPause()
{
    if (!g_firstBinocucom)
        return true;
    const uint32_t mode = g_firstBinocucom->Mode();
    return mode < kModeAllowPauseFirst || mode > kModeAllowPauseLast;
}

// @func 0x002AB428 BinocucomComponent::SetPower
void BinocucomComponent::SetPower(float power)
{
    const float oldPower = g_power;
    g_power = std::max(std::min(power, g_powerMax), 0.0f);
    NotifyPowerChange(oldPower);
}

// @func 0x002AB5F8 BinocucomComponent::SetPowerMax
float BinocucomComponent::Power() { return g_power; }

// @func 0x0074E780 BinocucomComponent::HasPower
bool BinocucomComponent::HasPower()
{
    return std::fabs(g_powerMax) < kPowerEpsilon || g_power > 0.0f;
}

void BinocucomComponent::SetPowerMax(float power)
{
    g_powerMax = std::max(power, 0.0f);
    if (g_power > g_powerMax)
        g_power = g_powerMax;
    if (g_powerMax <= 0.0f)
        return;
    // NOTE: unlike SetPower, the "drained" step does not fire here.
    if (std::fabs(g_power) < kPowerEpsilon) {
        if (ape::ApeAnimScriptInstance* script =
                StartObjectScript(g_binocucomPhotoPowerDrainedScript.Get(), nullptr, 0, true))
            script->Update(0.0167f);
        if (g_firstBinocucom && g_firstBinocucom->Mode() != 0)
            g_firstBinocucom->flags |= kFlag_Leaving;
        if (g_gadgetScript)
            g_gadgetScript->SetStateAndUpdate(kScriptState_PowerEmpty);
    }
    if (std::fabs(g_power - g_powerMax) < kPowerEpsilon && g_gadgetScript)
        g_gadgetScript->SetStateAndUpdate(kScriptState_PowerFull);
}

// @func 0x002AB76C BinocucomComponent::PhotoRenderCallback
void BinocucomComponent::PhotoRenderCallback(void* unused, BinocucomComponent* component)
{
    (void)unused;
    if (component && component->IsVisible() && component->staticGeometry)
        QueueObjectDraw(component->staticGeometry);
}

// @func 0x002AB7EC BinocucomComponent::Update
void BinocucomComponent::Update(float dt)
{
    UpdateView(dt);
}

// @func 0x002AB80C BinocucomComponent::ResetState
void BinocucomComponent::ResetState()
{
    Open(false, 0, false);
    visionIndex = 0;
    for (ScanObject& scan : scanObjects)
        scan.object->Release();
    scanObjects.Clear();
}

// @func 0x002AB8C4 BinocucomComponent::OpenView
void BinocucomComponent::OpenView(uint32_t viewType)
{
    Open(true, viewType, true);
}

// @func 0x002AB8F0 BinocucomComponent::Close
void BinocucomComponent::Close()
{
    Open(false, ViewType(), true);
}

// @func 0x002AB920 BinocucomComponent::SetModelStyle
void BinocucomComponent::SetModelStyle(uint32_t slot, uint32_t style)
{
    if (slot >= 2)
        return;
    modelSlots[slot].Set(static_cast<const hud::HudBinocucomCharacter*>(*hud::Hud().defBuffers.Find(style)), 0);
}

// @func 0x002AB9B0 BinocucomComponent::ModelEntity
entity::Entity* BinocucomComponent::ModelEntity(uint32_t slot) const
{
    return modelSlots[slot].entity;
}

// @func 0x002AB9D0 BinocucomComponent::ModelMaterial
agl::AglMaterial* BinocucomComponent::ModelMaterial(uint32_t slot) const
{
    return modelSlots[slot].material;
}

// @func 0x002AB9F0 BinocucomComponent::ModelCamera
ape::world::ApeDef* BinocucomComponent::ModelCamera(uint32_t slot) const
{
    return modelSlots[slot].camera;
}

// @func 0x002ABA10 BinocucomComponent::ModelColorA
ape::xml::Color8 BinocucomComponent::ModelColorA(uint32_t slot) const
{
    if (slot >= 2)
        return kNoColor;
    auto* style = const_cast<hud::HudBinocucomCharacter*>(modelSlots[slot].style);
    return hud::ColorStyleColorA(&style);
}

// @func 0x002ABAB8 BinocucomComponent::ModelColorB
ape::xml::Color8 BinocucomComponent::ModelColorB(uint32_t slot) const
{
    if (slot >= 2)
        return kNoColor;
    auto* style = const_cast<hud::HudBinocucomCharacter*>(modelSlots[slot].style);
    return hud::ColorStyleColorB(&style);
}

// @func 0x002ABB60 BinocucomComponent::SetMeterVariant
void BinocucomComponent::SetMeterVariant(bool on)
{
    if (!geometry || !geometry->IsVisible())
        return;
    if (owner) {
        // A target of the player's team that an awake enemy is after.
        auto* targeting = static_cast<TargetingComponent*>(owner->GetComponent(entity::kComp_01));
        if (targeting && targeting->lists[0]) {
            const TargetList& list = *targeting->lists[0];
            for (uint32_t i = 0; i < list.count; ++i) {
                entity::Entity* target = list.entries[i].entity;
                if (!target)
                    continue;
                if ((target->typeBits[0] & kTypeBit3) != 0 && ((target->flags >> 22) & 3u) == kTeamPlayer &&
                    target->listener != nullptr)
                    on = true;
                break;
            }
        }
    }
    if (on && scripts[0] == nullptr && ViewType() == 0)
        ReplaceObjectScript(scripts[0], alertScript, 0, WorldObjectScriptRef(geometry), 0, true);
    if (!on && scripts[0] != nullptr)
        ReplaceObjectScript(scripts[0], "", "", WorldObjectScriptRef(geometry), 0, true);
}

// @func 0x002ABD08 BinocucomComponent::SetUsage
void BinocucomComponent::SetUsage(uint32_t usageName)
{
    if (usageName == 0)
        return;
    for (uint32_t i = 0; i < 2; ++i) {
        if (kUsageNames[i] == usageName)
            usage = i;
    }
}

// @func 0x002ABD48 BinocucomComponent::SetSubtitle
void BinocucomComponent::SetSubtitle(float time, const char* text, uint32_t textHash, uint32_t field19C,
                                     uint32_t field1A0, audio::SoundRequest* request)
{
    if (subtitleSound)
        audio::Requests().Release(subtitleSound);
    subtitleTime = time;
    subtitleHash = textHash;
    subtitleSound = request;
    subtitleShown = false;
    subtitlePending = true;
    if (request)
        ++request->refCount;
    subtitleBuffer[0] = '\0';
    if (text && text[0] != '\0')
        ape::StrNCopy(subtitleBuffer, text, sizeof(subtitleBuffer) - 1);
    subtitle19C = field19C;
    subtitle1A0 = field1A0;
}

// @func 0x002ABE5C BinocucomComponent::QueuePhotoRender
void BinocucomComponent::QueuePhotoRender()
{
    if (Mode() == kMode_Photo)
        QueueWorldCallback(11, reinterpret_cast<void*>(&PhotoRenderCallback), this, nullptr);
}

// @func 0x002ABEB8 BinocucomComponent::PlayNoPowerScript
void BinocucomComponent::PlayNoPowerScript()
{
    if (ape::ApeAnimScriptInstance* script =
            StartObjectScript(g_binocucomActivationNoPowerScript.Get(), nullptr, 0, true))
        script->Update(0.0167f);
}

// @func 0x002AC1B8 BinocucomComponent::RenderCallback8
void BinocucomComponent::RenderCallback8(void* unused, BinocucomComponent* component)
{
    (void)unused;
    component->Render8();
}

// @func 0x002AC7CC BinocucomComponent::RenderCallback6
void BinocucomComponent::RenderCallback6(void* unused, BinocucomComponent* component)
{
    (void)unused;
    component->Render6();
}

BinocucomComponent* BinocucomComponent::First()
{
    return g_firstBinocucom;
}

// @func 0x002A60A0 BinocucomComponent::PlaceRadarBlip
void BinocucomComponent::PlaceRadarBlip(ape::Matrix34& blip, float* alpha, const ape::Matrix34& camera,
                                        const ape::Matrix34& toPanel, bool project) const
{
    // NOTE: the turn axis is the console global 0x01164B70 (filled at start
    // up), taken to be +Z like elsewhere; the panel's normal is about +Z too.
    static const ape::Vec3 kTurnAxis = {0.0f, 0.0f, 1.0f, 0.0f};

    // Heading of the entity relative to the camera, signed by the side the
    // entity's forward points to.
    float cosine = ape::Vec3Dot(camera.zAxis, blip.zAxis);
    cosine = cosine > 1.0f ? 1.0f : (cosine < -1.0f ? -1.0f : cosine);
    const float side = -ape::Vec3Dot(camera.xAxis, blip.zAxis);
    float angle = ape::SafeACos(cosine);
    if (side > 0.0f)
        angle = -angle;
    ape::Matrix34 turn;
    ape::MatrixAxisAngle(angle, turn, kTurnAxis);

    const float* origin = g_uiBinocucomRadarOrigin.Get();
    ape::Vec3 position = {origin[0], origin[1], origin[2], 0.0f};
    // NOTE: the player is the first of the game's character slots (+0x1280F0).
    const entity::Entity* player = g_game ? g_game->pausedEntities[0] : nullptr;
    if (project && player) {
        const ape::Vec3& from = player->transform.translation;
        const float dx = blip.translation.x - from.x;
        const float dz = blip.translation.z - from.z;
        // The ground offset in panel space (a row vector through the matrix).
        float px = toPanel.xAxis.x * dx + toPanel.zAxis.x * dz;
        float py = toPanel.xAxis.y * dx + toPanel.zAxis.y * dz;
        float pz = toPanel.xAxis.z * dx + toPanel.zAxis.z * dz;
        // Inside the radius the blip scales with distance; beyond it the
        // offset is normalised so the blip rides the panel's rim.
        float scale = g_uiBinocucomRadarWorldRadius;
        if (std::sqrt(dx * dx + dz * dz) > scale)
            scale = std::sqrt(px * px + py * py + pz * pz);
        px /= scale;
        pz /= scale;
        const float* basisX = g_uiBinocucomRadarBasisX.Get();
        const float* basisY = g_uiBinocucomRadarBasisY.Get();
        position.x = origin[0] - basisX[0] * px + basisY[0] * pz;
        position.y = origin[1] - basisX[1] * px + basisY[1] * pz;
        position.z = origin[2] - basisX[2] * px + basisY[2] * pz;

        // Entities far above or below the player fade out.
        const float yMin = g_uiBinocucomRadarAlphaWorldYMin, yMax = g_uiBinocucomRadarAlphaWorldYMax;
        float height = std::fabs(blip.translation.y - from.y);
        height = height > yMax ? yMax : (height < yMin ? yMin : height);
        const float aMin = g_uiBinocucomRadarAlphaMin, aMax = g_uiBinocucomRadarAlphaMax;
        if (alpha)
            *alpha = (yMax - height) / (yMax - yMin) * (aMax - aMin) + aMin;
    }

    blip.xAxis = turn.xAxis;
    blip.yAxis = turn.yAxis;
    blip.zAxis = turn.zAxis;
    blip.translation.x = position.x;
    blip.translation.y = position.y;
    blip.translation.z = position.z;
}
// @func 0x002A1290 BinocucomComponent::ApplyVision
void BinocucomComponent::ApplyVision(agl::AglRenderTarget* view, const BinocucomVision& vision)
{
    constexpr uint32_t kTextureA = ape::NameHash("BinocucomNoise_C.tga");
    constexpr uint32_t kTextureB = ape::NameHash("BinocucomVignet_C.tga");
    constexpr uint32_t kDefaultReplacement = ape::NameHash("BinocucomHeat_C.tga");
    agl::AglTexture* textureA = agl::FindTexture(kTextureA);
    agl::AglTexture* textureB = agl::FindTexture(kTextureB);
    if (!view || !view->postProc)
        return;
    auto* thermal = static_cast<agl::AglThermalVisionBase*>(view->postProc->effects[agl::AglPostProcChain::kThermalVision]);
    auto* bloom = static_cast<agl::AglBloomBase*>(view->postProc->effects[agl::AglPostProcChain::kBloom]);
    if (thermal) {
        thermal->field_18 = textureB;
        thermal->field_1C = textureA;
        thermal->field_20 = vision.mono ? 1 : 0;
        thermal->field_30 = vision.visionOffset;
        thermal->field_68 = vision.scanLineFreq;
        thermal->color[0] = vision.colorTint.r;
        thermal->color[1] = vision.colorTint.g;
        thermal->color[2] = vision.colorTint.b;
        thermal->color[3] = vision.colorTint.a;
        thermal->gridSize[0] = thermal->gridSize[1] = 8.0f;
        thermal->field_50[0] = 0.75f;
        thermal->field_50[1] = 1.0f;
        thermal->field_60[0] = 0.75f;
        thermal->field_60[1] = 1.0f;
    }
    if (bloom) {
        if (vision.bloom) {
            bloom->intensity = 8.53f;
            bloom->threshold[0] = 35.0f;
            bloom->threshold[1] = 120.0f;
            bloom->threshold[2] = 77.0f;
            bloom->SetEnabled(true);
        } else {
            bloom->SetEnabled(false);
        }
    }

    // The vision draw materials: the two textures, the material's
    // replacement texture and the effect's constants.
    static const float kConstants[] = {8.0f, 8.0f, 0.75f, 1.0f, 0.75f, 1.0f};
    for (int i = 0; i < 4; ++i) {
        agl::AglMaterial* material = visionDrawMaterials[i];
        if (!material)
            continue;
        const uint32_t replacement = visionMaterials[i].replacement ? visionMaterials[i].replacement : kDefaultReplacement;
        material->SetTexture(textureA, 1);
        material->SetTexture(textureB, 2);
        material->SetTexture(agl::FindTexture(replacement), 3);
        for (int c = 0; c < 6; ++c)
            *material->GetConstant(2 + c) = kConstants[c];
        *material->GetConstant(8) = vision.scanLineFreq;
        *material->GetConstant(9) = 1.0f;
        *material->GetConstant(10) = 1.5f;
        *material->GetConstant(11) = 0.35f;
        *material->GetConstant(12) = 1.0f;
    }
    if (thermal)
        thermal->SetEnabled(true);
}

// @func 0x002ABF18 BinocucomComponent::Render8
// The help text lines are drawn in the world, on the "bicom text" object of
// the geometry (turned to face the camera: its x and y axes flipped); the
// second line takes the first one's colour and sits a little lower.
void BinocucomComponent::Render8()
{
    if (!bicomText)
        return;
    ape::Matrix34 frame = bicomText->GetWorld();
    frame.xAxis = {-frame.xAxis.x, -frame.xAxis.y, -frame.xAxis.z, frame.xAxis.pad};
    frame.yAxis = {-frame.yAxis.x, -frame.yAxis.y, -frame.yAxis.z, frame.yAxis.pad};
    const float dt = g_game ? g_game->FrameTime() : 0.0f;
    auto draw = [&](ape::ApeGuiObject* text) {
        text->SetTransform(frame);
        text->Tick(dt);
        text->Draw();
    };
    if (helpText)
        draw(helpText);
    if (helpTextSecondary) {
        if (helpText)
            helpTextSecondary->SetColor(helpText->GetColor());
        frame.translation.y += g_binocucomDefaultHelpTextSecondaryYOffset;
        draw(helpTextSecondary);
    }
}
// @func 0x002AC1E8 BinocucomComponent::Render6
// Debug lines of the radar panel in radar mode (3): the outline of the
// panel (an ellipse spanned by the two basis vectors around the origin),
// its axes and the current sweep line, each when its debug switch is on.
void BinocucomComponent::Render6()
{
    constexpr uint32_t kRadarMode = 3;
    constexpr int kOutlineSegments = 16;
    constexpr uint8_t kLinePrimitive = 2;   // NOTE: primitive type 2 read as a line list
    if (Mode() != kRadarMode || !g_game || !g_game->frameRing || !g_game->frameRing->current)
        return;
    agl::AglDrawList* list = g_game->frameRing->current;
    static const ape::Matrix34 kIdentity{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                                         {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    list->SetMaterial(agl::GetDebugMaterial(0), 0);
    list->SetWorldMatrix(kIdentity, 0);

    const bool outline = g_uiBinocucomRadarDebugOutlineRegion;
    const bool axes = g_uiBinocucomRadarDebugDrawAxes;
    const bool sweep = g_uiBinocucomRadarDebugDrawSweep;
    if (!outline && !axes && !sweep)
        return;
    const uint32_t count = (outline ? 2 * kOutlineSegments : 0) + (axes ? 4 : 0) + (sweep ? 2 : 0);
    agl::AglDrawPrimitive prim;
    list->AllocPrimitive(&prim, kLinePrimitive, count, 0);
    agl::AglDrawVertex* vertex = prim.vertices;

    const float* origin = g_uiBinocucomRadarOrigin.Get();
    const float* basisX = g_uiBinocucomRadarBasisX.Get();
    const float* basisY = g_uiBinocucomRadarBasisY.Get();
    // NOTE: the console colours the lines with a constant colour global
    // (0x01164CAC) taken to be opaque white.
    auto emit = [&vertex](float x, float y, float z) {
        vertex->position[0] = x;
        vertex->position[1] = y;
        vertex->position[2] = z;
        vertex->color[0] = vertex->color[1] = vertex->color[2] = vertex->color[3] = 0xFF;
        ++vertex;
    };
    // The point at `angle` on the panel's ellipse.
    auto emitOnPanel = [&](float angle) {
        const float c = ape::FastCos(angle), s = ape::FastSin(angle);
        emit(origin[0] + c * basisX[0] + s * basisY[0], origin[1] + c * basisX[1] + s * basisY[1],
             origin[2] + c * basisX[2] + s * basisY[2]);
    };

    if (outline) {
        const float step = 0.39269909f;   // pi / 8
        for (int i = 0; i < kOutlineSegments; ++i) {
            emitOnPanel(float(i) * step);
            emitOnPanel(float(i + 1) * step);
        }
    }
    if (axes) {
        emit(origin[0] + basisX[0], origin[1] + basisX[1], origin[2] + basisX[2]);
        emit(origin[0] - basisX[0], origin[1] - basisX[1], origin[2] - basisX[2]);
        emit(origin[0] + basisY[0], origin[1] + basisY[1], origin[2] + basisY[2]);
        emit(origin[0] - basisY[0], origin[1] - basisY[1], origin[2] - basisY[2]);
    }
    if (sweep) {
        emit(origin[0], origin[1], origin[2]);
        emitOnPanel(radarSweepAngle);
    }
    list->EndPrimitive();
}
// @func 0x002AC808 BinocucomComponent::DrawScanObjects
void BinocucomComponent::DrawScanObjects()
{
    constexpr uint32_t kThermalVision = 1;
    constexpr int32_t kScanBucket = 16;
    if (visionIndex != kThermalVision || Mode() == 0 || scanObjects.Count() == 0)
        return;
    for (agl::AglMaterial* material : visionDrawMaterials) {
        material->SetTexture(agl::CreateDisplayTexture(), 0);
        // Two samples of the game generator: the stored value and the
        // intermediate value of a double step (as RandomDirection2D takes them).
        ape::RandomState& rng = ape::g_gameRandom;
        auto rotl = [](uint32_t x, int n) { return (x << n) | (x >> (32 - n)); };
        const uint32_t step1 = (rotl(rng.seed, 4) + rotl(rng.seed, 16)) ^ 0x87654321u;
        const uint32_t step2 = (rotl(step1, 20) + step1) ^ 0x87654321u;
        const float u = float(rng.value) / 65536.0f;
        const float v = float(step1 & 0xFFFF) / 65536.0f;
        rng.value = step2 & 0xFFFF;
        rng.seed = rotl(step2, 16);
        *material->GetConstant(0) = u;
        *material->GetConstant(1) = v;
    }
    ape::ApeCallBuffer* calls = (g_game && g_game->openPassBuffers) ? g_game->openPassBuffers->current : nullptr;
    if (!calls)
        return;
    for (const ScanObject& scan : scanObjects) {
        // NOTE: the scanned objects are geometry instances; the list keeps
        // them under the reference-counted base type.
        auto* object = reinterpret_cast<ape::world::ApeRenderObj*>(scan.object);
        if (!object->IsVisible() || !object->IsDrawnThisFrame())
            continue;
        ape::world::ApeDrawRequest request;
        request.obj = object;
        request.bucket = kScanBucket;
        auto** materials = static_cast<agl::AglMaterial**>(calls->AllocData(sizeof(agl::AglMaterial*)));
        materials[0] = visionDrawMaterials[scan.materialIndex];
        request.materials = materials;
        request.flags = 0;
        request.lod = 0;
        request.alpha = 0xFF;
        request.materialMode = ape::world::kDrawMaterials_Single;
        request.extraSize = 0;
        calls->PushWithData(&ape::world::DrawRequestCallback, &request, sizeof(request));
    }
}

// @func 0x002A2998 BinocucomComponent::LeaveMode
// Leaving mode 0 opens the gadget: it joins the list of open binocucoms,
// the owner (a character) hides unless viewing in view type 2, the radar is
// hidden (in game) or switched off, an in-game view pushes the binocucom
// camera, the scripts restart, the ambient sound plays and the target list's
// rest heights are taken. Leaving the other modes hides what they showed;
// leaving any mode but 0, 6 and 10 plays the hide script of the view type,
// and leaving the photo and zoom modes (6-10) lets the camera's zoom go.
void BinocucomComponent::LeaveMode(uint32_t mode)
{
    constexpr uint32_t kViewTypeTutorial = 2;
    constexpr uint64_t kClass_UsingBinocucom = 0x100;
    constexpr uint32_t kTypeBit_Character = 3;
    constexpr uint32_t kWorldFlags_Photo = 0x2u | 0x4u;   // NOTE: game world flags the photo view sets
    constexpr float kScriptStep = 1.0f / 60.0f;

    bool releaseZoom = false;
    switch (mode) {
    case 10:
        if (g_game)
            g_game->SetWorldFlags(kWorldFlags_Photo, false);
        if (photoGeometry)
            photoGeometry->SetVisible(false, true);
        audio::StopVoice(photoVoice, true);
        photoVoice &= 0xFFFF0000u;   // serial 0: no voice
        // NOTE: the console then asks whether a null sound exists (never).
        if (cameraMode)
            cameraMode->HoldZoom(false);
        return;
    case 6:
        if (photoGeometry)
            photoGeometry->SetVisible(false, true);
        if (cameraMode)
            cameraMode->HoldZoom(false);
        return;
    case 7:
    case 9:
        delete photoJob;
        photoJob = nullptr;
        [[fallthrough]];
    case 8:
        releaseZoom = true;
        if (photoParentGroup)
            photoParentGroup->SetVisible(false);
        break;
    case 3:
        if (uiParentGroup)
            uiParentGroup->SetVisible(false);
        // The subtitle and the group it sits in.
        if (subtitle && subtitle->parent) {
            subtitle->SetVisible(false);
            subtitle->parent->SetVisible(false);
        }
        if (helpText)
            helpText->SetVisible(false);
        if (helpTextSecondary)
            helpTextSecondary->SetVisible(false);
        break;
    case 0: {
        // Opening: join the open binocucoms.
        next = g_firstBinocucom;
        g_firstBinocucom = this;
        entity::Entity* user = owner;
        if (user && user->HasTypeBit(kTypeBit_Character)) {
            user->classBits |= kClass_UsingBinocucom;
            if (ViewType() != kViewTypeTutorial)
                user->SetVisible(false, true, true, true);
            if (auto* radar = static_cast<RadarComponent*>(user->GetComponent(entity::kComp_Targeting))) {
                if (ViewType() == 0) {
                    radar->SetVisible(true, true);
                    radar->running = false;
                    if (radar->enabled) {
                        radar->stopping = false;
                        radar->refreshPending = true;
                    }
                    radar->SetPathsVisible(false);
                } else {
                    flags = radar->enabled ? (flags | kFlag_TargetingWas) : (flags & ~uint32_t(kFlag_TargetingWas));
                    radar->SetOption(false);
                    flags |= kFlag_TargetingSet;
                }
            }
            if (ViewType() == 0) {
                if (entity::Entity* camera = GameCameraEntity()) {
                    cameraMode = CreateBinocucomCameraMode(camera, user, viewPoint);
                    if (cameraMode)
                        static_cast<entity::GameCamera*>(camera)->PushMode(-1.0f, cameraMode, false);
                    if (viewPoint) {
                        ape::Matrix34 frame = user->transform;
                        frame.translation = viewPoint->GetWorld().translation;
                        user->SetTransform(frame);
                    }
                    viewPoint = nullptr;
                }
            }
        }
        ape::ApeRefCounted* geometryRef = WorldObjectScriptRef(geometry);
        ReplaceObjectScript(scripts[0], "", "", geometryRef, 0, true);
        ReplaceObjectScript(scripts[2], "", "", geometryRef, 0, true);
        ReplaceObjectScript(scripts[3], "", "", geometryRef, 0, true);
        ReplaceObjectScript(scripts[4], "", "", geometryRef, 0, true);
        audio::StopVoice(ambientVoice, true);
        audio::StopVoice(voice8FC, true);
        audio::StopVoice(voice900, true);
        flags &= ~uint32_t(kFlag_16);
        ambientVoice = audio::PlaySound(ambientSound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
        if (targetText[0])
            targetTextY = targetText[0]->GetPosition().y;
        if (checkMark[0])
            checkMarkY = checkMark[0]->GetPosition().y;
        if (checkBox[0])
            checkBoxY = checkBox[0]->GetPosition().y;
        helpTextAlpha = helpText ? helpText->GetColor().a : 0;
        helpTextFade = 0.0f;
        return;
    }
    default:
        break;
    }

    // The view type's hide script.
    if (geometry) {
        const uint32_t hideScripts[3] = {inGameHideScript, cinematicHideScript, tutorialHideScript};
        const uint32_t viewType = ViewType();
        const uint32_t script = viewType < 3 ? hideScripts[viewType] : 0;
        if (ape::ApeAnimScriptInstance* instance = StartObjectScript(script, WorldObjectScriptRef(geometry), 0, true))
            instance->Update(kScriptStep);
    }
    if (releaseZoom && cameraMode)
        cameraMode->HoldZoom(false);
}
// @func 0x002A1658 BinocucomComponent::EnterMode
// Entering mode 0 puts the gadget away: the view's post effects go off, the
// gadget script exits, the binocucom leaves the open list, the owner shows
// again (its radar gets its option and paths back, the binocucom camera is
// removed and deleted), the scripts and sounds stop, the HUD models clear.
// Modes 1-5 (show, idle views, hide) play the geometry's clips, show the UI
// of the view and run the view type's show scripts; the photo modes (6-10)
// show the photo geometry or the photo UI and hold the camera's zoom.
void BinocucomComponent::EnterMode(uint32_t mode)
{
    constexpr uint32_t kViewTypeTutorial = 2;
    constexpr uint64_t kClass_UsingBinocucom = 0x100;
    constexpr uint32_t kTypeBit_Character = 3;
    constexpr uint32_t kWorldFlags_Photo = 0x2u | 0x4u;   // NOTE: as in LeaveMode
    constexpr uint32_t kUsageShooting = 1;
    constexpr uint32_t kScriptState_Enter = ape::NameHash("ENTER");
    constexpr uint32_t kScriptState_Exit = ape::NameHash("exit");
    // NOTE: the hash the owner's components get (slot 32) and the state its
    // anim script goes to when the gadget is put away; names unknown.
    constexpr uint32_t kOwnerMessage_PutAway = 0x0A6FCB42u;
    constexpr uint32_t kOwnerScriptState_PutAway = ape::NameHash("onExitBinocucom");
    constexpr float kScriptStep = 1.0f / 60.0f;

    auto playClip = [](anim::AnimController* controller, uint32_t clip, bool loop) {
        if (!controller)
            return;
        if (auto* binding = static_cast<anim::HkaAnimationBinding*>(anim::FindAnimClip(clip)))
            controller->Play(binding, 1.0f, 0.0f, 0.0f, loop, 0);
    };
    auto runScript = [this](uint32_t script) {
        if (ape::ApeAnimScriptInstance* instance = StartObjectScript(script, WorldObjectScriptRef(geometry), 0, true))
            instance->Update(kScriptStep);
    };
    auto showPhotoGeometry = [&]() {
        if (g_game)
            g_game->SetWorldFlags(kWorldFlags_Photo, true);
        if (!photoGeometry)
            return;
        photoGeometry->SetVisible(true, true);
        playClip(photoAnim, photo3DAnim, true);
        audio::PlaySound(photoSound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
    };
    auto startPhotoScript = [this](uint32_t script) {
        if (photoParentGroup)
            photoJob = ape::PlayGuiScript(script, photoParentGroup, false, false);
    };

    const uint32_t viewType = ViewType();
    bool viewShown = false;     // modes 1-4: the static overlay may show again
    bool holdZoom = false;
    bool showView = false;      // run the view's show scripts
    switch (mode) {
    case 0: {
        if (g_game && g_game->mainView && g_game->mainView->postProc) {
            agl::AglPostProcEffect** effects = g_game->mainView->postProc->effects;
            if (effects[agl::AglPostProcChain::kThermalVision])
                effects[agl::AglPostProcChain::kThermalVision]->SetEnabled(false);
            if (effects[agl::AglPostProcChain::kBloom])
                effects[agl::AglPostProcChain::kBloom]->SetEnabled(false);
        }
        if (g_gadgetScript)
            g_gadgetScript->SetStateAndUpdate(kScriptState_Exit);
        flags &= ~uint32_t(kFlag_Leaving);
        // Leave the open binocucoms.
        if (prev)
            prev->next = next;
        else
            g_firstBinocucom = next;
        entity::Entity* user = owner;
        if (user && user->HasTypeBit(kTypeBit_Character)) {
            user->classBits &= ~kClass_UsingBinocucom;
            user->SetVisible(true, true, true, true);
            user->SetTimeScale(kOwnerMessage_PutAway, true);
            user->SetScriptState(kOwnerScriptState_PutAway);
            static_cast<entity::Character*>(user)->CheckPermanentPrompts();
            if (auto* radar = static_cast<RadarComponent*>(user->GetComponent(entity::kComp_Targeting))) {
                if (flags & kFlag_TargetingSet) {
                    radar->SetOption((flags & kFlag_TargetingWas) != 0);
                    flags &= ~uint32_t(kFlag_TargetingSet);
                }
                radar->pathsVisible = true;
            }
            if (cameraMode) {
                if (g_game && g_game->camera)
                    g_game->camera->RemoveMode(-1.0f, cameraMode);
                delete cameraMode;
                cameraMode = nullptr;
            }
        }
        ape::ApeRefCounted* geometryRef = WorldObjectScriptRef(geometry);
        for (ape::ApeAnimScriptInstance*& script : scripts)
            ReplaceObjectScript(script, "", "", geometryRef, 0, true);
        audio::StopVoice(ambientVoice, true);
        audio::StopVoice(voice8FC, true);
        audio::StopVoice(voice900, true);
        flags &= ~uint32_t(kFlag_16);
        // The target list goes back to its rest heights (taken on opening),
        // the help text to its own opacity.
        auto restoreHeight = [](ape::ApeGuiObject* object, float y) {
            if (!object)
                return;
            ape::Vec3 position = object->GetPosition();
            position.y = y;
            object->SetPosition(position);
        };
        restoreHeight(targetText[0], targetTextY);
        restoreHeight(checkMark[0], checkMarkY);
        restoreHeight(checkBox[0], checkBoxY);
        if (helpText) {
            ape::xml::Color8 color = helpText->GetColor();
            color.a = helpTextAlpha;
            helpText->SetColor(color);
        }
        modelSlots[0].Clear();
        modelSlots[1].Clear();
        flags &= ~uint32_t(kFlag_Static);
        HideBlips();
        break;
    }
    case 1:
        playClip(geometryAnim, anims[0], false);
        viewShown = true;
        if (viewType != kViewTypeTutorial) {
            ReplaceObjectScript(scripts[1], staticScript, 0, WorldObjectScriptRef(geometry), 0, true);
            if (g_gadgetScript)
                g_gadgetScript->SetStateAndUpdate(kScriptState_Enter);
        }
        audio::PlaySound(showSound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
        if (g_game)
            ApplyVision(g_game->mainView, visions[visionIndex]);
        showView = true;
        break;
    case 2:
        viewShown = true;
        playClip(geometryAnim, anims[3], false);
        showView = true;
        break;
    case 3: {
        viewShown = true;
        if (uiParentGroup)
            uiParentGroup->SetVisible(true);
        if (subtitle && subtitle->parent) {
            subtitle->SetVisible(true);
            subtitle->parent->SetVisible(true);
        }
        const bool inGame = viewType == 0;
        const bool shooting = usage == kUsageShooting;
        if (helpText) {
            helpText->SetVisible(inGame);
            if (shooting) {
                ape::xml::Color8 color = helpText->GetColor();
                color.a = helpTextAlpha;
                helpText->SetColor(color);
                helpText->SetText(g_uiBinocucomCtrlHintMoveStr.Get(), false);
            } else {
                helpText->SetText("", false);
            }
        }
        if (helpTextSecondary) {
            helpTextSecondary->SetVisible(inGame);
            helpTextSecondary->SetText(shooting ? g_uiBinocucomCtrlHintShootStr.Get() : "", false);
        }
        if (g_game) {
            GameEvent event;
            InitEvent09(event, reinterpret_cast<WorldObject*>(owner));   // the entity is the world object
            g_game->RecordEvent(0xFFFFFFFFu, event);
        }
        playClip(geometryAnim, inGame ? anims[1] : anims[4], true);
        showView = true;
        break;
    }
    case 4:
        if (owner && owner->HasTypeBit(kTypeBit_Character))
            owner->SetVisible(true, true, true, true);
        playClip(geometryAnim, anims[5], false);
        showView = true;
        break;
    case 5:
        playClip(geometryAnim, anims[2], false);
        audio::PlaySound(hideSound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
        showView = true;
        break;
    case 6:
        holdZoom = true;
        showPhotoGeometry();
        if (g_game)
            g_game->SetReturnTreasureHudActive(false);
        HideBlips();
        break;
    case 7:
        // Take the photo: the photo image shows the middle square of the
        // capture target (the share set up at level start), and the next
        // frame is captured into it.
        if (photoImage && g_photoTarget && g_photoResource) {
            const float width = float(g_photoTarget->width);
            static const float uv[2] = {(width - float(g_photoTarget->height)) / width * 0.5f, 0.0f};
            static const float st[2] = {float(g_photoTarget->height) / width, g_photoHeightScale};
            static_cast<ape::ApeGuiImage*>(photoImage)->SetTexture(static_cast<ape::ApeGuiTexture*>(g_photoResource), uv, st);
            RequestFrameCapture(g_photoTarget);
        }
        SetAiEntitiesVisible(false);
        startPhotoScript(photo2DStartAnim);
        HideBlips();
        break;
    case 8:
        holdZoom = true;
        if (photoParentGroup)
            photoParentGroup->SetVisible(true);
        showView = true;
        break;
    case 9:
        holdZoom = true;
        startPhotoScript(photo2DEndAnim);
        HideBlips();
        break;
    case 10:
        holdZoom = true;
        showPhotoGeometry();
        if (flags & kFlag_ZoomIn)
            photoFraming = 0;
        else if (flags & kFlag_ZoomOut)
            photoFraming = 1;
        else if (flags & kFlag_TargetSeen)
            photoFraming = 2;
        else
            photoFraming = 3;
        photoErrorTime = 1.0f;
        HideBlips();
        break;
    default:
        showView = true;
        break;
    }

    if (showView && geometry) {
        const uint32_t showScripts[3] = {inGameShowScript, cinematicShowScript, tutorialShowScript};
        runScript(viewType < 3 ? showScripts[viewType] : 0);
        const uint32_t characterScripts[2] = {showLCharScript, showRCharScript};
        for (int i = 0; i < 2; ++i) {
            if (modelSlots[i].style)
                runScript(characterScripts[i]);
        }
        if (viewShown && (flags & kFlag_Static))
            runScript(showStaticScript);
        // Only the icon of the projectile the owner may fire shows (in game).
        for (Projectile& projectile : projectiles) {
            if (projectile.icon)
                projectile.icon->SetVisible(false, true);
        }
        if (viewType == 0) {
            if (Projectile* available = AvailableProjectile(); available && available->icon)
                available->icon->SetVisible(true, true);
        }
    }
    if (holdZoom && cameraMode)
        cameraMode->HoldZoom(true);
}
// @func 0x002A0F5C BinocucomComponent::HideBlips
void BinocucomComponent::HideBlips()
{
    HideObjects(enemyBlips);
    HideObjects(goalBlips);
    HideObjects(goalEdgeBlips);
    HideObjects(playerBlips);
    HideObjects(bottleBlips);
    if (followBlip)
        followBlip->SetVisible(false, true);
    if (safeBlip)
        safeBlip->SetVisible(false, true);
    if (hideoutBlip)
        hideoutBlip->SetVisible(false, true);
}

// @func 0x002A80D0 BinocucomComponent::UpdateCompass
// The compass texture turns with the camera's heading (the angle of its
// horizontal forward direction from world +z, in turns).
void BinocucomComponent::UpdateCompass()
{
    if (!owner)
        return;
    entity::Entity* camera = GameCameraEntity();
    if (!camera)
        return;
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
    ape::Vec3 side{};
    ape::Vec3Cross(side, up, camera->transform.zAxis);
    ape::Vec3Normalize(side);
    ape::Vec3 forward{};
    ape::Vec3Cross(forward, side, up);
    float angle = ape::AngleFromCosine(forward.z);
    if (-forward.x > 0.0f)
        angle = -angle;
    if (compassMaterial && compassMaterial->anim) {
        agl::AglMaterialAnim::Channel& channel = compassMaterial->anim->u;
        channel.SetManual();
        channel.value = -angle / 6.28318548f;
    }
}
// @func 0x002A44FC BinocucomComponent::UpdateTargetList
// The photo checklist beside the view: one row (text, check box, check mark)
// per photo marker of the tracked goal, at most 16. Rows past the first are
// cloned from row 0 on first use ("Text%02d", "CheckBox%02d",
// "CheckMark%02d"). The list is centred on the rows' rest heights
// (TargetListYAdjust of its total height) and a row is ticked once its
// marker no longer waits or its entity is the photo target. Only shown in
// the plain view type while the UI group is visible and nothing pauses it.
void BinocucomComponent::UpdateTargetList()
{
    constexpr int kMaxRows = 16;
    for (int i = 0; i < kMaxRows; ++i) {
        if (targetText[i])
            targetText[i]->SetVisible(false);
        if (checkBox[i])
            checkBox[i]->SetVisible(false);
        if (checkMark[i])
            checkMark[i]->SetVisible(false);
    }
    if (!uiParentGroup || !uiParentGroup->IsVisible() || ViewType() != 0 || pauseCount > 0)
        return;
    game::JobManager* jobs = game::GetJobManager();
    goals::Goal* goal = jobs ? jobs->trackedGoal : nullptr;
    if (!goal)
        return;

    goals::GoalMarkerList list;
    goal->CollectAllMarkers(&list);
    const int rows = list.markers.Count() < kMaxRows ? int(list.markers.Count()) : kMaxRows;
    const float spacing = g_uiBinocucomTargetListSpacing;

    auto cloneRow = [](ape::ApeGuiObject*& row, ape::ApeGuiObject* first, const char* format, int index) {
        if (row || !first)
            return;
        char name[0x40];
        std::snprintf(name, sizeof(name), format, index);
        row = first->Clone(name, first->parent, g_game ? g_game->guiCommon : nullptr, true);
    };
    auto rowHeight = [](ape::ApeGuiObject* text) {
        float size[2] = {};
        text->GetLayoutSize(size);
        return size[1];
    };
    auto placeAt = [](ape::ApeGuiObject* object, float y) {
        ape::Vec3 position = object->GetPosition();
        position.y = y;
        object->SetPosition(position);
    };

    // Fill the texts and measure the list.
    float height = -spacing;
    for (int i = 0; i < rows; ++i) {
        const goals::GoalMarker& marker = list.markers[i];
        if (marker.kind != goals::GoalMarker::kKind_Photo)
            continue;
        cloneRow(targetText[i], targetText[0], "Text%02d", i);
        cloneRow(checkBox[i], checkBox[0], "CheckBox%02d", i);
        cloneRow(checkMark[i], checkMark[0], "CheckMark%02d", i);
        if (targetText[i]) {
            targetText[i]->SetText(marker.texts[0], false);
            height += rowHeight(targetText[i]) + spacing;
        }
    }

    // Place and show the rows, top to bottom.
    const float shift = height * g_uiBinocucomTargetListYAdjust;
    float textY = targetTextY - shift;
    float boxY = checkBoxY - shift;
    float markY = checkMarkY - shift;
    float step = 0.0f;
    for (int i = 0; i < rows; ++i) {
        const goals::GoalMarker& marker = list.markers[i];
        if (marker.kind != goals::GoalMarker::kKind_Photo)
            continue;
        if (ape::ApeGuiObject* text = targetText[i]) {
            text->SetVisible(true);
            placeAt(text, textY);
            step = rowHeight(text) + spacing;
        }
        if (ape::ApeGuiObject* box = checkBox[i]) {
            box->SetVisible(true);
            placeAt(box, boxY);
        }
        if (ape::ApeGuiObject* mark = checkMark[i]) {
            const auto* target = static_cast<const entity::Entity*>(marker.entity);
            const bool ticked = !marker.pending || (target && target->nameHash == photoTargetName);
            mark->SetVisible(ticked);
            placeAt(mark, markY);
        }
        textY += step;
        boxY += step;
        markY += step;
    }
}
// @func 0x002A82B8 BinocucomComponent::SelectPhotoTarget
// Scores every photo marker (kinds 2 and 3) of the tracked goal that has an
// entity and lies within its cull distance of the camera:
// TargetAngleWeight * cos(angle off the view axis) + TargetDistanceWeight *
// distance. The best one in front of the camera that is not occluded
// becomes the photo target (its marker kept in photoMarker; photoTarget is
// cleared when there is none); the best one overall is kept in
// nearestMarker (reset when there is none).
void BinocucomComponent::SelectPhotoTarget()
{
    if (!owner || !g_game || !g_game->camera)
        return;
    game::JobManager* jobs = game::GetJobManager();
    goals::Goal* goal = jobs ? jobs->trackedGoal : nullptr;
    if (!goal)
        return;
    goals::GoalMarkerList list;
    goal->CollectMarkers(&list);

    const ape::Matrix34& view = g_game->camera->transform;
    const float angleWeight = g_uiBinocucomTargetAngleWeight;
    const float distanceWeight = g_uiBinocucomTargetDistanceWeight;
    constexpr float kNoScore = -1000000.0f;
    float bestScore = kNoScore;
    float nearestScore = kNoScore;
    const goals::GoalMarker* best = nullptr;
    const goals::GoalMarker* nearest = nullptr;
    entity::Entity* target = nullptr;

    for (uint32_t i = 0; i < list.markers.Count(); ++i) {
        const goals::GoalMarker& marker = list.markers[i];
        auto* entity = static_cast<entity::Entity*>(marker.entity);
        if (!entity || marker.kind < 2 || marker.kind > 3)
            continue;
        // The marker's offset in the entity's space, then relative to the camera.
        const ape::Matrix34& frame = entity->transform;
        ape::Vec3 delta{};
        delta.x = frame.xAxis.x * marker.position[0] + frame.yAxis.x * marker.position[1] +
                  frame.zAxis.x * marker.position[2] + frame.translation.x - view.translation.x;
        delta.y = frame.xAxis.y * marker.position[0] + frame.yAxis.y * marker.position[1] +
                  frame.zAxis.y * marker.position[2] + frame.translation.y - view.translation.y;
        delta.z = frame.xAxis.z * marker.position[0] + frame.yAxis.z * marker.position[1] +
                  frame.zAxis.z * marker.position[2] + frame.translation.z - view.translation.z;
        const float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
        if (distance > marker.distCull)
            continue;
        const float cosine = (view.zAxis.x * delta.x + view.zAxis.y * delta.y + view.zAxis.z * delta.z) / distance;
        const float score = distanceWeight * distance + angleWeight * cosine;
        const bool occluded = (marker.flags74 >> 24) != 0;
        if (score > bestScore && cosine >= 0.0f && !occluded) {
            bestScore = score;
            best = &marker;
            target = entity;
        }
        if (score > nearestScore) {
            nearestScore = score;
            nearest = &marker;
        }
    }

    const auto copyMarker = CopyPhotoMarker;
    photoTarget = target;
    if (best)
        copyMarker(photoMarker, *best);
    if (nearest) {
        copyMarker(nearestMarker, *nearest);
    } else {
        // NOTE: the original takes the colour from a global default
        // (0x01164CA4) and the position from a zero vector (0x01164B40).
        goals::GoalMarker none;
        none.flags78 = 0x80000000u;
        none.radarPathWidth = 1.0f;
        copyMarker(nearestMarker, none);
    }
}
// @func 0x002A51F0 BinocucomComponent::UpdateReticle
// Frames the photo target in the plain in-game view and shows the matching
// reticle at its place on screen. The framing goes through these stages
// (each one sets its flag and needs the previous one):
//  * kFlag_TargetSeen  - there is a photo target;
//  * kFlag_OnScreen    - photo power is left (when power is used) and the
//    marker lies within Max2DReticleDistance of the screen centre;
//  * kFlag_InRange     - the marker faces the camera within its photo angle
//    and the view's width at its depth is at most distMax;
//  * then the width picks zoom in (> distMin), zoom out (<= distMaxClose)
//    or, for a photo marker in between, kFlag_PhotoReady.
// The reticle state only changes when the stage differs from last frame's.
void BinocucomComponent::UpdateReticle()
{
    const uint32_t previous = flags;
    const bool wasReady = (previous & kFlag_PhotoReady) != 0;
    const bool wasInRange = (previous & kFlag_InRange) != 0;
    const bool wasOnScreen = (previous & kFlag_OnScreen) != 0;
    const bool wasSeen = (previous & kFlag_TargetSeen) != 0;
    flags &= ~uint32_t(kFlag_PhotoReady | kFlag_InRange | kFlag_OnScreen | kFlag_TargetSeen | kFlag_ZoomIn |
                       kFlag_ZoomOut);
    if (!owner || !g_game || !g_game->camera)
        return;
    entity::GameCamera* camera = g_game->camera;

    float screenSize[2];
    ape::GetGuiScreenSize(screenSize);
    for (ape::ApeGuiObject* object : {fullReticle, partialReticle, ngReticle})
        if (object)
            object->SetVisible(false);
    if (!uiParentGroup || !uiParentGroup->IsVisible() || ViewType() != 0 || pauseCount > 0)
        return;

    ape::Vec3 screenPos{};          // reticle position, GUI units from the centre
    float zoomFraction = 1.0f;      // how far the partial reticle's colour is towards the far colour
    if (photoTarget) {
        const ape::Matrix34& view = camera->transform;
        flags |= kFlag_TargetSeen;

        // The marker's frame: its rotation and offset on the target's bone.
        ape::Matrix34 frame = photoTarget->BoneTransformByName(photoMarker.bone, true, true);
        ape::Quat rotation;
        ape::QuatFromEuler(photoMarker.angles[0], photoMarker.angles[1], photoMarker.angles[2], rotation);
        ape::Matrix34 local;
        ape::Matrix34FromQuat(local, rotation, ape::Vec3{});
        local.translation = {photoMarker.offset[0], photoMarker.offset[1], photoMarker.offset[2], 0.0f};
        ape::Matrix34PreMultiply(frame, local);

        const ape::Vec3 target = {frame.translation.x, frame.translation.y, frame.translation.z, 0.0f};
        const ape::Vec3 delta = {target.x - view.translation.x, target.y - view.translation.y,
                                 target.z - view.translation.z, 0.0f};
        const float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);

        if (agl::AglRenderTarget* mainView = g_game->mainView) {
            float projected[4];
            mainView->WorldToScreen(projected, target);
            screenPos = {(projected[0] - 0.5f) * screenSize[0], (projected[1] - 0.5f) * screenSize[1], 0.0f, 0.0f};
        }
        // Distance from the (offset) screen centre, in screen heights.
        const float* centre = g_uiBinocucomScreenCenterOffset.Get();
        const float dx = (screenPos.x - centre[0]) / screenSize[1];
        const float dy = (screenPos.y - centre[1]) / screenSize[1];
        const float dz = (screenPos.z - centre[2]) / screenSize[1];
        const bool hasPower = std::fabs(g_powerMax) < kPowerEpsilon || g_power > 0.0f;
        const bool centred = std::sqrt(dx * dx + dy * dy + dz * dz) <= g_uiBinocucomMax2DReticleDistance;
        if (hasPower && centred) {
            flags |= kFlag_OnScreen;
            // Angle between the marker's facing axis and the way to the camera.
            float cosine = -(frame.zAxis.x * delta.x + frame.zAxis.y * delta.y + frame.zAxis.z * delta.z) / distance;
            cosine = std::clamp(cosine, -1.0f, 1.0f);
            const float angle = std::acos(cosine) * 57.2957795f;
            if (angle < photoMarker.angle) {
                // Width of the view at the marker's depth.
                entity::CameraView cameraView;
                camera->GetView(cameraView);
                const float halfFov = std::tan(cameraView.field_40 * 0.5f * 0.0174532925f);
                const float depth = view.zAxis.x * delta.x + view.zAxis.y * delta.y + view.zAxis.z * delta.z;
                const float width = depth * 2.0f * halfFov;
                if (width <= photoMarker.distMax) {
                    flags |= kFlag_InRange;
                    if (width > photoMarker.distMin) {
                        flags |= kFlag_ZoomIn;
                        zoomFraction = (width - photoMarker.distMin) / (photoMarker.distMax - photoMarker.distMin);
                    } else if (width <= photoMarker.distMaxClose) {
                        flags |= kFlag_ZoomOut;
                        zoomFraction = 1.0f - (width - photoMarker.distMinClose) /
                                                  (photoMarker.distMaxClose - photoMarker.distMinClose);
                    } else if (photoMarker.kind == goals::GoalMarker::kKind_Photo) {
                        flags |= kFlag_PhotoReady;
                    }
                }
            }
        }
    }

    // The owner's off-screen marker points at the nearest photo marker while
    // nothing is framed, and is off otherwise.
    auto* marker = static_cast<OffscreenMarkerComponent*>(EntityComponent1E(owner));
    auto retarget = [](entity::Entity*& slot, entity::Entity* entity) {
        if (slot)
            slot->Release(false);
        slot = entity;
        if (entity && entity->IsAlive())
            entity->AddRef();
    };
    if (!(flags & kFlag_TargetSeen)) {
        if (marker) {
            marker->SetOption(true);
            retarget(marker->target, static_cast<entity::Entity*>(nearestMarker.entity));
            retarget(marker->target2, owner);
        }
        ReplaceObjectScript(scripts[2], "", "", WorldObjectScriptRef(geometry), 0, true);
        ReplaceObjectScript(scripts[3], "", "", WorldObjectScriptRef(geometry), 0, true);
        ReplaceObjectScript(scripts[4], "", "", WorldObjectScriptRef(geometry), 0, true);
        return;
    }
    if (marker) {
        marker->SetOption(false);
        retarget(marker->target, nullptr);
    }

    const uint32_t options = photoMarker.flags74;
    if (flags & kFlag_InRange) {
        const bool ready = (flags & kFlag_PhotoReady) != 0;
        if (!ready && (!wasInRange || wasReady))
            SetReticlePartial();
        if (ready) {
            if (!wasReady)
                SetReticleFull();
            if (fullReticle && (options & kMarker_FullReticle)) {
                fullReticle->SetVisible(true);
                fullReticle->SetPosition(screenPos);
            }
            if (reticleTitle)
                reticleTitle->SetText(photoMarker.texts[1], false);
        } else if (partialReticle && (options & kMarker_PartialReticle)) {
            // Near colour when framed, far colour when fully out of zoom.
            const ape::xml::Color8 nearColor = g_uiBinocucomNearReticleColor.Get();
            const ape::xml::Color8 farColor = g_uiBinocucomFarReticleColor.Get();
            auto mix = [zoomFraction](uint8_t nearValue, uint8_t farValue) {
                const float value = (farValue / 255.0f) * zoomFraction + (nearValue / 255.0f) * (1.0f - zoomFraction);
                return static_cast<uint8_t>(static_cast<int>(value * 255.0f));
            };
            partialReticle->SetVisible(true);
            partialReticle->SetColor({mix(nearColor.r, farColor.r), mix(nearColor.g, farColor.g),
                                      mix(nearColor.b, farColor.b), mix(nearColor.a, farColor.a)});
            partialReticle->SetPosition(screenPos);
        }
        return;
    }

    const bool onScreen = (flags & kFlag_OnScreen) != 0;
    if (onScreen && (!wasOnScreen || wasInRange)) {
        SetReticleNone();
    } else if (wasSeen && (onScreen || !wasOnScreen)) {
        // Seen again without having been centred: the reticle scripts stop.
        ReplaceObjectScript(scripts[2], "", "", WorldObjectScriptRef(geometry), 0, true);
        ReplaceObjectScript(scripts[3], "", "", WorldObjectScriptRef(geometry), 0, true);
        ReplaceObjectScript(scripts[4], "", "", WorldObjectScriptRef(geometry), 0, true);
    } else {
        // Seen but not centred: the help text asks to move the view (fading in).
        reticle = kReticle_Seen;
        if (usage == 0) {
            helpTextFade = 0.0f;
            if (helpText) {
                helpText->SetText(g_uiBinocucomCtrlHintMoveStr.Get(), false);
                ape::xml::Color8 color = helpText->GetColor();
                color.a = 0;
                helpText->SetColor(color);
            }
        }
    }
    if (ngReticle && (options & kMarker_NGReticle)) {
        ngReticle->SetVisible(true);
        ngReticle->SetPosition(screenPos);
    }
}

// @func 0x002A6498 BinocucomComponent::UpdateRadar
// The radar panel of the in-game view: the sweep angle follows the sweep
// geometry's UV animation; then (while the player, the camera and the
// player's radar component are there and the gadget is shown) the blips,
// placed relative to the camera's flat heading: the player's characters,
// the radar component's goal markers (at the rim when out of range, the
// followed entity turned to its heading), the safehouse exit, the clue
// bottles still to find and the safe (with the safe radar ability), and
// the AI characters in range by awareness.
void BinocucomComponent::UpdateRadar()
{
    radarField8D0 = 0;
    if (ViewType() != 0 || !g_uiBinocucomRadarEnabled || !owner || !g_game || !g_game->camera)
        return;
    SlyGame& game = *g_game;

    // The sweep turns with the sweep geometry's U animation (in turns).
    if (ape::world::ApeObj* sweep = FindInHierarchy(geometry, g_uiBinocucomRadarSweepAnimGeo.Get())) {
        auto* def = static_cast<ape::world::ApeGeomDef*>(sweep->GetDef());
        agl::AglMaterial* material = def ? def->GetLodMaterial(0, 0) : nullptr;
        if (material && material->anim)
            radarSweepAngle = kTwoPi * (1.0f - material->anim->u.value) + g_uiBinocucomRadarSweepAnimAngleOffset;
    }

    entity::Entity* player = game.players[0].character;
    if (!player || !IsVisible())
        return;
    auto* radar = static_cast<RadarComponent*>(entity::EntityTargeting(player));
    if (!radar)
        return;
    HideRadarObject(followBlip);
    const ape::Vec3 playerPos = player->transform.translation;

    // The camera's flat heading frame and its inverse.
    ape::Matrix34 frame;
    frame.xAxis = kRadarAxisX;
    frame.yAxis = kRadarAxisY;
    frame.zAxis = game.camera->transform.zAxis;
    frame.translation = ape::Vec3{};
    frame.zAxis.y = 0.0f;
    ape::Vec3Normalize(frame.zAxis);
    ape::Vec3Cross(frame.xAxis, frame.yAxis, frame.zAxis);
    ape::Vec3Cross(frame.zAxis, frame.xAxis, frame.yAxis);
    ape::Matrix34NormalizeAxes(frame);
    ape::Matrix34 toPanel = frame;
    ape::Matrix34InvertRigid(toPanel);

    const float radius = g_uiBinocucomRadarWorldRadius;
    const float* origin = g_uiBinocucomRadarOrigin.Get();
    const float* basisX = g_uiBinocucomRadarBasisX.Get();
    const float* basisY = g_uiBinocucomRadarBasisY.Get();
    // The flat offset of `position` from the player in panel space, scaled
    // by the radius; normalised (riding the rim) beyond it, which is returned.
    auto panelOffset = [&](const ape::Vec3& position, ape::Vec3& offset, float& distance) {
        ape::Vec3Sub(offset, position, playerPos);
        offset.y = 0.0f;
        distance = ape::Vec3Length(offset);
        ape::Matrix34RotateVectorInPlace(offset, toPanel);
        if (distance > radius) {
            ape::Vec3Normalize(offset);
            return true;
        }
        ape::Vec3ScaleInPlace(1.0f / radius, offset);
        return false;
    };
    // The blip frame on the panel for an offset.
    auto panelFrame = [&](const ape::Vec3& offset) {
        ape::Matrix34 blip = ape::world::kWorldIdentity;
        blip.translation = {origin[0] - basisX[0] * offset.x + basisY[0] * offset.z,
                            origin[1] - basisX[1] * offset.x + basisY[1] * offset.z,
                            origin[2] - basisX[2] * offset.x + basisY[2] * offset.z, 0.0f};
        return blip;
    };
    uint32_t order = kFirstRadarOrder;
    auto showBlip = [&order](ape::world::ApeObj* blip, const ape::Matrix34& at, ape::xml::Color8 color) {
        blip->SetLocalTransform(at);
        blip->SetVisible(true, true);
        SetRadarColor(blip, color);
        blip->SetSortOffset(order, true);
        order -= kRadarOrderStep;
    };
    const ape::xml::Color8 kWhite{0xFF, 0xFF, 0xFF, 0xFF};   // NOTE: console 0x01164CA0, assumed white

    // The player's characters; the first sits in the panel's centre.
    // NOTE: shown blips fill the slots in order while missing characters
    // hide the slot of their own index, as on the console.
    uint32_t playerCount = 0;
    for (int i = 0; i < SlyGame::kMaxPlayers; ++i) {
        entity::Entity* character = game.pausedEntities[i];
        if (!character || (character->classBits & kClass_NoRadar)) {
            HideRadarObject(playerBlips[i]);
            continue;
        }
        float alpha = 1.0f;
        ape::Matrix34 at = character->transform;
        PlaceRadarBlip(at, &alpha, frame, toPanel, i != 0);
        ape::world::ApeObj* blip = playerBlips[playerCount];
        blip->SetLocalTransform(at);
        blip->SetVisible(IsVisible(), true);
        SetRadarColor(blip, CharacterHudColor(RadarDefName(character), kWhite));
        SetRadarAlpha(blip, alpha);
        blip->SetSortOffset(order, true);
        order -= kRadarOrderStep;
        ++playerCount;
    }
    const uint32_t playerOrder = order;

    // The radar component's markers.
    goals::GoalMarkerList found;
    const ape::ApeTArray<goals::GoalMarker>& markers = found.markers;
    const ape::xml::Color8 playerColor = CharacterHudColor(RadarDefName(player), kWhite);
    radar->CollectGoalMarkers(&found);
    radar->CollectTriggerMarkers(&found);
    radar->CollectMarkers(&found);
    const ape::Vec3 panelX = {basisX[0], basisX[1], basisX[2], 0.0f};
    const ape::Vec3 panelY = {basisY[0], basisY[1], basisY[2], 0.0f};
    const ape::Vec3 panelOrigin = {origin[0], origin[1], origin[2], 0.0f};
    uint32_t goalCount = 0;
    uint32_t edgeCount = 0;
    for (uint32_t m = 0; m < markers.Count() && goalCount < 12 && edgeCount < 12; ++m) {
        const goals::GoalMarker& marker = markers[m];
        auto* target = static_cast<entity::Entity*>(marker.entity);
        if ((marker.flags78 & kMarkerFlag_NoRadar) || !target)
            continue;
        ape::Vec3 offset;
        float distance;
        const bool atRim = panelOffset(target->Position(), offset, distance);
        ape::Matrix34 at = panelFrame(offset);
        const ape::xml::Color8 color =
            marker.color[3] != 0 ? ape::xml::Color8{marker.color[0], marker.color[1], marker.color[2], marker.color[3]}
                                 : playerColor;
        if (marker.kind == kMarkerKind_Follow && followBlip) {
            // The followed entity's blip points where it faces.
            ape::Vec3 left;
            ape::Vec3Negate(left, frame.xAxis);
            TurnRadarBlip(at, frame.zAxis, left, target->transform.zAxis);
            showBlip(followBlip, at, CharacterHudColor(RadarDefName(target), playerColor));
        } else if (atRim) {
            // At the rim the blip points away from the panel's centre.
            ape::Vec3 outward;
            ape::Vec3Sub(outward, at.translation, panelOrigin);
            ape::Vec3Normalize(outward);
            ape::Vec3 up = panelY, side = panelX;
            ape::Vec3Normalize(side);
            ape::Vec3Normalize(up);
            TurnRadarBlip(at, up, side, outward);
            showBlip(goalEdgeBlips[edgeCount++], at, color);
        } else {
            showBlip(goalBlips[goalCount++], at, color);
        }
    }
    for (uint32_t i = edgeCount; i < 12; ++i)
        HideRadarObject(goalEdgeBlips[i]);
    for (uint32_t i = goalCount; i < 12; ++i)
        HideRadarObject(goalBlips[i]);

    // A blip at a fixed world position (in range or on the rim).
    auto showFixed = [&](ape::world::ApeObj* blip, const ape::Vec3& position, ape::xml::Color8 color) {
        ape::Vec3 offset;
        float distance;
        panelOffset(position, offset, distance);
        showBlip(blip, panelFrame(offset), color);
    };

    // The safehouse exit.
    if (void* exitPoint = FindPointInstance(kRadarHideoutExit)) {
        if (hideoutBlip)
            showFixed(hideoutBlip, PointInstanceTransform(exitPoint).translation,
                      CharacterHudColor(kRadarHideoutColor, kWhite));
    } else {
        HideRadarObject(hideoutBlip);
    }

    // Clue bottles and the safe, for a player with the ability.
    if (game::PlayerProfileRef{game.players[0].index}.HasAbility(kAbility_SafeRadar)) {
        SpawnGroup* group = g_spawnManager ? g_spawnManager->FindGroup(kRadarBottleGroup) : nullptr;
        uint32_t bottleCount = 0;
        if (group) {
            game::JobManager* jobs = game::GetJobManager();
            const game::Job* episode = jobs ? jobs->CurrentEpisode() : nullptr;
            const uint8_t slot = episode ? episode->bottleSlot : 0xFF;
            if (slot != 0xFF && game::PlayerProgress::ValidEpisodeSlot(slot)) {
                const uint32_t collected = game::ProfileProgress(game.players[0].index).bottleBits[slot];
                for (int32_t i = 0; i < group->spawnerCount && i < 32; ++i) {
                    if (collected & (1u << i))
                        continue;
                    Spawner* spawner = group->FindSpawner(i);
                    if (!spawner)
                        continue;
                    const auto* spawn = static_cast<const ape::Matrix34*>(spawner->SpawnTransform());
                    ape::Vec3 offset;
                    float distance;
                    panelOffset(spawn->translation, offset, distance);
                    if (distance > radius)
                        continue;
                    showBlip(bottleBlips[bottleCount++], panelFrame(offset), g_uiBinocucomRadarBottleColor.Get());
                }
            }
        }
        for (uint32_t i = bottleCount; i < 32; ++i)
            HideRadarObject(bottleBlips[i]);
        // NOTE: the console steps the draw order once more after the bottles.
        order -= kRadarOrderStep;

        game::JobManager* jobs = game::GetJobManager();
        auto* safe = jobs ? static_cast<entity::EntityComponent*>(jobs->safeSource) : nullptr;
        if (safe && game::SafeSourceState(safe) <= 1 && safe->owner && safeBlip)
            showFixed(safeBlip, safe->owner->transform.translation, g_uiBinocucomRadarSafeColor.Get());
        else
            HideRadarObject(safeBlip);
    } else {
        HideRadarObject(safeBlip);
    }

    // AI characters in range, unless the radar ignores entities.
    if (radar->ignoreEntities)
        return;
    uint32_t enemyCount = 0;
    const uint32_t entityCount = entity::EntityCount(entity::kList_All);
    for (uint32_t n = 0; n < entityCount && enemyCount < 12; ++n) {
        entity::Entity* e = entity::EntityAt(entity::kList_All, n);
        if (e->classBits & kClass_NoRadar)
            continue;
        const uint32_t awareness = (e->flags >> 22) & 3u;
        if (awareness == 2)
            continue;
        ape::Vec3 flat;
        ape::Vec3Sub(flat, e->transform.translation, playerPos);
        flat.y = 0.0f;
        if (ape::Vec3Length(flat) > radius)
            continue;
        // Entities with a goal marker already have their blip.
        bool marked = false;
        for (uint32_t m = 0; m < markers.Count() && !marked; ++m)
            marked = markers[m].entity == e;
        if (marked || !enemyBlips[enemyCount])
            continue;

        ape::Matrix34RotateVectorInPlace(flat, toPanel);
        ape::Vec3ScaleInPlace(1.0f / radius, flat);
        const ape::Matrix34 at = panelFrame(flat);
        // Fainter the further above or below the player.
        const float yMin = g_uiBinocucomRadarAlphaWorldYMin, yMax = g_uiBinocucomRadarAlphaWorldYMax;
        const float height = ape::Clamp(std::fabs(e->transform.translation.y - playerPos.y), yMin, yMax);
        const float aMin = g_uiBinocucomRadarAlphaMin, aMax = g_uiBinocucomRadarAlphaMax;
        const float alpha = (yMax - height) / (yMax - yMin) * (aMax - aMin) + aMin;
        ape::xml::Color8 color = CharacterHudColor(RadarDefName(e), g_uiBinocucomRadarEnemyColor2.Get());
        SetColorAlpha(color, alpha);

        if (awareness == 0) {
            // An unaware character (top flag byte 0xFF) shows as a player blip.
            if ((e->flags >> 24) != 0xFFu || playerCount >= SlyGame::kMaxPlayers)
                continue;
            float blipAlpha = 1.0f;
            ape::Matrix34 placed = e->transform;
            PlaceRadarBlip(placed, &blipAlpha, frame, toPanel, true);
            ape::world::ApeObj* blip = playerBlips[playerCount++];
            blip->SetLocalTransform(placed);
            blip->SetVisible(IsVisible(), true);
            SetRadarColor(blip, color);
            SetRadarAlpha(blip, blipAlpha);
            blip->SetSortOffset(playerOrder, true);
        } else if (awareness == 1 || awareness == 3) {
            ape::world::ApeObj* blip = enemyBlips[enemyCount++];
            blip->SetLocalTransform(at);
            blip->SetVisible(true, true);
            SetRadarColor(blip, color);
            SetRadarAlpha(blip, alpha);
            if (radar->ignoreEntities)
                blip->SetVisible(false, true);
            blip->SetSortOffset(order, true);
        }
    }
    for (uint32_t i = enemyCount; i < 12; ++i)
        HideRadarObject(enemyBlips[i]);
}

// @func 0x002A9190 BinocucomComponent::UpdateView
// Per-frame logic of an open binocucom. The view mode advances when its
// clip or GUI script ends:
//   1 show        -> 2 (opened with view type 1 or 2) or 3 when the clip ends
//   2 intro view  -> 3 when the clip ends
//   3 viewing     -> closes smoothly when asked to leave (kFlag_Leaving)
//   4 / 5 hide    -> 5 / 0 when the clip ends (the HUD comes back unless a
//                    cutscene is queued)
//   6 photo flash -> 7 when the photo clip ends
//   7 photo shown -> 8 when the start script ends
//   8 photo held  -> 9 after photoTime
//   9 photo away  -> 3 (locked gadget) or 5 when the end script ends; the
//                    photo target is recorded, the markers are forgotten
//  10 photo error -> 3 when the photo clip ends
// While modes 2-4 run, the preview models go back to their idle clips.
// Then, every frame: target selection, the zoom arrow and bar follow the
// camera's field of view, radar, help text (photo error, reticle hint or the
// tracked goal's cycling text), subtitle line, reticle, target list, input.
void BinocucomComponent::UpdateView(float dt)
{
    PruneScanObjects();
    if (Mode() == 0)
        return;
    if (geometryAnim)
        geometryAnim->UpdateLayers(dt);
    if (photoAnim)
        photoAnim->UpdateLayers(dt);

    auto clipPlaying = [](anim::AnimController* controller) {
        if (!controller)
            return false;
        anim::AnimLayer* layer = controller->FindLayer(0);
        return layer && !layer->IsDone(true);
    };
    auto photoScriptRunning = [this]() {
        return photoJob && (photoJob->actions || photoJob->currentStep);
    };
    // The preview models return to their style's idle clip once their
    // current clip has stopped.
    auto idleModels = [this]() {
        for (hud::HudModelSlot& slot : modelSlots) {
            if (!slot.style || !slot.entity)
                continue;
            if (slot.entity->IsAnimDone(0, false))
                slot.entity->PlayClipByHash(1.0f, 0.25f, 0.0f, slot.style->idleAnim, 0, true);
        }
    };

    switch (Mode()) {
    case 1:
        if (!clipPlaying(geometryAnim))
            ChangeMode(ViewType() >= 1 && ViewType() <= 2 ? 2 : 3);
        break;
    case 2:
        idleModels();
        if (!clipPlaying(geometryAnim))
            ChangeMode(3);
        break;
    case 3:
        idleModels();
        if (flags & kFlag_Leaving) {
            flags &= ~uint32_t(kFlag_Leaving);
            Open(false, ViewType(), true);
        }
        break;
    case 4:
        idleModels();
        if (!clipPlaying(geometryAnim))
            ChangeMode(5);
        break;
    case 5:
        if (!clipPlaying(geometryAnim)) {
            if (g_game && g_game->cutsceneQueue.Count() == 0)
                hud::SetAllEnabled(true, false);
            ChangeMode(0);
        }
        break;
    case 6:
        if (!clipPlaying(photoAnim))
            ChangeMode(7);
        break;
    case 7:
        if (!photoScriptRunning())
            ChangeMode(8);
        break;
    case 8:
        photoTimer -= dt;
        if (photoTimer <= 0.0f)
            ChangeMode(9);
        break;
    case 9:
        if (!photoScriptRunning())
            FinishPhoto();
        break;
    case 10:
        if (!clipPlaying(photoAnim))
            ChangeMode(3);
        break;
    default:
        break;
    }

    SelectPhotoTarget();
    if (uiParentGroup && uiParentGroup->IsVisible())
        UpdateViewUi(dt);
    UpdateSubtitle(dt);
    UpdateReticle();
    UpdateTargetList();
    UpdateInput();
}

// End of the photo (mode 9): back to viewing when scripts locked the gadget,
// otherwise it is put away. The photographed target is recorded as a game
// event, both photo markers are forgotten and the game world leaves the
// photo state (AI entities visible, the treasure return HUD resumed).
void BinocucomComponent::FinishPhoto()
{
    ChangeMode(IsLocked() ? 3 : 5);
    if (photoTargetName != 0) {
        if (owner && g_game) {
            GameEvent event;
            InitEvent07(event, reinterpret_cast<WorldObject*>(owner), photoTargetName);
            g_game->RecordEvent(0xFFFFFFFFu, event);
        }
        photoTargetName = 0;
    }
    // NOTE: 0x00760FD8 copies a default marker in (photo options of flags78
    // kept); the default's colour comes from 0x01164CA4 and its position
    // from the zero vector 0x01164B40, as in SelectPhotoTarget.
    auto resetMarker = [](goals::GoalMarker& marker) {
        goals::GoalMarker none;
        none.flags78 = 0x80000000u;
        none.radarPathWidth = 1.0f;
        CopyPhotoMarker(marker, none);
    };
    resetMarker(photoMarker);
    resetMarker(nearestMarker);
    if (g_game) {
        SetAiEntitiesVisible(true);
        g_game->SetWorldFlags(0x2u | 0x4u, false);   // NOTE: the photo world flags, as in LeaveMode
        g_game->SetReturnTreasureHudActive(true);
        g_game->PauseReturnTreasure(false);
    }
}

// The view's UI while it is shown (part of 0x002A9190).
void BinocucomComponent::UpdateViewUi(float dt)
{
    UpdateCompass();
    if (owner) {
        // Zoom: where the camera's field of view sits between the widest
        // (field_104) and narrowest (field_100) zoom, mapped onto the U
        // offsets of the zoom arrow and the zoom bar textures.
        float fov = 0.0f;
        if (g_game && g_game->camera && g_game->camera->renderTarget)
            fov = static_cast<agl::AglRenderTarget*>(g_game->camera->renderTarget)->fov * 57.2958f;
        const float zoom = (fov - field_100) / (field_104 - field_100);
        auto setU = [](agl::AglMaterial* material, float u) {
            if (!material || !material->anim)
                return;
            agl::AglMaterialAnim::Channel& channel = material->anim->u;
            channel.SetManual();
            channel.value = u;
        };
        setU(reticleMaterial, float(g_uiBinocucomZoomArrowMinU) + zoom * (float(g_uiBinocucomZoomArrowMaxU) - float(g_uiBinocucomZoomArrowMinU)));
        setU(meterMaterial, float(g_uiBinocucomZoomBarMinU) + zoom * (float(g_uiBinocucomZoomBarMaxU) - float(g_uiBinocucomZoomBarMinU)));
    }
    UpdateRadar();
    if (ape::ApeGuiObject* readout = ape::FindGuiObject("BinocucomDisReadout", uiParentGroup))
        readout->SetVisible(false);
    if (ViewType() != 0)
        return;

    if (helpText && usage == 0)
        UpdateHelpText(dt);
    QueueWorldCallback(8, reinterpret_cast<void*>(&RenderCallback8), this, nullptr);
    QueueWorldCallback(6, reinterpret_cast<void*>(&RenderCallback6), this, nullptr);
    // The owner reports the time spent looking unless it is unaware (top
    // byte of its flags all set).
    if (owner && (owner->flags >> 24) != 0xFFu && g_game) {
        GameEvent event;
        InitEvent0A(event, dt, reinterpret_cast<WorldObject*>(owner));
        g_game->RecordEvent(0xFFFFFFFFu, event);
    }
}

// The help text of the plain photo view (part of 0x002A9190): a photo error
// stays up for photoErrorTime, then the reticle's hint comes back; without
// an error the tracked goal's cycling text fades out while a target is seen
// and back in when it is lost (CtrlHintAlphaSpeed per second).
void BinocucomComponent::UpdateHelpText(float dt)
{
    if (photoErrorTime > 0.0f) {
        photoErrorTime -= dt;
        if (photoErrorTime > 0.0f) {
            const char* text = nullptr;
            switch (photoFraming) {
            case 0: text = g_uiBinocucomPhotoErrorZoomInStr.Get(); break;
            case 1: text = g_uiBinocucomPhotoErrorZoomOutStr.Get(); break;
            case 2: text = g_uiBinocucomPhotoErrorBadFramingStr.Get(); break;
            case 3: text = g_uiBinocucomPhotoErrorNoItemsInViewStr.Get(); break;
            default: break;
            }
            helpText->SetText(text, false);
            ape::xml::Color8 color = helpText->GetColor();
            SetColorAlpha(color, float(helpTextAlpha) / 255.0f);
            helpText->SetColor(color);
            return;
        }
        switch (reticle) {
        case kReticle_Seen:
            helpText->SetText(g_uiBinocucomCtrlHintMoveStr.Get(), false);
            break;
        case kReticle_None:
        case kReticle_Partial:
            helpText->SetText(g_uiBinocucomCtrlHintZoomInStr.Get(), false);
            break;
        case kReticle_Full:
            helpText->SetText(g_uiBinocucomCtrlHintTakePhotoStr.Get(), false);
            break;
        default:
            break;
        }
        return;
    }

    photoErrorTime = 0.0f;
    game::JobManager* jobs = game::GetJobManager();
    goals::Goal* goal = jobs ? jobs->trackedGoal : nullptr;
    if (!goal)
        return;
    if (!photoTarget && helpTextFade <= 0.0f) {
        float fade = 0.0f;
        const char* text = goal->CurrentCycleText(&fade);
        helpText->SetText(text, false);
        ape::xml::Color8 color = helpText->GetColor();
        SetColorAlpha(color, float(helpTextAlpha) * fade / 255.0f);
        helpText->SetColor(color);
        return;
    }
    const float step = g_uiBinocucomCtrlHintAlphaSpeed * dt;
    helpTextFade = ape::Clamp(helpTextFade + (photoTarget ? step : -step), 0.0f, 1.0f);
    ape::xml::Color8 color = helpText->GetColor();
    SetColorAlpha(color, float(helpTextAlpha) * helpTextFade / 255.0f);
    helpText->SetColor(color);
    if (helpTextFade <= 0.0f)
        goal->ResetCycle();
}

// The subtitle line (part of 0x002A9190). A pending subtitle is shown in its
// speaker's colour style and typed out, the preview models play the clips
// that came with it (looping unless the model already shows that speaker).
// A shown one stays up for field_190 seconds: once its sound is loaded the
// typing is paced to the sound's length. The text moves up a line for every
// line past MaxLines.
void BinocucomComponent::UpdateSubtitle(float dt)
{
    auto* text = static_cast<objects::TypewriterLabel*>(subtitleText);
    if (subtitlePending) {
        if (subtitle) {
            subtitle->SetVisible(true);
            // The fallback colour is yellow (0x01164CC4).
            ape::xml::Color8 color(0xFF, 0xFF, 0x00, 0xFF);
            if (hud::HudBinocucomCharacter* style = static_cast<hud::HudBinocucomCharacter*>(*hud::Hud().defBuffers.Find(subtitleHash)))
                color = ape::xml::Color8(style->colors[2][0], style->colors[2][1], style->colors[2][2], style->colors[2][3]);
            field_190 = 1.0f;
            if (text) {
                text->SetColor(color);
                text->SetTypedText(subtitleBuffer);
                field_190 = float(text->glyphCount) * kRevealInterval + 0.01f;
                text->revealInterval = kRevealInterval;
            }
        }
        subtitleShown = true;
        auto playTalk = [this](hud::HudModelSlot& slot, uint32_t clip) {
            if (clip != 0 && slot.entity)
                slot.entity->PlayClipByHash(1.0f, 0.25f, 0.0f, clip, 0, slot.styleName != subtitleHash);
        };
        playTalk(modelSlots[0], subtitle19C);
        playTalk(modelSlots[1], subtitle1A0);
        subtitlePending = false;
    } else if (subtitleShown) {
        if (subtitleSound && audio::IsRequestReady(subtitleSound)) {
            const float duration =
                std::max(audio::RequestDuration(subtitleSound) - g_uiBinocucomDisplayRateFudgeFactor, 0.5f);
            if (text) {
                // NOTE: with no glyphs the console divides by zero; the
                // port keeps the text fully shown and the line up briefly.
                if (text->glyphCount != 0) {
                    text->revealInterval = duration / float(text->glyphCount);
                    field_190 = duration;
                } else {
                    text->revealInterval = 0.0f;
                    field_190 = 0.01f;
                }
            }
            audio::Requests().Release(subtitleSound);
            subtitleSound = nullptr;
        }
        field_190 -= dt;
        if (field_190 <= 0.0f)
            subtitleShown = false;
    }

    if (text) {
        const uint32_t lines = uint32_t(text->progress[1]);
        const float spacing = text->GetLineSpacing();
        float y = field_B4;
        const uint32_t maxLines = uint32_t(int32_t(g_uiBinocucomMaxLines));
        if (lines > maxLines)
            y -= float(lines - maxLines) * spacing;
        ape::Vec3 position = text->GetPosition();
        position.y = y;
        text->SetPosition(position);
    }
}

} // namespace components
} // namespace sly
