// openTIT - Default bodies of the game shell's calls into unported modules
// (see GameShellHooks.h).
#include "ape/world/ApeSceneSetup.h"
#include "sly/entity/Entity.h"
#include "sly/game/GameShellHooks.h"
#include "sly/game/goals/JobManager.h"
#include "sly/components/Binocucom.h"

namespace sly {

bool GadgetsAllowPause() { return components::BinocucomComponent::AllowPause(); }
void SetGadgetsPaused(bool paused) { components::BinocucomComponent::SetAllPaused(paused); }
void TravelTargetDeclined(entity::Entity*) {}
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
bool AiDebugMeterSwitch() { return false; }
int CharacterState(const entity::Entity*, uint32_t) { return 0; }
void CameraMode1SetTarget(void*, entity::Entity*) {}
void CharacterThrowTowards(entity::Entity*, const ape::Vec3&) {}
void CharacterDropTowards(entity::Entity*, const ape::Vec3&) {}
void Component24Restart(entity::EntityComponent*, bool) {}
int VehicleDefCameraKind(const void*) { return 1; }
float VehicleDefCameraFov(const void*) { return 55.0f; }
void HudFrameBegin(float) {}
void SetEngineUpdateMasks(uint8_t mask) { ape::world::SetUpdateMasks(mask); }
void HudFrameEnd(float) {}
void LoadingScreenGuiHide() {}
void LoadingScreenGuiShow() {}
void* LoadingScreenGuiResource() { return nullptr; }
bool LoadingScreenThreadRunning() { return false; }
void PhysicsMemoryGarbageCollect() {}

int32_t CharacterPower(const entity::Entity*) { return 0; }
int32_t CharacterPowerMax(const entity::Entity*) { return 0; }
// TODO(0x001753C0 Character::SetPower)
void CharacterSetPower(entity::Entity*, int32_t) {}
int32_t CharacterBombs(const entity::Entity*) { return 0; }
// TODO(0x0016B5F0 Character::SetBombs)
void CharacterSetBombs(entity::Entity*, int32_t) {}
void JobManagerCollectMask(entity::Entity* pickup)
{
    if (game::JobManager* jobs = game::GetJobManager())
        jobs->CollectMask(pickup);
}

} // namespace sly
