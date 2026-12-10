// openTIT - Default bodies of the game shell's calls into unported modules
// (see GameShellHooks.h).
#include "sly/LoadingScreen.h"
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
void Component24Restart(entity::EntityComponent*, bool) {}
int VehicleDefCameraKind(const void*) { return 1; }
float VehicleDefCameraFov(const void*) { return 55.0f; }
void HudFrameBegin(float dt) { hud::BeginFrame(dt); }
void SetEngineUpdateMasks(uint8_t mask) { ape::world::SetUpdateMasks(mask); }
void HudFrameEnd(float dt) { hud::EndFrame(dt); }
void LoadingScreenGuiShow() { LoadingScreenPrepareGui(); }
void* LoadingScreenGuiResource() { return LoadingScreenGuiImage(); }
bool AppPollSystemState() { return PollSystemState(); }

namespace {
void (*g_loadingScreenPump)() = nullptr;   // 0x011DE094 +0x14 (wait callback record)
} // namespace
void SetLoadingScreenPump(void (*pump)()) { g_loadingScreenPump = pump; }
void RunLoadingScreenPump()
{
    if (g_loadingScreenPump)
        g_loadingScreenPump();
}
void PhysicsMemoryGarbageCollect() {}

int32_t CharacterPower(const entity::Entity*) { return 0; }
int32_t CharacterPowerMax(const entity::Entity*) { return 0; }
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
