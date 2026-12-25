// openTIT - AlterEgoEntity: its two anim script slots (0x00177078-0x0017A2C8;
// see PropEntities.h).
#include "sly/entity/PropEntities.h"
#include "ape/core/ApeString.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/GameEntityHooks.h"

namespace sly {
namespace entity {

namespace {
// Ends the instance in `slot` and starts the named director script there.
void ReplaceSlotScript(AlterEgoEntity* entity, void*& slot, uint32_t scriptName)
{
    if (slot)
        OrphanAndReleaseAnimScript(slot);
    slot = nullptr;
    ape::ApeAnimScriptInstance* script = entity->StartScript(scriptName, 0, true);
    slot = script;
    if (script)
        script->SetRemoveWhenFinished(false);
}
} // namespace

// @func 0x00177078 AlterEgoEntity::PlayScript1A0
void AlterEgoEntity::PlayScript1A0(uint32_t scriptName)
{
    ReplaceSlotScript(this, animScript1A0, scriptName);
}

// @func 0x001771DC AlterEgoEntity::PlayScript1A4
void AlterEgoEntity::PlayScript1A4(uint32_t scriptName)
{
    ReplaceSlotScript(this, animScript1A4, scriptName);
}

// @func 0x0017A2C8 AlterEgoEntity::ScriptHasEvent
bool AlterEgoEntity::ScriptHasEvent(uint32_t eventName, const void* script) const
{
    const auto* instance = static_cast<const ape::ApeAnimScriptInstance*>(script);
    if (!instance || !instance->GetState())
        return false;
    // Only the running state counts: the scripts listen in some of their states.
    ape::AnimScriptEventMap* events = instance->GetState()->GetEvents();
    return events && events->Find(eventName) != nullptr;
}

} // namespace entity
} // namespace sly

#include "ape/math/ApeMath.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/GameMath.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kDef_DropsPickup = ape::NameHash("NanoBot_Ghost");
constexpr uint32_t kDef_AlterEgoBit = ape::NameHash("AlterEgoBit");
constexpr uint32_t kDef_AlterEgoMegabit = ape::NameHash("AlterEgoMegabit");
constexpr uint32_t kType_BentleyShip = 0x400u;       // typeBits[0] bit 10 (CompoundEntity)
constexpr uint32_t kAlter_FadeOut = 0x8000u;

// Spawns the pickup definition `defName` at `frame`, using the level's
// placement of that name when there is one.
void SpawnPickup(uint32_t defName, const char* placementName, const ape::Matrix34& frame)
{
    EntityDef* pickupDef = FindEntityDef(defName);
    if (!pickupDef)
        return;
    EntityPlacement placement(placementName, pickupDef);
    placement.transform = frame;
    EntityPlacement* used = &placement;
    if (EntityPlacement* registered = FindEntityPlacement(defName)) {
        registered->sourceObject = placement.sourceObject;
        registered->transform = placement.transform;
        registered->field_60 = placement.field_60;
        registered->def = pickupDef;
        used = registered;
    }
    if (Entity* spawned = SpawnFromDef(pickupDef, *used))
        spawned->SetVisible(true, true, true, true);
}
} // namespace

// @func 0x00179460 AlterEgoEntity::Damage
bool AlterEgoEntity::Damage(float amount, Entity* source, uint32_t type)
{
    if (amount <= 0.0f)
        return true;
    ScriptedEntity::Damage(amount, source, type);
    if (health != 0.0f)
        return health > 0.0f;

    const bool dropsPickup = def && def->nameHash == kDef_DropsPickup && source;
    if (dropsPickup) {
        // Look for a spot in the screen plane around the alter ego that the
        // camera sees clearly, widening the circle from 1 to 5 units, four
        // random tries per circle (the last good one is taken).
        const ape::Vec3 at = transform.translation;
        ape::Vec3 spot = at;
        bool found = false;
        CameraView view;
        for (float radius = 1.0f; !found && radius <= 5.0f; radius += 1.0f) {
            for (int attempt = 0; attempt < 4; ++attempt) {
                const float rx = ape::RandomUnit(ape::g_gameRandom) * 2.0f - 1.0f;
                const float ry = ape::RandomUnit(ape::g_gameRandom) * 2.0f - 1.0f;
                const float rz = ape::RandomUnit(ape::g_gameRandom) * 2.0f - 1.0f;
                const float inv = 1.0f / std::sqrt(rx * rx + ry * ry + rz * rz);
                const ape::Vec3 candidate = {at.x + rx * inv * radius, at.y + ry * inv * radius, at.z, 0.0f};
                if (GameCamera* camera = MainGameCamera())
                    camera->GetView(view);
                const ape::Vec3& eye = view.transform.translation;
                const float dx = candidate.x - eye.x, dy = candidate.y - eye.y, dz = candidate.z - eye.z;
                const float invLen = 1.0f / std::sqrt(dx * dx + dy * dy + dz * dz);
                const ape::Vec3 dir = {dx * invLen, dy * invLen, dz * invLen, 0.0f};
                if (!CastRayFrom(dir, eye, 100.0f, 0, nullptr)) {
                    found = true;
                    spot = candidate;
                }
            }
        }
        if (found && (source->typeBits[0] & kType_BentleyShip)) {
            const uint32_t partLevel = static_cast<CompoundEntity*>(source)->partLevel;
            ape::Matrix34 frame = transform;
            frame.translation = {spot.x, spot.y, 0.0f, 0.0f};
            // NOTE: the console draws one random number here and drops it
            // (kept for the sequence).
            if (partLevel >= 2 && partLevel < 7) {
                (void)ape::RandomUnit(ape::g_gameRandom);
                SpawnPickup(kDef_AlterEgoBit, "AlterEgoBit", frame);
            } else if (partLevel < 2) {
                (void)ape::RandomUnit(ape::g_gameRandom);
                SpawnPickup(kDef_AlterEgoMegabit, "AlterEgoMegabit", frame);
            }
        }
    }
    alterFlags |= kAlter_FadeOut;
    return health > 0.0f;
}

} // namespace entity
} // namespace sly
