// openTIT - Definition factories of the actor classes (ActorDefLoaders.cpp).
// Each takes the loader's shared description and the "from" parent (may be
// null) and returns the new definition.
#pragma once

#include "sly/entity/EntityDef.h"

namespace ape::xml { class XmlElement; }

namespace sly {
namespace entity {

#define SLY_DECLARE_DEF_FACTORY(name)                                                                             \
    EntityDef* name(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,          \
                    const EntityDef* parent)

SLY_DECLARE_DEF_FACTORY(CreateActorGroupDef);        // 0x201FA54F
SLY_DECLARE_DEF_FACTORY(CreateDamageMoverActorDef);   // "DamageMover"
SLY_DECLARE_DEF_FACTORY(CreateDispenserActorDef);        // "Dispenser"
SLY_DECLARE_DEF_FACTORY(CreateRollerActorDef);       // "Roller"
SLY_DECLARE_DEF_FACTORY(CreatePullHookActorDef);       // "PullHook"
SLY_DECLARE_DEF_FACTORY(CreateTeleporterActorDef);       // 0xC475D118 "Teleporter"
SLY_DECLARE_DEF_FACTORY(CreateInteractivePropDef);   // 0x044344C9
SLY_DECLARE_DEF_FACTORY(CreateSearchlightDef);       // 0x6F429D34
SLY_DECLARE_DEF_FACTORY(CreateTargetRangeActorDef);        // 0x55B67D7C
SLY_DECLARE_DEF_FACTORY(CreateTimedStealPropDef);  // 0x6927A078
SLY_DECLARE_DEF_FACTORY(CreateGadgetActorDef);        // 0x7CDC084C
SLY_DECLARE_DEF_FACTORY(CreateRadiusActivateActorDef);  // "RadiusActivate"
SLY_DECLARE_DEF_FACTORY(CreateSentryLightActorDef);  // 0xEE9D8477 "SentryLight"
SLY_DECLARE_DEF_FACTORY(CreateDamageSwitchActorDef);  // "DmgSwitch"
SLY_DECLARE_DEF_FACTORY(CreatePressSwitchActorDef);  // "PressSwitch"
SLY_DECLARE_DEF_FACTORY(CreateWindVolumeActorDef);  // "GadgetTriggerWind"
SLY_DECLARE_DEF_FACTORY(CreatePressDeactivateActorDef);  // "PressDeactivate"
SLY_DECLARE_DEF_FACTORY(CreateDamageVolumeActorDef);  // "GadgetTriggerDamage"
SLY_DECLARE_DEF_FACTORY(CreatePlayerTurretDef);  // 0xB3748711 (the player turret prop)
SLY_DECLARE_DEF_FACTORY(CreateInputMoverActorDef);       // 0x70542137 (the input mover)
SLY_DECLARE_DEF_FACTORY(CreateTurretActorDef);  // 0x942B64F0 (the gadget turret)
SLY_DECLARE_DEF_FACTORY(CreateSafeDef);              // "Safe"
SLY_DECLARE_DEF_FACTORY(CreateSpringboardActorDef); // 0x554FC0D9
// Physical classes (PhysicalEntityDefs.cpp).
SLY_DECLARE_DEF_FACTORY(CreateProjectileMineDef);    // 0xBC13B5BC
SLY_DECLARE_DEF_FACTORY(CreateProjectileDef);        // "ProjectileMissile"
SLY_DECLARE_DEF_FACTORY(CreateSplineProjectileDef);       // "ProjectileSpline"

} // namespace entity
} // namespace sly
