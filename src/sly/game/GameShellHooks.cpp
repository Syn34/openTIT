// openTIT - The game shell's calls into the other modules (see GameShellHooks.h).
#include "middleware/havok/hkBaseSystem.h"
#include "ape/sys/ApeFrameClock.h"
#include "middleware/havok/hkMemorySystem.h"
#include "sly/LoadingScreen.h"
#include "sly/components/WheelchairComponent.h"
#include "sly/levels/ai/AIController.h"
#include "sly/objects/Vehicle.h"
#include "sly/camera/FollowCameraMode.h"
#include "sly/game/hud/HudManager.h"
#include "ape/world/ApeSceneSetup.h"
#include "sly/entity/Entity.h"
#include "sly/entity/Character.h"
#include "sly/SlySystemPoll.h"
#include "sly/entity/PropEntities.h"
#include "sly/game/GameShellHooks.h"
#include "sly/game/goals/JobManager.h"
#include "sly/components/Binocucom.h"

namespace sly {

bool GadgetsAllowPause() { return components::BinocucomComponent::AllowPause(); }
void SetGadgetsPaused(bool paused) { components::BinocucomComponent::SetAllPaused(paused); }
void AiSetContextualMarker(entity::EntityComponent* controller, ape::world::ApeObj* marker)
{
    static_cast<entity::InteractionComponent*>(controller)->SetContextualMarker(marker);
}
void GadgetPutAway(entity::EntityComponent* gadget, bool a, bool b, bool c)
{
    if (gadget)
        static_cast<components::BinocucomComponent*>(gadget)->Open(a, b ? 1u : 0u, c);
}
void GadgetSetMeterVariant(entity::EntityComponent* gadget, bool on)
{
    if (gadget)
        static_cast<components::BinocucomComponent*>(gadget)->SetMeterVariant(on);
}
bool AiDebugMeterSwitch()
{
    const levels::ai::AIManager* ai = levels::ai::GetAIManager();
    return ai && ai->alert;
}
int CharacterState(const entity::Entity* character, uint32_t layer)
{
    return const_cast<entity::Entity*>(character)->GetState(layer);
}
void CameraMode1SetTarget(void* mode, entity::Entity* target)
{
    static_cast<camera::FollowCameraMode*>(mode)->SetTarget(target);
}
void CharacterThrowTowards(entity::Entity* character, const ape::Vec3& target)
{
    static_cast<entity::Character*>(character)->ThrowTowards(target);
}
void CharacterDropTowards(entity::Entity* character, const ape::Vec3& target)
{
    static_cast<entity::Character*>(character)->DropTowards(target);
}
void Component24Restart(entity::EntityComponent* component, bool flag)
{
    static_cast<components::WheelchairComponent*>(component)->ResetArms(flag);
}
int VehicleDefCameraKind(const void* def) { return static_cast<const objects::VehicleDef*>(def)->camera.behavior; }
float VehicleDefCameraFov(const void* def) { return static_cast<const objects::VehicleDef*>(def)->camera.ortho.fov; }
void HudFrameBegin(float dt) { hud::BeginFrame(dt); }
void SetEngineUpdateMasks(uint8_t mask) { ape::world::SetUpdateMasks(mask); }
void HudFrameEnd(float dt) { hud::EndFrame(dt); }
void LoadingScreenGuiShow() { LoadingScreenPrepareGui(); }
agl::AglTextureImage* LoadingScreenGuiResource() { return LoadingScreenGuiImage(); }
bool AppPollSystemState() { return PollSystemState(); }

// The frame clock's progress callback: files being opened and chunk files
// being parsed run it (ape::RunFrameClockProgress).
void SetLoadingScreenPump(void (*pump)())
{
    ape::FrameClock& clock = ape::GetFrameClock();
    clock.progressArg = reinterpret_cast<void*>(pump);
    clock.progressCallback = pump ? +[](void* fn) { reinterpret_cast<void (*)()>(fn)(); } : nullptr;
}
void PhysicsMemoryGarbageCollect()
{
    if (hk::BaseSystem::isInitialized())
        hk::MemorySystem::getInstance().garbageCollect();
}

int32_t CharacterPower(const entity::Entity* character)
{
    return character && character->HasTypeBit(10)
               ? static_cast<int32_t>(static_cast<const entity::CompoundEntity*>(character)->powPips)
               : 0;
}
int32_t CharacterPowerMax(const entity::Entity* character)
{
    return character && character->HasTypeBit(10)
               ? static_cast<int32_t>(static_cast<const entity::CompoundEntity*>(character)->pipsPerLevel)
               : 0;
}
// Character::SetPower 0x001753C0 lives on the Bentley alter ego (CompoundEntity).
void CharacterSetPower(entity::Entity* character, int32_t pips)
{
    static_cast<entity::CompoundEntity*>(character)->SetPower(uint32_t(pips));
}
// The characters with type bit 10 are the Bentley alter ego (CompoundEntity).
int32_t CharacterBombs(const entity::Entity* character)
{
    return static_cast<int32_t>(static_cast<const entity::CompoundEntity*>(character)->bombs);
}
void CharacterSetBombs(entity::Entity* character, int32_t bombs)
{
    static_cast<entity::CompoundEntity*>(character)->SetBombs(static_cast<uint32_t>(bombs));
}
void JobManagerCollectMask(entity::Entity* pickup)
{
    if (game::JobManager* jobs = game::GetJobManager())
        jobs->CollectMask(pickup);
}

} // namespace sly
