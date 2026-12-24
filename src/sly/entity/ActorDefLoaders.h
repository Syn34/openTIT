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
SLY_DECLARE_DEF_FACTORY(CreateHitCounterActorDef);   // "DamageMover"
SLY_DECLARE_DEF_FACTORY(CreateWatchActorDef);        // "Dispenser"
SLY_DECLARE_DEF_FACTORY(CreateSignalActorDef);       // 0x906A55EA
SLY_DECLARE_DEF_FACTORY(CreateActorB15E60Def);       // "PullHook"
SLY_DECLARE_DEF_FACTORY(CreateObjectActorDef);       // 0xC475D118 "Teleporter"
SLY_DECLARE_DEF_FACTORY(CreateInteractivePropAUseDef);   // 0x044344C9
SLY_DECLARE_DEF_FACTORY(CreateSearchlightDef);       // 0x6F429D34
SLY_DECLARE_DEF_FACTORY(CreateTweenActorDef);        // 0x55B67D7C
SLY_DECLARE_DEF_FACTORY(CreateInteractivePropBDef);  // 0x6927A078
SLY_DECLARE_DEF_FACTORY(CreateSoundActorDef);        // 0x7CDC084C
SLY_DECLARE_DEF_FACTORY(CreateSoundActorB17728Def);  // "RadiusActivate"
SLY_DECLARE_DEF_FACTORY(CreateSoundActorB174C0Def);  // 0xEE9D8477 "SentryLight"
SLY_DECLARE_DEF_FACTORY(CreateSoundActorB16678Def);  // "DmgSwitch"
SLY_DECLARE_DEF_FACTORY(CreateSoundActorB168E0Def);  // "PressSwitch"
SLY_DECLARE_DEF_FACTORY(CreateSoundActorB17008Def);  // 0x4F590DD4
SLY_DECLARE_DEF_FACTORY(CreateSoundActorB16B48Def);  // "PressDeactivate"
SLY_DECLARE_DEF_FACTORY(CreateSoundActorB16DB0Def);  // 0xBC6FA23B
SLY_DECLARE_DEF_FACTORY(CreateInteractivePropADef);  // 0xB3748711 (the player turret prop)
SLY_DECLARE_DEF_FACTORY(CreateActorB17990Def);       // 0x70542137 (the input mover)
SLY_DECLARE_DEF_FACTORY(CreateSoundActorB17270Def);  // 0x942B64F0 (the gadget turret)
SLY_DECLARE_DEF_FACTORY(CreateSafeDef);              // 0x0026B78D
SLY_DECLARE_DEF_FACTORY(CreateScriptObjectActorDef); // 0x554FC0D9
// Physical classes (PhysicalEntityDefs.cpp).
SLY_DECLARE_DEF_FACTORY(CreateProjectileMineDef);    // 0xBC13B5BC
SLY_DECLARE_DEF_FACTORY(CreateProjectileDef);        // "ProjectileMissile"
SLY_DECLARE_DEF_FACTORY(CreateProjectileBDef);       // "ProjectileSpline"

} // namespace entity
} // namespace sly
