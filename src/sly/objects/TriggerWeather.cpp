// openTIT - Weather trigger volumes.
#include "sly/objects/TriggerWeather.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeBounds.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/EntityHooks.h"
#include "sly/objects/TriggerTuning.h"
#include "sly/objects/TriggerTypes.h"

#include <cstring>
#include <vector>

namespace sly {
namespace objects {

namespace {
constexpr uint32_t kWeatherFilter = 0x11;   // collision filter of weather volumes
// Entity type bits of weather triggers (+0xC0): bit 22 like every trigger,
// bit 29 marks the weather triggers among an entity's watchers.
constexpr uint32_t kTypeWord0_Bit22 = 1u << 22;
constexpr uint32_t kTypeWord0_WeatherTrigger = 1u << 29;
constexpr uint32_t kTypeBit_WeatherTrigger = 29;

constexpr uint32_t kScriptState_End = ape::NameHash("End");
constexpr uint32_t kScriptState_Move = ape::NameHash("Move");
constexpr uint32_t kVar_Transform = ape::NameHash("Ac9C");  // NOTE: name unknown (matrix variable)
constexpr float kFirstStep = 0.0167f;                 // one frame at 60 Hz

// @func 0x00222654 WeatherTrigger::BindEmitters
// @func 0x00223640 WeatherTrigger::UnbindEmitters
// Hands the weather particle emitters a script refers to (object variables
// holding emitter instances) to the level's camera instances, or takes them
// away (the two console copies differ only in that).
void BindEmitters(ape::ApeAnimScriptInstance* instance, bool bind)
{
    if (bind && !LevelHasCameraInstances())
        return;
    const ape::world::ApeEmitterCullList* list = bind ? LevelEmitterCullList() : nullptr;
    instance->Vars().ForEach([list](ape::ApeAnimScriptVar* var) {
        if (!var || var->GetType() != ape::AnimScriptVarType::Object)
            return;
        ape::world::ApeObj* object = static_cast<ape::ApeAnimScriptObjectVar*>(var)->GetSceneObject();
        if (object && object->GetType() == ape::world::kObjType_EmitterInstance)
            EmitterSetCameraList(object, list);
    });
}
} // namespace

WeatherTriggerDefDesc::WeatherTriggerDefDesc(const EntityDefDesc& loader)
    : TriggerDefDesc(kDefClass_WeatherTrigger | kDefClass_Trigger, loader, "TriggerWeather_")
{
}

// @func 0x002220C8 WeatherTriggerDefDesc::Parse
void WeatherTriggerDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                  const EntityDefDesc& loader, const EntityDef* parent)
{
    TriggerDefDesc::Parse(root, elem, loader, parent);
    uint32_t defaultScript = 0;
    float defaultBlend = 15.0f;
    if (parent && parent->IsClass(kDefClass_WeatherTrigger)) {
        const WeatherTriggerDef* from = static_cast<const WeatherTriggerDef*>(parent);
        // NOTE: the console hashes an empty string here, so a parent's script
        // is never inherited (only the blend time is).
        if (from->script)
            defaultScript = ape::HashNameNoCase("");
        defaultBlend = from->blendTime;
    }
    elem->GetHash(kAttr_WeatherScript, &script, defaultScript);
    elem->GetFloat(kAttr_WeatherBlendTime, &blendTime, defaultBlend);
}

// @func 0x00221F3C WeatherTriggerDef::WeatherTriggerDef
WeatherTriggerDef::WeatherTriggerDef(const WeatherTriggerDefDesc& desc)
    : TriggerDef(desc), blendTime(desc.blendTime)
{
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0))
        script = library->FindScript(desc.script);
}

// @func 0x002221D8 CreateWeatherTriggerDef
EntityDef* CreateWeatherTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                   const EntityDefDesc& loader, const EntityDef* parent)
{
    WeatherTriggerDefDesc desc(loader);
    desc.Parse(root, elem, loader, parent);
    return new WeatherTriggerDef(desc);
}

// @func 0x002222F0 WeatherTriggerDef::Spawn
Entity* WeatherTriggerDef::Spawn(EntityPlacement* placement)
{
    if (TriggerPlacementSkips(placement, (placement->flags & kDefClass_WeatherTrigger) != 0))
        return nullptr;
    TriggerInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[0] |= kTypeWord0_WeatherTrigger | kTypeWord0_Bit22;
    placement->FillInstanceDesc(desc);
    WeatherTrigger* trigger = new WeatherTrigger(desc);
    trigger->OnSpawn();
    return trigger;
}

WeatherTrigger::WeatherTrigger(const TriggerInstanceDesc& desc) : TriggerBase(desc, 0x20, true)
{
    if (m_volume)
        VolumeSetCollisionFilter(m_volume, kWeatherFilter);
}

// @func 0x002225B0 WeatherTrigger::Release
bool WeatherTrigger::Release(bool immediate)
{
    if (immediate) {
        for (auto& plane : m_scripts)
            for (auto& row : plane)
                for (void* script : row)
                    if (script)
                        ScriptInstanceSetPaused(script, true);
    }
    return TriggerBase::Release(immediate);
}

ape::Vec3 WeatherTrigger::CellPosition(int x, int y, int z) const
{
    const float size = static_cast<const WeatherTriggerDef*>(def)->blendTime;
    return {m_origin.x + float(x) * size, m_origin.y + float(y) * size, m_origin.z + float(z) * size, 0.0f};
}

// The instance's frame goes to its new cell and it plays its "Move" state.
void WeatherTrigger::MoveToCell(ScriptInstance* instance, int x, int y, int z) const
{
    ape::ApeAnimScriptVar* var = instance->FindVar(kVar_Transform);
    if (var && var->GetType() == ape::AnimScriptVarType::Matrix) {
        ape::Matrix34 frame = ape::world::kWorldIdentity;
        frame.translation = CellPosition(x, y, z);
        static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(frame);
    }
    instance->SetState(kScriptState_Move);
    instance->Update(kFirstStep);
}

// @func 0x002228C8 WeatherTrigger::SpawnWeather
// Centres the grid on the camera and starts the definition's script in
// every empty cell. NOTE: `entity` is not used.
void WeatherTrigger::SpawnWeather(Entity* entity)
{
    (void)entity;
    const WeatherTriggerDef* weatherDef = static_cast<const WeatherTriggerDef*>(def);
    m_origin = entity::GameCameraPosition();
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            for (int z = -1; z <= 1; ++z) {
                ScriptInstance*& slot = m_scripts[x + 1][y + 1][z + 1];
                if (slot)
                    continue;
                ape::Matrix34 frame = ape::world::kWorldIdentity;
                frame.translation = CellPosition(x, y, z);
                slot = entity::StartScriptAt(weatherDef->script, frame, true);
                if (!slot)
                    continue;
                slot->SetRemoveWhenFinished(false);
                slot->Update(kFirstStep);
                BindEmitters(slot, true);
            }
        }
    }
}

void WeatherTrigger::EndWeather()
{
    for (auto& plane : m_scripts) {
        for (auto& row : plane) {
            for (ScriptInstance*& slot : row) {
                if (!slot)
                    continue;
                slot->SetState(kScriptState_End);
                slot->SetRemoveWhenFinished(true);
                BindEmitters(slot, false);
                slot = nullptr;
            }
        }
    }
}

WeatherTrigger* WeatherTrigger::OtherWeatherTrigger(Entity* entity) const
{
    if (!entity->watchers)
        entity->watchers = new ape::ApeTArray<void*>(4);
    for (size_t i = entity->watchers->Count(); i-- > 0;) {
        auto* watcher = static_cast<Entity*>((*entity->watchers)[i]);
        if (watcher && watcher->HasTypeBit(kTypeBit_WeatherTrigger) && watcher != this)
            return static_cast<WeatherTrigger*>(watcher);
    }
    return nullptr;
}

// @func 0x00222B18 WeatherTrigger::Update
bool WeatherTrigger::Update(float dt)
{
    if (!m_enabled)
        return true;
    if (!m_active || m_occupants.empty())
        return TriggerBase::Update(dt);

    const float size = static_cast<const WeatherTriggerDef*>(def)->blendTime;
    const float half = size * 0.5f;
    const ape::Aabb centre = {{m_origin.x - half, m_origin.y - half, m_origin.z - half, 0.0f},
                              {m_origin.x + half, m_origin.y + half, m_origin.z + half, 0.0f}};
    const float reach = half * 3.0f;
    const ape::Aabb grid = {{m_origin.x - reach, m_origin.y - reach, m_origin.z - reach, 0.0f},
                            {m_origin.x + reach, m_origin.y + reach, m_origin.z + reach, 0.0f}};
    const ape::Vec3 camera = entity::GameCameraPosition();

    if (!ape::AabbContainsPoint(grid, camera)) {
        // The camera jumped away: take every instance off the grid and lay
        // them out again around it.
        m_origin = camera;
        std::vector<ScriptInstance*> spare;
        for (auto& plane : m_scripts)
            for (auto& row : plane)
                for (ScriptInstance*& slot : row)
                    if (slot) {
                        spare.push_back(slot);
                        slot = nullptr;
                    }
        if (spare.empty()) {
            SpawnWeather(m_occupants.front());
        } else {
            m_origin = entity::GameCameraPosition();
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    for (int z = -1; z <= 1; ++z) {
                        ScriptInstance*& slot = m_scripts[x + 1][y + 1][z + 1];
                        if (slot || spare.empty())
                            continue;
                        slot = spare.back();
                        spare.pop_back();
                        if (slot)
                            MoveToCell(slot, x, y, z);
                    }
        }
        return TriggerBase::Update(dt);
    }
    if (ape::AabbContainsPoint(centre, camera))
        return TriggerBase::Update(dt);

    // The camera left the centre cell: shift the grid one cell its way.
    auto step = [half](float at, float from) {
        if (at > from && at - from > half)
            return 1;
        if (at < from && from - at > half)
            return -1;
        return 0;
    };
    const int dx = step(camera.x, m_origin.x);
    const int dy = step(camera.y, m_origin.y);
    const int dz = step(camera.z, m_origin.z);
    std::memset(m_moved, 0, sizeof(m_moved));
    if (dx == 0 && dy == 0 && dz == 0)
        return TriggerBase::Update(dt);
    m_origin = CellPosition(dx, dy, dz);

    // Instances still on the grid keep their place in the world.
    for (int x = 0; x < 3; ++x)
        for (int y = 0; y < 3; ++y)
            for (int z = 0; z < 3; ++z) {
                const int sx = x + dx, sy = y + dy, sz = z + dz;
                if (sx < 0 || sx >= 3 || sy < 0 || sy >= 3 || sz < 0 || sz >= 3)
                    continue;
                m_moved[x][y][z] = m_scripts[sx][sy][sz];
                m_scripts[sx][sy][sz] = nullptr;
            }
    // The ones that fell off fill the new cells.
    std::vector<ScriptInstance*> spare;
    for (auto& plane : m_scripts)
        for (auto& row : plane)
            for (ScriptInstance*& slot : row)
                if (slot) {
                    spare.push_back(slot);
                    slot = nullptr;
                }
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            for (int z = -1; z <= 1; ++z) {
                ScriptInstance*& moved = m_moved[x + 1][y + 1][z + 1];
                if (!moved && !spare.empty()) {
                    moved = spare.back();
                    spare.pop_back();
                    if (moved)
                        MoveToCell(moved, x, y, z);
                }
                m_scripts[x + 1][y + 1][z + 1] = moved;
            }
    return TriggerBase::Update(dt);
}

// @func 0x00223890 WeatherTrigger::OnEnter
void WeatherTrigger::OnEnter(Entity* entity)
{
    TriggerBase::OnEnter(entity);   // NOTE: the console goes on only when the entity took the trigger as a watcher (always)
    if (WeatherTrigger* previous = OtherWeatherTrigger(entity))
        previous->EndWeather();
    SpawnWeather(entity);
    m_active = true;
}

// @func 0x00223A7C WeatherTrigger::OnExit
void WeatherTrigger::OnExit(Entity* entity)
{
    if (!entity)
        return;
    TriggerBase::OnExit(entity);
    EndWeather();
    m_active = false;
    if (WeatherTrigger* next = OtherWeatherTrigger(entity))
        next->SpawnWeather(entity);
}

// @func 0x00223C60 WeatherTrigger::IsDebugDisplayed
bool WeatherTrigger::IsDebugDisplayed() const
{
    return TriggerDebugSwitch(g_debugDisplayTriggerWeather.Get());
}

} // namespace objects
} // namespace sly
