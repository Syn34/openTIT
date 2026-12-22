// Game-side Havok helper classes the game linked next to its own physics glue
// (0x00770F08-0x00771CB8): the no-collide collision filter's destructors, the game's
// broad-phase border, the foot-placement raycast interface and its closest-hit collector.
#include "middleware/havok/hkBroadPhaseBorder.h"
#include "middleware/havok/hkClassRegistry.h"
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkInterfaceDtors.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkWorldCinfo.h"
#include "middleware/havok/hkWorldListeners.h"
#include "sly/physics/PhysicsWorld.h"

#include <initializer_list>

namespace hk {

// ---------------------------------------------------------------------------
// NoCollideCollisionFilter: an hkpCollisionFilter (console vtable 0x00B1F378) whose
// isCollisionEnabled overloads all reject the pair (see reject_all_filter below). It is
// an hkReferencedObject plus the four filter interfaces (collidable, shape-collection,
// ray-shape-collection, ray-collidable; bases at +8, +0xC, +0x10, +0x14). None of the
// bases own anything, so its destructor only rewinds the vtables; the deleting
// variant frees the object with its recorded size. The thunks enter through each of
// the four interface bases.
namespace {
// The four filter interfaces (console vtables 0x00B1F228 at +8, 0x00B1F250 at +0xC,
// 0x00B1F26C at +0x10, 0x00B1F23C at +0x14). Their destructors were emitted next to
// the listener: each only rewinds the vtable, the deleting one frees through the heap.
struct FilterInterfaceA { virtual ~FilterInterfaceA(); };
struct FilterInterfaceB { virtual ~FilterInterfaceB(); };
struct FilterInterfaceC { virtual ~FilterInterfaceC(); };
struct FilterInterfaceD { virtual ~FilterInterfaceD(); };

// @func 0x007703D0 FilterInterfaceA::~FilterInterfaceA
// @func 0x007703E0 FilterInterfaceA::~FilterInterfaceA (deleting)
FilterInterfaceA::~FilterInterfaceA() = default;
// @func 0x00770478 FilterInterfaceB::~FilterInterfaceB
// @func 0x00770488 FilterInterfaceB::~FilterInterfaceB (deleting)
FilterInterfaceB::~FilterInterfaceB() = default;
// @func 0x007704CC FilterInterfaceC::~FilterInterfaceC
// @func 0x007704DC FilterInterfaceC::~FilterInterfaceC (deleting)
FilterInterfaceC::~FilterInterfaceC() = default;
// @func 0x00770424 FilterInterfaceD::~FilterInterfaceD
// @func 0x00770434 FilterInterfaceD::~FilterInterfaceD (deleting)
FilterInterfaceD::~FilterInterfaceD() = default;

struct NoCollideCollisionFilter : ReferencedObject,
                           FilterInterfaceA,
                           FilterInterfaceB,
                           FilterInterfaceC,
                           FilterInterfaceD {
    ~NoCollideCollisionFilter() override;
    static void destroyAndFree(NoCollideCollisionFilter* listener)
    {
        ReferencedObject::deleteWithTrivialDestructor(listener);
    }
};

// @func 0x0076BE3C NoCollideCollisionFilter::~NoCollideCollisionFilter
// @func 0x0076EAEC NoCollideCollisionFilter::~NoCollideCollisionFilter (copy)
NoCollideCollisionFilter::~NoCollideCollisionFilter() = default;
} // namespace

// @func 0x00770F08 NoCollideCollisionFilter::~NoCollideCollisionFilter (deleting)
void deleteNoCollideCollisionFilter(void* listener)
{
    if (listener)
        NoCollideCollisionFilter::destroyAndFree(static_cast<NoCollideCollisionFilter*>(static_cast<ReferencedObject*>(listener)));
}

// @func 0x00770FA4 NoCollideCollisionFilter::~NoCollideCollisionFilter (deleting, thunk via 4th filter base)
void deleteNoCollideCollisionFilterFromBaseD(void* base)
{
    NoCollideCollisionFilter::destroyAndFree(static_cast<NoCollideCollisionFilter*>(static_cast<FilterInterfaceD*>(base)));
}

// @func 0x00771044 NoCollideCollisionFilter::~NoCollideCollisionFilter (deleting, thunk via 3rd filter base)
void deleteNoCollideCollisionFilterFromBaseC(void* base)
{
    NoCollideCollisionFilter::destroyAndFree(static_cast<NoCollideCollisionFilter*>(static_cast<FilterInterfaceC*>(base)));
}

// @func 0x007710E4 NoCollideCollisionFilter::~NoCollideCollisionFilter (deleting, thunk via 2nd filter base)
void deleteNoCollideCollisionFilterFromBaseB(void* base)
{
    NoCollideCollisionFilter::destroyAndFree(static_cast<NoCollideCollisionFilter*>(static_cast<FilterInterfaceB*>(base)));
}

// @func 0x00771184 NoCollideCollisionFilter::~NoCollideCollisionFilter (deleting, thunk via 1st filter base)
void deleteNoCollideCollisionFilterFromBaseA(void* base)
{
    NoCollideCollisionFilter::destroyAndFree(static_cast<NoCollideCollisionFilter*>(static_cast<FilterInterfaceA*>(base)));
}

// @func 0x00771224 NoCollideCollisionFilter::~NoCollideCollisionFilter (thunk via 4th filter base)
void destroyNoCollideCollisionFilterFromBaseD(void* base)
{
    static_cast<NoCollideCollisionFilter*>(static_cast<FilterInterfaceD*>(base))->~NoCollideCollisionFilter();
}

// @func 0x0077126C NoCollideCollisionFilter::~NoCollideCollisionFilter (thunk via 3rd filter base)
void destroyNoCollideCollisionFilterFromBaseC(void* base)
{
    static_cast<NoCollideCollisionFilter*>(static_cast<FilterInterfaceC*>(base))->~NoCollideCollisionFilter();
}

// @func 0x007712B4 NoCollideCollisionFilter::~NoCollideCollisionFilter (thunk via 2nd filter base)
void destroyNoCollideCollisionFilterFromBaseB(void* base)
{
    static_cast<NoCollideCollisionFilter*>(static_cast<FilterInterfaceB*>(base))->~NoCollideCollisionFilter();
}

// @func 0x007712FC NoCollideCollisionFilter::~NoCollideCollisionFilter (thunk via 1st filter base)
void destroyNoCollideCollisionFilterFromBaseA(void* base)
{
    static_cast<NoCollideCollisionFilter*>(static_cast<FilterInterfaceA*>(base))->~NoCollideCollisionFilter();
}

// ---------------------------------------------------------------------------
// GameBroadPhaseBorder: the game's hkpBroadPhaseBorder subclass. Anything that can
// move and leaves the broad phase is taken out of its world (fixed and keyframed
// bodies are left alone); callbacks are never postponed, and the border only
// registers itself as a world deletion listener.
namespace {
class GameBroadPhaseBorder : public BroadPhaseBorder {
public:
    explicit GameBroadPhaseBorder(sly::physics::World* world) : BroadPhaseBorder(world, Behaviour::DoNothing, false)
    {
        m_memSizeAndFlags = std::uint16_t(sizeof(GameBroadPhaseBorder));   // counted
    }

    void maxPositionExceededCallback(sly::physics::Body* body) override
    {
        if (!body || !body->IsDynamic())
            return;
        if (sly::physics::World* world = body->GetWorld())
            world->Remove(body);
    }

    void collidableAddedCallback(sly::physics::WorldObject* owner) override
    {
        if (sly::physics::Body* body = owner ? owner->AsBody() : nullptr)
            maxPositionExceededCallback(body);
    }

    // Phantom-overlap removals need no handling.
    void collidableRemovedCallback(sly::physics::WorldObject*) override {}

    // The world going away is the one the border watches: stop listening and drop the
    // reference the world held.
    void worldDeletedCallback(sly::physics::World* world) override
    {
        removeWorldDeletionListener(world, this);
        // The console leaves the post-simulation entry to die with the world; the border
        // can also be taken off a world that stays.
        removeWorldPostSimulationListener(world, this);
        removeReference();
    }
};
} // namespace

// Part of ResourceManager::SetUpLevel (0x003451C0) on the console.
BroadPhaseBorder* createGameBroadPhaseBorder(sly::physics::World* world) { return new GameBroadPhaseBorder(world); }

// @func 0x00771344 GameBroadPhaseBorder::maxPositionExceededCallback
void gameBorderMaxPositionExceeded(BroadPhaseBorder* border, sly::physics::Body* body)
{
    static_cast<GameBroadPhaseBorder*>(border)->GameBroadPhaseBorder::maxPositionExceededCallback(body);
}

// @func 0x007713C0 GameBroadPhaseBorder::collidableAddedCallback
void gameBorderCollidableAdded(BroadPhaseBorder* border, sly::physics::WorldObject* owner)
{
    static_cast<GameBroadPhaseBorder*>(border)->GameBroadPhaseBorder::collidableAddedCallback(owner);
}

// @func 0x0077142C GameBroadPhaseBorder::collidableAddedCallback (thunk via phantom overlap listener)
void gameBorderCollidableAddedFromBase(PhantomOverlapListener* base, sly::physics::WorldObject* owner)
{
    static_cast<GameBroadPhaseBorder*>(static_cast<BroadPhaseBorder*>(base))->GameBroadPhaseBorder::collidableAddedCallback(owner);
}

// @func 0x007714A0 GameBroadPhaseBorder::collidableRemovedCallback
// @func 0x007714A4 GameBroadPhaseBorder::collidableRemovedCallback (thunk via phantom overlap listener)
void gameBorderCollidableRemoved(BroadPhaseBorder* border, sly::physics::WorldObject* owner)
{
    static_cast<GameBroadPhaseBorder*>(border)->GameBroadPhaseBorder::collidableRemovedCallback(owner);
}

// @func 0x007714A8 GameBroadPhaseBorder::worldDeletedCallback
void gameBorderWorldDeleted(BroadPhaseBorder* border, sly::physics::World* world)
{
    static_cast<GameBroadPhaseBorder*>(border)->GameBroadPhaseBorder::worldDeletedCallback(world);
}

// @func 0x007714F0 GameBroadPhaseBorder::worldDeletedCallback (thunk via world deletion listener)
void gameBorderWorldDeletedFromBase(WorldDeletionListener* base, sly::physics::World* world)
{
    static_cast<GameBroadPhaseBorder*>(static_cast<BroadPhaseBorder*>(base))->GameBroadPhaseBorder::worldDeletedCallback(world);
}

// The listener slots the border leaves at the interfaces' empty defaults (the
// game's own copies in its listener vtables 0x00B1F434 / 0x00B1F468).
// The border does not react to a world being emptied.
// @func 0x0077068C GameBroadPhaseBorder::worldRemoveAllCallback
void gameBorderWorldRemoveAll(BroadPhaseBorder* /*border*/, sly::physics::World* /*world*/)
{
}

// ...nor to sleeping bodies being moved.
// @func 0x00770690 GameBroadPhaseBorder::inactiveEntityMovedCallback
void gameBorderInactiveEntityMoved(BroadPhaseBorder* /*border*/, sly::physics::Body* /*entity*/)
{
}

// The subclass adds nothing to destroy: its destructors are the base border's,
// entered from the full object or from one of the three listener bases.
// The complete-object destructor: rewinds the listener vtables and runs
// hkpBroadPhaseBorder's destructor.
// @func 0x0076EB2C GameBroadPhaseBorder::~GameBroadPhaseBorder
void destroyGameBroadPhaseBorder(BroadPhaseBorder* border)
{
    static_cast<GameBroadPhaseBorder*>(border)->~GameBroadPhaseBorder();
}

// @func 0x0077153C GameBroadPhaseBorder::~GameBroadPhaseBorder (deleting)
void deleteGameBroadPhaseBorder(BroadPhaseBorder* border)
{
    if (border)
        BroadPhaseBorder::destroyAndFree(border);
}

// @func 0x007715D4 GameBroadPhaseBorder::~GameBroadPhaseBorder (deleting, thunk via world post-simulation listener)
void deleteGameBroadPhaseBorderFromBase(WorldPostSimulationListener* base)
{
    BroadPhaseBorder::destroyAndFreeFromBase(base);
}

// @func 0x00771670 GameBroadPhaseBorder::~GameBroadPhaseBorder (deleting, thunk via phantom overlap listener)
void deleteGameBroadPhaseBorderFromBase(PhantomOverlapListener* base)
{
    BroadPhaseBorder::destroyAndFreeFromBase(base);
}

// @func 0x0077170C GameBroadPhaseBorder::~GameBroadPhaseBorder (deleting, thunk via world deletion listener)
void deleteGameBroadPhaseBorderFromBase(WorldDeletionListener* base)
{
    BroadPhaseBorder::destroyAndFreeFromBase(base);
}

// @func 0x007717A8 GameBroadPhaseBorder::~GameBroadPhaseBorder (thunk via world post-simulation listener)
void destroyGameBroadPhaseBorderFromBase(WorldPostSimulationListener* base)
{
    BroadPhaseBorder::destroyFromBase(base);
}

// @func 0x007717FC GameBroadPhaseBorder::~GameBroadPhaseBorder (thunk via phantom overlap listener)
void destroyGameBroadPhaseBorderFromBase(PhantomOverlapListener* base)
{
    BroadPhaseBorder::destroyFromBase(base);
}

// @func 0x00771850 GameBroadPhaseBorder::~GameBroadPhaseBorder (thunk via world deletion listener)
void destroyGameBroadPhaseBorderFromBase(WorldDeletionListener* base)
{
    BroadPhaseBorder::destroyFromBase(base);
}

// ---------------------------------------------------------------------------
// FootGroundRaycaster: the game's hkaRaycastInterface for the foot-placement solver
// (its castRay is sly's CastFootGroundRay, 0x00354C18).
namespace {
class FootGroundRaycaster : public AnimRaycastInterface {
public:
    // The overload with a collision filter word of its own finds nothing on the console either: the solver
    // (0x00A3D6B8) only calls it when its input asks for that (byte +0x84), and the game's input never does
    // (cleared at 0x0076E8A0).
    bool castRayWithFilterInfo() const { return false; }
};
} // namespace

// @func 0x0077036C FootGroundRaycaster::~FootGroundRaycaster
void destroyFootGroundRaycaster(AnimRaycastInterface* raycaster)
{
    raycaster->~AnimRaycastInterface();
}

// @func 0x00771B74 FootGroundRaycaster::~FootGroundRaycaster (deleting)
void deleteFootGroundRaycaster(AnimRaycastInterface* raycaster)
{
    if (raycaster)
        AnimRaycastInterface::destroyAndFree(raycaster);
}

// @func 0x00771BE4 FootGroundRaycaster::castRay (with collision filter info)
bool footGroundCastRayWithFilterInfo(const AnimRaycastInterface* raycaster)
{
    return static_cast<const FootGroundRaycaster*>(raycaster)->castRayWithFilterInfo();
}

// FootGroundRayCollector: keeps the closest ray hit whose root collidable the group
// filter lets collide with the probe's own filter word.
class FootGroundRayCollector : public RayHitCollector {
public:
    void addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo) override;

    Vector4 m_normal;
    const GroupFilter* m_filter = nullptr;
    std::uint32_t m_filterInfo = 0;
    float m_hitFraction = 1.0f;
    bool m_hasHit = false;
};

// @func 0x00771BF0 FootGroundRayCollector::addRayHit
void FootGroundRayCollector::addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo)
{
    if (!(hitInfo.hitFraction < m_hitFraction))
        return;
    const Collidable& root = rootCollidable(cdBody);
    if (!m_filter->isCollisionEnabled(m_filterInfo, root.m_collisionFilterInfo))
        return;
    m_hasHit = true;
    m_normal = hitInfo.normal;
    m_hitFraction = hitInfo.hitFraction;
}

// ---------------------------------------------------------------------------
// GameGroupFilter: the game's hkpGroupFilter (0x110 bytes, kept by the physics
// resource manager). Its constructor sets up the collision layer table: every
// layer starts out colliding with every other; layers 1-3 (the static world)
// do not collide among themselves; each layer from 5 on then collides only
// with layer 0 and the layers listed for it below (the table is symmetric, so
// a later layer's list adds to the earlier ones').
namespace {
struct LayerRule {
    int layer;
    std::initializer_list<int> partners;
};
const LayerRule kGameLayerRules[] = {
    {5, {1, 3, 24, 12}},
    {6, {1, 2, 3, 4, 8, 9, 10, 11, 12, 24, 6, 28, 29}},
    {7, {6}},
    {15, {6, 2, 9}},
    {10, {2, 3, 4, 9, 6, 28, 7, 29}},
    {11, {8, 9, 7}},
    {13, {1, 2, 3, 4, 28}},
    {14, {2, 3, 4, 5, 6, 9, 23, 24, 29}},
    {16, {16, 1, 2, 3, 4, 28}},   // and not 23 (cleared before the list)
    {17, {8}},
    {18, {9}},
    {19, {12}},
    {20, {8, 9, 12}},
    {21, {4, 6, 28}},
    {22, {8, 9, 12, 4, 6, 3}},
    {23, {8, 9, 12, 10, 3, 30}},
    {24, {8, 9, 12, 4, 5, 6, 29}},
    {25, {}},
    {26, {}},
    {27, {28}},
    {30, {1, 2, 3, 4, 6, 7, 8, 9, 12, 23, 28, 29}},
    {31, {30}},
};
constexpr std::uint32_t kAllButLayer0 = 0xFFFFFFFEu;

class GameGroupFilter : public GroupFilter {
public:
    ~GameGroupFilter() override;
    GameGroupFilter()
    {
        enableCollisionsUsingBitfield(0xFFFFFFFFu, 0xFFFFFFFFu);
        disableCollisionsBetween(1, 1);
        disableCollisionsBetween(2, 2);
        disableCollisionsBetween(2, 1);
        disableCollisionsBetween(3, 1);
        disableCollisionsBetween(3, 3);
        for (const LayerRule& rule : kGameLayerRules) {
            disableCollisionsUsingBitfield(1u << rule.layer, kAllButLayer0);
            if (rule.layer == 16)
                disableCollisionsBetween(16, 23);
            for (int partner : rule.partners)
                enableCollisionsBetween(rule.layer, partner);
        }
    }
};
} // namespace

// The filter adds no members, so its destructor is hkpGroupFilter's. The console
// also emitted entries through each of the four filter interface bases (this
// adjusted by -0x14/-0x10/-0xC/-8), with and without freeing.
// @func 0x0076EA98 GameGroupFilter::~GameGroupFilter
// @func 0x007709D8 GameGroupFilter::~GameGroupFilter (deleting)
// @func 0x00770A78 GameGroupFilter::~GameGroupFilter (deleting, thunk via 4th filter base)
// @func 0x00770B1C GameGroupFilter::~GameGroupFilter (deleting, thunk via 3rd filter base)
// @func 0x00770BC0 GameGroupFilter::~GameGroupFilter (deleting, thunk via 2nd filter base)
// @func 0x00770C64 GameGroupFilter::~GameGroupFilter (deleting, thunk via 1st filter base)
// @func 0x00770D08 GameGroupFilter::~GameGroupFilter (thunk via 4th filter base)
// @func 0x00770D64 GameGroupFilter::~GameGroupFilter (thunk via 3rd filter base)
// @func 0x00770DC0 GameGroupFilter::~GameGroupFilter (thunk via 2nd filter base)
// @func 0x00770E1C GameGroupFilter::~GameGroupFilter (thunk via 1st filter base)
GameGroupFilter::~GameGroupFilter() = default;

// A filter-interface default that both hkpGroupFilter and the game's GameGroupFilter
// share (vtables 0x00B1F2C4 and hkpGroupFilter's): the slot right after the two ray
// isCollisionEnabled overloads. It reports nothing (0 / null) for every query.
// NOTE: the slot's Havok name is not recoverable from the binary; it is modelled as
// the "no extra filter data" query of the ray-collidable filter interface.
// @func 0x00770684 hkpCollisionFilter::queryExtraFilterData (default)
int queryExtraFilterDataDefault(const void* /*filter*/)
{
    return 0;
}

// @func 0x00341E24 GameGroupFilter::GameGroupFilter
GroupFilter* createGameGroupFilter()
{
    return new GameGroupFilter();
}

// ---------------------------------------------------------------------------
// Game-side copies of the collector base classes (vtables 0x00B13C84 / 0x00B13C9C).
// The game's physics glue derives point and pair collectors from hkpCdPointCollector
// and hkpCdBodyPairCollector and the compiler emitted the bases' reset() and
// destructors next to them. Both bases own nothing: reset() re-arms the early-out
// state and the destructors only rewind the vtable; the deleting variants return the
// 8-byte object to the Havok heap.

// @func 0x007490C0 hkpCdPointCollector::reset
void resetPointCollector(CdPointCollector& collector)
{
    collector.m_earlyOutDistance = 3.40282e38f;   // HK_REAL_MAX
}

// @func 0x007490D0 hkpCdPointCollector::~hkpCdPointCollector
void destroyPointCollector(CdPointCollector& collector)
{
    collector.~CdPointCollector();
}

// @func 0x007490E0 hkpCdPointCollector::~hkpCdPointCollector (deleting)
void deletePointCollector(CdPointCollector* collector)
{
    delete collector;
}

// @func 0x00749150 hkpCdBodyPairCollector::reset
void resetBodyPairCollector(CdBodyPairCollector& collector)
{
    collector.m_earlyOut = false;
}

// @func 0x0074915C hkpCdBodyPairCollector::~hkpCdBodyPairCollector
void destroyBodyPairCollector(CdBodyPairCollector& collector)
{
    collector.~CdBodyPairCollector();
}

// @func 0x0074916C hkpCdBodyPairCollector::~hkpCdBodyPairCollector (deleting)
void deleteBodyPairCollector(CdBodyPairCollector* collector)
{
    delete collector;
}

// hkpRayHitCollector (game copy, vtable 0x00B0EF40: addRayHit, then the destructor).
// The game's ray probes (surface angle probe, wheel placement, super-shot aim) build
// collectors on the stack over this base. Two identical pairs were emitted; the
// deleting forms free through the engine heap since the game allocates them there.
// @func 0x007369FC hkpRayHitCollector::~hkpRayHitCollector
// @func 0x0077035C hkpRayHitCollector::~hkpRayHitCollector (copy)
void destroyRayHitCollector(RayHitCollector& collector)
{
    collector.~RayHitCollector();
}

// @func 0x00736A0C hkpRayHitCollector::~hkpRayHitCollector (deleting)
// @func 0x00771CB8 hkpRayHitCollector::~hkpRayHitCollector (deleting, copy)
void deleteRayHitCollector(RayHitCollector* collector)
{
    delete collector;
}

// The game's PhysicalEntity gravity/steering actions are hkpUnaryActions and report
// that record as their type.
// @func 0x00746CEC PhysicalEntityAction::getClassType
const Class* physicalEntityActionClassType()
{
    return &reflect::hkpUnaryActionClass;
}

// AnyOverlapCollector (vtable 0x00B19E10, used by the sound zone trigger's overlap
// query): the first reported pair marks a hit and stops the query.
namespace {
class AnyOverlapCollector : public CdBodyPairCollector {
public:
    ~AnyOverlapCollector() override;
    void addCdBodyPair(const CdBody& a, const CdBody& b) override;

    bool m_hasHit = false;   // +0x05
};
} // namespace

// @func 0x007594F8 AnyOverlapCollector::~AnyOverlapCollector
// @func 0x00759D38 AnyOverlapCollector::~AnyOverlapCollector (deleting)
AnyOverlapCollector::~AnyOverlapCollector() = default;

// @func 0x00759D28 AnyOverlapCollector::addCdBodyPair
void AnyOverlapCollector::addCdBodyPair(const CdBody& /*a*/, const CdBody& /*b*/)
{
    m_hasHit = true;
    m_earlyOut = true;
}

bool anyBodyPairOverlaps(void (*query)(CdBodyPairCollector& collector, void* context), void* context)
{
    AnyOverlapCollector collector;
    query(collector, context);
    return collector.m_hasHit;
}

// ---------------------------------------------------------------------------
// hkpConstraintData's inline defaults, emitted in the game for its base vtable
// (0x00F24314): constraint datas without a ball-socket atom have no impulse limit,
// stabilisation or breach notification.
namespace constraint_defaults {

// @func 0x00770380 hkpConstraintData::setMaximumLinearImpulse
void setMaximumLinearImpulse(float /*maxImpulse*/) {}

// @func 0x00770390 hkpConstraintData::getMaximumLinearImpulse
float getMaximumLinearImpulse() { return 3.40282e38f; }

// @func 0x007703A0 hkpConstraintData::setSolvingMethod
void setSolvingMethod(int /*method*/) {}

// Both report HK_FAILURE: there is no stabilisation factor to read or write.
// @func 0x007703A4 hkpConstraintData::getInertiaStabilizationFactor
Result getInertiaStabilizationFactor(float& /*factorOut*/) { return 1; }

// @func 0x007703AC hkpConstraintData::setInertiaStabilizationFactor
Result setInertiaStabilizationFactor(float /*factor*/) { return 1; }

// @func 0x007703B4 hkpConstraintData::setBodyToNotify
void setBodyToNotify(int /*bodyIndex*/) {}

// @func 0x007703B8 hkpConstraintData::getNotifiedBodyIndex
std::uint8_t getNotifiedBodyIndex() { return 0xFF; }

// @func 0x007703C0 hkpConstraintData::isBuildJacobianCallbackEnabled
bool isBuildJacobianCallbackEnabled() { return false; }

// @func 0x007703CC hkpConstraintData::buildJacobianCallback
void buildJacobianCallback() {}

} // namespace constraint_defaults

// ---------------------------------------------------------------------------
// The object called NoCollideCollisionFilter above has the vtable layout of an
// hkpCollisionFilter (vtable 0x00B1F378): the four interface bases at +8..+0x14 are
// the collidable-collidable, shape-collection, ray-shape-collection and
// ray-collidable filter interfaces. Every one of its isCollisionEnabled overloads
// answers false, so it is a filter that lets nothing collide. The thunks entering
// through the interface bases return the same answer.
namespace reject_all_filter {

// hkpCollisionFilter::init(hkpWorld*): nothing to set up (shared with GameGroupFilter).
// @func 0x00770520 hkpCollisionFilter::init
void init(void* /*world*/) {}

// @func 0x00770E90 RejectAllFilter::isCollisionEnabled (collidable, collidable)
// @func 0x00770E9C RejectAllFilter::isCollisionEnabled (collidable, collidable; thunk)
bool collidablesCollide() { return false; }

// @func 0x00770EA8 RejectAllFilter::isCollisionEnabled (shape collection child)
// @func 0x00770EB4 RejectAllFilter::isCollisionEnabled (shape collection child; thunk)
bool shapeCollectionChildCollides() { return false; }

// @func 0x00770EC0 RejectAllFilter::isCollisionEnabled (shape collection)
// @func 0x00770ECC RejectAllFilter::isCollisionEnabled (shape collection; thunk)
bool shapeCollectionCollides() { return false; }

// @func 0x00770ED8 RejectAllFilter::isCollisionEnabled (shape ray cast)
// @func 0x00770EE4 RejectAllFilter::isCollisionEnabled (shape ray cast; thunk)
bool shapeRayCastHits() { return false; }

// @func 0x00770EF0 RejectAllFilter::isCollisionEnabled (world ray cast)
// @func 0x00770EFC RejectAllFilter::isCollisionEnabled (world ray cast; thunk)
bool worldRayCastHits() { return false; }

} // namespace reject_all_filter

// ---------------------------------------------------------------------------
// hkpWorldCinfo as the physics resource manager builds it on the stack when it
// creates the level world (vtable 0x00B1F280). Its destructor, emitted in the game,
// drops the three reference-counted members (collision filter +0x54, convex list
// filter +0x58, memory watchdog +0x68) in reverse order.
class GameWorldCinfo : public ReferencedObject {
public:
    ~GameWorldCinfo() override;

    WorldCinfo m_info;
    ReferencedObject* m_collisionFilter = nullptr;
    ReferencedObject* m_convexListFilter = nullptr;
    ReferencedObject* m_memoryWatchDog = nullptr;
};

// @func 0x00770524 hkpWorldCinfo::~hkpWorldCinfo
// @func 0x007705B8 hkpWorldCinfo::~hkpWorldCinfo (deleting)
GameWorldCinfo::~GameWorldCinfo()
{
    for (ReferencedObject** member : { &m_memoryWatchDog, &m_convexListFilter, &m_collisionFilter }) {
        if (*member)
            (*member)->removeReference();
        *member = nullptr;
    }
}

} // namespace hk
