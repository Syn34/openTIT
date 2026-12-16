// Game-side Havok helper classes the game linked next to its own physics glue
// (0x00770F08-0x00771CB8): the shared world-listener bundle's destructors, the game's
// broad-phase border, the foot-placement raycast interface and its closest-hit collector.
#include "middleware/havok/hkBroadPhaseBorder.h"
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkInterfaceDtors.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkWorldListeners.h"
#include "sly/physics/PhysicsWorld.h"

#include <initializer_list>

namespace hk {

// ---------------------------------------------------------------------------
// GameWorldListener: an hkReferencedObject that also implements four of the world's
// listener interfaces (bases at +8, +0xC, +0x10, +0x14 on the console). None of the
// bases own anything, so its destructor only rewinds the vtables; the deleting
// variant frees the object with its recorded size. The thunks enter through each of
// the four interface bases.
namespace {
struct WorldListenerInterfaceA { virtual ~WorldListenerInterfaceA() = default; };
struct WorldListenerInterfaceB { virtual ~WorldListenerInterfaceB() = default; };
struct WorldListenerInterfaceC { virtual ~WorldListenerInterfaceC() = default; };
struct WorldListenerInterfaceD { virtual ~WorldListenerInterfaceD() = default; };

struct GameWorldListener : ReferencedObject,
                           WorldListenerInterfaceA,
                           WorldListenerInterfaceB,
                           WorldListenerInterfaceC,
                           WorldListenerInterfaceD {
    static void destroyAndFree(GameWorldListener* listener)
    {
        ReferencedObject::deleteWithTrivialDestructor(listener);
    }
};
} // namespace

// @func 0x00770F08 GameWorldListener::~GameWorldListener (deleting)
void deleteGameWorldListener(void* listener)
{
    if (listener)
        GameWorldListener::destroyAndFree(static_cast<GameWorldListener*>(static_cast<ReferencedObject*>(listener)));
}

// @func 0x00770FA4 GameWorldListener::~GameWorldListener (deleting, thunk via 4th listener base)
void deleteGameWorldListenerFromBaseD(void* base)
{
    GameWorldListener::destroyAndFree(static_cast<GameWorldListener*>(static_cast<WorldListenerInterfaceD*>(base)));
}

// @func 0x00771044 GameWorldListener::~GameWorldListener (deleting, thunk via 3rd listener base)
void deleteGameWorldListenerFromBaseC(void* base)
{
    GameWorldListener::destroyAndFree(static_cast<GameWorldListener*>(static_cast<WorldListenerInterfaceC*>(base)));
}

// @func 0x007710E4 GameWorldListener::~GameWorldListener (deleting, thunk via 2nd listener base)
void deleteGameWorldListenerFromBaseB(void* base)
{
    GameWorldListener::destroyAndFree(static_cast<GameWorldListener*>(static_cast<WorldListenerInterfaceB*>(base)));
}

// @func 0x00771184 GameWorldListener::~GameWorldListener (deleting, thunk via 1st listener base)
void deleteGameWorldListenerFromBaseA(void* base)
{
    GameWorldListener::destroyAndFree(static_cast<GameWorldListener*>(static_cast<WorldListenerInterfaceA*>(base)));
}

// @func 0x00771224 GameWorldListener::~GameWorldListener (thunk via 4th listener base)
void destroyGameWorldListenerFromBaseD(void* base)
{
    static_cast<GameWorldListener*>(static_cast<WorldListenerInterfaceD*>(base))->~GameWorldListener();
}

// @func 0x0077126C GameWorldListener::~GameWorldListener (thunk via 3rd listener base)
void destroyGameWorldListenerFromBaseC(void* base)
{
    static_cast<GameWorldListener*>(static_cast<WorldListenerInterfaceC*>(base))->~GameWorldListener();
}

// @func 0x007712B4 GameWorldListener::~GameWorldListener (thunk via 2nd listener base)
void destroyGameWorldListenerFromBaseB(void* base)
{
    static_cast<GameWorldListener*>(static_cast<WorldListenerInterfaceB*>(base))->~GameWorldListener();
}

// @func 0x007712FC GameWorldListener::~GameWorldListener (thunk via 1st listener base)
void destroyGameWorldListenerFromBaseA(void* base)
{
    static_cast<GameWorldListener*>(static_cast<WorldListenerInterfaceA*>(base))->~GameWorldListener();
}

// ---------------------------------------------------------------------------
// GameBroadPhaseBorder: the game's hkpBroadPhaseBorder subclass. Anything that can
// move and leaves the broad phase is taken out of its world (fixed and keyframed
// bodies are left alone); callbacks are never postponed, and the border only
// registers itself as a world deletion listener.
namespace {
class GameBroadPhaseBorder : public BroadPhaseBorder {
public:
    void maxPositionExceededCallback(sly::physics::Body* body) override
    {
        if (!body || !body->IsDynamic())
            return;
        if (sly::physics::World* world = body->GetWorld())
            world->Remove(body);
    }

    void collidableAdded(sly::physics::WorldObject* owner)
    {
        if (sly::physics::Body* body = owner ? owner->AsBody() : nullptr)
            maxPositionExceededCallback(body);
    }

    // Phantom-overlap removals need no handling.
    void collidableRemoved(sly::physics::WorldObject*) {}

    // The world going away is the one the border watches: stop listening and drop the
    // reference the world held.
    void worldDeleted(sly::physics::World* world)
    {
        removeWorldDeletionListener(world, this);
        removeReference();
    }
};
} // namespace

// @func 0x00771344 GameBroadPhaseBorder::maxPositionExceededCallback
void gameBorderMaxPositionExceeded(BroadPhaseBorder* border, sly::physics::Body* body)
{
    static_cast<GameBroadPhaseBorder*>(border)->GameBroadPhaseBorder::maxPositionExceededCallback(body);
}

// @func 0x007713C0 GameBroadPhaseBorder::collidableAddedCallback
void gameBorderCollidableAdded(BroadPhaseBorder* border, sly::physics::WorldObject* owner)
{
    static_cast<GameBroadPhaseBorder*>(border)->collidableAdded(owner);
}

// @func 0x0077142C GameBroadPhaseBorder::collidableAddedCallback (thunk via phantom overlap listener)
void gameBorderCollidableAddedFromBase(PhantomOverlapListener* base, sly::physics::WorldObject* owner)
{
    static_cast<GameBroadPhaseBorder*>(static_cast<BroadPhaseBorder*>(base))->collidableAdded(owner);
}

// @func 0x007714A0 GameBroadPhaseBorder::collidableRemovedCallback
// @func 0x007714A4 GameBroadPhaseBorder::collidableRemovedCallback (thunk via phantom overlap listener)
void gameBorderCollidableRemoved(BroadPhaseBorder* border, sly::physics::WorldObject* owner)
{
    static_cast<GameBroadPhaseBorder*>(border)->collidableRemoved(owner);
}

// @func 0x007714A8 GameBroadPhaseBorder::worldDeletedCallback
void gameBorderWorldDeleted(BroadPhaseBorder* border, sly::physics::World* world)
{
    static_cast<GameBroadPhaseBorder*>(border)->worldDeleted(world);
}

// @func 0x007714F0 GameBroadPhaseBorder::worldDeletedCallback (thunk via world deletion listener)
void gameBorderWorldDeletedFromBase(WorldDeletionListener* base, sly::physics::World* world)
{
    static_cast<GameBroadPhaseBorder*>(static_cast<BroadPhaseBorder*>(base))->worldDeleted(world);
}

// The subclass adds nothing to destroy: its destructors are the base border's,
// entered from the full object or from one of the three listener bases.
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
    // The overload taking an explicit collision filter word is not supported: no hit.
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

// @func 0x00341E24 GameGroupFilter::GameGroupFilter
GroupFilter* createGameGroupFilter()
{
    return new GameGroupFilter();
}

} // namespace hk
