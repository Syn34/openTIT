// openTIT - Camera behaviour trigger volumes.
#include "sly/objects/TriggerCameraBehavior.h"

#include "ape/memory/ApeMem.h"

#include "sly/camera/CameraModes.h"
#include "sly/camera/CameraSettings.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/SlyGame.h"
#include "sly/objects/ObjectsHooks.h"

#include "sly/objects/TriggerTuning.h"
#include "sly/objects/TriggerTypes.h"

namespace sly {
namespace objects {

namespace {
}

// @func 0x002172A8 CameraBehaviorTriggerDef::~CameraBehaviorTriggerDef
// @func 0x00217374 CameraBehaviorTriggerDef::~CameraBehaviorTriggerDef (deleting)
CameraBehaviorTriggerDef::~CameraBehaviorTriggerDef()
{
    for (void*& block : m_behaviorBlocks) {
        if (block) {
            ape::MemFree(block, 0);
            block = nullptr;
        }
    }
}

// @func 0x00218980 CameraBehaviorTriggerDef::Spawn
Entity* CameraBehaviorTriggerDef::Spawn(EntityPlacement* placement)
{
    if (TriggerPlacementSkips(placement, (placement->flags & kDefClass_CameraBehaviorTrigger) != 0))
        return nullptr;
    TriggerInstanceDesc desc(InstanceName(placement), this);
    placement->FillInstanceDesc(desc);
    CameraBehaviorTrigger* trigger = new CameraBehaviorTrigger(desc);
    trigger->OnSpawn();
    return trigger;
}

// @func 0x00218D30 CameraBehaviorTrigger::~CameraBehaviorTrigger (deleting)
CameraBehaviorTrigger::~CameraBehaviorTrigger() = default;

// @func 0x00218D78 CameraBehaviorTrigger::Update
bool CameraBehaviorTrigger::Update(float dt)
{
    // Disabled volumes do not even process their reports.
    if (IsEnabled())
        return TriggerBase::Update(dt);
    return true;
}

// @func 0x0021941C CameraBehaviorTrigger::OnEnter
// Only player characters (or player vehicles, class2 flag 0x400) count.
void CameraBehaviorTrigger::OnEnter(Entity* entity)
{
    if (!entity)
        return;
    const bool character = entity->HasTypeBit(kType_Character);
    const bool vehicle = (EntityClass2(entity) & 0x400) != 0;
    if ((!character && !vehicle) || !EntityIsPlayer(entity))
        return;
    TriggerBase::OnEnter(entity);
    ApplyBehavior(entity);
}

// @func 0x002194DC CameraBehaviorTrigger::OnExit
void CameraBehaviorTrigger::OnExit(Entity* entity)
{
    // Entity type bit of the camera behaviour volumes (+0xC0 0x01000000).
    constexpr uint32_t kType_CameraBehaviorTrigger = 24;
    // Only characters and vehicles count; others do not even leave the
    // volume's list.
    if (!entity || (!entity->HasTypeBit(kType_Character) && !(EntityClass2(entity) & 0x400)))
        return;
    entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
    if (gameCamera) {
        const auto* ownDef = static_cast<const CameraBehaviorTriggerDef*>(def);
        if (!entity->watchers)
            entity->watchers = new ape::ApeTArray<void*>();
        // The newest other behaviour volume the entity is in takes over.
        CameraBehaviorTrigger* next = nullptr;
        for (size_t i = entity->watchers->Count(); i-- > 0;) {
            auto* other = static_cast<Entity*>((*entity->watchers)[i]);
            if (!other || !other->HasTypeBit(kType_CameraBehaviorTrigger) || other == this)
                continue;
            auto* trigger = static_cast<CameraBehaviorTrigger*>(other);
            if (static_cast<const CameraBehaviorTriggerDef*>(trigger->def)->behavior ==
                CameraBehaviorTriggerDef::kBehavior_Override)
                continue;
            next = trigger;
            break;
        }

        if (next) {
            next->ApplyBehavior(entity);
        } else {
            // The deepest mode of a type in the camera's stack.
            auto deepest = [gameCamera](int32_t type) {
                camera::CameraMode* found = nullptr;
                for (camera::CameraMode* mode = gameCamera->TopMode(); mode; mode = gameCamera->ModeBelow(mode)) {
                    if (mode->GetType() == type)
                        found = mode;
                }
                return found;
            };
            switch (ownDef->behavior) {
            case CameraBehaviorTriggerDef::kBehavior_Type1Mode:
                if (camera::CameraMode* mode = deepest(1))
                    CameraModeType1Reset(mode);
                break;
            case CameraBehaviorTriggerDef::kBehavior_Vehicle:
                if (camera::CameraMode* mode = deepest(camera::kCamMode_Vehicle))
                    static_cast<camera::VehicleCameraMode*>(mode)->LoadTargetSettings();
                break;
            case CameraBehaviorTriggerDef::kBehavior_Override: {
                auto* settings = static_cast<camera::CameraSettings*>(ownDef->m_behaviorBlocks[0]);
                for (camera::CameraMode* mode = gameCamera->TopMode(); mode; mode = gameCamera->ModeBelow(mode)) {
                    if (mode->GetType() == camera::kCamMode_Default) {
                        if (settings)
                            static_cast<camera::DefaultCameraMode*>(mode)->RemoveOverride(settings);
                        break;
                    }
                }
                break;
            }
            default:
                break;
            }
        }
    }
    TriggerBase::OnExit(entity);
}

// @func 0x00219864 CameraBehaviorTrigger::IsDebugDisplayed
bool CameraBehaviorTrigger::IsDebugDisplayed() const
{
    return TriggerDebugSwitch(g_debugDisplayTriggerCameraBehavior.Get());
}

} // namespace objects
} // namespace sly
