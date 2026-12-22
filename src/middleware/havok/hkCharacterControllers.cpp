// Teardown of hkpTriggerVolume, hkpCharacterProxy and hkpCharacterRigidBody; see
// hkCharacterControllers.h.
#include "middleware/havok/hkCharacterControllers.h"

#include "middleware/havok/hkEntityCallbackUtil.h"

#include <algorithm>
#include <vector>
#include "middleware/havok/hkWorldListeners.h"
#include "middleware/havok/hkWorldExtension.h"

#include "middleware/havok/hkMemory.h"
#include "sly/physics/CharacterContacts.h"
#include "sly/physics/PhysicsWorld.h"

#include <cmath>
#include <memory>
#include <unordered_map>

namespace hk {

// --- hkpTriggerVolume ------------------------------------------------------------------

// Unmarks and stops listening to the trigger body, then drops the references held by
// the overlap list and the pending event queue.
// @func 0x009D9520 hkpTriggerVolume::~hkpTriggerVolume
TriggerVolume::~TriggerVolume()
{
    if (m_triggerBody) {
        m_triggerBody->RemoveProperty(kPropertyCharacterRigidBody);
        m_triggerBody->RemoveProperty(kPropertyTriggerVolume);
        m_triggerBody->RemoveEntityListener(static_cast<const EntityListener*>(this));
        m_triggerBody->RemoveContactListener(static_cast<const ContactListener*>(this));
    }
    for (sly::physics::Body* body : m_overlappingBodies)
        body->RemoveReference();
    for (EventInfo& event : m_eventQueue)
        event.body->RemoveReference();
    m_eventQueue.clearAndDeallocate();
    m_overlappingBodies.clearAndDeallocate();
}

void TriggerVolume::destroy(TriggerVolume* volume) { volume->~TriggerVolume(); }

namespace {
// hkpEntity::m_uid stand-in: a stable number per body, given on first use.
std::uint32_t bodyUid(const sly::physics::Body* body)
{
    static std::unordered_map<const sly::physics::Body*, std::uint32_t> uids;
    const auto it = uids.find(body);
    if (it != uids.end())
        return it->second;
    const std::uint32_t uid = std::uint32_t(uids.size()) + 1;
    uids.emplace(body, uid);
    return uid;
}
} // namespace

void TriggerVolume::queueEvent(sly::physics::Body* body, Operation operation)
{
    EventInfo info;
    info.sortValue = (std::uint64_t(bodyUid(body)) << 32) | m_sequenceNumber++;
    info.body = body;
    info.operation = operation;
    m_eventQueue.pushBack(info);
    body->AddReference();
}

// The new contact's constraint is switched off, then the other body's arrival is queued.
// @func 0x009D8EF4 hkpTriggerVolume::collisionAddedCallback
void TriggerVolume::collisionAddedCallback(const CollisionEvent& event)
{
    ConstraintInstance* instance = event.m_contactMgr->getConstraintInstance();
    ResponseModifier::disableConstraint(instance->owner, *instance);
    queueEvent(event.otherBody(), AddedOp);
}

// @func 0x009D8EEC hkpTriggerVolume::collisionAddedCallback (thunk via contact listener)
void TriggerVolume::collisionAddedCallbackFromBase(ContactListener* base, const CollisionEvent& event)
{
    static_cast<TriggerVolume*>(base)->collisionAddedCallback(event);
}

// @func 0x009D8E10 hkpTriggerVolume::collisionRemovedCallback
void TriggerVolume::collisionRemovedCallback(const CollisionEvent& event)
{
    queueEvent(event.otherBody(), RemovedOp);
}

// The contact is switched off; a TOI becomes a TOI event, a new manifold point a
// contact event.
// @func 0x009D9010 hkpTriggerVolume::contactPointCallback
void TriggerVolume::contactPointCallback(const ContactPointEvent& event)
{
    event.m_contactPointProperties->m_flags |= ContactPointProperties::kContactIsDisabled;
    if (event.m_type == ContactPointEvent::TypeToi)
        queueEvent(event.otherBody(), ToiOp);
    else if (event.m_type == ContactPointEvent::TypeExpandManifold)
        queueEvent(event.otherBody(), ContactOp);
}

// @func 0x009D8E08 hkpTriggerVolume::collisionRemovedCallback (thunk via contact listener)
void TriggerVolume::collisionRemovedCallbackFromBase(ContactListener* base, const CollisionEvent& event)
{
    static_cast<TriggerVolume*>(base)->collisionRemovedCallback(event);
}

// @func 0x009D9008 hkpTriggerVolume::contactPointCallback (thunk via contact listener)
void TriggerVolume::contactPointCallbackFromBase(ContactListener* base, const ContactPointEvent& event)
{
    static_cast<TriggerVolume*>(base)->contactPointCallback(event);
}

// Entity events name the callback target; the port's work goes by the body behind it.
void TriggerVolume::entityAddedCallback(EntityCallbackTarget* entity)
{
    if (entity->m_body)
        entityAddedCallback(entity->m_body);
}
void TriggerVolume::entityRemovedCallback(EntityCallbackTarget* entity)
{
    if (entity->m_body)
        entityRemovedCallback(entity->m_body);
}
void TriggerVolume::entityDeletedCallback(EntityCallbackTarget* entity)
{
    if (entity->m_body)
        entityDeletedCallback(entity->m_body);
}
void CharacterProxy::entityRemovedCallback(EntityCallbackTarget* entity)
{
    if (entity->m_body)
        onEntityRemoved(entity->m_body);
}
void CharacterRigidBody::entityAddedCallback(EntityCallbackTarget* entity)
{
    if (entity->m_body)
        entityAddedCallback(entity->m_body);
}
void CharacterRigidBody::entityRemovedCallback(EntityCallbackTarget* entity)
{
    if (entity->m_body)
        entityRemovedCallback(entity->m_body);
}

// @func 0x009D9174 hkpTriggerVolume::entityAddedCallback
void TriggerVolume::entityAddedCallback(sly::physics::Body* entity)
{
    sly::physics::World* world = entity->GetWorld();
    addWorldPostSimulationListener(world, this);
    CollisionCallbackUtil::require(world);
}

void TriggerVolume::detachFromWorld(sly::physics::World* world)
{
    removeWorldPostSimulationListener(world, this);
    CollisionCallbackUtil::release(world);

    for (sly::physics::Body* body : m_overlappingBodies) {
        triggerEventCallback(body, TriggerBodyLeftEvent);
        body->RemoveReference();
    }
    for (EventInfo& event : m_eventQueue)
        event.body->RemoveReference();
    m_eventQueue.clearAndDeallocate();
    m_overlappingBodies.clearAndDeallocate();
}

// @func 0x009DA730 hkpTriggerVolume::entityRemovedCallback
void TriggerVolume::entityRemovedCallback(sly::physics::Body*)
{
    detachFromWorld(m_triggerBody->GetWorld());
}

// @func 0x009D8D40 hkpTriggerVolume::EventInfo less-than (sort predicate)
bool TriggerVolume::eventLess(const EventInfo& a, const EventInfo& b)
{
    return a.sortValue < b.sortValue;
}

// @func 0x009D9710 hkAlgorithm::quickSortRecursive<hkpTriggerVolume::EventInfo>
void TriggerVolume::sortEvents(EventInfo* events, int count)
{
    std::sort(events, events + count, eventLess);
}

namespace {
// Per-body state while the step's events are replayed. Each event moves the
// state through kTransitions[state][operation]; the final state decides the
// callback.
enum BodyState : int {
    StateInvalid = 0,         // event sequence that cannot happen: ignored
    StateInside = 1,          // overlapping before the step, still overlapping
    StateOutside = 2,         // not overlapping, nothing happened
    StateEnteredTentative = 3,// collision added, no contact seen yet
    StateEntered = 4,         // entered and touching
    StateEnteredAndLeft = 5,  // touched and gone again within the step
    StateLeft = 6,            // overlapping before, gone now
};
// Rows: state; columns: Added, Removed, Contact, Toi (the table at 0x00B57AC0).
constexpr std::uint8_t kTransitions[7][4] = {
    {0, 0, 0, 0},
    {0, 6, 1, 1},
    {3, 0, 0, 5},
    {0, 2, 4, 4},
    {0, 5, 4, 4},
    {4, 0, 0, 5},
    {1, 0, 0, 6},
};
} // namespace

// Both the old overlapping list and the sorted queue are ordered by body uid,
// so one merge pass visits every body: untouched old bodies are kept, bodies
// with events get their final state. Each queued event held a reference to
// its body; the new list keeps one reference per overlapping body.
// @func 0x009D9E80 hkpTriggerVolume::postSimulationCallback
void TriggerVolume::postSimulationCallback(sly::physics::World*)
{
    std::vector<sly::physics::Body*> overlapping;
    overlapping.reserve(std::size_t(m_overlappingBodies.size()));

    sortEvents(m_eventQueue.begin(), m_eventQueue.size());

    sly::physics::Body** old = m_overlappingBodies.begin();
    sly::physics::Body** oldEnd = m_overlappingBodies.end();
    EventInfo* event = m_eventQueue.begin();
    EventInfo* eventEnd = m_eventQueue.end();

    while (event != eventEnd) {
        sly::physics::Body* body = event->body;
        const std::uint32_t uid = bodyUid(body);
        while (old != oldEnd && bodyUid(*old) < uid)
            overlapping.push_back(*old++);

        int state;
        if (old != oldEnd && bodyUid(*old) == uid) {
            state = StateInside;      // the old list's reference carries over
            ++old;
        } else {
            state = StateOutside;
            body->AddReference();
        }
        for (; event != eventEnd && event->body == body; ++event) {
            state = kTransitions[state][event->operation];
            body->RemoveReference();
        }

        switch (state) {
        case StateInside:
            overlapping.push_back(body);
            break;
        case StateOutside:
            body->RemoveReference();
            break;
        case StateEnteredTentative:
        case StateEntered:
            overlapping.push_back(body);
            triggerEventCallback(body, EnteredEvent);
            break;
        case StateEnteredAndLeft:
            triggerEventCallback(body, EnteredAndLeftEvent);
            body->RemoveReference();
            break;
        case StateLeft:
            triggerEventCallback(body, LeftEvent);
            body->RemoveReference();
            break;
        default:
            break;
        }
    }
    while (old != oldEnd)
        overlapping.push_back(*old++);

    m_eventQueue.clearAndDeallocate();
    m_sequenceNumber = 0;
    m_overlappingBodies.clearAndDeallocate();
    for (sly::physics::Body* body : overlapping)
        m_overlappingBodies.pushBack(body);
}

// @func 0x009D9E78 hkpTriggerVolume::postSimulationCallback (thunk via world post-simulation listener)
void TriggerVolume::postSimulationCallbackFromBase(WorldPostSimulationListener* base, sly::physics::World* world)
{
    static_cast<TriggerVolume*>(base)->postSimulationCallback(world);
}

// @func 0x009DA550 hkpTriggerVolume::entityDeletedCallback
void TriggerVolume::entityDeletedCallback(sly::physics::Body* entity)
{
    if (sly::physics::World* world = m_triggerBody->GetWorld())
        detachFromWorld(world);
    entity->RemoveEntityListener(static_cast<const EntityListener*>(this));
    entity->RemoveContactListener(static_cast<const ContactListener*>(this));
    m_triggerBody = nullptr;
    removeReference();
}

// @func 0x009D916C hkpTriggerVolume::entityAddedCallback (thunk via entity listener)
void TriggerVolume::entityAddedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<TriggerVolume*>(base)->entityAddedCallback(entity);
}

// @func 0x009DA728 hkpTriggerVolume::entityRemovedCallback (thunk via entity listener)
void TriggerVolume::entityRemovedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<TriggerVolume*>(base)->entityRemovedCallback(entity);
}

// @func 0x009DA548 hkpTriggerVolume::entityDeletedCallback (thunk via entity listener)
void TriggerVolume::entityDeletedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<TriggerVolume*>(base)->entityDeletedCallback(entity);
}

// @func 0x009D92D8 hkpTriggerVolume::~hkpTriggerVolume (deleting)
void TriggerVolume::destroyAndFree(TriggerVolume* volume)
{
    const int size = volume->m_memSizeAndFlags;
    volume->~TriggerVolume();
    MemoryRouter::getInstance().heap().blockFree(volume, size);
}

// @func 0x009D9518 hkpTriggerVolume::~hkpTriggerVolume (thunk via contact listener)
void TriggerVolume::destroyFromBase(ContactListener* base) { destroy(static_cast<TriggerVolume*>(base)); }
// @func 0x009D9510 hkpTriggerVolume::~hkpTriggerVolume (thunk via world post-simulation listener)
void TriggerVolume::destroyFromBase(WorldPostSimulationListener* base) { destroy(static_cast<TriggerVolume*>(base)); }
// @func 0x009D9508 hkpTriggerVolume::~hkpTriggerVolume (thunk via entity listener)
void TriggerVolume::destroyFromBase(EntityListener* base) { destroy(static_cast<TriggerVolume*>(base)); }
// @func 0x009D92D0 hkpTriggerVolume::~hkpTriggerVolume (deleting, thunk via contact listener)
void TriggerVolume::destroyAndFreeFromBase(ContactListener* base) { destroyAndFree(static_cast<TriggerVolume*>(base)); }
// @func 0x009D92C8 hkpTriggerVolume::~hkpTriggerVolume (deleting, thunk via world post-simulation listener)
void TriggerVolume::destroyAndFreeFromBase(WorldPostSimulationListener* base) { destroyAndFree(static_cast<TriggerVolume*>(base)); }
// @func 0x009D92C0 hkpTriggerVolume::~hkpTriggerVolume (deleting, thunk via entity listener)
void TriggerVolume::destroyAndFreeFromBase(EntityListener* base) { destroyAndFree(static_cast<TriggerVolume*>(base)); }

// --- hkpCharacterProxy -----------------------------------------------------------------

// Stops listening to every body, phantom and trigger body it registered with, unmarks
// and releases its shape phantom, then frees its lists.
// @func 0x009CF078 hkpCharacterProxy::~hkpCharacterProxy
CharacterProxy::~CharacterProxy()
{
    const EntityListener* entityKey = this;
    const PhantomListener* phantomKey = this;

    for (sly::physics::Body* body : m_bodies)
        body->RemoveEntityListener(entityKey);
    for (sly::physics::Phantom* phantom : m_phantoms)
        phantom->RemoveListener(phantomKey);
    for (TriggerVolume* volume : m_overlappingTriggerVolumes)
        volume->triggerBody()->RemoveEntityListener(entityKey);

    m_shapePhantom->RemoveProperty(kPropertyCharacterProxy);
    m_shapePhantom->RemoveReference();

    m_listeners.clearAndDeallocate();
    m_overlappingTriggerVolumes.clearAndDeallocate();
    m_phantoms.clearAndDeallocate();
    m_bodies.clearAndDeallocate();
    m_manifold.clearAndDeallocate();
}

void CharacterProxy::destroy(CharacterProxy* proxy) { proxy->~CharacterProxy(); }

namespace {
// hkArray::removeAt: the last element takes the place of the removed one.
template <typename T>
void removeAtSwap(Array<T>& array, int index)
{
    const int last = array.size() - 1;
    if (index != last)
        array[index] = array[last];
    array.removeAtAndCopy(last, int(sizeof(T)));
}

template <typename T, typename Pred>
void removeAllSwap(Array<T>& array, Pred pred)
{
    for (int i = array.size() - 1; i >= 0; --i)
        if (pred(array[i]))
            removeAtSwap(array, i);
}
} // namespace

// NOTE: the port's manifold names the touched object itself as its root collidable.
// @func 0x009CF9B0 hkpCharacterProxy::phantomRemovedCallback
// @func 0x009CF9A8 hkpCharacterProxy::phantomRemovedCallback (thunk via phantom listener)
void CharacterProxy::onPhantomRemoved(sly::physics::Phantom* phantom)
{
    const PhantomListener* key = this;
    phantom->RemoveListener(key);
    removeAllSwap(m_manifold, [&](const RootCdPoint& p) { return p.rootCollidableB == phantom; });
    removeAllSwap(m_phantoms, [&](sly::physics::Phantom* p) { return p == phantom; });
}

// @func 0x009CFB88 hkpCharacterProxy::entityRemovedCallback
// @func 0x009CFB80 hkpCharacterProxy::entityRemovedCallback (thunk via entity listener)
void CharacterProxy::onEntityRemoved(sly::physics::Body* body)
{
    const EntityListener* key = this;
    body->RemoveEntityListener(key);
    removeAllSwap(m_overlappingTriggerVolumes, [&](TriggerVolume* v) { return v->triggerBody() == body; });
    removeAllSwap(m_manifold, [&](const RootCdPoint& p) { return p.rootCollidableB == body; });
    removeAllSwap(m_bodies, [&](sly::physics::Body* b) { return b == body; });
}

// @func 0x009CF620 hkpCharacterProxy::~hkpCharacterProxy (deleting)
void CharacterProxy::destroyAndFree(CharacterProxy* proxy)
{
    const int size = proxy->m_memSizeAndFlags;
    proxy->~CharacterProxy();
    MemoryRouter::getInstance().heap().blockFree(proxy, size);
}

// @func 0x009CF070 hkpCharacterProxy::~hkpCharacterProxy (thunk via entity listener)
void CharacterProxy::destroyFromBase(EntityListener* base) { destroy(static_cast<CharacterProxy*>(base)); }
// @func 0x009CF068 hkpCharacterProxy::~hkpCharacterProxy (thunk via phantom listener)
void CharacterProxy::destroyFromBase(PhantomListener* base) { destroy(static_cast<CharacterProxy*>(base)); }
// @func 0x009CF618 hkpCharacterProxy::~hkpCharacterProxy (deleting, thunk via entity listener)
void CharacterProxy::destroyAndFreeFromBase(EntityListener* base) { destroyAndFree(static_cast<CharacterProxy*>(base)); }
// @func 0x009CF610 hkpCharacterProxy::~hkpCharacterProxy (deleting, thunk via phantom listener)
void CharacterProxy::destroyAndFreeFromBase(PhantomListener* base) { destroyAndFree(static_cast<CharacterProxy*>(base)); }

namespace {
Vector4 asVector4(const ape::Vec3& v) { return {v.x, v.y, v.z, 0.0f}; }
ape::Vec3 asVec3(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }

// Velocity of `body` at the world point `position`.
Vector4 pointVelocity(const sly::physics::Body& body, const Vector4& position)
{
    const Vector4 arm = position - asVector4(body.CenterOfMass());
    return asVector4(body.AngularVelocity()).cross(arm) + asVector4(body.LinearVelocity());
}

// Forwards the port body's deletion to the proxy (hkpEntityListener).
class ProxyBodyListener : public sly::physics::EntityListener {
public:
    explicit ProxyBodyListener(CharacterProxy* proxy) : m_proxy(proxy) {}
    void BodyDeleted(sly::physics::Body& body) override { m_proxy->onEntityRemoved(&body); }

private:
    CharacterProxy* m_proxy;
};

// Forwards the port phantom's deletion to the proxy (hkpPhantomListener).
class ProxyPhantomListener : public sly::physics::PhantomListener {
public:
    explicit ProxyPhantomListener(CharacterProxy* proxy) : m_proxy(proxy) {}
    void OverlapAdded(sly::physics::Phantom&, sly::physics::WorldObject&) override {}
    void OverlapRemoved(sly::physics::Phantom&, sly::physics::WorldObject&) override {}
    void PhantomDeleted(sly::physics::Phantom& phantom) override { m_proxy->onPhantomRemoved(&phantom); }

private:
    CharacterProxy* m_proxy;
};

template <typename T>
bool contains(Array<T*>& array, const T* value)
{
    for (T* entry : array)
        if (entry == value)
            return true;
    return false;
}
} // namespace

// @func 0x009D14B8 hkpCharacterProxy::hkpCharacterProxy
CharacterProxy::CharacterProxy(const CharacterProxyCinfo& info) { updateFromCinfo(info); }

// hkpCharacterProxy::updateFromCinfo (inlined into the constructor): takes the shape
// phantom (counted) and the settings, normalises up, keeps the slope limit as a cosine,
// places the phantom if it is in a world, forgets every contact and marks the phantom
// with the proxy property.
void CharacterProxy::updateFromCinfo(const CharacterProxyCinfo& info)
{
    info.shapePhantom->AddReference();
    if (m_shapePhantom)
        m_shapePhantom->RemoveReference();

    m_velocity = info.velocity;
    m_dynamicFriction = info.dynamicFriction;
    m_staticFriction = info.staticFriction;
    m_keepContactTolerance = info.keepContactTolerance;
    m_extraUpStaticFriction = info.extraUpStaticFriction;
    m_extraDownStaticFriction = info.extraDownStaticFriction;
    m_keepDistance = info.keepDistance;
    m_shapePhantom = info.shapePhantom;
    m_contactAngleSensitivity = info.contactAngleSensitivity;
    m_userPlanes = info.userPlanes;
    m_maxCharacterSpeedForSolver = info.maxCharacterSpeedForSolver;
    m_characterStrength = info.characterStrength;
    m_characterMass = info.characterMass;
    m_maxSlopeCosine = ape::FastCos(info.maxSlope);
    m_penetrationRecoverySpeed = info.penetrationRecoverySpeed;
    m_maxCastIterations = info.maxCastIterations;
    m_refreshManifoldInCheckSupport = info.refreshManifoldInCheckSupport;

    const Vector4 up = asVector4(info.up);
    const float lengthSq = up.lengthSquared3();
    m_up = lengthSq > 0.0f ? asVec3(up * (1.0f / std::sqrt(lengthSq))) : ape::Vec3{};

    if (m_shapePhantom->InWorld())
        setPosition(info.position);
    m_oldDisplacement = {};

    stopListeningToAll(m_bodies, m_phantoms);
    m_manifold.reserve(ContainerHeapAllocator::s_alloc, 10, int(sizeof(RootCdPoint)));
    m_manifold.clearAndDeallocate();

    if (!m_shapePhantom->HasProperty(kPropertyCharacterProxy))
        m_shapePhantom->SetProperty(kPropertyCharacterProxy, reinterpret_cast<std::uintptr_t>(this));
}

// NOTE: the console also refreshes the phantom's broad-phase box, widened by the keep
// distance plus the keep-contact tolerance; the port's phantom works its overlaps out
// from its transform on the world step.
// @func 0x009CEF60 hkpCharacterProxy::setPosition
void CharacterProxy::setPosition(const ape::Vec3& position)
{
    ape::Matrix34 transform = m_shapePhantom->Transform();
    transform.translation = position;
    m_shapePhantom->SetTransform(transform);
}

void CharacterProxy::stopListeningToAll(Array<sly::physics::Body*>& bodies, Array<sly::physics::Phantom*>& phantoms)
{
    const EntityListener* entityKey = this;
    const PhantomListener* phantomKey = this;
    for (sly::physics::Body* body : bodies)
        body->RemoveEntityListener(entityKey);
    bodies.clearAndDeallocate();
    for (sly::physics::Phantom* phantom : phantoms)
        phantom->RemoveListener(phantomKey);
    phantoms.clearAndDeallocate();
}

void CharacterProxy::listenTo(sly::physics::Body* body, Array<sly::physics::Body*>& bodies)
{
    if (contains(bodies, body))
        return;
    bodies.pushBack(body);
    body->AddEntityListener(static_cast<const EntityListener*>(this), std::make_unique<ProxyBodyListener>(this));
}

void CharacterProxy::listenTo(sly::physics::Phantom* phantom, Array<sly::physics::Phantom*>& phantoms)
{
    if (contains(phantoms, phantom))
        return;
    phantoms.pushBack(phantom);
    phantom->SetListener(static_cast<const PhantomListener*>(this), std::make_unique<ProxyPhantomListener>(this));
}

// NOTE: the console reads dynamic bodies' velocities from their motion state
// (interpolated to the step's time); the port's bodies give their current velocities.
// @func 0x009CF3B0 hkpCharacterProxy::extractSurfaceConstraintInfo
void CharacterProxy::extractSurfaceConstraintInfo(const RootCdPoint& point, SurfaceConstraintInfo& surface,
                                                  float timeTravelled) const
{
    surface.plane = point.separatingNormal;
    surface.plane.w -= m_keepDistance;
    surface.staticFriction = m_staticFriction;
    surface.dynamicFriction = m_dynamicFriction;
    surface.extraUpStaticFriction = m_extraUpStaticFriction;
    surface.extraDownStaticFriction = m_extraDownStaticFriction;
    surface.velocity = {};
    surface.priority = 0;

    sly::physics::Body* body = point.rootCollidableB ? point.rootCollidableB->AsBody() : nullptr;
    if (body) {
        surface.velocity = pointVelocity(*body, point.position);
        // Move the plane to where the surface will be after the time already travelled.
        surface.plane.w -= surface.velocity.dot3(surface.plane) * timeTravelled;
        if (body->IsStatic())
            surface.priority = 2;
        else if (body->IsKeyframed())
            surface.priority = 1;
    }

    // Penetrating: push out at the recovery speed instead.
    if (surface.plane.w < -1.1920929e-7f) {
        surface.velocity = surface.velocity + surface.plane * (-surface.plane.w * m_penetrationRecoverySpeed);
        surface.velocity.w = 0.0f;
        surface.plane.w = 0.0f;
    }
}

Vector4 CharacterProxy::surfaceVelocity(const RootCdPoint& point)
{
    sly::physics::Body* body = point.rootCollidableB ? point.rootCollidableB->AsBody() : nullptr;
    return body ? pointVelocity(*body, point.position) : Vector4{};
}

float CharacterProxy::matchScore(const RootCdPoint& a, const RootCdPoint& b) const
{
    const float angleTerm = (1.0f - a.separatingNormal.dot3(b.separatingNormal)) * m_contactAngleSensitivity *
                            m_contactAngleSensitivity * 10.0f;
    const float velocityTerm = (surfaceVelocity(a) - surfaceVelocity(b)).lengthSquared3() * 0.1f;
    const float distanceDelta = a.separatingNormal.w - b.separatingNormal.w;
    return angleTerm + velocityTerm + distanceDelta * distanceDelta;
}

int CharacterProxy::findBestMatch(const RootCdPoint& point, const RootCdPoint* candidates, int count,
                                  float limit) const
{
    int best = -1;
    float bestScore = limit;
    for (int i = 0; i < count; ++i) {
        const float score = matchScore(point, candidates[i]);
        if (score < bestScore) {
            bestScore = score;
            best = i;
        }
    }
    return best;
}

// Listeners are told newest first.
void CharacterProxy::fireContactAdded(const RootCdPoint& point)
{
    for (int i = m_listeners.size() - 1; i >= 0; --i)
        m_listeners[i]->contactPointAddedCallback(this, &point);
}

void CharacterProxy::fireContactRemoved(const RootCdPoint& point)
{
    for (int i = m_listeners.size() - 1; i >= 0; --i)
        m_listeners[i]->contactPointRemovedCallback(this, &point);
}

void CharacterProxy::replaceContact(Array<RootCdPoint>& manifold, int index, const RootCdPoint& point)
{
    if (manifold[index].rootCollidableB != point.rootCollidableB) {
        fireContactRemoved(manifold[index]);
        fireContactAdded(point);
    }
    manifold[index] = point;
}

void CharacterProxy::addContact(Array<RootCdPoint>& manifold, const RootCdPoint& point)
{
    manifold.pushBack(point);
    fireContactAdded(point);
}

void CharacterProxy::removeContact(Array<RootCdPoint>& manifold, int index)
{
    fireContactRemoved(manifold[index]);
    removeAtSwap(manifold, index);
}

void CharacterProxy::mergeContact(Array<RootCdPoint>& manifold, const RootCdPoint& point)
{
    const int match = findBestMatch(point, manifold.begin(), manifold.size(), 0.1f);
    if (match >= 0)
        replaceContact(manifold, match, point);
    else
        addContact(manifold, point);
}

// @func 0x009CFED8 hkpCharacterProxy::updateManifold
void CharacterProxy::updateManifold(const Array<RootCdPoint>& startPoints, const Array<RootCdPoint>& castHits,
                                    Array<RootCdPoint>& manifold, Array<sly::physics::Body*>& bodies,
                                    Array<sly::physics::Phantom*>& phantoms, bool isTemporary)
{
    if (!isTemporary)
        stopListeningToAll(bodies, phantoms);

    // Work on a copy of the start points; note the closest distance among them.
    std::vector<RootCdPoint> unmatched;
    float closestDistance = 3.4028e38f;
    for (int i = 0; i < startPoints.size(); ++i) {
        unmatched.push_back(startPoints[i]);
        closestDistance = std::min(closestDistance, startPoints[i].separatingNormal.w);
    }

    // 1. Each old contact follows the start point that matches it best (or goes).
    for (int i = manifold.size() - 1; i >= 0; --i) {
        const int match = findBestMatch(manifold[i], unmatched.data(), int(unmatched.size()), 1.1f);
        if (match < 0) {
            removeContact(manifold, i);
            continue;
        }
        replaceContact(manifold, i, unmatched[match]);
        unmatched[match] = unmatched.back();
        unmatched.pop_back();
    }

    // 2. The closest of the remaining start points join (or refresh a near-identical contact).
    for (const RootCdPoint& point : unmatched)
        if (point.separatingNormal.w == closestDistance)
            mergeContact(manifold, point);

    // 3. So does the first surface the cast would run into.
    if (castHits.size() > 0)
        mergeContact(manifold, castHits[0]);

    // 4. Drop contacts that duplicate an earlier one.
    for (int i = manifold.size() - 1; i > 0; --i) {
        for (int j = i - 1; j >= 0; --j) {
            if (matchScore(manifold[i], manifold[j]) < 0.1f) {
                removeContact(manifold, i);
                break;
            }
        }
    }

    // 5. Listen to whatever the manifold touches.
    if (isTemporary)
        return;
    for (int i = 0; i < manifold.size(); ++i) {
        sly::physics::WorldObject* object = manifold[i].rootCollidableB;
        if (!object)
            continue;
        if (sly::physics::Body* body = object->AsBody())
            listenTo(body, bodies);
        else if (sly::physics::Phantom* phantom = object->AsPhantom())
            listenTo(phantom, phantoms);
    }
}

// --- hkpCharacterRigidBody -------------------------------------------------------------

// @func 0x009D1A48 hkpCharacterRigidBody::entityAddedCallback
void CharacterRigidBody::entityAddedCallback(sly::physics::Body* entity)
{
    addReference();
    if (m_listener) {
        addWorldPostSimulationListener(entity->GetWorld(), this);
        installSolverHook(entity->GetWorld());
    }
}

// The port's stand-in for the console listener editing the contact managers: the
// listener sees each of the character's contacts before the world solves it.
void CharacterRigidBody::installSolverHook(sly::physics::World* world)
{
    if (!world)
        return;
    world->SetContactSolverHook(m_character, [this](sly::physics::World& w, int self, sly::physics::SolverContact& contact) {
        if (m_listener)
            m_listener->processActualPoints(&w, this, self, contact);
    });
}

// @func 0x009D1AD0 hkpCharacterRigidBody::setListener
void CharacterRigidBody::setListener(CharacterRigidBodyListener* listener)
{
    m_listener = listener;
    listener->addReference();
    if (sly::physics::World* world = m_character->GetWorld()) {
        addWorldPostSimulationListener(world, this);
        installSolverHook(world);
    }
}

// @func 0x009D19E8 hkpCharacterRigidBody::entityRemovedCallback
void CharacterRigidBody::entityRemovedCallback(sly::physics::Body* entity)
{
    if (m_listener) {
        removeWorldPostSimulationListener(entity->GetWorld(), this);
        if (sly::physics::World* world = entity->GetWorld())
            world->SetContactSolverHook(m_character, nullptr);
    }
    removeReference();
}

// @func 0x009D1A40 hkpCharacterRigidBody::entityAddedCallback (thunk via entity listener)
void CharacterRigidBody::entityAddedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<CharacterRigidBody*>(base)->entityAddedCallback(entity);
}

// @func 0x009D19E0 hkpCharacterRigidBody::entityRemovedCallback (thunk via entity listener)
void CharacterRigidBody::entityRemovedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<CharacterRigidBody*>(base)->entityRemovedCallback(entity);
}

// Releases the user listener, detaches from and unmarks the character's body, drops the
// body reference and frees the support contact list.
// @func 0x009D20D8 hkpCharacterRigidBody::~hkpCharacterRigidBody
CharacterRigidBody::~CharacterRigidBody()
{
    if (m_listener)
        m_listener->removeReference();
    if (sly::physics::World* world = m_character->GetWorld())
        world->SetContactSolverHook(m_character, nullptr);
    m_character->RemoveEntityListener(static_cast<const EntityListener*>(this));
    m_character->RemoveProperty(kPropertyCharacterRigidBody);
    m_character->RemoveReference();
    m_verticalContactPoints.clearAndDeallocate();
}

void CharacterRigidBody::destroy(CharacterRigidBody* character) { character->~CharacterRigidBody(); }

// @func 0x009D220C hkpCharacterRigidBody::~hkpCharacterRigidBody (deleting)
void CharacterRigidBody::destroyAndFree(CharacterRigidBody* character)
{
    const int size = character->m_memSizeAndFlags;
    character->~CharacterRigidBody();
    MemoryRouter::getInstance().heap().blockFree(character, size);
}

// @func 0x009D20D0 hkpCharacterRigidBody::~hkpCharacterRigidBody (thunk via entity listener)
void CharacterRigidBody::destroyFromBase(EntityListener* base) { destroy(static_cast<CharacterRigidBody*>(base)); }
// @func 0x009D20C8 hkpCharacterRigidBody::~hkpCharacterRigidBody (thunk via world post-simulation listener)
void CharacterRigidBody::destroyFromBase(WorldPostSimulationListener* base) { destroy(static_cast<CharacterRigidBody*>(base)); }
// @func 0x009D2204 hkpCharacterRigidBody::~hkpCharacterRigidBody (deleting, thunk via entity listener)
void CharacterRigidBody::destroyAndFreeFromBase(EntityListener* base) { destroyAndFree(static_cast<CharacterRigidBody*>(base)); }
// @func 0x009D21FC hkpCharacterRigidBody::~hkpCharacterRigidBody (deleting, thunk via world post-simulation listener)
void CharacterRigidBody::destroyAndFreeFromBase(WorldPostSimulationListener* base) { destroyAndFree(static_cast<CharacterRigidBody*>(base)); }

// @func 0x009D19D0 hkpCharacterRigidBody::getPosition
const ape::Vec3& CharacterRigidBody::getPosition() const { return m_character->Position(); }

// @func 0x009D1AB0 hkpCharacterRigidBody::getLinearVelocity
const ape::Vec3& CharacterRigidBody::getLinearVelocity() const { return m_character->LinearVelocity(); }

// @func 0x009D1AC0 hkpCharacterRigidBody::getAngularVelocity
const ape::Vec3& CharacterRigidBody::getAngularVelocity() const { return m_character->AngularVelocity(); }

// @func 0x009D1980 hkpCharacterRigidBody::postSimulationCallback
void CharacterRigidBody::postSimulationCallback(sly::physics::World* world) { m_listener->characterCallback(world, this); }

// @func 0x009D1978 hkpCharacterRigidBody::postSimulationCallback (thunk via world post-simulation listener)
void CharacterRigidBody::postSimulationCallbackFromBase(WorldPostSimulationListener* base, sly::physics::World* world)
{
    static_cast<CharacterRigidBody*>(base)->postSimulationCallback(world);
}

} // namespace hk

namespace hk {

// NOTE: the console wraps this in a "TtcheckSupport" monitor timer.
// @func 0x009D1F28 hkpCharacterRigidBody::checkSupport
void CharacterRigidBody::checkSupport(float stepDeltaTime, SurfaceInfo& ground)
{
    Array<SupportInfo> supportInfo;
    ground.supportedState = getSupportInfo(stepDeltaTime, supportInfo);
    if (ground.supportedState != SurfaceInfo::Unsupported)
        getGround(supportInfo, false, ground);
    supportInfo.clearAndDeallocate();
}

namespace {
Vector4 rbVector4(const ape::Vec3& v) { return {v.x, v.y, v.z, 0.0f}; }
ape::Vec3 rbVec3(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }

// Velocity of `body` at the world point `position`.
Vector4 bodyPointVelocity(const sly::physics::Body& body, const Vector4& position)
{
    const Vector4 arm = position - rbVector4(body.CenterOfMass());
    return rbVector4(body.AngularVelocity()).cross(arm) + rbVector4(body.LinearVelocity());
}

// True when some axis of `a` and `b` differs by more than `epsilon`.
bool differs(const ape::Vec3& a, const ape::Vec3& b, float epsilon)
{
    return std::fabs(a.x - b.x) > epsilon || std::fabs(a.y - b.y) > epsilon || std::fabs(a.z - b.z) > epsilon;
}

// The character only registers to get the body's added / removed callbacks; the port's
// bodies report deletion alone, which the character does not need.
class CharacterBodyListener : public sly::physics::EntityListener {
public:
    void BodyDeleted(sly::physics::Body&) override {}
};
} // namespace

// NOTE: the console body uses the character motion type (MOTION_CHARACTER) with zero
// restitution; the port makes a dynamic body of the character quality and locks its
// rotation with a zero inverse inertia, as the console does. allowedPenetrationDepth
// has no port counterpart.
// @func 0x009D32E0 hkpCharacterRigidBody::hkpCharacterRigidBody
CharacterRigidBody::CharacterRigidBody(const CharacterRigidBodyCinfo& info)
{
    constexpr std::uint8_t kCollidableQualityCharacter = 7;

    sly::physics::BodyInfo body;
    if (info.shape)
        body.shape = *info.shape;
    Quaternion rotation;
    rotation.vec = {info.rotation.x, info.rotation.y, info.rotation.z, info.rotation.w};
    Rotation frame;
    frame.set(rotation);
    body.transform.xAxis = rbVec3(frame.col[0]);
    body.transform.yAxis = rbVec3(frame.col[1]);
    body.transform.zAxis = rbVec3(frame.col[2]);
    body.transform.translation = info.position;
    body.filterInfo = info.collisionFilterInfo;
    body.mass = info.mass;
    body.friction = info.friction;
    body.restitution = 0.0f;
    body.qualityType = kCollidableQualityCharacter;

    m_character = new sly::physics::Body(body);
    m_character->SetMaxLinearVelocity(info.maxLinearVelocity);
    m_character->SetInertiaInvLocal(ape::Matrix34{});
    m_character->SetProperty(kPropertyCharacterRigidBody, std::uint64_t(std::int64_t(info.vdbColor)));

    m_up = info.up;
    m_maxSlopeCosine = ape::FastCos(info.maxSlope);
    m_supportDistance = info.supportDistance;
    m_hardSupportDistance = info.hardSupportDistance;
    m_maxSpeedForSimplexSolver = info.maxSpeedForSimplexSolver;
    m_unweldingHeightOffsetFactor = info.unweldingHeightOffsetFactor;
    m_acceleration = {};
    m_maxForce = info.maxForce;

    m_character->AddEntityListener(static_cast<const EntityListener*>(this), std::make_unique<CharacterBodyListener>());
    m_listener = nullptr;
}

// @func 0x009D2378 hkpCharacterRigidBody::setAngularVelocity
void CharacterRigidBody::setAngularVelocity(const ape::Vec3& velocity)
{
    if (!differs(velocity, m_character->AngularVelocity(), 1e-3f))
        return;
    m_character->SetAngularVelocity(velocity);
}

// @func 0x009D2460 hkpCharacterRigidBody::setLinearVelocity
void CharacterRigidBody::setLinearVelocity(const ape::Vec3& velocity, float timestep)
{
    const ape::Vec3& current = m_character->LinearVelocity();
    if (!differs(velocity, current, 1e-3f))
        return;
    m_acceleration = rbVec3((rbVector4(velocity) - rbVector4(current)) * (1.0f / timestep));
    m_character->SetLinearVelocity(velocity);
}

// Lets a point fall by the support distance onto the planes of the character's contacts: held still it is
// supported, sent sideways it slides.
// NOTE: the console takes the planes from the contact points of the body's contact managers; the port takes the
// character contacts the port's physics reports (CollectCharacterContacts, which gives no separation, so the
// distances are zero). The console wraps this in a "TtgetSupportInfo" monitor timer.
// @func 0x009D2580 hkpCharacterRigidBody::getSupportInfo
SurfaceInfo::SupportedState CharacterRigidBody::getSupportInfo(float stepDeltaTime, Array<SupportInfo>& supportInfo)
{
    std::vector<sly::physics::CharacterContact> contacts;
    sly::physics::CollectCharacterContacts(*m_character, m_up, m_supportDistance, contacts);

    std::vector<SupportInfo> supports;
    std::vector<SurfaceConstraintInfo> planes;
    for (const sly::physics::CharacterContact& contact : contacts) {
        SupportInfo& support = supports.emplace_back();
        support.position = rbVector4(contact.position);
        support.normal = rbVector4(contact.normal);
        support.body = contact.other;
        if (contact.other && !contact.other->IsStatic())
            support.surfaceVelocity = bodyPointVelocity(*contact.other, support.position);

        SurfaceConstraintInfo& plane = planes.emplace_back();
        plane.plane = support.normal;
        plane.priority = !contact.other || contact.other->IsStatic() ? 2 : contact.other->IsKeyframed() ? 1 : 0;
    }

    const float maxSpeed = m_maxSpeedForSimplexSolver;
    SimplexSolverInput input;
    input.velocity = rbVector4(m_up) * (-m_supportDistance / stepDeltaTime);
    input.maxSurfaceVelocity = {maxSpeed, maxSpeed, maxSpeed, maxSpeed};
    input.upVector = rbVector4(m_up);
    input.deltaTime = input.minDeltaTime = stepDeltaTime;
    input.constraints = planes.data();
    input.numConstraints = int(planes.size());
    SimplexSolverOutput output;
    simplexSolverSolve(input, output);

    const Vector4& velocity = output.velocity;
    const Vector4 change = velocity - input.velocity;
    if (std::fabs(change.x) <= 1e-3f && std::fabs(change.y) <= 1e-3f && std::fabs(change.z) <= 1e-3f)
        return SurfaceInfo::Unsupported;
    const SurfaceInfo::SupportedState state =
        velocity.lengthSquared3() < 1e-3f ? SurfaceInfo::Supported : SurfaceInfo::Sliding;

    // Surfaces that stopped the fall and face up hold the character.
    int numSupports = 0;
    for (std::size_t i = 0; i < supports.size(); ++i) {
        if (!output.planeInteractions[i].touched || supports[i].normal.dot3(input.upVector) <= 0.08f)
            continue;
        supportInfo.pushBack(supports[i]);
        ++numSupports;
    }
    return numSupports > 0 ? state : SurfaceInfo::Unsupported;
}

// NOTE: the console wraps this in a "TtgetGround" monitor timer.
// @func 0x009D1B38 hkpCharacterRigidBody::getGround
void CharacterRigidBody::getGround(const Array<SupportInfo>& supportInfo, bool useDynamicBodyVelocities,
                                   SurfaceInfo& ground) const
{
    Vector4 normal;
    Vector4 velocity;
    float distance = 0.0f;
    ground.surfaceIsDynamic = false;

    const int count = supportInfo.size();
    for (int i = 0; i < count; ++i) {
        const SupportInfo& support = supportInfo[i];
        velocity = velocity + support.surfaceVelocity;
        normal = normal + support.normal;
        distance += support.normal.w;

        const sly::physics::Body* body = support.body;
        if (body->IsKeyframed()) {
            velocity = velocity + bodyPointVelocity(*body, support.position);
        } else if (!body->IsStatic()) {
            ground.surfaceIsDynamic = true;
            if (useDynamicBodyVelocities)
                velocity = velocity + bodyPointVelocity(*body, support.position);
        }
    }

    const float lengthSq = normal.lengthSquared3();
    normal = lengthSq > 0.0f ? normal * (1.0f / std::sqrt(lengthSq)) : Vector4{};
    const float share = 1.0f / float(count);
    ground.surfaceNormal = normal;
    ground.surfaceVelocity = velocity * share;
    distance *= share;
    // A dynamic ground may move under the character: claim a small fixed gap.
    ground.surfaceDistanceExcess = ground.surfaceIsDynamic ? 0.01f : distance - m_hardSupportDistance;
}

// --- hkpCharacterRigidBodyListener ---------------------------------------------------

namespace {
float dot3(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 sub3(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
ape::Vec3 madd3(const ape::Vec3& a, const ape::Vec3& b, float s) { return {a.x + b.x * s, a.y + b.y * s, a.z + b.z * s, 0.0f}; }
ape::Vec3 normalized3(const ape::Vec3& v)
{
    const float lenSq = dot3(v, v);
    if (lenSq <= 0.0f)
        return v;
    const float inv = 1.0f / std::sqrt(lenSq);
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}
// The solver's normals point from bodies[1] to bodies[0]; seen from the character
// they point away from the surface when the character is bodies[0].
float characterSign(int self) { return self == 0 ? 1.0f : -1.0f; }
} // namespace

// @func 0x009D43D8 hkpCharacterRigidBodyListener::characterCallback
// NOTE: on the console this also walks the body's collision entries and calls
// processActualPoints for each contact manager; the port does that from the world's
// contact solver hook, during the solve, so only the vertical-point discard is left.
void CharacterRigidBodyListener::characterCallback(sly::physics::World* /*world*/, CharacterRigidBody* character)
{
    character->verticalContactPoints().clearAndDeallocate();
}

// @func 0x009D3614 hkpCharacterRigidBodyListener::processActualPoints
void CharacterRigidBodyListener::processActualPoints(sly::physics::World* world, CharacterRigidBody* character,
                                                     int self, sly::physics::SolverContact& contact)
{
    unweldContactPoints(character, self, contact);
    considerCollisionEntryForSlope(world, character, self, contact);
    considerCollisionEntryForMassModification(world, character, self, contact);
}

// Only capsule characters are unwelded. A point within the band around the capsule's
// cylindrical part (half the axis plus radius x unweldingHeightOffsetFactor, measured
// along up from the capsule centre) whose surface is closer than the radius gets the
// direction from the nearest axis point to the contact as its normal.
// @func 0x009D3728 hkpCharacterRigidBodyListener::unweldContactPoints
void CharacterRigidBodyListener::unweldContactPoints(CharacterRigidBody* character, int self,
                                                     sly::physics::SolverContact& contact)
{
    const sly::physics::Body* body = character->getRigidBody();
    const sly::physics::Shape& shape = body->GetShape();
    if (shape.kind != sly::physics::ShapeKind::Capsule)
        return;
    const ape::Matrix34 frame = shape.hasOffset ? sly::physics::Concatenate(shape.offset, body->Transform())
                                                : body->Transform();
    const ape::Vec3 top = sly::physics::TransformPoint(frame, {0.0f, shape.halfExtents.y, 0.0f, 0.0f});
    const ape::Vec3 centre = sly::physics::TransformPoint(frame, {0.0f, 0.0f, 0.0f, 0.0f});
    const ape::Vec3 halfAxis = sub3(top, centre);
    const float halfLength = std::sqrt(dot3(halfAxis, halfAxis));
    if (halfLength <= 0.0f)
        return;
    const ape::Vec3 axis = {halfAxis.x / halfLength, halfAxis.y / halfLength, halfAxis.z / halfLength, 0.0f};
    const ape::Vec3& up = character->up();
    const float band = shape.radius * character->unweldingHeightOffsetFactor() + std::fabs(dot3(up, halfAxis));
    const float sign = characterSign(self);

    for (sly::physics::SolverPoint& point : contact.points) {
        if (point.added || point.distance <= -shape.radius)
            continue;
        const ape::Vec3 offset = sub3(point.position, centre);
        if (std::fabs(dot3(up, offset)) >= band)
            continue;
        const float along = std::clamp(dot3(offset, axis), -halfLength, halfLength);
        const ape::Vec3 fromAxis = sub3(madd3(centre, axis, along), point.position);
        if (dot3(fromAxis, fromAxis) <= 0.0f)
            continue;
        const ape::Vec3 n = normalized3(fromAxis);
        point.normal = {n.x * sign, n.y * sign, n.z * sign, 0.0f};
    }
}

// A point on a surface that faces up (cosine above 0.01) but more steeply than the
// max slope gets a companion point with the normal's horizontal part, never apart
// from the surface (distance clamped to <= 0); the companion is recorded in the
// character's vertical contact points.
// @func 0x009D3F98 hkpCharacterRigidBodyListener::considerCollisionEntryForSlope
void CharacterRigidBodyListener::considerCollisionEntryForSlope(sly::physics::World* /*world*/,
                                                                CharacterRigidBody* character, int self,
                                                                sly::physics::SolverContact& contact)
{
    const ape::Vec3& up = character->up();
    const float sign = characterSign(self);
    const size_t count = contact.points.size();
    for (size_t i = 0; i < count; ++i) {
        const sly::physics::SolverPoint point = contact.points[i];
        if (point.added)
            continue;
        const float cosine = sign * dot3(point.normal, up);
        if (cosine <= 0.01f || cosine >= character->maxSlopeCosine())
            continue;
        sly::physics::SolverPoint wall = point;
        wall.normal = normalized3(madd3(point.normal, up, -dot3(point.normal, up)));
        wall.distance = std::min(point.distance, 0.0f);
        wall.added = true;
        contact.points.push_back(wall);

        CharacterRigidBody::VerticalContactPoint record;
        record.position = wall.position;
        record.normal = wall.normal;
        record.other = contact.bodies[1 - self];
        character->verticalContactPoints().pushBack(record);
    }
}

// With a max force set, the push the character's acceleration asks for along the
// summed contact normal n (mass x acceleration . n / |n|^2) beyond maxForce makes the
// character lighter for this contact by the same factor; otherwise its mass counts
// in full.
// @func 0x009D3C48 hkpCharacterRigidBodyListener::considerCollisionEntryForMassModification
void CharacterRigidBodyListener::considerCollisionEntryForMassModification(sly::physics::World* /*world*/,
                                                                           CharacterRigidBody* character, int self,
                                                                           sly::physics::SolverContact& contact)
{
    float scale = 1.0f;
    const float maxForce = character->maxForce();
    if (maxForce > 0.0f && !contact.points.empty()) {
        const float sign = characterSign(self);
        ape::Vec3 mean{};   // the sum of the normals, seen from the character
        for (const sly::physics::SolverPoint& point : contact.points)
            mean = madd3(mean, point.normal, sign);
        const float lenSq = dot3(mean, mean);
        if (lenSq > 0.0f) {
            const float force = character->getRigidBody()->Mass() * dot3(character->acceleration(), mean) / lenSq;
            if (force > maxForce)
                scale = force / maxForce;
        }
    }
    contact.invMassScale[self] = scale;
}

} // namespace hk
