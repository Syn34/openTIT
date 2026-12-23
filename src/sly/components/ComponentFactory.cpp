// openTIT - Component factory: builds a component from its description.
#include "sly/components/WheelchairComponent.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/BallRoll.h"
#include "sly/components/BuoyancyComponent.h"
#include "sly/components/RadarComponent.h"
#include "sly/components/Binocucom.h"
#include "sly/components/WeaponComponent.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/ComponentDescs.h"
#include "sly/components/ComponentDescs2.h"
#include "sly/components/Components.h"
#include "sly/components/ContextualMarker.h"
#include "sly/components/ControlComponents.h"
#include "sly/components/CustomModel.h"
#include "sly/components/DamageSequence.h"
#include "sly/components/InventoryDescs.h"
#include "sly/components/MonsterCloset.h"
#include "sly/components/OffscreenMarker.h"
#include "sly/components/FacePlayer.h"
#include "sly/components/FxComponent.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ProcAnim.h"
#include "sly/components/ProcEyes.h"
#include "sly/components/ProjectorComponent.h"
#include "sly/components/SplineFollower.h"
#include "sly/components/ReceptacleComponent.h"
#include "sly/components/ShootingComponent.h"
#include "sly/components/SimplePhysics.h"
#include "sly/components/PulseField.h"
#include "sly/components/SystemCracker.h"
#include "sly/components/JumpRope.h"
#include "sly/components/TargetingComponent.h"
#include "sly/components/TrackerComponent.h"
#include "sly/components/WallClimb.h"
#include "sly/entity/EntityHooks.h"
#include "sly/levels/ai/AIBossGrizz.h"
#include "sly/levels/ai/AIComponent.h"

namespace sly {
namespace entity {

using namespace components;

namespace {

// The factory builds type 0x0D through CreateAIComponent and then swaps in
// its own vtable (0x00B1D2C8): an AI component whose only override is the
// destructor emitted next to the other component classes.
class FactoryAIComponent : public levels::ai::AIComponent {
public:
    explicit FactoryAIComponent(const levels::ai::AIComponentDesc* desc) : AIComponent(desc) {}
    ~FactoryAIComponent() override;
};

// @func 0x00765B64 FactoryAIComponent::~FactoryAIComponent
// @func 0x00765B94 FactoryAIComponent::~FactoryAIComponent (deleting)
FactoryAIComponent::~FactoryAIComponent() = default;

} // namespace

// @func 0x002635E8 CreateComponent
// A switch over the description type (0x00-0x30; AI components go through
// the AI factory). Unknown types give null.
EntityComponent* CreateComponent(ComponentDesc* desc)
{
    if (!desc)
        return nullptr;
    switch (desc->type) {
    case kCompDesc_Physics: {
        // The body starts where its owner stands; players and other characters are on
        // collision layers of their own.
        auto* physics = static_cast<PhysicsComponentDesc*>(desc);
        if (const entity::Entity* owner = physics->owner) {
            physics->transform = owner->transform;
            physics->field60 = (owner->classBits & 1) ? 0 : 1;
        }
        return new PhysicsComponent(physics);
    }
    case kCompDesc_Targeting:
        return new TargetingComponent(static_cast<TargetingComponentDesc*>(desc));
    case kCompDesc_Combat:
        return new CombatComponent(static_cast<CombatComponentDesc*>(desc));
    case kCompDesc_Anim:
        return new AnimComponent(static_cast<AnimComponentDesc*>(desc));
    case kCompDesc_FacePlayer:
        return new FacePlayerComponent(static_cast<FacePlayerComponentDesc*>(desc));
    case kCompDesc_Projector:
        return new ProjectorComponent(static_cast<ProjectorComponentDesc*>(desc));
    case kCompDesc_CustomModel:
        return new CustomModelComponent(static_cast<CustomModelComponentDesc*>(desc));
    case kCompDesc_ProcAnim:
        return new ProcAnimComponent(static_cast<ProcAnimComponentDesc*>(desc));
    case kCompDesc_ProcEyes:
        return new ProcEyesComponent(static_cast<ProcEyesComponentDesc*>(desc));
    case kCompDesc_FX:
        return new FxComponent(static_cast<FxComponentDesc*>(desc));
    case kCompDesc_ContextualMarker:
        return new ContextualMarkerComponent(static_cast<ContextualMarkerComponentDesc*>(desc));
    case 0x05:
        return new ControlPlayerComponent(static_cast<ControlComponentDesc*>(desc));
    case 0x07:
        return new ControlPassiveComponent(desc);
    case 0x08:
        return new ControlScriptedA(desc);
    case 0x09:
        return new ControlVehicleComponent(static_cast<ControlComponentDesc*>(desc));
    case 0x0A:
        return new ControlScriptedB(desc);
    case 0x0B:
        return new ControlRadarComponent(static_cast<ControlComponentDesc*>(desc));
    case 0x0C:
        return new ControlScriptedC(desc);
    case 0x0D:
        return new FactoryAIComponent(static_cast<levels::ai::AIComponentDesc*>(desc));
    case 0x30:
        return new levels::ai::BossGrizzComponent(static_cast<levels::ai::BossGrizzDesc*>(desc));
    case kCompDesc_ControlAI:
        return new ControlAIComponent(static_cast<ControlAIComponentDesc*>(desc));
    case kCompDesc_AnimMap:
        return new AnimMapComponent(static_cast<AnimMapComponentDesc*>(desc));
    case kCompDesc_IK:
        return new IKComponent(static_cast<IKComponentDesc*>(desc));
    case kCompDesc_Inventory:
        return new InventoryComponent(static_cast<InventoryComponentDesc*>(desc));
    case kCompDesc_RadarBlip:
        return new RadarBlipComponent(static_cast<RadarBlipComponentDesc*>(desc));
    case kCompDesc_Interact:
        return new InteractionComponent(static_cast<InteractComponentDesc*>(desc));
    case kCompDesc_Buoyancy:
        return new BuoyancyComponent(static_cast<BuoyancyComponentDesc*>(desc));
    case kCompDesc_Receptacle:
        return new ReceptacleComponent(static_cast<ReceptacleComponentDesc*>(desc));
    case kCompDesc_Mover:
        return new MoverComponent(static_cast<MoverComponentDesc*>(desc));
    case kCompDesc_OffscreenMarker:
        return new OffscreenMarkerComponent(static_cast<OffscreenMarkerComponentDesc*>(desc));
    case kCompDesc_SimplePhysics:
        return new SimplePhysicsComponent(static_cast<SimplePhysicsComponentDesc*>(desc));
    case kCompDesc_AeSpline:
        return new SplineFollowerComponent(desc);
    case 0x23:
        return new ControlExtComponent(desc);
    case kCompDesc_Wheelchair:
        return new WheelchairComponent(static_cast<WheelchairComponentDesc*>(desc));
    case kCompDesc_Tracker:
        return new TrackerComponent(static_cast<TrackerComponentDesc*>(desc));
    case kCompDesc_Vortex:
        return new VortexComponent(static_cast<VortexComponentDesc*>(desc));
    case kCompDesc_Scoring:
        return new ScoringComponent(static_cast<ScoringComponentDesc*>(desc));
    case kCompDesc_SystemCracker:
        return new SystemCrackerComponent(static_cast<SystemCrackerComponentDesc*>(desc));
    case kCompDesc_JumpRope:
        return new JumpRopeComponent(static_cast<JumpRopeComponentDesc*>(desc));
    case kCompDesc_MagNet:
        return new MagNetComponent(static_cast<MagNetComponentDesc*>(desc));
    case kCompDesc_SpeedBoost:
        return new SpeedBoostComponent(static_cast<SpeedBoostComponentDesc*>(desc));
    case kCompDesc_MonsterCloset:
        return new MonsterClosetComponent(static_cast<MonsterClosetComponentDesc*>(desc));
    case kCompDesc_Weapon:
        return new WeaponComponent(static_cast<WeaponComponentDesc*>(desc));
    case kCompDesc_Radar:
        return new RadarComponent(static_cast<RadarComponentDesc*>(desc));
    case kCompDesc_Binocucom:
        return new BinocucomComponent(static_cast<BinocucomComponentDesc*>(desc));
    case kCompDesc_WallClimb:
        return new WallClimbComponent(static_cast<WallClimbComponentDesc*>(desc));
    case kCompDesc_BallRoll:
        return new BallRollComponent(static_cast<BallRollComponentDesc*>(desc));
    case kCompDesc_Shooting:
        return new ShootingComponent(static_cast<ShootingComponentDesc*>(desc));
    case kCompDesc_DamageSequence:
        return new DamageSequenceComponent(static_cast<DamageSequenceComponentDesc*>(desc));
    default:
        return nullptr;
    }
}

} // namespace entity
} // namespace sly
