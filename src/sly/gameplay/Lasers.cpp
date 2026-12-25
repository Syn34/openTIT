// openTIT - Security lasers (0x00398E64-0x003A233C).
#include "sly/gameplay/Lasers.h"
#include "sly/game/AudioVoices.h"

#include "agl/AglRenderTarget.h"
#include "agl/AglDrawList.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/setting/ApeSetting.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/ScriptedEntity.h"
#include "ape/math/ApeBounds.h"
#include "ape/spline/ApeSpline.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/GameMath.h"
#include "sly/game/SAISettings.h"
#include "sly/game/SlyGame.h"
#include "sly/levels/nav/NavGraph.h"
#include "sly/tuning/LaserFieldTuning.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/objects/TriggerEnv.h"
#include "sly/objects/TriggerFx.h"
#include "sly/physics/PhysicsWorld.h"
#include <memory>

#include <cfloat>
#include <algorithm>
#include <cmath>
#include <new>

namespace sly {

namespace {

LaserManager* g_laserManager = nullptr;   // 0x00F657FC

// Script states.
constexpr uint32_t kScript_End = 0x00010CBBu;          // sent before a script is let go
constexpr uint32_t kScript_PointStart = ape::NameHash("enable");  // direction scripts
constexpr uint32_t kScriptVar_Object = 0x0027469Eu;    // object variable of the direction scripts
constexpr uint32_t kJoint_FlickerStart = ape::NameHash("TurnOn");
constexpr uint32_t kLifetime_FlickerStart = ape::NameHash("FlickerIntro");
constexpr uint32_t kLifetime_On = ape::NameHash("enabled");
constexpr uint32_t kLifetime_Off = ape::NameHash("Disabled");
constexpr uint32_t kJoint_Disabled = ape::NameHash("TurnOff");
constexpr uint32_t kJoint_StartOn = ape::NameHash("StartOn");  // NOTE: names from the hover vehicle's turbo script
constexpr uint32_t kJoint_StartOff = ape::NameHash("StartOff");
constexpr uint32_t kLifetime_FlickerDelayOver = ape::NameHash("FlickerStart");
constexpr uint32_t kLifetime_FlickerOver = ape::NameHash("FlickerEnd");
constexpr uint32_t kJoint_DisabledAgain = ape::NameHash("InstantTurnOff");
constexpr uint32_t kTriggerTypeBit = 0x00400000u;      // NOTE: entity type bit of the trigger classes
constexpr float kFirstScriptStep = 0.0167f;            // NOTE: 0x3F9119CE as a float

// Lets a script instance run out on its own: the end state, then the
// instance manager deletes it once finished.
void ReleaseScript(ape::ApeAnimScriptInstance* script)
{
    script->SetState(kScript_End);
    script->SetRemoveWhenFinished(true);
    ape::ApeAnimScriptInstance::Register(script);
}

ape::ApeAnimScriptInstance* EntityScript(entity::Entity* entity)
{
    return entity ? static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript()) : nullptr;
}

uint32_t ObjectName(ape::world::ApeObj* object)
{
    const uint32_t hash = object->GetNameHash();
    return hash ? hash : ape::HashNameNoCase(object->GetName());
}

void TagObject(ape::world::ApeObj* object, uint32_t tag, void* user)
{
    object->field_114 = reinterpret_cast<void*>(uintptr_t(tag));
    object->field_118 = user;
}

// Takes the next free element of a pool (-1 when it is full).
template <class T>
int16_t AllocSlot(ape::ApeTFixedArray<T>& pool)
{
    const uint16_t used = pool.Used();
    if (used >= pool.Capacity())
        return -1;
    if (pool.Handles())
        pool.Handles()[used] = 0;
    pool.SetUsed(uint16_t(used + 1));
    return int16_t(used);
}

// The sphere is inside every plane of the view frustum (planes stored
// transposed, four per group).
bool SphereInFrustum(const agl::AglFrustum& frustum, const ape::Sphere& sphere)
{
    for (int group = 0; group < 2; ++group) {
        const ape::Vec4* soa = &frustum.soa[group * 4];
        const float dist[4] = {
            soa[0].x * sphere.x + soa[1].x * sphere.y + soa[2].x * sphere.z + soa[3].x,
            soa[0].y * sphere.x + soa[1].y * sphere.y + soa[2].y * sphere.z + soa[3].y,
            soa[0].z * sphere.x + soa[1].z * sphere.y + soa[2].z * sphere.z + soa[3].z,
            soa[0].w * sphere.x + soa[1].w * sphere.y + soa[2].w * sphere.z + soa[3].w,
        };
        for (float d : dist)
            if (!(sphere.w + d >= 0.0f))
                return false;
    }
    return true;
}

// Point instance of the loaded level by name.
ape::world::ApeObj* FindPoint(uint32_t nameHash)
{
    return ape::world::ApeTInstanceList<ape::world::ApePointInstance>::Find(nameHash);
}

// The world object an object script variable refers to.
ape::world::ApeObj* ScriptVarObject(ape::ApeAnimScriptObjectVar* var)
{
    return var ? var->GetSceneObject() : nullptr;
}

} // namespace

// @func 0x00399AB0 ComputeLaserBeamFrame
// Frame of a beam geometry `geometryLength` long (its half extent along y)
// stretched over `length` from `start` along `dir` (unit): y follows the
// beam, x is perpendicular to it and to z (or to y for vertical beams), and
// the geometry is scaled along y.
void ComputeLaserBeamFrame(float length, float geometryLength, ape::Matrix34& frame, ape::Vec3& scale,
                           const ape::Vec3& start, const ape::Vec3& dir)
{
    const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
    const ape::Vec3 forward{0.0f, 0.0f, 1.0f, 0.0f};
    frame.yAxis = dir;
    const float dotForward = dir.x * forward.x + dir.y * forward.y + dir.z * forward.z;
    ape::Vec3& x = frame.xAxis;
    if (std::fabs(std::fabs(dotForward) - 1.0f) < 1e-05f || std::fabs(dotForward + 1.0f) < 1e-05f) {
        x = {up.y * dir.z - up.z * dir.y, up.z * dir.x - up.x * dir.z, up.x * dir.y - up.y * dir.x, 0.0f};
    } else {
        x = {dir.y * forward.z - dir.z * forward.y, dir.z * forward.x - dir.x * forward.z,
             dir.x * forward.y - dir.y * forward.x, 0.0f};
    }
    const ape::Vec3& y = frame.yAxis;
    frame.zAxis = {x.y * y.z - x.z * y.y, x.z * y.x - x.x * y.z, x.x * y.y - x.y * y.x, 0.0f};
    ape::Matrix34NormalizeAxes(frame);
    const float half = length * 0.5f;
    frame.translation = {dir.x * half + start.x, dir.y * half + start.y, dir.z * half + start.z, 0.0f};
    scale.x = 1.0f;
    scale.z = 1.0f;
    scale.y = length / (geometryLength * 2.0f);
}

// ===========================================================================
// Laser

// @func 0x0039BFC4 Laser::Laser
Laser::Laser()
{
    ape::Matrix34 identity;
    ape::Matrix34FromTranslation(identity, {0.0f, 0.0f, 0.0f, 0.0f});
    for (LaserEndpoint& p : points)
        p.transform = identity;
    beam = identity;
    geometryLength = 1.0f;
    damageType = g_gadgetLaserForceElectricDamage.Get() ? 1u : 0u;
    flags = kFlag_Visible;
}

// @func 0x0039BEDC Laser::Reset
void Laser::Reset()
{
    points[0].splinePos = 0.0f;
    points[1].splinePos = 0.0f;
}

// @func 0x003992AC Laser::SetEnabled
void Laser::SetEnabled(bool enabled, bool force, bool fromTrigger)
{
    const bool wasEnabled = (flags & kFlag_Enabled) != 0;
    if (!force && wasEnabled == enabled)
        return;
    const uint32_t old = flags;
    flags = enabled ? (flags | kFlag_Enabled) : (flags & ~kFlag_Enabled);
    if (fromTrigger) {
        // A flickering laser already handed to its trigger keeps flickering.
        if ((old & kFlag_Triggered) && initType == kInit_Flicker)
            return;
        flags |= kFlag_Triggered;
    }
    flags = enabled ? (flags | kFlag_Visible) : (flags & ~kFlag_Visible);

    auto showPoints = [this](bool show) {
        for (LaserEndpoint& p : points) {
            if (!p.script || !p.scriptObject)
                continue;
            if (ape::world::ApeObj* object = ScriptVarObject(p.scriptObject))
                object->SetVisible(show, true);
        }
    };
    auto stopSound = [this]() {
        if (!audio::SoundNameHasDef(sound))
            return false;
        audio::StopVoice(voice, true);
        voice = 0;
        return true;
    };

    if (initType == kInit_Flicker) {
        // The switch takes effect after a flicker; meanwhile the beam shows
        // the state it had.
        if (geometry)
            geometry->SetVisible(false, true);
        showPoints((flags & kFlag_ShowPoints) != 0);
        stopSound();
        if (((old & kFlag_Enabled) != 0) != enabled) {
            flickerDelay = g_laserFlickerDelayTimeMax.Get();
            flickerTime = g_laserFlickerTimeMax.Get();
            flags = enabled ? (flags & ~kFlag_Visible) : (flags | kFlag_Visible);
            if (geometry)
                geometry->SetVisible(!enabled, true);
            showPoints((flags & kFlag_ShowPoints) != 0 || !enabled);
            if (!(flags & kFlag_Enabled))
                flags |= kFlag_80000000;
        }
        return;
    }

    if (geometry)
        geometry->SetVisible(enabled, true);
    showPoints((flags & kFlag_ShowPoints) != 0 || enabled);
    if (stopSound() && enabled)
        voice = entity::PlayEntitySound(sound, &beam.translation, nullptr);
}

// @func 0x0039A110 Laser::SetGeometry
void Laser::SetGeometry(const char* geomName)
{
    if (geometry) {
        geometry->Release();
        geometry = nullptr;
    }
    const char* name = (geomName && *geomName) ? geomName : g_laserDefaultGeom.Get();
    if (!name || !*name)
        return;
    const uint32_t hash = ape::HashNameNoCase(name);
    if (ape::world::ApeObj* placed = ape::world::FindGeomInstance(hash)) {
        geometry = placed->Clone(ape::world::kClone_Children | ape::world::kClone_Def | ape::world::kClone_04);
    } else if (auto* def = ape::world::ApeTDefList<ape::world::ApeGeomDef>::Find(hash)) {
        geometry = ape::world::CreateGeomInstance(def, false);
    }
    if (geometry) {
        geometry->SetVisible(true, true);
        geometryLength = geometry->GetDef()->GetBounds().max.y;
    }
}

// @func 0x00399DA8 Laser::StartPointScripts
void Laser::StartPointScripts(const char* const scriptNames[2])
{
    for (int i = 0; i < 2; ++i) {
        LaserEndpoint& p = points[i];
        if (p.script) {
            ReleaseScript(p.script);
            p.script = nullptr;
            p.scriptObject = nullptr;
        }
        // NOTE: both end points fall back to the first default script; the
        // second default (Entity.Laser.DefaultDirScriptPt2) is never read.
        const char* name = (scriptNames[i] && *scriptNames[i]) ? scriptNames[i] : g_laserDefaultDirScriptPt1.Get();
        if (!name || !*name)
            continue;
        ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0);
        ape::ApeAnimScript* source = library ? library->FindScript(ape::HashNameNoCase(name)) : nullptr;
        if (!source)
            continue;
        auto* script = new ape::ApeAnimScriptInstance(source);
        script->SetRemoveWhenFinished(false);
        script->Update(kFirstScriptStep);
        script->SetState(kScript_PointStart);
        ape::ApeAnimScriptVar* var = script->FindVar(kScriptVar_Object);
        if (var && var->GetType() == ape::AnimScriptVarType::Object) {
            auto* objectVar = static_cast<ape::ApeAnimScriptObjectVar*>(var);
            if (ape::world::ApeObj* object = ScriptVarObject(objectVar))
                object->SetLocalTransform(p.transform);
            p.scriptObject = objectVar;
        }
        p.script = script;
    }
}

// @func 0x003998BC Laser::ApplyBeam
void Laser::ApplyBeam()
{
    if (!geometry)
        return;
    geometry->SetLocalTransform(beam);
    const ape::Vec3& scale = geometry->GetScale();
    if (scale.x != beamScale.x || scale.y != beamScale.y || scale.z != beamScale.z)
        geometry->SetScale(beamScale, false);
    // The loop sound follows the beam.
    audio::SoundParams params;
    std::copy(&beam.translation.x, &beam.translation.x + 3, params.position);
    params.flags |= audio::kPlay_Positional;
    audio::UpdateVoiceParams(voice, &params);
}

void Laser::UpdateBeam()
{
    const ape::Vec3& a = points[0].transform.translation;
    const ape::Vec3& b = points[1].transform.translation;
    ape::Vec3 dir{b.x - a.x, b.y - a.y, b.z - a.z, 0.0f};
    // NOTE: a degenerate beam keeps the squared length (console behaviour).
    float length = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
    if (length >= 1e-05f) {
        length = std::sqrt(length);
        const float inv = 1.0f / length;
        dir = {dir.x * inv, dir.y * inv, dir.z * inv, 0.0f};
    }
    ComputeLaserBeamFrame(length, geometryLength, beam, beamScale, a, dir);
}

// ===========================================================================
// Laser group

// @func 0x00398ED0 LaserGroup::LaserGroup
LaserGroup::LaserGroup()
{
    bounds.min = {FLT_MAX, FLT_MAX, FLT_MAX, 0.0f};
    bounds.max = {-FLT_MAX, -FLT_MAX, -FLT_MAX, 0.0f};
}

Laser* LaserGroup::FindLaser(uint32_t nameHash)
{
    return g_laserManager ? g_laserManager->LaserAt(*lasers.Find(nameHash)) : nullptr;
}

// @func 0x00398FF8 LaserGroup::AddNavObstacle
void LaserGroup::AddNavObstacle()
{
    if (!setting || !setting->Value(sai_params::GroupNavObstacle).b || !(bounds.min.x < FLT_MAX))
        return;
    levels::NavManager* nav = levels::GetNavManager();
    if (!nav)
        return;
    levels::NavObstacleDesc desc;
    ape::Vec3 center;
    ape::AabbCenter(bounds, center);
    ape::Matrix34FromTranslation(desc.transform, center);
    desc.extents = {bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y, bounds.max.z - bounds.min.z, 0.0f};
    desc.name = "laser";
    desc.mask = 0xFFFF;
    navObstacle = levels::AddNavObstacle(*nav, desc);
}

// @func 0x003991A0 LaserGroup::FinishBounds
void LaserGroup::FinishBounds()
{
    ape::Vec3& lo = bounds.min;
    ape::Vec3& hi = bounds.max;
    const bool tiny = std::fabs(lo.x - hi.x) < 1e-05f && std::fabs(lo.y - hi.y) < 1e-05f &&
                      std::fabs(lo.z - hi.z) < 1e-05f;
    if (tiny || lo.x == hi.x || lo.y == hi.y || lo.z == hi.z) {
        lo = {lo.x - 0.005f, lo.y - 0.005f, lo.z - 0.005f, lo.pad};
        hi = {hi.x + 0.005f, hi.y + 0.005f, hi.z + 0.005f, hi.pad};
    }
    ape::SphereFromAabb(sphere, bounds);
    AddNavObstacle();
}

// @func 0x00399758 LaserGroup::SetEnabled
void LaserGroup::SetEnabled(bool enabled, bool force, bool fromTrigger)
{
    if (!force && ((flags & kFlag_Enabled) != 0) == enabled)
        return;
    flags = enabled ? (flags | kFlag_Enabled) : (flags & ~kFlag_Enabled);
    for (uint16_t i = 0; i < lasers.Count(); ++i)
        if (Laser* laser = g_laserManager->LaserAt(lasers.Data()[i].value))
            laser->SetEnabled(enabled, force, fromTrigger);
    if (setting && setting->Value(sai_params::GroupNavObstacle).b) {
        if (levels::NavManager* nav = levels::GetNavManager())
            levels::RemoveNavObstacle(*nav, navObstacle);
        navObstacle = nullptr;
    }
    if (flags & kFlag_Enabled)
        AddNavObstacle();
}

// @func 0x0039BC48 LaserGroup::Start
void LaserGroup::Start()
{
    for (uint16_t i = 0; i < lasers.Count(); ++i) {
        Laser* laser = g_laserManager->LaserAt(lasers.Data()[i].value);
        if (!laser)
            continue;
        laser->flickerDelay = 0.0f;
        laser->flickerTime = 0.0f;
        laser->flickerToggle = 0.0f;
        laser->flags &= ~(Laser::kFlag_80000000 | Laser::kFlag_Triggered);
        switch (laser->setting->def->GetTypeHash()) {
        case kLaserSetting_Spline:
            LaserSetupSpline(*laser, laser->setting, laser->point);
            break;
        case kLaserSetting_Anchor:
            LaserSetupAnchor(*laser, laser->setting, laser->point);
            break;
        case kLaserSetting_Fixed:
            LaserSetupFixed(*laser, laser->setting, laser->point);
            break;
        default:
            break;
        }
    }
    if (!setting) {
        SetEnabled(true, true, false);
        return;
    }
    const char* triggerName = setting->Value(sai_params::GroupActivationTrigger).str;
    if (triggerName && *triggerName) {
        if (entity::Entity* found = entity::FindEntity(ape::HashNameNoCase(triggerName)))
            trigger = (found->typeBits[0] & kTriggerTypeBit) ? found : nullptr;
    }
    SetEnabled(setting->Value(sai_params::GroupStartEnabled).b, true, false);
}

// @func 0x0039BEFC LaserGroup::ResetLasers
// NOTE: the console repeats the pass once per laser; one pass does the same.
void LaserGroup::ResetLasers()
{
    for (uint16_t i = 0; i < lasers.Count(); ++i)
        if (Laser* laser = g_laserManager->LaserAt(lasers.Data()[i].value))
            laser->Reset();
}

// ===========================================================================
// Laser field

// @func 0x0039CB9C LaserField::LaserField
// NOTE: the colour starts as the engine's transparent entry (0x01164CA4).
LaserField::LaserField() = default;

// @func 0x0039FEBC LaserField::Name
uint32_t LaserField::Name() const
{
    return point ? point->GetNameHash() : 0;
}

// @func 0x0039CD68 LaserField::Release
void LaserField::Release()
{
    if (point)
        TagObject(point, kLaserFieldObjectTag, nullptr);
    triangles.Clear();
    altTriangles.Clear();
    damagePhantom = nullptr;
    fxPhantom = nullptr;
    if (lifetimeScript) {
        ReleaseScript(lifetimeScript);
        lifetimeScript = nullptr;
    }
    for (MaterialSet& set : materialSets) {
        for (uint32_t i = 0; i < set.count; ++i) {
            if (set.materials[i]) {
                set.materials[i]->Release();
                set.materials[i] = nullptr;
            }
        }
        set.count = 0;
    }
    for (ape::world::ApeObj* outline : outlines)
        if (outline)
            outline->Release();
    outlines.Clear();
    for (entity::Entity* joint : joints)
        if (joint)
            joint->Release(true);
    joints.Clear();
}

// @func 0x0039CF9C LaserField::SetShown
void LaserField::SetShown(bool shown)
{
    flags = shown ? (flags | kFlag_Shown) : (flags & ~kFlag_Shown);
    for (ape::world::ApeObj* outline : outlines)
        if (outline)
            outline->SetVisible(shown, true);
}

// @func 0x0039D054 LaserField::Start
void LaserField::Start()
{
    flags |= kFlag_Started;
    if (initType != 1)
        return;
    // A flickering field comes up hidden and flickers in.
    flags &= ~kFlag_Shown;
    for (ape::world::ApeObj* outline : outlines)
        if (outline)
            outline->SetVisible(false, true);
    for (entity::Entity* joint : joints)
        if (ape::ApeAnimScriptInstance* script = EntityScript(joint))
            script->SetStateAndUpdate(kJoint_FlickerStart);
    if (lifetimeScript)
        lifetimeScript->SetStateAndUpdate(kLifetime_FlickerStart);
    flickerDelay = g_laserFlickerDelayTimeMax.Get();
    flickerTime = g_laserFlickerTimeMax.Get();
}

// @func 0x0039D1D4 LaserField::SetActive
void LaserField::SetActive(bool active)
{
    if (damagePhantom)
        LaserPhantomSetEnabled(damagePhantom, active);
    if (fxPhantom)
        LaserPhantomSetEnabled(fxPhantom, active);
    if (lifetimeScript)
        lifetimeScript->SetStateAndUpdate(active ? kLifetime_On : kLifetime_Off);
    SetShown(active);
}

// @func 0x0039D32C LaserField::SetEnabled
void LaserField::SetEnabled(bool enabled, bool force, bool applyNow)
{
    const bool wasEnabled = (flags & kFlag_Enabled) != 0;
    if (!force && wasEnabled == enabled)
        return;
    // Switching also forgets the trigger and start state.
    flags &= ~(kFlag_Enabled | kFlag_Occupied | kFlag_Started | kFlag_Flickering);
    if (enabled)
        flags |= kFlag_Enabled;
    if (!enabled) {
        const uint32_t jointState = wasEnabled == enabled ? kJoint_DisabledAgain : kJoint_Disabled;
        if (wasEnabled == enabled || initType != 1) {
            for (entity::Entity* joint : joints)
                if (ape::ApeAnimScriptInstance* script = EntityScript(joint))
                    script->SetStateAndUpdate(jointState);
        }
    }
    if (trigger && !applyNow) {
        SetActive(false);
        return;
    }
    if (initType == 1) {
        SetActive(false);
        if (!(flags & kFlag_Enabled) && wasEnabled != enabled) {
            // Switched off: show the field and flicker it out.
            SetShown(true);
            flags |= kFlag_Flickering;
            flickerDelay = g_laserFlickerDelayTimeMax.Get();
            flickerTime = g_laserFlickerTimeMax.Get();
        }
    } else {
        SetActive((flags & kFlag_Enabled) != 0);
    }
    if (flags & kFlag_Enabled)
        Start();
}

// @func 0x0039FEE0 LaserField::SetOutline
void LaserField::SetOutline(const ape::ApeTArray<ape::Vec3>* outline)
{
    altTriangles.Clear();
    if (outline && outline->Count() != 0)
        TriangulatePolygonXZ(*outline, altTriangles);
}

// @func 0x0039D620 LaserField::SpawnJoint
void LaserField::SpawnJoint(entity::EntityDef* def, const ape::Vec3& position)
{
    if (!def)
        return;
    entity::EntityPlacement placement(nullptr, def);
    ape::Matrix34FromTranslation(placement.transform, position);
    entity::Entity* joint = entity::SpawnFromDef(def, placement);
    if (!joint)
        return;
    if (ape::ApeAnimScriptInstance* script = EntityScript(joint))
        script->SetStateAndUpdate(initType == 1 ? kJoint_StartOff : kJoint_StartOn);
    joints.PushBack(joint);
}

// @func 0x0039FF34 LaserField::SetScriptState
void LaserField::SetScriptState(uint32_t state)
{
    if (lifetimeScript)
        lifetimeScript->SetState(state);
    if (state == 0)
        return;
    for (entity::Entity* joint : joints)
        if (ape::ApeAnimScriptInstance* script = EntityScript(joint))
            script->SetStateAndUpdate(state);
}

// @func 0x0039C1C8 LaserUpdate
bool LaserUpdate(Laser& laser, float dt)
{
    auto showPoints = [&laser](bool show) {
        for (LaserEndpoint& p : laser.points) {
            if (!p.script || !p.scriptObject)
                continue;
            if (ape::world::ApeObj* object = ScriptVarObject(p.scriptObject))
                object->SetVisible(show, true);
        }
    };

    bool moved = false;
    if (laser.initType == Laser::kInit_Flicker && laser.flickerTime > 0.0f) {
        laser.flickerDelay -= dt;
        if (laser.flickerDelay <= 0.0f) {
            laser.flickerDelay = 0.0f;
            laser.flickerTime -= dt;
            laser.flickerToggle -= dt;
            if (laser.flickerTime <= 0.0f) {
                // Flicker over: the beam takes the state it was switched to.
                laser.flickerTime = 0.0f;
                laser.flickerToggle = 0.0f;
                const bool off = (laser.flags & Laser::kFlag_80000000) != 0;
                laser.flags = off ? (laser.flags & ~Laser::kFlag_Visible) : (laser.flags | Laser::kFlag_Visible);
                if (laser.geometry)
                    laser.geometry->SetVisible(!off, true);
                showPoints((laser.flags & Laser::kFlag_ShowPoints) != 0 || !off);
                if (audio::SoundNameHasDef(laser.sound)) {
                    audio::StopVoice(laser.voice, true);
                    laser.voice = 0;
                    if (!off)
                        laser.voice = entity::PlayEntitySound(laser.sound, &laser.beam.translation, nullptr);
                }
            } else if (laser.flickerToggle <= 0.0f) {
                const bool visible = !(laser.flags & Laser::kFlag_Visible);
                laser.flags = visible ? (laser.flags | Laser::kFlag_Visible) : (laser.flags & ~Laser::kFlag_Visible);
                laser.flickerToggle = ape::RandomRange(g_laserFlickerMinToggleTime.Get(),
                                                       g_laserFlickerMaxToggleTime.Get(), ape::g_gameRandom);
                if (laser.geometry)
                    laser.geometry->SetVisible(visible, true);
                showPoints((laser.flags & Laser::kFlag_ShowPoints) != 0 || visible);
            }
        }
        moved = true;
    }

    if (!g_laserAlwaysUpdate.Get() && !(laser.flags & Laser::kFlag_Enabled) && !moved)
        return moved;
    for (LaserEndpoint& p : laser.points) {
        const uint32_t moveType = p.flags >> LaserEndpoint::kMoveTypeShift;
        const bool splineMoves = p.spline && ((p.flags & LaserEndpoint::kMoveable) ||
                                              ((moveType == 1 || moveType == 2) && p.speed > 0.0f));
        if (!p.object && !splineMoves)
            continue;
        if (!p.object) {
            // Type 1 wraps around the spline, the other types turn round at its ends.
            const float direction = (p.flags & LaserEndpoint::kReverse) ? -1.0f : 1.0f;
            const float pos = dt * p.speed * direction + p.splinePos;
            const float whole = std::trunc(pos);
            p.splinePos = pos;
            if (moveType == 1) {
                if (pos > 1.0f)
                    p.splinePos = pos - whole;
                else if (pos < 0.0f)
                    p.splinePos = (pos - whole) + 1.0f;
            } else if (pos > 1.0f) {
                p.splinePos = 1.0f - (pos - whole);
                p.flags |= LaserEndpoint::kReverse;
            } else if (pos < 0.0f) {
                p.splinePos = whole - pos;
                p.flags &= ~LaserEndpoint::kReverse;
            }
        } else {
            LaserGroup* group = laser.group;
            ape::AabbAddPoint(group->bounds, p.object->GetWorld().translation);
            ape::SphereFromAabb(group->sphere, group->bounds);
        }
        if (!(laser.flags & Laser::kFlag_Visible) && !moved)
            continue;
        moved = true;
        if (p.object) {
            p.transform = p.object->GetWorld();
        } else if (p.spline) {
            const bool reverse = (p.flags & LaserEndpoint::kReverse) != 0;
            p.splineSegment = p.spline->EvaluatePosition(p.splinePos, p.transform.translation,
                                                         uint32_t(p.splineSegment), reverse);
        }
        if (p.script && p.scriptObject)
            if (ape::world::ApeObj* object = ScriptVarObject(p.scriptObject))
                object->SetLocalTransform(p.transform);
    }
    return moved;
}

// @func 0x0039FBD8 LaserFieldUpdate
// Flickering fields: after the delay the outline blinks at random intervals
// until the flicker time is over, then the field takes its final state.
void LaserFieldUpdate(LaserField& field, float dt)
{
    if (field.initType != 1 || !(field.flickerTime > 0.0f))
        return;
    field.flickerDelay -= dt;
    if (field.flickerDelay <= 0.0f) {
        field.flickerDelay = 0.0f;
        if (field.lifetimeScript)
            field.lifetimeScript->SetStateAndUpdate(kLifetime_FlickerDelayOver);
    }
    if (field.flickerDelay > 0.0f)
        return;
    field.flickerTime -= dt;
    field.field_160 -= dt;
    if (field.flickerTime <= 0.0f) {
        field.flickerDelay = 0.0f;
        field.flickerTime = 0.0f;
        field.field_160 = 0.0f;
        if (field.lifetimeScript)
            field.lifetimeScript->SetStateAndUpdate(kLifetime_FlickerOver);
        // A field flickering out ends switched off.
        const bool flickeringOut = (field.flags & LaserField::kFlag_Flickering) != 0;
        field.SetActive(!flickeringOut);
        if (flickeringOut) {
            for (entity::Entity* joint : field.joints)
                if (ape::ApeAnimScriptInstance* script = EntityScript(joint))
                    script->SetStateAndUpdate(kJoint_Disabled);
        }
    } else if (field.field_160 <= 0.0f) {
        const bool shown = !(field.flags & LaserField::kFlag_Shown);
        field.flags = shown ? (field.flags | LaserField::kFlag_Shown) : (field.flags & ~LaserField::kFlag_Shown);
        field.field_160 = ape::RandomRange(g_laserFlickerMinToggleTime.Get(), g_laserFlickerMaxToggleTime.Get(),
                                           ape::g_gameRandom);
        for (ape::world::ApeObj* outline : field.outlines)
            if (outline)
                outline->SetVisible(shown, true);
    }
}

// ===========================================================================
// Manager

LaserManager* GetLaserManager() { return g_laserManager; }

// @func 0x003A0010 LaserManager::LaserManager
LaserManager::LaserManager()
{
    groups.Init(kMaxGroups, nullptr, ape::GetDefaultAllocator());
    lasers.Init(kMaxLasers, nullptr, ape::GetDefaultAllocator());
    fields.Init(kMaxFields, nullptr, ape::GetDefaultAllocator());
    g_laserManager = this;
}

// @func 0x003A01E4 LaserManager::~LaserManager
LaserManager::~LaserManager()
{
    g_laserManager = nullptr;
}

LaserGroup* LaserManager::FindGroup(uint32_t nameHash)
{
    const int16_t index = *groupNames.Find(nameHash);
    return index < 0 ? nullptr : &groups[size_t(index)];
}

Laser* LaserManager::FindLaser(uint32_t nameHash)
{
    for (uint16_t i = 0; i < groups.Used(); ++i)
        if (Laser* laser = groups[i].FindLaser(nameHash))
            return laser;
    return nullptr;
}

LaserField* LaserManager::FindField(uint32_t nameHash)
{
    for (uint16_t i = 0; i < fields.Used(); ++i)
        if (fields[i].Name() == nameHash)
            return &fields[i];
    return nullptr;
}

// @func 0x003A0380 LaserManager::StartLevel
void LaserManager::StartLevel()
{
    for (uint16_t i = 0; i < groups.Used(); ++i) {
        groups[i].Start();
        groups[i].FinishBounds();
    }
    for (uint16_t i = 0; i < fields.Used(); ++i)
        LaserFieldSetup(fields[i]);
}

// @func 0x003A0470 LaserManager::Update
void LaserManager::Update(float dt)
{
    const bool always = g_laserAlwaysUpdate.Get();
    for (uint16_t i = 0; i < groups.Used(); ++i) {
        LaserGroup& group = groups[i];
        if (group.trigger)
            group.SetEnabled(always || entity::TriggerOccupantCount(group.trigger) != 0, false, true);
        if (!always && !(group.flags & LaserGroup::kFlag_Enabled))
            continue;
        const bool inView = g_game && g_game->mainView && SphereInFrustum(g_game->mainView->frustum, group.sphere);
        group.flags = inView ? (group.flags | LaserGroup::kFlag_InView) : (group.flags & ~LaserGroup::kFlag_InView);
        for (uint16_t j = 0; j < group.lasers.Count(); ++j) {
            Laser* laser = LaserAt(group.lasers.Data()[j].value);
            if (!laser || laser->initType == Laser::kInit_Flicker)
                continue;
            laser->flags = inView ? (laser->flags | Laser::kFlag_Visible) : (laser->flags & ~Laser::kFlag_Visible);
        }
    }

    for (uint16_t i = 0; i < fields.Used(); ++i) {
        LaserField& field = fields[i];
        if ((field.flags & LaserField::kFlag_Enabled) && field.trigger) {
            const bool occupied = entity::TriggerOccupantCount(field.trigger) != 0;
            if (!(field.flags & (LaserField::kFlag_Started | LaserField::kFlag_Occupied)) && occupied)
                field.Start();
            field.flags = occupied ? (field.flags | LaserField::kFlag_Occupied)
                                   : (field.flags & ~LaserField::kFlag_Occupied);
            if (field.initType != 1)
                field.SetActive(occupied);
        }
        LaserFieldUpdate(field, dt);
    }

    if (lasers.Used() == 0 || !(dt > 0.0f))
        return;
    updated.Clear();
    for (uint16_t i = 0; i < lasers.Used(); ++i)
        if (LaserUpdate(lasers[i], dt))
            updated.PushBack(&lasers[i]);
    if (updated.Count() != 0)
        UpdateBeams();
}

// @func 0x0039C8F0 LaserManager::UpdateBeams
// NOTE: the console copies the lasers in batches of 256 to a scratch buffer
// (job style) and back; the beams are computed in place here.
void LaserManager::UpdateBeams()
{
    for (Laser* laser : updated)
        laser->UpdateBeam();
}

// @func 0x003A0924 LaserManager::ApplyBeams
void LaserManager::ApplyBeams()
{
    for (Laser* laser : updated)
        laser->ApplyBeam();
}

// @func 0x003A13C8 LaserManager::UpdateFieldMaterials
void LaserManager::UpdateFieldMaterials()
{
    for (uint16_t i = 0; i < fields.Used(); ++i) {
        LaserField& field = fields[i];
        if (!(field.flags & LaserField::kFlag_Shown))
            continue;
        const ape::ApeTArray<ape::Vec3>& points = field.altTriangles.Count() == 0 ? field.triangles : field.altTriangles;
        for (LaserField::MaterialSet& set : field.materialSets)
            LaserFieldColorMaterials(points, field.color, set);
    }
}

// @func 0x003A1500 LaserManager::Unload
void LaserManager::Unload()
{
    for (uint16_t i = 0; i < lasers.Used(); ++i) {
        Laser& laser = lasers[i];
        if (laser.point)
            TagObject(laser.point, kLaserObjectTag, nullptr);
        if (laser.geometry) {
            laser.geometry->Release();
            laser.geometry = nullptr;
        }
        for (LaserEndpoint& p : laser.points) {
            if (p.script) {
                ReleaseScript(p.script);
                p.script = nullptr;
                p.scriptObject = nullptr;
            }
        }
        audio::StopVoice(laser.voice, true);
        laser.voice = 0;
        laser.navObstacle = nullptr;   // NOTE: the NavPower handle is dropped (0x00638498)
    }
    for (uint16_t i = 0; i < fields.Used(); ++i) {
        fields[i].Release();
        fields[i].~LaserField();
    }
    for (uint16_t i = 0; i < groups.Used(); ++i)
        groups[i].~LaserGroup();
    groups.SetUsed(0);
    lasers.SetUsed(0);
    fields.SetUsed(0);
    groupNames.Clear();
}

// @func 0x00755CB4 LaserManager::QueueBeamQuery
void LaserManager::QueueBeamQuery(void* user,
                                  void (*callback)(void* user, const ape::Vec3& start, const ape::Vec3& end))
{
    beamQueries.Add({user, callback});
}

// @func 0x003A11A8 LaserManager::DispatchBeamQueries
void LaserManager::DispatchBeamQueries()
{
    if (lasers.Used() == 0 && groups.Used() == 0)
        return;
    for (uint8_t i = 0; i < g_game->localPlayerCount; ++i)
        LaserTestCharacter(*this, g_game->players[i].character);
    const bool always = g_laserAlwaysUpdate.Get();
    for (const BeamQuery& query : beamQueries) {
        for (uint16_t g = 0; g < groups.Used(); ++g) {
            LaserGroup& group = groups[g];
            const uint32_t live = LaserGroup::kFlag_Enabled | LaserGroup::kFlag_InView;
            if (!always && (group.flags & live) != live)
                continue;
            for (uint16_t j = 0; j < group.lasers.Count(); ++j) {
                Laser& laser = lasers[size_t(group.lasers.Data()[j].value)];
                if (always || (laser.flags & Laser::kFlag_Enabled))
                    query.callback(query.user, laser.points[0].transform.translation,
                                   laser.points[1].transform.translation);
            }
        }
    }
    beamQueries.Clear();
}

// @func 0x003A1808 UnloadLasers
void UnloadLasers()
{
    if (g_laserManager)
        g_laserManager->Unload();
}

// @func 0x003A187C LaserManager::FindOrAddGroup
LaserGroup* LaserManager::FindOrAddGroup(uint32_t nameHash, ape::world::ApeObj* point)
{
    (void)point;   // named in the "out of group slots" warning
    if (nameHash)
        if (LaserGroup* group = FindGroup(nameHash))
            return group;
    const int16_t index = AllocSlot(groups);
    if (index < 0)
        return nullptr;
    groupNames.Add(nameHash, index);
    return new (&groups[size_t(index)]) LaserGroup();
}

// @func 0x003A1BFC LaserManager::AddLaser
void LaserManager::AddLaser(LaserGroup* group, ape::world::ApeObj* point, ape::setting::Setting* setting)
{
    if (!group)
        return;
    const uint32_t name = ObjectName(point);
    const int16_t index = AllocSlot(lasers);
    // NOTE: the console goes on with an invalid slot when the pool is full;
    // the callers check for room first.
    if (index < 0)
        return;
    Laser* laser = new (&lasers[size_t(index)]) Laser();
    laser->setting = setting;
    laser->point = point;
    laser->group = group;
    if (point)
        TagObject(point, kLaserObjectTag, laser);
    group->lasers.Add(name, index);
}

// @func 0x003A1DC4 LaserManager::AddLaserForPoint
void LaserManager::AddLaserForPoint(ape::world::ApeObj* point, ape::setting::Setting* setting)
{
    if (!point || !point->GetParent())
        return;
    ape::world::ApeObj* parent = point->GetParent();
    if (const uint32_t name = ObjectName(point)) {
        for (uint16_t i = 0; i < groups.Used(); ++i) {
            if (groups[i].FindLaser(name))
                return;   // "Duplicate laser found!"
        }
    }
    if (lasers.Used() >= lasers.Capacity())
        return;   // "Ran out of laser slots"
    if (LaserGroup* group = FindOrAddGroup(ObjectName(parent), parent))
        AddLaser(group, point, setting);
}

// @func 0x003A20F8 LaserManager::AddField
void LaserManager::AddField(ape::world::ApeObj* point, ape::setting::Setting* setting)
{
    if (!point)
        return;
    if (const uint32_t name = point->GetNameHash()) {
        for (uint16_t i = 0; i < fields.Used(); ++i)
            if (fields[i].Name() == name)
                return;   // "Duplicate laser field found!"
    }
    const int16_t index = AllocSlot(fields);
    if (index < 0)
        return;   // "Ran out of laser field slots"
    LaserField* field = new (&fields[size_t(index)]) LaserField();
    field->point = point;
    ape::world::ApeObj* child = point->GetFirstChild();
    if (child && child->GetType() == ape::world::kObjType_SplineInstance)
        field->outlineSpline = child;
    if (setting->def->GetTypeHash() == kLaserSetting_Field)
        field->setting = setting;
    TagObject(point, kLaserFieldObjectTag, field);
}

namespace {

// Deferred halves of the associations: the point instances exist now.
// @func 0x003A1A84 CreateLaserGroup
void CreateLaserGroup(void* settingPtr, uint32_t objectName)
{
    auto* setting = static_cast<ape::setting::Setting*>(settingPtr);
    ape::world::ApeObj* point = FindPoint(objectName);
    if (!point || !g_laserManager)
        return;   // "Fail to find the associate object (%s) from the scene"
    LaserGroup* group = g_laserManager->FindOrAddGroup(ObjectName(point), point);
    if (group && setting->def->GetTypeHash() == kLaserSetting_Group)
        group->setting = setting;
}

// @func 0x003A200C CreateLaser
void CreateLaser(void* settingPtr, uint32_t objectName)
{
    ape::world::ApeObj* point = FindPoint(objectName);
    if (point && g_laserManager)
        g_laserManager->AddLaserForPoint(point, static_cast<ape::setting::Setting*>(settingPtr));
}

// @func 0x003A233C CreateLaserField
void CreateLaserField(void* settingPtr, uint32_t objectName)
{
    ape::world::ApeObj* point = FindPoint(objectName);
    if (point && g_laserManager)
        g_laserManager->AddField(point, static_cast<ape::setting::Setting*>(settingPtr));
}

using DeferredCallback = void (*)(void*, uint32_t);

void QueueAssociation(ape::setting::Setting* setting, const char* objectName, DeferredCallback callback)
{
    if (!objectName)
        return;
    entity::QueueDeferredEvent(setting, ape::HashNameNoCase(objectName), reinterpret_cast<uintptr_t>(callback));
}

// The laser settings reach the manager through the association hooks.
struct InstallAssociations {
    InstallAssociations()
    {
        g_saiAssociationHooks.laserGroup = &AssociateLaserGroup;
        g_saiAssociationHooks.laser = &AssociateLaser;
        g_saiAssociationHooks.laserField = &AssociateLaserField;
    }
} s_installAssociations;

} // namespace

// @func 0x003A1828 AssociateLaserGroup
void AssociateLaserGroup(ape::setting::Setting* setting, const char* objectName, bool reload)
{
    (void)reload;
    QueueAssociation(setting, objectName, &CreateLaserGroup);
}

// @func 0x003A1BA8 AssociateLaser
void AssociateLaser(ape::setting::Setting* setting, const char* objectName, bool reload)
{
    (void)reload;
    QueueAssociation(setting, objectName, &CreateLaser);
}

// @func 0x003A20A4 AssociateLaserField
void AssociateLaserField(ape::setting::Setting* setting, const char* objectName, bool reload)
{
    (void)reload;
    QueueAssociation(setting, objectName, &CreateLaserField);
}

// ===========================================================================
// Hooks into other modules

// The field's damage and FX triggers are switched with the field.
void LaserPhantomSetEnabled(void* phantom, bool enabled)
{
    if (phantom)
        static_cast<objects::TriggerBase*>(phantom)->SetEnabled(enabled);
}

// @func 0x003A09C0 LaserTestCharacter
void LaserTestCharacter(LaserManager& manager, entity::Entity* character)
{
    constexpr uint32_t kTypeBit_Character = 1;
    constexpr uint32_t kTypeBit_Vehicle = 74;          // NOTE: type word +0xC8 bit 0x400
    // Hit reactions by LaserDamageType (table 0x00F65800).
    constexpr uint32_t kDamageReactions[2] = {ape::NameHash("Fire") /* fire */, ape::NameHash("Electric") /* electric */};
    constexpr float kMinBeamLength = 0.001f;

    if (!character || !character->HasTypeBit(kTypeBit_Character))
        return;

    // The character as a vertical cylinder: slot 72 gives its half size,
    // slot 73 the offset of its base. NOTE: the port names the two slots
    // GetUpVector / GetSideVector.
    const ape::Vec3 halfSize = character->GetUpVector();
    const ape::Vec3 baseOffset = character->GetSideVector();
    const float* scale = (character->HasTypeBit(kTypeBit_Vehicle) ? g_laserVehicleCylinderScale
                                                                  : g_laserPlayerCylinderScale).Get();
    const float halfHeight = halfSize.y * scale[1];

    const ape::Matrix34& frame = character->transform;
    ape::Vec3 base{};
    ape::Matrix34TransformPoint(base, baseOffset, frame);
    const ape::Vec3& up = frame.yAxis;
    const ape::Vec3 top{base.x + up.x * halfHeight * 2.0f, base.y + up.y * halfHeight * 2.0f,
                        base.z + up.z * halfHeight * 2.0f, 0.0f};

    // World box and sphere of the cylinder.
    ape::Matrix34 boxFrame = frame;
    boxFrame.translation = {base.x + up.x * halfHeight, base.y + up.y * halfHeight,
                            base.z + up.z * halfHeight, frame.translation.pad};
    ape::Aabb box{{-halfSize.x, -halfHeight, -halfSize.z, 0.0f}, {halfSize.x, halfHeight, halfSize.z, 0.0f}};
    ape::AabbTransformInPlace(box, boxFrame);
    const float radius = std::sqrt(halfSize.x * halfSize.x + halfSize.z * halfSize.z) * scale[0];
    ape::Sphere sphere{};
    ape::SphereFromAabb(sphere, box);

    const bool always = g_laserAlwaysUpdate.Get();
    for (uint16_t g = 0; g < manager.groups.Used(); ++g) {
        LaserGroup& group = manager.groups[g];
        if (!always && (!(group.flags & LaserGroup::kFlag_Enabled) || !(group.flags & LaserGroup::kFlag_InView)))
            continue;
        const float dx = group.sphere.x - sphere.x, dy = group.sphere.y - sphere.y, dz = group.sphere.z - sphere.z;
        const float reach = group.sphere.w + sphere.w;
        if (dx * dx + dy * dy + dz * dz >= reach * reach || !ape::AabbOverlaps(group.bounds, box))
            continue;
        auto* entries = group.lasers.Data();
        for (uint32_t e = 0; e < group.lasers.Count(); ++e) {
            Laser* laser = manager.LaserAt(entries[e].value);
            if (!laser)
                continue;
            if (!always && !(laser->flags & Laser::kFlag_Enabled))
                continue;
            if (!(laser->flags & Laser::kFlag_Visible))
                continue;
            const ape::Vec3& start = laser->points[0].transform.translation;
            const ape::Vec3& end = laser->points[1].transform.translation;
            if (!SegmentsWithin(radius, start, end, base, top))
                continue;

            // Pushed sideways off the beam, horizontally, on the character's side.
            const float bx = end.x - start.x, bz = end.z - start.z;
            const float length = std::sqrt(bx * bx + bz * bz);
            ape::Vec3 push{0.0f, 0.0f, 0.0f, 0.0f};   // NOTE: console constant 0x01164B40 for a vertical beam
            if (length > kMinBeamLength) {
                push = {bz / length, 0.0f, -bx / length, 0.0f};
                const ape::Vec3& at = character->transform.translation;
                const float side = (at.x - start.x) * push.x + (at.y - start.y) * push.y + (at.z - start.z) * push.z;
                if (side < 0.0f)
                    push = {-push.x, -push.y, -push.z, 0.0f};
            }
            entity::EntityHitRecord hit;
            hit.SetKnockback(nullptr, kDamageReactions[laser->damageType & 1], 0x80, false, push,
                             laser->damageAmount, 0.0f);
            static_cast<entity::ScriptedEntity*>(character)->OnHitCategory3(hit);
            return;
        }
    }
}

agl::AglDrawList* LaserWorldDrawList() { return g_game && g_game->frameRing ? g_game->frameRing->current : nullptr; }

// @func 0x0039F840 LaserFieldColorMaterials
void LaserFieldColorMaterials(const ape::ApeTArray<ape::Vec3>& points, const uint8_t color[4],
                              LaserField::MaterialSet& set)
{
    if (set.count == 0 || points.Count() == 0)
        return;
    // Extent of the triangles in X and Z.
    float minX = 3.4028235e38f, minZ = 3.4028235e38f;
    float maxX = -3.4028235e38f, maxZ = -3.4028235e38f;
    for (const ape::Vec3& p : points) {
        minX = std::min(minX, p.x);
        minZ = std::min(minZ, p.z);
        maxX = std::max(maxX, p.x);
        maxZ = std::max(maxZ, p.z);
    }
    const float uDist = set.uDist > 0.0f ? set.uDist : maxX - minX;
    const float vDist = set.vDist > 0.0f ? set.vDist : maxZ - minZ;

    agl::AglMaterial* first = set.materials[0];
    agl::AglMaterialAnim* anim = first ? first->anim : nullptr;
    agl::AglMaterial* material = first;
    bool animateUVs = true;
    if (anim && set.count > 1) {
        // A flip book: the animation's U offset picks the frame.
        animateUVs = false;
        const float* uv = agl::GetMaterialAnimMatrix(anim);
        material = set.materials[int(uv[8] * float(set.count - 1))];
        if (material != first)
            anim->Update();
    }

    agl::AglDrawList* list = LaserWorldDrawList();
    if (!list)
        return;
    static const ape::Matrix34 kIdentity{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                                         {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};
    list->SetMaterial(material, 0);
    list->SetWorldMatrix(kIdentity, 0);
    agl::AglDrawPrimitive prim;
    list->AllocPrimitive(&prim, 5, points.Count(), 0);   // NOTE: primitive type 5 read as a triangle list
    for (uint32_t i = 0; i < points.Count(); ++i) {
        const ape::Vec3& p = points[i];
        float u = (p.x - minX) / uDist;
        float v = (p.z - minZ) / vDist;
        if (animateUVs && anim) {
            const float* m = agl::GetMaterialAnimMatrix(anim);
            const float su = u * m[0] + v * m[4] + m[8];
            const float sv = u * m[1] + v * m[5] + m[9];
            u = su;
            v = sv;
        }
        agl::AglDrawVertex& vertex = prim.vertices[i];
        vertex.position[0] = p.x;
        vertex.position[1] = p.y;
        vertex.position[2] = p.z;
        for (int c = 0; c < 4; ++c)
            vertex.color[c] = color[c];
        vertex.uv[0] = u;
        vertex.uv[1] = v;
    }
    list->EndPrimitive();
}


// ---------------------------------------------------------------------------
// Set-up from the settings

namespace {

const char* const kInitTypeNames[2] = {"None", "Flicker"};
const char* const kDamageTypeNames[2] = {"Fire", "Electric"};
const char* const kMoveTypeNames[3] = {"Fixed", "Loop", "PingPong"};
const char* const kSpeedTypeNames[3] = {"PercentPerSec", "MeterPerSec", "TimeFromAtoB"};

// Index of an enumerated setting value among its names (0 when unknown).
template <size_t N>
uint32_t EnumIndex(uint32_t value, const char* const (&names)[N])
{
    for (uint32_t i = 0; i < N; ++i)
        if (value == ape::HashNameNoCase(names[i]))
            return i;
    return 0;
}

const char* SettingString(const ape::setting::Setting* setting, const ape::setting::SettingParam& param)
{
    const char* text = setting->Value(param).str;
    return (text && *text) ? text : nullptr;
}

ape::world::ApeSplineInstance* FindSpline(const char* name)
{
    return name ? ape::world::ApeTInstanceList<ape::world::ApeSplineInstance>::Find(ape::HashNameNoCase(name))
                : nullptr;
}

ape::world::ApeObj* FindGeom(const char* name)
{
    return name ? ape::world::FindGeomInstance(ape::HashNameNoCase(name)) : nullptr;
}

bool IsSpline(const ape::world::ApeObj* object)
{
    return object && object->GetType() == ape::world::kObjType_SplineInstance;
}

// Arc length of a spline instance's definition. NOTE: read from definition
// +0x78 on the console, taken to be the spline's length.
float SplineLength(const ape::world::ApeSplineInstance* spline)
{
    return static_cast<const ape::world::ApeSplineDef*>(spline->GetDef())->m_spline.GetLength();
}

// The group's bounds grow by a spline's world box.
void AddSplineBounds(LaserGroup& group, const ape::world::ApeObj* spline)
{
    ape::Aabb box;
    ape::AabbTransform(box, spline->GetDef()->GetBounds(), spline->GetWorld());
    ape::AabbAddBox(group.bounds, box);
    ape::SphereFromAabb(group.sphere, group.bounds);
}

void AddPointBounds(LaserGroup& group, const ape::Vec3& point)
{
    ape::AabbAddPoint(group.bounds, point);
    ape::SphereFromAabb(group.sphere, group.bounds);
}

// The parameters every laser kind starts with.
void ReadCommon(Laser& laser, const ape::setting::Setting* setting, const sai_params::LaserCommonParams& common)
{
    laser.initType = EnumIndex(setting->Value(common.initType).u, kInitTypeNames);
    laser.damageAmount = setting->Value(common.damageAmount).f;
    laser.damageType = g_gadgetLaserForceElectricDamage.Get() ? 1u
                                                               : EnumIndex(setting->Value(common.damageType).u,
                                                                           kDamageTypeNames);
}

// Geometry, point scripts, the first beam placement, the sound and the end
// point display: the common tail of every set-up.
void FinishSetup(Laser& laser, const ape::setting::Setting* setting, const sai_params::LaserCommonParams& common,
                 const char* const scripts[2])
{
    laser.SetGeometry(setting->Value(common.geomDef).str);
    laser.StartPointScripts(scripts);
    if (laser.geometry) {
        laser.UpdateBeam();
        laser.ApplyBeam();
    }
    audio::StopVoice(laser.voice, true);
    laser.voice = 0;
    if (const char* sound = SettingString(setting, common.sound))
        laser.sound = audio::CreateSoundName(ape::HashNameNoCase(sound), 0);
    laser.flags = setting->Value(common.alwaysShowEndPoints).b ? (laser.flags | Laser::kFlag_ShowPoints)
                                                               : (laser.flags & ~Laser::kFlag_ShowPoints);
}

} // namespace

// @func 0x0039B5A0 LaserSetupFixed
// The end points are two objects (the "MoveableObj" geometry instances, else
// the point's first child and its child or sibling), or the two ends of a
// spline (the "MoveableSpline", else the point's first child spline).
void LaserSetupFixed(Laser& laser, ape::setting::Setting* setting, ape::world::ApeObj* point)
{
    using namespace sai_params;
    ReadCommon(laser, setting, LaserFixedCommon);
    ape::world::ApeObj* moveableSpline = FindSpline(SettingString(setting, FixedMoveableSpline));
    ape::world::ApeObj* moveable1 = FindGeom(SettingString(setting, MoveableObj1));
    ape::world::ApeObj* moveable2 = FindGeom(SettingString(setting, MoveableObj2));

    ape::world::ApeObj* first = moveable1;
    ape::world::ApeObj* second = moveable2;
    ape::world::ApeObj* spline = moveableSpline;
    ape::world::ApeObj* child = (moveableSpline && moveable1 && moveable2) ? nullptr : point->GetFirstChild();
    for (; child; child = child->GetNextSibling()) {
        if (IsSpline(child)) {
            spline = child;
            break;
        }
        if (!first) {
            first = child;
            if (!moveable2 && child->GetFirstChild()) {
                second = child->GetFirstChild();
                break;
            }
        } else if (!moveable2) {
            second = child;
            break;
        }
    }

    LaserGroup& group = *laser.group;
    if (!spline) {
        if (first && second) {
            laser.points[0].transform.translation = first->GetWorld().translation;
            laser.points[0].object = moveable1;
            AddPointBounds(group, laser.points[0].transform.translation);
            laser.points[1].transform.translation = second->GetWorld().translation;
            laser.points[1].object = moveable2;
            AddPointBounds(group, laser.points[1].transform.translation);
        }
    } else {
        auto* path = static_cast<ape::world::ApeSplineInstance*>(spline);
        for (int i = 0; i < 2; ++i) {
            LaserEndpoint& p = laser.points[i];
            p.splineSegment = path->EvaluatePosition(float(i), p.transform.translation, uint32_t(p.splineSegment), false);
            p.spline = path;
            p.flags = moveableSpline ? (p.flags | LaserEndpoint::kMoveable) : (p.flags & ~LaserEndpoint::kMoveable);
        }
        AddSplineBounds(group, spline);
    }
    const char* const scripts[2] = {setting->Value(Point1DirScript).str, setting->Value(Point2DirScript).str};
    FinishSetup(laser, setting, LaserFixedCommon, scripts);
}

// @func 0x0039A2B8 LaserSetupSpline
// Each end point runs along its own spline (the "MoveableSpline1/2" spline
// instances, else child splines of the point): start offset with a random
// variance, movement type and a speed (per second as a share of the spline,
// in metres per second, or as the time from one end to the other).
void LaserSetupSpline(Laser& laser, ape::setting::Setting* setting, ape::world::ApeObj* point)
{
    using namespace sai_params;
    ReadCommon(laser, setting, LaserSplineCommon);
    ape::world::ApeObj* moveable[2] = {FindSpline(SettingString(setting, SplineMove1.moveableSpline)),
                                       FindSpline(SettingString(setting, SplineMove2.moveableSpline))};

    // Without both splines named, the first child spline is the first path
    // and the second is its own child spline or the next child spline.
    ape::world::ApeObj* first = moveable[0];
    ape::world::ApeObj* second = moveable[1];
    ape::world::ApeObj* child = (moveable[0] && moveable[1]) ? nullptr : point->GetFirstChild();
    for (; child; child = child->GetNextSibling()) {
        if (!first && IsSpline(child)) {
            first = child;
        } else if (!moveable[1] && IsSpline(child)) {
            second = child;
            break;
        }
        if (first && !moveable[1] && IsSpline(first->GetFirstChild())) {
            second = first->GetFirstChild();
            break;
        }
    }

    if (first && second) {
        ape::world::ApeObj* splines[2] = {first, second};
        const LaserSplineMoveParams* moves[2] = {&SplineMove1, &SplineMove2};
        float offsetJitter = 0.0f;
        float speedJitter = 0.0f;
        for (int i = 0; i < 2; ++i) {
            const LaserSplineMoveParams& move = *moves[i];
            LaserEndpoint& p = laser.points[i];
            auto* path = static_cast<ape::world::ApeSplineInstance*>(splines[i]);

            // The second point reuses the first one's random offset unless
            // it asks for its own.
            if (i == 0 || !setting->Value(UseSplineStartOffsetVariance1).b) {
                const float variance = setting->Value(move.startOffsetVariance).f;
                offsetJitter = ape::RandomRange(-variance, variance, ape::g_gameRandom);
            }
            const float start = ape::Clamp(setting->Value(move.startOffset).f + offsetJitter, 0.0f, 1.0f);
            p.spline = path;
            p.splineSegment = path->EvaluatePosition(start, p.transform.translation, uint32_t(p.splineSegment), false);
            p.flags = moveable[i] ? (p.flags | LaserEndpoint::kMoveable) : (p.flags & ~LaserEndpoint::kMoveable);
            AddSplineBounds(*laser.group, path);
            p.splinePos = start;

            const uint32_t moveType = EnumIndex(setting->Value(move.moveType).u, kMoveTypeNames);
            p.flags = (p.flags & ~(3u << LaserEndpoint::kMoveTypeShift)) | (moveType << LaserEndpoint::kMoveTypeShift);

            if (i == 0 || !setting->Value(UseSplineMoveSpeedVariance1).b) {
                const float variance = setting->Value(move.moveSpeedVariance).f;
                speedJitter = ape::RandomRange(-variance, variance, ape::g_gameRandom);
            }
            const float signedSpeed = setting->Value(move.moveSpeed).f + speedJitter;
            p.flags = signedSpeed < 0.0f ? (p.flags | LaserEndpoint::kReverse) : (p.flags & ~LaserEndpoint::kReverse);
            float speed = std::fabs(signedSpeed);
            const uint32_t speedType = EnumIndex(setting->Value(move.speedType).u, kSpeedTypeNames);
            if (speed > 0.0f) {
                const float length = SplineLength(path);
                if (length > 0.0f) {
                    if (speedType == 1)
                        speed = speed / length;
                    else if (speedType == 2)
                        speed = (length / speed) / length;
                }
            }
            p.speed = speed;
        }
    }
    const char* const scripts[2] = {setting->Value(SplineMove1.dirScript).str, setting->Value(SplineMove2.dirScript).str};
    FinishSetup(laser, setting, LaserSplineCommon, scripts);
}

// @func 0x0039AD48 LaserSetupAnchor
// The first end point sits on an anchor object (the "MoveableAnchorObj"
// geometry instance, else the laser's point); the second runs along a
// spline as in LaserSetupSpline.
void LaserSetupAnchor(Laser& laser, ape::setting::Setting* setting, ape::world::ApeObj* point)
{
    using namespace sai_params;
    ReadCommon(laser, setting, LaserAnchorCommon);
    ape::world::ApeObj* moveableSpline = FindSpline(SettingString(setting, AnchorMove.moveableSpline));
    ape::world::ApeObj* moveableAnchor = FindGeom(SettingString(setting, MoveableAnchorObj));
    ape::world::ApeObj* anchor = moveableAnchor ? moveableAnchor : point;

    ape::world::ApeObj* spline = moveableSpline;
    if (!moveableSpline) {
        for (ape::world::ApeObj* child = point->GetFirstChild(); child; child = child->GetNextSibling()) {
            if (IsSpline(child)) {
                spline = child;
                break;
            }
        }
    }
    if (anchor && spline) {
        LaserGroup& group = *laser.group;
        const float variance = setting->Value(AnchorMove.startOffsetVariance).f;
        const float start = ape::Clamp(
            setting->Value(AnchorMove.startOffset).f + ape::RandomRange(-variance, variance, ape::g_gameRandom), 0.0f,
            1.0f);

        LaserEndpoint& a = laser.points[0];
        a.transform.translation = anchor->GetWorld().translation;
        a.object = moveableAnchor;
        AddPointBounds(group, a.transform.translation);

        LaserEndpoint& b = laser.points[1];
        auto* path = static_cast<ape::world::ApeSplineInstance*>(spline);
        b.splineSegment = path->EvaluatePosition(start, b.transform.translation, uint32_t(b.splineSegment), false);
        b.spline = path;
        b.flags = moveableSpline ? (b.flags | LaserEndpoint::kMoveable) : (b.flags & ~LaserEndpoint::kMoveable);
        AddSplineBounds(group, path);
        b.splinePos = start;
        const uint32_t moveType = EnumIndex(setting->Value(AnchorMove.moveType).u, kMoveTypeNames);
        b.flags = (b.flags & ~(3u << LaserEndpoint::kMoveTypeShift)) | (moveType << LaserEndpoint::kMoveTypeShift);

        const float speedVariance = setting->Value(AnchorMove.moveSpeedVariance).f;
        const float signedSpeed =
            setting->Value(AnchorMove.moveSpeed).f + ape::RandomRange(-speedVariance, speedVariance, ape::g_gameRandom);
        b.flags = signedSpeed < 0.0f ? (b.flags | LaserEndpoint::kReverse) : (b.flags & ~LaserEndpoint::kReverse);
        float speed = std::fabs(signedSpeed);
        const uint32_t speedType = EnumIndex(setting->Value(AnchorMove.speedType).u, kSpeedTypeNames);
        if (speed > 0.0f) {
            const float length = SplineLength(path);
            if (length > 0.0f) {
                if (speedType == 1)
                    speed = speed / length;
                else if (speedType == 2)
                    speed = (length / speed) / length;
            }
        }
        b.speed = speed;
    }
    const char* const scripts[2] = {setting->Value(PointAnchorDirScript).str, setting->Value(AnchorMove.dirScript).str};
    FinishSetup(laser, setting, LaserAnchorCommon, scripts);
}

// @func 0x0039F3D8 LaserFieldSetup
void LaserFieldSetup(LaserField& field)
{
    using namespace sai_params;
    field.flickerDelay = 0.0f;
    field.flickerTime = 0.0f;
    field.field_160 = 0.0f;
    field.flags &= ~(LaserField::kFlag_Occupied | LaserField::kFlag_Started | LaserField::kFlag_Flickering);
    const ape::setting::Setting* setting = field.setting;
    if (!setting) {
        field.SetEnabled(true, true, false);
        return;
    }
    if (const char* triggerName = SettingString(setting, FieldActivationTrigger)) {
        if (entity::Entity* found = entity::FindEntity(ape::HashNameNoCase(triggerName)))
            field.trigger = (found->typeBits[0] & kTriggerTypeBit) ? found : nullptr;
    }

    // The outline: the control points of the point's child spline in world space.
    ape::ApeTArray<ape::Vec3> outline;
    if (auto* spline = static_cast<ape::world::ApeSplineInstance*>(field.outlineSpline)) {
        const ape::ApeSpline& path = static_cast<const ape::world::ApeSplineDef*>(spline->GetDef())->m_spline;
        const ape::Matrix34& m = spline->GetWorld();
        for (uint32_t i = 0; i < path.GetNumPoints(); ++i) {
            const ape::Vec3& p = path.GetPoint(i).position;
            outline.PushBack({m.xAxis.x * p.x + m.yAxis.x * p.y + m.zAxis.x * p.z + m.translation.x,
                              m.xAxis.y * p.x + m.yAxis.y * p.y + m.zAxis.y * p.z + m.translation.y,
                              m.xAxis.z * p.x + m.yAxis.z * p.y + m.zAxis.z * p.z + m.translation.z, 0.0f});
        }
    }
    field.initType = EnumIndex(setting->Value(FieldInitType).u, kInitTypeNames);
    TriangulatePolygonXZ(outline, field.triangles);

    if (field.lifetimeScript) {
        ReleaseScript(field.lifetimeScript);
        field.lifetimeScript = nullptr;
    }
    if (const char* scriptName = SettingString(setting, LifetimeScript)) {
        if (ape::ApeAnimScript* script = ape::ApeAnimScriptLibrary::FindScriptAnywhere(ape::HashNameNoCase(scriptName), 0, true)) {
            field.lifetimeScript = new ape::ApeAnimScriptInstance(script);
            field.lifetimeScript->SetRemoveWhenFinished(false);
        }
    }
    LaserFieldBuildPhantoms(field);
    LaserFieldBuildVisuals(field, outline);
    field.SetEnabled(field.trigger != nullptr || setting->Value(FieldStartEnabled).b, true, false);
}

namespace {

constexpr float kFieldMeshRadius = 0.05f;         // 0x00F9203C
constexpr float kFieldFxHeight = 1.5f;            // the FX volume sits this far above the damage volume
// DamagePhantomLayer values and the "ColFlags" layer they give the volume.
constexpr uint32_t kPhantomLayer_OnlyPlayer = ape::NameHash("OnlyPlayer");
constexpr uint32_t kPhantomLayer_730C66AB = ape::NameHash("AllCharacters");
constexpr uint32_t kElectricReaction = ape::NameHash("Electric");

// A volume of the field's triangles (as a thin mesh around `centre`) at `centre`.
objects::TriggerVolume* MakeFieldVolume(const LaserField& field, const ape::Vec3& centre,
                                        const ape::Vec3& position)
{
    auto mesh = std::make_shared<physics::TriangleMesh>();
    const uint32_t count = field.triangles.Count();
    for (uint32_t i = 0; i < count; ++i) {
        const ape::Vec3& p = field.triangles[i];
        mesh->vertices.push_back({p.x - centre.x, p.y - centre.y, p.z - centre.z, 0.0f});
    }
    for (uint32_t t = 0; t + 2 < count; t += 3) {
        physics::TriangleMesh::Triangle triangle;
        triangle.v[0] = t;
        triangle.v[1] = t + 1;
        triangle.v[2] = t + 2;
        triangle.key = t / 3;
        mesh->triangles.push_back(triangle);
    }
    mesh->Finish();
    physics::Shape shape = physics::Shape::MakeMesh(mesh);
    shape.radius = kFieldMeshRadius;
    ape::Matrix34 frame = ape::world::kWorldIdentity;
    frame.translation = {position.x, position.y, position.z, 0.0f};
    return objects::VolumeHandle(new physics::Phantom(shape, frame));
}

} // namespace

// @func 0x0039E6F8 LaserFieldBuildPhantoms
// Two trigger volumes of the field's surface, both off until the field is
// enabled: a damage trigger (DamageAmount on entering, DamageAmountPerSec
// while inside, the field's damage type or electric when forced, the layer
// from DamagePhantomLayer) and, 1.5 higher, a players-only FX trigger running
// the TriggerFXDirScript (or the default) script.
void LaserFieldBuildPhantoms(LaserField& field)
{
    const uint32_t count = field.triangles.Count();
    if (count == 0)
        return;
    ape::Vec3 centre{0.0f, 0.0f, 0.0f, 0.0f};
    for (uint32_t i = 0; i < count; ++i) {
        centre.x += field.triangles[i].x;
        centre.y += field.triangles[i].y;
        centre.z += field.triangles[i].z;
    }
    const float inv = 1.0f / float(count);
    centre = {centre.x * inv, centre.y * inv, centre.z * inv, 0.0f};
    const ape::setting::Setting* setting = field.setting;
    ape::Matrix34 placed = ape::world::kWorldIdentity;
    placed.translation = centre;

    // The damage trigger.
    objects::TriggerVolume* damageVolume = MakeFieldVolume(field, centre, centre);
    const uint32_t layer = setting->Value(sai_params::DamagePhantomLayer).u;
    if (layer == kPhantomLayer_OnlyPlayer)
        objects::VolumeAddProperty(damageVolume, objects::kVolumeProp_ColFlags, 0);
    else if (layer == kPhantomLayer_730C66AB)
        objects::VolumeAddProperty(damageVolume, objects::kVolumeProp_ColFlags, 3);
    objects::DamageTriggerInstanceDesc damageDesc("LaserField_DamagePhantom", nullptr);
    damageDesc.typeBits[0] |= 0x08400000u;
    damageDesc.volume = damageVolume;
    damageDesc.aabbVolume = false;
    damageDesc.ownsVolume = false;
    damageDesc.startEnabled = false;
    damageDesc.playersOnly = false;
    damageDesc.allEvents = false;
    damageDesc.navObstacle = false;
    damageDesc.rotation = {0.0f, 0.0f, 0.0f, 0.0f};
    damageDesc.reactType = g_gadgetLaserForceElectricDamage.Get() ? kElectricReaction
                                                                  : setting->Value(sai_params::FieldDamageType).u;
    damageDesc.amount = setting->Value(sai_params::DamageAmount).f;
    damageDesc.value2 = setting->Value(sai_params::DamageAmountPerSec).f;
    damageDesc.knockback = 0.0f;
    for (bool& flag : damageDesc.flags)
        flag = false;
    auto* damage = new objects::DamageTrigger(damageDesc);
    field.damagePhantom = damage;
    damage->OnSpawn();
    damage->SetTransform(placed);
    objects::VolumeAddToWorld(damageVolume);
    LaserPhantomSetEnabled(damage, false);

    // The FX trigger, 1.5 above.
    const ape::Vec3 raised{centre.x, centre.y + kFieldFxHeight, centre.z, 0.0f};
    objects::TriggerVolume* fxVolume = MakeFieldVolume(field, centre, raised);
    objects::VolumeAddProperty(fxVolume, objects::kVolumeProp_ColFlags, 0);
    objects::FxTriggerInstanceDesc fxDesc("LaserField_FxPhantom", nullptr);
    fxDesc.typeBits[0] |= objects::kDefClass_FxTrigger | 0x00400000u;
    fxDesc.volume = fxVolume;
    fxDesc.aabbVolume = false;
    fxDesc.ownsVolume = false;
    fxDesc.startEnabled = false;
    fxDesc.allEvents = false;
    fxDesc.navObstacle = false;
    fxDesc.params = objects::FxTriggerParams{};
    const char* script = setting->Value(sai_params::TriggerFXDirScript).str;
    if (!script || !script[0])
        script = g_laserFieldDefaultTrigFXDirScript.Get();
    fxDesc.params.script = ape::HashNameNoCase(script);
    fxDesc.playersOnly = true;
    auto* fx = new objects::ScriptedFxTrigger(fxDesc);
    field.fxPhantom = fx;
    fx->OnSpawn();
    ape::Matrix34 raisedFrame = placed;
    raisedFrame.translation = raised;
    fx->SetTransform(raisedFrame);
    objects::VolumeAddToWorld(fxVolume);
    LaserPhantomSetEnabled(fx, false);
}

namespace {

// The default material names of each material set (0x0106FD70): the
// material, then up to fifteen flip book frames ("...ChildN").
const ape::TuningString* const kFieldDefaultMaterials[3][16] = {
    {&g_laserFieldDefaultMaterial1, &g_laserFieldDefaultMaterial1Child1, &g_laserFieldDefaultMaterial1Child2,
     &g_laserFieldDefaultMaterial1Child3, &g_laserFieldDefaultMaterial1Child4, &g_laserFieldDefaultMaterial1Child5,
     &g_laserFieldDefaultMaterial1Child6, &g_laserFieldDefaultMaterial1Child7, &g_laserFieldDefaultMaterial1Child8,
     &g_laserFieldDefaultMaterial1Child9, &g_laserFieldDefaultMaterial1Child10,
     &g_laserFieldDefaultMaterial1Child11, &g_laserFieldDefaultMaterial1Child12,
     &g_laserFieldDefaultMaterial1Child13, &g_laserFieldDefaultMaterial1Child14,
     &g_laserFieldDefaultMaterial1Child15},
    {&g_laserFieldDefaultMaterial2, &g_laserFieldDefaultMaterial2Child1, &g_laserFieldDefaultMaterial2Child2,
     &g_laserFieldDefaultMaterial2Child3, &g_laserFieldDefaultMaterial2Child4, &g_laserFieldDefaultMaterial2Child5,
     &g_laserFieldDefaultMaterial2Child6, &g_laserFieldDefaultMaterial2Child7, &g_laserFieldDefaultMaterial2Child8,
     &g_laserFieldDefaultMaterial2Child9, &g_laserFieldDefaultMaterial2Child10,
     &g_laserFieldDefaultMaterial2Child11, &g_laserFieldDefaultMaterial2Child12,
     &g_laserFieldDefaultMaterial2Child13, &g_laserFieldDefaultMaterial2Child14,
     &g_laserFieldDefaultMaterial2Child15},
    {&g_laserFieldDefaultMaterial3, &g_laserFieldDefaultMaterial3Child1, &g_laserFieldDefaultMaterial3Child2,
     &g_laserFieldDefaultMaterial3Child3, &g_laserFieldDefaultMaterial3Child4, &g_laserFieldDefaultMaterial3Child5,
     &g_laserFieldDefaultMaterial3Child6, &g_laserFieldDefaultMaterial3Child7, &g_laserFieldDefaultMaterial3Child8,
     &g_laserFieldDefaultMaterial3Child9, &g_laserFieldDefaultMaterial3Child10,
     &g_laserFieldDefaultMaterial3Child11, &g_laserFieldDefaultMaterial3Child12,
     &g_laserFieldDefaultMaterial3Child13, &g_laserFieldDefaultMaterial3Child14,
     &g_laserFieldDefaultMaterial3Child15},
};

constexpr uint32_t kShader_PrimNoTxr = ape::NameHash("PrimNoTxr");
constexpr uint32_t kShader_PrimTxr = ape::NameHash("PrimTxr");

// A private copy of the live material named `name` drawn with the
// primitive shader (textured or not); null when there is none.
agl::AglMaterial* CloneFieldMaterial(const char* name)
{
    const uint32_t hash = name ? ape::HashNameNoCase(name) : 0;
    if (hash == 0)
        return nullptr;
    agl::AglMaterial* source = agl::FindLiveMaterial(hash);
    if (!source)
        return nullptr;
    agl::AglMaterial* copy =
        agl::AglMaterial::CreateForClassHash(source->textureCount == 0 ? kShader_PrimNoTxr : kShader_PrimTxr);
    if (copy)
        copy->CopyFrom(*source);
    return copy;
}

} // namespace

// @func 0x0039DA30 LaserFieldBuildVisuals
void LaserFieldBuildVisuals(LaserField& field, const ape::ApeTArray<ape::Vec3>& outline)
{
    using namespace sai_params;
    ape::setting::Setting* setting = field.setting;

    // Material sets: the named (or default) material and, when it exists,
    // the default flip book frames after it.
    for (int s = 0; s < 3; ++s) {
        LaserField::MaterialSet& set = field.materialSets[s];
        for (uint32_t i = 0; i < set.count; ++i) {
            if (set.materials[i]) {
                set.materials[i]->Release();
                set.materials[i] = nullptr;
            }
        }
        set.count = 0;
    }
    for (int s = 0; s < 3; ++s) {
        LaserField::MaterialSet& set = field.materialSets[s];
        const char* name = setting->Value(LaserFieldMaterials[s].name).str;
        if (!name || !*name)
            name = kFieldDefaultMaterials[s][set.count]->Get();
        if (name && *name) {
            if (agl::AglMaterial* material = CloneFieldMaterial(name)) {
                set.materials[set.count++] = material;
                for (uint32_t frame = 1; frame < 16; ++frame) {
                    if (agl::AglMaterial* next = CloneFieldMaterial(kFieldDefaultMaterials[s][set.count]->Get()))
                        set.materials[set.count++] = next;
                }
            }
        }
        set.uDist = setting->Value(LaserFieldMaterials[s].uDist).f;
        set.vDist = setting->Value(LaserFieldMaterials[s].vDist).f;
    }

    // Vertex colour (the default one while the alpha is zero).
    field.color[0] = uint8_t(setting->Value(VertexColorR).u);
    field.color[1] = uint8_t(setting->Value(VertexColorG).u);
    field.color[2] = uint8_t(setting->Value(VertexColorB).u);
    field.color[3] = uint8_t(setting->Value(VertexColorA).u);
    if (field.color[3] == 0) {
        const ape::xml::Color8 def = g_laserFieldDefaultVertColor.Get();
        field.color[0] = def.r;
        field.color[1] = def.g;
        field.color[2] = def.b;
        field.color[3] = def.a;
    }

    for (ape::world::ApeObj* object : field.outlines) {
        if (object)
            object->Release();
    }
    field.outlines.Clear();
    field.joints.Clear();
    if (outline.Count() < 2)
        return;

    // One outline geometry per edge (a placed instance is hidden and
    // cloned, else the definition is instantiated) and a joint at each
    // corner.
    const char* geomName = SettingString(setting, OutlineGeomDef);
    if (!geomName || !*geomName)
        geomName = g_laserFieldDefaultOutlineGeom.Get();
    ape::world::ApeObj* placed = nullptr;
    ape::world::ApeGeomDef* geomDef = nullptr;
    if (geomName && *geomName) {
        const uint32_t hash = ape::HashNameNoCase(geomName);
        placed = ape::world::FindGeomInstance(hash);
        if (placed)
            placed->SetVisible(false, true);
        else
            geomDef = ape::world::ApeTDefList<ape::world::ApeGeomDef>::Find(hash);
    }
    const char* jointName = SettingString(setting, JointEntityDef);
    if (!jointName || !*jointName)
        jointName = g_laserFieldDefaultJointEntityDef.Get();
    entity::EntityDef* jointDef =
        (jointName && *jointName) ? entity::FindEntityDef(ape::HashNameNoCase(jointName)) : nullptr;

    const float ownJointY = setting->Value(JointYOffset).f;
    const float jointY = ownJointY != 0.0f ? ownJointY : float(g_laserFieldDefaultJointYOffset);

    const ape::Vec3 first = outline[0];
    for (uint32_t i = 0; i < outline.Count(); ++i) {
        const ape::Vec3 start = outline[i];
        const ape::Vec3 end = i + 1 != outline.Count() ? outline[i + 1] : outline[0];
        if (start.x == end.x && start.y == end.y && start.z == end.z)
            continue;
        ape::world::ApeObj* object = nullptr;
        if (geomDef)
            object = ape::world::CreateGeomInstance(geomDef, false);
        else if (placed)
            object = placed->Clone(ape::world::kClone_Children | ape::world::kClone_Def | ape::world::kClone_04);
        if (object) {
            object->SetVisible(true, true);
            ape::Vec3 dir = {end.x - start.x, end.y - start.y, end.z - start.z, 0.0f};
            const float length = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
            if (length > 1e-5f) {
                dir.x /= length;
                dir.y /= length;
                dir.z /= length;
            }
            ape::Matrix34 frame;
            ape::Matrix34FromTranslation(frame, {0.0f, 0.0f, 0.0f, 0.0f});
            ape::Vec3 scale{1.0f, 1.0f, 1.0f, 0.0f};
            ComputeLaserBeamFrame(length, object->GetDef()->GetBounds().max.y, frame, scale, start, dir);
            object->SetLocalTransform(frame);
            object->SetScale(scale, false);
            field.outlines.PushBack(object);
        }
        if (jointDef) {
            const auto spawnJoint = [&](const ape::Vec3& at) {
                field.SpawnJoint(jointDef, {at.x, at.y + jointY, at.z, 0.0f});
            };
            if (i == 0) {
                spawnJoint(start);
                spawnJoint(end);
            } else if (end.x != first.x || end.y != first.y || end.z != first.z) {
                spawnJoint(end);
            }
        }
    }
}

} // namespace sly
