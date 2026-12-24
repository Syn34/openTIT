// openTIT - Destructors of the actor variant definitions (see ActorDefs.h).
// All of them only run the base destructor (and free their own arrays,
// which are members here).
#include "sly/entity/ActorDefs.h"

#include "sly/entity/GameEntityHooks.h"

namespace sly {
namespace entity {

// @func 0x007511B8 ActorGroupDef::~ActorGroupDef
// @func 0x007511E8 ActorGroupDef::~ActorGroupDef (deleting)
ActorGroupDef::~ActorGroupDef() = default;

// @func 0x00751948 DamageMoverActorDef::~DamageMoverActorDef
// @func 0x00751978 DamageMoverActorDef::~DamageMoverActorDef (deleting)
DamageMoverActorDef::~DamageMoverActorDef() = default;

// @func 0x00751F4C DispenserActorDef::~DispenserActorDef
// @func 0x00751F7C DispenserActorDef::~DispenserActorDef (deleting)
DispenserActorDef::~DispenserActorDef() = default;

// @func 0x00752550 RollerActorDef::~RollerActorDef
// @func 0x00752580 RollerActorDef::~RollerActorDef (deleting)
RollerActorDef::~RollerActorDef() = default;

// @func 0x00752B54 PullHookActorDef::~PullHookActorDef
// @func 0x00752B84 PullHookActorDef::~PullHookActorDef (deleting)
PullHookActorDef::~PullHookActorDef() = default;

// @func 0x00753AAC SpringboardActorDef::~SpringboardActorDef
// @func 0x00753ADC SpringboardActorDef::~SpringboardActorDef (deleting)
SpringboardActorDef::~SpringboardActorDef() = default;

// @func 0x00755FF8 InputMoverActorDef::~InputMoverActorDef
// @func 0x00756028 InputMoverActorDef::~InputMoverActorDef (deleting)
InputMoverActorDef::~InputMoverActorDef() = default;

// @func 0x007565FC InteractivePropDef::~InteractivePropDef
// @func 0x0075662C InteractivePropDef::~InteractivePropDef (deleting)
InteractivePropDef::~InteractivePropDef() = default;

// @func 0x00757390 TeleporterActorDef::~TeleporterActorDef
// @func 0x007573C0 TeleporterActorDef::~TeleporterActorDef (deleting)
TeleporterActorDef::~TeleporterActorDef() = default;

// @func 0x00757418 TeleporterActorDef::Spawn
Entity* TeleporterActorDef::Spawn(EntityPlacement* placement)
{
    (void)placement;
    return nullptr;
}

// @func 0x00757420 TargetRangeActorDef::~TargetRangeActorDef
// @func 0x00757450 TargetRangeActorDef::~TargetRangeActorDef (deleting)
TargetRangeActorDef::~TargetRangeActorDef() = default;

// @func 0x0075757C TimedStealPropDef::~TimedStealPropDef
// @func 0x007575AC TimedStealPropDef::~TimedStealPropDef (deleting)
TimedStealPropDef::~TimedStealPropDef() = default;

// @func 0x007540B0 DamageSwitchActorDef::~DamageSwitchActorDef
// @func 0x007540E0 DamageSwitchActorDef::~DamageSwitchActorDef (deleting)
DamageSwitchActorDef::~DamageSwitchActorDef() = default;

// @func 0x00754430 PressSwitchActorDef::~PressSwitchActorDef
// @func 0x00754460 PressSwitchActorDef::~PressSwitchActorDef (deleting)
PressSwitchActorDef::~PressSwitchActorDef() = default;

// @func 0x007547A8 PressDeactivateActorDef::~PressDeactivateActorDef
// @func 0x0075483C PressDeactivateActorDef::~PressDeactivateActorDef (deleting)
PressDeactivateActorDef::~PressDeactivateActorDef() = default;

// @func 0x00754A18 DamageVolumeActorDef::~DamageVolumeActorDef
// @func 0x00754A48 DamageVolumeActorDef::~DamageVolumeActorDef (deleting)
DamageVolumeActorDef::~DamageVolumeActorDef() = default;

// @func 0x00754D90 WindVolumeActorDef::~WindVolumeActorDef
// @func 0x00754DC0 WindVolumeActorDef::~WindVolumeActorDef (deleting)
WindVolumeActorDef::~WindVolumeActorDef() = default;

// @func 0x00755034 TurretActorDef::~TurretActorDef
// @func 0x00755064 TurretActorDef::~TurretActorDef (deleting)
TurretActorDef::~TurretActorDef() = default;

// @func 0x00755190 SentryLightActorDef::~SentryLightActorDef
// @func 0x007551C0 SentryLightActorDef::~SentryLightActorDef (deleting)
SentryLightActorDef::~SentryLightActorDef() = default;

// @func 0x00755218 RadiusActivateActorDef::~RadiusActivateActorDef
// @func 0x00755248 RadiusActivateActorDef::~RadiusActivateActorDef (deleting)
RadiusActivateActorDef::~RadiusActivateActorDef() = default;

// @func 0x0075399C EntityDefRope::~EntityDefRope
// @func 0x007539CC EntityDefRope::~EntityDefRope (deleting)
EntityDefRope::~EntityDefRope() = default;

// @func 0x00757A3C CollectItemDef::~CollectItemDef
// @func 0x00758A3C CollectItemDef::~CollectItemDef (deleting)
CollectItemDef::~CollectItemDef() = default;

// @func 0x00750EAC BreakableChainDef::~BreakableChainDef
// @func 0x00750F14 BreakableChainDef::~BreakableChainDef (deleting)
BreakableChainDef::~BreakableChainDef() = default;

// @func 0x007549BC PressDeactivateActor::Slot65
bool PressDeactivateActor::Slot65() { return EntityGetState(this, 0) == 1; }

} // namespace entity
} // namespace sly
