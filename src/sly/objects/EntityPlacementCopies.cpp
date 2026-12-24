// openTIT - Placement copies (slot 2 of the placement classes): each hands
// its fields to the instance description an entity is constructed from.
// See EntityPlacements.h for the layouts.
#include "sly/objects/EntityPlacements.h"

#include "platform/Platform.h"

namespace sly {
namespace objects {

namespace {

// Placement words that keep only their top two bits (30/31) in the
// description.
uint32_t TakeTopBits(uint32_t into, uint32_t from)
{
    return (into & 0x3FFFFFFFu) | (from & 0xC0000000u);
}

// Copies x, y and z (the fourth lane stays).
void CopyXYZ(ape::Vec3& to, const ape::Vec3& from)
{
    to = {from.x, from.y, from.z, to.pad};
}

void CopyPhysical(PhysicalSettings& to, const PhysicalSettings& from)
{
    CopyXYZ(to.velocity, from.velocity);
    CopyXYZ(to.rotation, from.rotation);
    to.gravityScalar = from.gravityScalar;
}

// Appends the 0x4A meaningful bytes of every override record.
void AppendOverrides(ape::ApeTArray<ScriptPropertyOverride>& to, const ape::ApeTArray<ScriptPropertyOverride>& from)
{
    for (const ScriptPropertyOverride& record : from)
        to.PushBack(record);
}

} // namespace

void WarnPlacementClass(const char* placementName)
{
    plat::Log(plat::LogLevel::Warning, "Placement '%s' is of another class than the definition it spawns\n",
              placementName);
}

// @func 0x000DFBFC ScriptedEntityPlacement::FillInstanceDesc
void ScriptedEntityPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    EntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<ScriptedInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.healthMax = healthMax;
    desc.scriptLifetime = scriptLifetime;
    desc.field_C0 = field_E4;
    desc.field_C4 = field_E8;
    AppendOverrides(desc.overridesA, overridesA);
    AppendOverrides(desc.overridesB, overridesB);
}

// @func 0x000E44C0 ActorPlacement::FillInstanceDesc
void ActorPlacement::FillInstanceDesc(EntityInstanceDesc& desc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(desc);
}

// @func 0x000EB080 PhysicalEntityPlacement::FillInstanceDesc
void PhysicalEntityPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<PhysicalInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    CopyPhysical(desc.settings, settings);
    desc.owner = owner;
}

// @func 0x00168114 RigidPropPlacement::FillInstanceDesc
void RigidPropPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<RigidPropInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    CopyPhysical(desc.settings, settings);
    desc.user = user;
}

// @func 0x0016CCD8 CompoundEntityPlacement::FillInstanceDesc
void CompoundEntityPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(baseDesc);
    if (auto* typed = TypedDesc<CompoundEntityInstanceDesc>(baseDesc, name))
        typed->field_C8 = field_EC;
}

// @func 0x00177FB4 AlterEgoPlacement::FillInstanceDesc
void AlterEgoPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<AlterEgoInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    CopyPhysical(desc.settings, settings);
    desc.user = user;
    desc.mass = mass;
    desc.gravityScalar = gravityScalar;
    desc.field_100[0] = field_120[0];
    desc.field_100[1] = field_120[1];
    // Placement bit 30 decides description flag 12 again.
    desc.flags = (desc.flags & ~EntityInstanceDesc::kDesc_PlacementBit30) |
                 ((bits84 >> 18) & EntityInstanceDesc::kDesc_PlacementBit30);
}

// @func 0x0017F318 SystemCrackerShipPlacement::FillInstanceDesc
void SystemCrackerShipPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<SystemCrackerShipInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    CopyPhysical(desc.settings, settings);
    desc.speed = speed;
    desc.field_F8 = field_118;
    desc.stopDamp = stopDamp;
    desc.rotDamp = rotDamp;
    desc.rotStrength = rotStrength;
    desc.reticle = reticle;
    desc.reticleDistance = reticleDistance;
    desc.field_110 = field_130;
    desc.gunObj = gunObj;
    desc.field_118 = field_138;
    desc.field_11C = field_13C;
    desc.field_120 = field_140;
    desc.user = user;
}

// @func 0x00191024 SystemCrackerDronePlacement::FillInstanceDesc
void SystemCrackerDronePlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<SystemCrackerDroneInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    CopyPhysical(desc.settings, settings);
    desc.speed = speed;
    desc.turnSpeed = turnSpeed;
    desc.shootRadius = shootRadius;
    desc.field_100 = field_120;
    desc.gunObject = gunObject;
    desc.field_108 = field_128;
    desc.field_10C = field_12C;
    desc.radius = radius;
    desc.field_114 = field_134;
    desc.field_118 = field_138;
    desc.field_11C = field_13C;
    desc.field_120 = field_140;
    desc.field_124 = field_144;
    desc.user = user;
}

// @func 0x001A5FF4 BreakableChainPlacement::FillInstanceDesc
void BreakableChainPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    EntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<BreakableChainInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    for (const BreakableChainPiece& piece : pieces)
        desc.pieces.PushBack(piece);
}

// @func 0x001A7D48 ChainPlacement::FillInstanceDesc
void ChainPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    EntityPlacement::FillInstanceDesc(baseDesc);
    if (auto* typed = TypedDesc<ChainInstanceDesc>(baseDesc, name))
        typed->field_90 = field_B4;
}

// @func 0x001AA57C ActorGroupPlacement::FillInstanceDesc
void ActorGroupPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<ActorGroupInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    for (int i = 0; i < 4; ++i)
        desc.field_D0[i] = field_F0[i];
    desc.field_E0 = field_100;
}

// @func 0x001ABA70 DamageMoverActorPlacement::FillInstanceDesc
void DamageMoverActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<DamageMoverActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    for (int i = 0; i < 5; ++i)
        desc.field_D0[i] = field_F0[i];
    desc.flags_E4 = TakeTopBits(desc.flags_E4, flags_104);
}

// @func 0x001AE3B4 GadgetActorPlacement::FillInstanceDesc
void GadgetActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<GadgetActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.timeOffset = timeOffset;
    for (int i = 0; i < 7; ++i)
        desc.slotTimes[i] = slotTimes[i];
    // Flags 17-31 give way to the sound flag.
    desc.flags = (desc.flags & 0x1FFFFu) | EntityInstanceDesc::kDesc_Sound;
}

// @func 0x001B0654 RollerActorPlacement::FillInstanceDesc
void RollerActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<RollerActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.field_D0[0] = field_F0[0];
    desc.field_D0[1] = field_F0[1];
    desc.flags_DC = TakeTopBits(desc.flags_DC, flags_FC);
    desc.field_D0[2] = field_F0[2];
}

// @func 0x001B29B8 PullHookActorPlacement::FillInstanceDesc
void PullHookActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<PullHookActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    for (int i = 0; i < 5; ++i)
        desc.field_D0[i] = field_F0[i];
}

// @func 0x001B57A4 PushBlockPlacement::FillInstanceDesc
void PushBlockPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<PushBlockInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.moveSpeed = moveSpeed;
    for (const Entry& entry : field_EC)
        desc.field_C8.PushBack(entry);
}

// @func 0x001BB920 RopePlacement::FillInstanceDesc
void RopePlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    EntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<RopeInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    CopyXYZ(desc.field_90, field_C0);
    CopyXYZ(desc.field_A0, field_D0);
    desc.field_B0 = field_E0;
    desc.field_B4 = field_E4;
    if (field_E8)
        desc.field_BC = field_E8;
}

// @func 0x001BDFE8 SpringboardActorPlacement::FillInstanceDesc
// NOTE: skips the actor step and uses the scripted copy directly (the same
// work on the console).
void SpringboardActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<SpringboardActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.launchVel = launchVel;
    for (int i = 0; i < 3; ++i) {
        desc.field_D0[i] = launchRot[i];
        desc.field_E8[i] = field_108[i];
    }
}

// @func 0x001BF6C0 DamageSwitchActorPlacement::FillInstanceDesc
void DamageSwitchActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    GadgetActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<DamageSwitchActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.switchState = switchState;
    desc.field_F4 = field_114;
    desc.field_F8[0] = field_118[0];
    desc.field_F8[1] = field_118[1];
}

// @func 0x001C103C PressSwitchActorPlacement::FillInstanceDesc
void PressSwitchActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    GadgetActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<PressSwitchActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.field_F0 = field_110;
    desc.flags_F4 = TakeTopBits(desc.flags_F4, flags_114);
}

// @func 0x001C3308 PressDeactivateActorPlacement::FillInstanceDesc
void PressDeactivateActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    GadgetActorPlacement::FillInstanceDesc(baseDesc);
    if (auto* typed = TypedDesc<PressDeactivateActorInstanceDesc>(baseDesc, name))
        typed->activationTime = activationTime;
}

// @func 0x001C6FB0 DamageVolumeActorPlacement::FillInstanceDesc
void DamageVolumeActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    GadgetActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<DamageVolumeActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.activationSpln = activationSpln;
    desc.activationTrigger = activationTrigger;
    desc.detectRadius = detectRadius;
    desc.activationRadius = activationRadius;
    desc.flags_2E0 = TakeTopBits(desc.flags_2E0, flags_300);
    desc.records = records;
}

// @func 0x001CBD04 TurretActorPlacement::FillInstanceDesc
void TurretActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    GadgetActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<TurretActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.activationTrigger = activationTrigger;
    for (int i = 0; i < 7; ++i)
        desc.field_F4[i] = field_114[i];
    desc.field_110 = field_130;
    desc.field_114[0] = field_134[0];
    desc.field_114[1] = field_134[1];
}

// @func 0x001D4620 RadiusActivateActorPlacement::FillInstanceDesc
void RadiusActivateActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    GadgetActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<RadiusActivateActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.activationTrigger = activationTrigger;
    desc.detectRadius = detectRadius;
}

// @func 0x001D80C4 InputMoverActorPlacement::FillInstanceDesc
void InputMoverActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<InputMoverActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    CopyXYZ(desc.field_D0, camOffset);
    CopyXYZ(desc.field_E0, field_100);
    for (int i = 0; i < 4; ++i)
        desc.field_F0[i] = field_110[i];
    desc.block = block;
    desc.flags_144 = TakeTopBits(desc.flags_144, flags_164);
}

// @func 0x001DEB58 PlayerTurretPlacement::FillInstanceDesc
void PlayerTurretPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<PlayerTurretInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.field_D0[0] = field_F0[0];
    desc.field_D0[1] = field_F0[1];
}

// @func 0x001E6F3C SafePlacement::FillInstanceDesc
void SafePlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<SafeInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.rewardDefName = rewardDefName;
    for (int i = 0; i < 3; ++i)
        desc.rewardOffset[i] = rewardOffset[i];
    desc.openScript = openScript;
}

// @func 0x001ED4F0 TargetRangeActorPlacement::FillInstanceDesc
void TargetRangeActorPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<TargetRangeActorInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.field_D0[0] = field_F0[0];
    desc.field_D0[1] = field_F0[1];
    desc.field_D8[0] = field_F8[0];
    desc.field_D8[1] = field_F8[1];
    for (int i = 0; i < 9; ++i)
        desc.names[i] = names[i];
    desc.projectileSpeed = projectileSpeed;
    desc.chargeSpeed = chargeSpeed;
    desc.field_10C = field_12C;
    desc.field_110 = field_130;
    for (int i = 0; i < 8; ++i)
        desc.field_114[i] = field_134[i];
}

// @func 0x00204AE0 BentleyRemotePlacement::FillInstanceDesc
void BentleyRemotePlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<BentleyRemoteInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    CopyPhysical(desc.settings, settings);
    desc.field_F4 = field_114;
    for (int i = 0; i < 3; ++i)
        desc.field_F8[i] = field_118[i];
}

// @func 0x0020AB8C GuideMarkerPlacement::FillInstanceDesc
void GuideMarkerPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    EntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<GuideMarkerInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    desc.label = label;
    desc.field_94 = field_B8;
}

// @func 0x001FAD7C ItemPlacement::FillInstanceDesc
void ItemPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ScriptedEntityPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<ItemInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    CopyPhysical(desc.settings, settings);
    desc.mass = mass;
    desc.gravityScalar = gravityScalar;
    desc.flags = (desc.flags & ~EntityInstanceDesc::kDesc_PlacementBit30) |
                 ((bits84 >> 18) & EntityInstanceDesc::kDesc_PlacementBit30);
    desc.field_FC = field_11C;
}

// @func 0x001FF404 CollectItemPlacement::FillInstanceDesc
// NOTE: the console repeats the Item copy inline.
void CollectItemPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ItemPlacement::FillInstanceDesc(baseDesc);
    if (auto* typed = TypedDesc<CollectItemInstanceDesc>(baseDesc, name))
        typed->field_FD = field_11D;
}

// @func 0x001F6238 TimedStealPropPlacement::FillInstanceDesc
void TimedStealPropPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    ActorPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<TimedStealPropInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    auto& desc = *typed;
    CopyXYZ(desc.field_E0, field_100);
    desc.rotation = rotation;
    desc.field_D0 = field_F0;
    desc.stealTime = stealTime;
    desc.failDamage = failDamage;
    desc.field_108 = field_128;
    desc.field_10C = field_12C;
    desc.field_110 = field_130;
}

} // namespace objects
} // namespace sly
