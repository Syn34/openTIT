// hkpSimpleConstraintContactMgr; see hkSimpleContactMgr.h.
#include "middleware/havok/hkSimpleContactMgr.h"

#include <algorithm>
#include <cmath>

#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkConstraintAtoms.h"
#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkEntityTargets.h"
#include "middleware/havok/hkReportContactMgr.h"
#include "middleware/havok/hkRigidMotionUtil.h"
#include "middleware/havok/hkSimpleConstraintUtil.h"
#include "middleware/havok/hkWorldCallbackUtil.h"
#include "middleware/havok/hkWorldQueries.h"
#include "sly/physics/PhysicsWorld.h"

namespace hk {

namespace {

constexpr float kSmallestInvMassSum = 1.0e-10f;

sly::physics::Body* bodyBehind(const CdBody& body)
{
    sly::physics::WorldObject* object = worldObjectOf(&rootCollidable(body));
    return object ? object->AsBody() : nullptr;
}

ContactBodyView contactViewOf(const EntityCallbackTarget* entity)
{
    ContactBodyView view{};
    view.numUserDatasInContactPointProperties = entity ? entity->m_numShapeKeysInContactPointProperties : 0;
    return view;
}

float inverseMassOf(const sly::physics::Body* body)
{
    return body && body->IsDynamic() ? 1.0f / body->Mass() : 0.0f;
}

bool hasContactListeners(const EntityCallbackTarget* entity)
{
    return entity && !entity->m_contactListeners.empty();
}

ape::Vec3 toApe(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }

// Shape keys from `leaf` up to its root, as many as there is room for. A part without a key of
// its own (a transform in between) is left out when it comes first.
void storeShapeKeyChain(const CdBody& leaf, std::uint32_t* out, int count)
{
    constexpr std::uint32_t kInvalidShapeKey = 0xFFFFFFFFu;
    const CdBody* body = &leaf;
    if (body->m_shapeKey == kInvalidShapeKey && body->m_parent)
        body = body->m_parent;
    for (; count > 0 && body; --count, body = body->m_parent)
        *out++ = body->m_shapeKey;
}

} // namespace

SimpleConstraintContactMgr::SimpleConstraintContactMgr(WorldListenerLists* listeners, const Collidable& collA,
                                                       const Collidable& collB)
    : m_worldListeners(listeners),
      m_entities{callbackTargetOf(bodyBehind(collA)), callbackTargetOf(bodyBehind(collB))},
      m_contactConstraintData(&m_contactConstraint, contactViewOf(m_entities[0]), contactViewOf(m_entities[1]), this),
      m_contactConstraint(ConstraintInstanceImpl::PriorityPsi)
{
    m_contactConstraint.borrowMembers(&m_contactConstraintData, constrainedEntityOf(bodyOf(m_entities[0])),
                                      constrainedEntityOf(bodyOf(m_entities[1])));
    m_responseModifiers.entityA = bodyOf(m_entities[0]);
}

// NOTE: the console's factory finds the listeners and the dispatcher through its world, and
// gives the constraint the larger rolling friction of the two bodies, which the port's bodies
// do not have.
// @func 0x0097AB18 hkpSimpleConstraintContactMgr::Factory::createContactMgr
SimpleConstraintContactMgr* SimpleConstraintContactMgr::create(WorldListenerLists* listeners,
                                                               const CollisionDispatcher& dispatcher,
                                                               const Collidable& collA, const Collidable& collB)
{
    auto* mgr = new SimpleConstraintContactMgr(listeners, collA, collB);
    const CollisionQualityInfo& quality =
        dispatcher.collisionQualityOf(collA.m_objectQualityType, collB.m_objectQualityType);
    mgr->m_contactConstraint.setPriority(ConstraintInstanceImpl::Priority(quality.constraintPriority));
    return mgr;
}

// @func 0x0097AED4 hkpSimpleConstraintContactMgr::~hkpSimpleConstraintContactMgr
// @func 0x0097AD04 hkpSimpleConstraintContactMgr::~hkpSimpleConstraintContactMgr (deleting)
SimpleConstraintContactMgr::~SimpleConstraintContactMgr()
{
    const ConstrainedEntity* entity = m_contactConstraint.entityA();
    if (m_contactConstraintData.m_atom->numContactPoints != 0 && entity && entity->world)
        removeConstraintImmediately(entity->world, &m_contactConstraint, true);
    m_contactConstraint.forgetUncountedMembers();
}

// @func 0x00979754 hkpSimpleConstraintContactMgr::cleanup
void SimpleConstraintContactMgr::cleanup() { delete this; }

// @func 0x009797C8 hkpSimpleConstraintContactMgr::reserveContactPoints
Result SimpleConstraintContactMgr::reserveContactPoints(int numPoints)
{
    const SimpleContactConstraintAtom& atom = *m_contactConstraintData.m_atom;
    if (numPoints + atom.numContactPoints + m_reservedContactPoints > atom.maxNumContactPoints - 2)
        return 1;
    m_reservedContactPoints = std::uint16_t(m_reservedContactPoints + numPoints);
    return 0;
}

// @func 0x0097980C hkpSimpleConstraintContactMgr::getContactPoint
ContactPoint* SimpleConstraintContactMgr::getContactPoint(ContactPointId id)
{
    return &m_contactConstraintData.m_atom->point(m_contactConstraintData.m_idMgrA[id]);
}

// @func 0x00979A30 hkpSimpleConstraintContactMgr::getContactPointProperties
ContactPointProperties* SimpleConstraintContactMgr::getContactPointProperties(ContactPointId id)
{
    const std::uint16_t slot = m_contactConstraintData.m_idMgrA[id];
    if (slot == SimpleContactConstraintData::kFreeId)
        return nullptr;
    return &m_contactConstraintData.m_atom->pointProperties(slot);
}

// @func 0x00979928 hkpSimpleConstraintContactMgr::getAllContactPointIds
void SimpleConstraintContactMgr::getAllContactPointIds(std::vector<ContactPointId>& idsOut) const
{
    const auto& slots = m_contactConstraintData.m_idMgrA;
    for (std::size_t id = 0; id < slots.size(); ++id) {
        if (slots[id] != SimpleContactConstraintData::kFreeId)
            idsOut.push_back(ContactPointId(id));
    }
}

// --- listeners ------------------------------------------------------------------------------

std::uint16_t SimpleConstraintContactMgr::callbackDelay() const
{
    const auto delayOf = [](const EntityCallbackTarget* entity) {
        return entity ? entity->m_processContactCallbackDelay : std::uint16_t(0);
    };
    return std::min(delayOf(m_entities[0]), delayOf(m_entities[1]));
}

void SimpleConstraintContactMgr::fireAdded(ContactPointAddedEvent& event)
{
    if (m_worldListeners)
        WorldCallbackUtil::fireContactPointAdded(*m_worldListeners, event);
    for (EntityCallbackTarget* entity : m_entities) {
        if (hasContactListeners(entity))
            EntityCallbackUtil::fireContactPointAdded(entity, event);
    }
}

void SimpleConstraintContactMgr::fireRemoved(ContactPointRemovedEvent& event)
{
    event.m_entityA = m_entities[0];
    event.m_entityB = m_entities[1];
    event.m_internalContactMgr = this;
    if (m_worldListeners)
        WorldCallbackUtil::fireContactPointRemoved(*m_worldListeners, event);
    for (EntityCallbackTarget* entity : m_entities) {
        if (hasContactListeners(entity))
            EntityCallbackUtil::fireContactPointRemoved(entity, event);
    }
}

void SimpleConstraintContactMgr::fireContactPoint(ContactPointEvent& event)
{
    constexpr std::int32_t kSourceWorld = 2;   // hkpCollisionEvent::SOURCE_WORLD
    event.m_source = kSourceWorld;
    if (m_worldListeners)
        WorldCallbackUtil::fireContactPointCallback(*m_worldListeners, event);
    for (int side = 0; side < 2; ++side) {
        event.m_source = side;
        if (hasContactListeners(m_entities[side]))
            EntityCallbackUtil::fireContactPointCallback(m_entities[side], event);
    }
}

// --- contact points -------------------------------------------------------------------------

// Friction and restitution are the geometric means of the two bodies' values.
void SimpleConstraintContactMgr::setMaterial(ContactPointProperties& properties) const
{
    const sly::physics::Body* bodyA = bodyOf(m_entities[0]);
    const sly::physics::Body* bodyB = bodyOf(m_entities[1]);
    const float friction = bodyA && bodyB ? std::sqrt(bodyA->Friction() * bodyB->Friction()) : 0.0f;
    const float restitution = bodyA && bodyB ? std::sqrt(bodyA->Restitution() * bodyB->Restitution()) : 0.0f;
    properties.m_friction = friction;
    properties.m_restitution = std::uint8_t(int(restitution / ContactPointProperties::kRestitutionUnit));
    properties.m_maxImpulse = {};
}

void SimpleConstraintContactMgr::storeShapeKeys(const CdBody& a, const CdBody& b, std::uint32_t* out, int numA,
                                                int numB) const
{
    if (numA + numB == 0)
        return;
    // The agents may hand the pair over the other way round.
    const bool swapped = bodyBehind(a) != bodyOf(m_entities[0]);
    storeShapeKeyChain(swapped ? b : a, out, numA);
    storeShapeKeyChain(swapped ? a : b, out + numA, numB);
}

// @func 0x0097A498 hkpSimpleConstraintContactMgr::addContactPoint
ContactPointId SimpleConstraintContactMgr::addContactPoint(const CdBody& a, const CdBody& b,
                                                           const ProcessCollisionInput& input,
                                                           ProcessCollisionOutput& output, const void* gskCache,
                                                           ContactPoint& point)
{
    {
        const SimpleContactConstraintAtom& atom = *m_contactConstraintData.m_atom;
        if (atom.numContactPoints + m_reservedContactPoints > atom.maxNumContactPoints - 2)
            return kInvalidId;
        if (atom.numContactPoints == 0)
            output.constraintOwner->addConstraintToCriticalLockedIsland(&m_contactConstraint);
    }

    std::uint8_t* pointBytes = nullptr;
    std::uint8_t* propertiesBytes = nullptr;
    const ContactPointId id = m_contactConstraintData.allocateContactPoint(
        output.constraintOwner->m_constraintInfo, pointBytes, propertiesBytes);
    SimpleContactConstraintAtom& atom = *m_contactConstraintData.m_atom;
    const int slot = m_contactConstraintData.m_idMgrA[id];
    ContactPointProperties& properties = atom.pointProperties(slot);
    atom.point(slot) = point;
    setMaterial(properties);
    storeShapeKeys(a, b, atom.extendedUserDatas(slot), atom.numUserDatasForBodyA, atom.numUserDatasForBodyB);
    properties.m_impulseApplied = 0.0f;
    properties.m_userData = 0;

    const sly::physics::Body* bodyA = bodyOf(m_entities[0]);
    const sly::physics::Body* bodyB = bodyOf(m_entities[1]);
    // NOTE: the console's sign follows the order the agent gave the bodies in.
    float projectedVelocity = 0.0f;
    if (bodyA && bodyB) {
        projectedVelocity =
            sly::physics::Body::SeparatingVelocity(*bodyA, *bodyB, bodyA->CenterOfMass(), bodyB->CenterOfMass(),
                                                   toApe(point.position), toApe(point.separatingNormal));
        if (bodyBehind(a) != bodyA)
            projectedVelocity = -projectedVelocity;
    }

    ContactPointAddedEvent event;
    event.m_bodyA = &a;
    event.m_bodyB = &b;
    event.m_type = ContactPointAddedEvent::TypeManifold;
    event.m_contactPoint = &point;
    event.m_gskCache = gskCache;
    event.m_contactPointProperties = &properties;
    event.m_projectedVelocity = projectedVelocity;
    event.m_internalContactMgr = this;
    event.m_collisionInput = &input;
    event.m_collisionOutput = &output;
    event.m_contactPointId = id;
    event.m_nextProcessCallbackDelay = m_skipNextNprocessCallbacks;
    fireAdded(event);
    if (event.m_status == ContactPointAddedEvent::Reject) {
        removeContactPoint(id, *output.constraintOwner);
        return kInvalidId;
    }
    m_skipNextNprocessCallbacks = event.m_nextProcessCallbackDelay;

    if (input.m_allowToSkipConfirmedCallbacks && properties.m_restitution == 0 &&
        !hasContactListeners(m_entities[0]) && !hasContactListeners(m_entities[1])) {
        // Nobody wants to hear of the point: give the solver its start value here.
        const float mass = 1.0f / (inverseMassOf(bodyA) + inverseMassOf(bodyB) + kSmallestInvMassSum);
        properties.m_impulseApplied = projectedVelocity * mass * -0.2f;
        properties.m_internalSolverData = 0.0f;
        properties.m_internalDataA = 0.0f;
    } else {
        output.constraintOwner->addCallbackRequest(&m_contactConstraint, kRequestNewContactPoint);
    }
    return id;
}

// @func 0x0097B060 hkpSimpleConstraintContactMgr::removeContactPoint
void SimpleConstraintContactMgr::removeContactPoint(ContactPointId id, ConstraintOwner& owner)
{
    ContactPointRemovedEvent event;
    event.m_contactPointId = id;
    event.m_contactPointProperties = getContactPointProperties(id);
    event.m_constraintOwner = &owner;
    fireRemoved(event);

    m_contactConstraintData.freeContactPoint(id, owner.m_constraintInfo);
    if (m_contactConstraintData.m_atom->numContactPoints == 0)
        owner.removeConstraintFromCriticalLockedIsland(&m_contactConstraint);
}

// @func 0x00979F18 hkpSimpleConstraintContactMgr::processContact
void SimpleConstraintContactMgr::processContact(const void* collidableA, const void* collidableB,
                                                const ProcessCollisionInput& /*input*/, void* collisionOutput)
{
    auto& output = *static_cast<ProcessCollisionOutput*>(collisionOutput);
    const int numPoints = output.numContactPoints();
    if (m_skipNextNprocessCallbacks == 0) {
        m_skipNextNprocessCallbacks = callbackDelay();

        ProcessCollisionData data;
        data.m_numContactPoints = numPoints;
        ContactProcessEvent event;
        event.m_collidableA = static_cast<const Collidable*>(collidableA);
        event.m_collidableB = static_cast<const Collidable*>(collidableB);
        event.m_collisionData = &data;
        event.m_internalContactMgr = this;
        for (int i = 0; i < numPoints; ++i)
            event.m_contactPointProperties[i] =
                getContactPointProperties(ContactPointId(output.contactPoints[i].contactPointId));
        if (m_worldListeners)
            WorldCallbackUtil::fireContactProcess(*m_worldListeners, event);
        for (EntityCallbackTarget* entity : m_entities) {
            if (hasContactListeners(entity))
                EntityCallbackUtil::fireContactProcess(entity, event);
        }
        if (output.constraintOwner)
            output.constraintOwner->addCallbackRequest(&m_contactConstraint, kRequestContactProcess);
    } else {
        --m_skipNextNprocessCallbacks;
    }

    for (int i = 0; i < numPoints; ++i) {
        const ProcessCdPoint& point = output.contactPoints[i];
        *getContactPoint(ContactPointId(point.contactPointId)) = point.contact;
    }
}

// --- times of impact ------------------------------------------------------------------------

// @func 0x00979A80 hkpSimpleConstraintContactMgr::addToi
Result SimpleConstraintContactMgr::addToi(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                          ProcessCollisionOutput& output, float toi, ContactPoint& point,
                                          const void* gskCache, float& projectedVelocity,
                                          ToiContactPointProperties& propertiesOut)
{
    setMaterial(propertiesOut);
    constexpr int kMaxKeys = ToiContactPointProperties::kMaxExtendedUserDatas;
    const SimpleContactConstraintAtom& atom = *m_contactConstraintData.m_atom;
    const int numA = std::min<int>(atom.numUserDatasForBodyA, kMaxKeys);
    const int numB = std::min<int>(atom.numUserDatasForBodyB, kMaxKeys - numA);
    storeShapeKeys(a, b, propertiesOut.m_extendedUserDatas, numA, numB);

    ContactPointAddedEvent event;
    event.m_bodyA = &a;
    event.m_bodyB = &b;
    event.m_type = ContactPointAddedEvent::TypeToi;
    event.m_contactPoint = &point;
    event.m_gskCache = gskCache;
    event.m_contactPointProperties = &propertiesOut;
    event.m_projectedVelocity = projectedVelocity;
    event.m_internalContactMgr = this;
    event.m_collisionInput = &input;
    event.m_collisionOutput = &output;
    event.m_toiTime = toi;
    fireAdded(event);
    if (event.m_status == ContactPointAddedEvent::Reject)
        removeToi(*output.constraintOwner, propertiesOut);
    else
        projectedVelocity = event.m_projectedVelocity;
    return event.m_status;
}

// @func 0x00979E60 hkpSimpleConstraintContactMgr::removeToi
void SimpleConstraintContactMgr::removeToi(ConstraintOwner& owner, ContactPointProperties& properties)
{
    ContactPointRemovedEvent event;
    event.m_contactPointProperties = &properties;
    event.m_constraintOwner = &owner;
    fireRemoved(event);
}

bool SimpleConstraintContactMgr::isIgnored() const
{
    const ModifierLink* first = m_contactConstraint.getModifiers();
    return (first && first->type == kModifierIgnoreConstraint) ||
           m_responseModifiers.hasModifier(kModifierIgnoreConstraint);
}

// @func 0x0097A168 hkpSimpleConstraintContactMgr::fireCallbacksForEarliestToi
bool SimpleConstraintContactMgr::fireCallbacksForEarliestToi(ToiEvent& toi, float& rotateNormal)
{
    if (m_worldListeners)
        fireToiContactPointCallbacks(*m_worldListeners, toi, rotateNormal);
    return !isIgnored() && (toi.m_properties.m_flags & ContactPointProperties::kContactIsDisabled) == 0;
}

// NOTE: names from their roles. The console's simulation has the second part to itself and also
// uses it without this manager's checks.
// @func 0x0097A2D8 hkpSimpleConstraintContactMgr::processToi
// @func 0x00943E90 hkpSimulation::handleToiCollisionResponse
void SimpleConstraintContactMgr::respondToToi(ToiEvent& toi, float frictionToNormal, Motion& motionA, Motion& motionB,
                                              std::vector<EntityCallbackTarget*>& bodiesToRecollide)
{
    const auto canMove = [](const Motion& motion) {
        return motion.m_type != Motion::MotionFixed && motion.m_type != Motion::MotionKeyframed;
    };
    const bool canMoveA = canMove(motionA), canMoveB = canMove(motionB);
    if ((toi.m_properties.m_flags & ContactPointProperties::kContactIsDisabled) || (!canMoveA && !canMoveB))
        return;

    simple_constraint::CollideParams params;
    params.friction = toi.m_properties.m_friction.toFloat();
    params.restitution = toi.m_properties.restitution();
    if (toi.m_properties.m_maxImpulse.value != 0)
        params.maxImpulse = toi.m_properties.m_maxImpulse.toFloat();
    params.externalSeparatingVelocity = toi.m_separatingVelocity;
    params.extraSeparatingVelocity = 0.1f;
    params.frictionToNormal = frictionToNormal;
    const modifiers::ContactPoint contact{toi.m_contactPoint.position, toi.m_contactPoint.separatingNormal};
    simple_constraint::ToiResult result;
    simple_constraint::collideAtTime(m_contactConstraint.getModifiers(), contact, toi.m_time, params, motionA, motionB,
                                     result);
    if (params.impulseLimitBreached) {   // the contact gave way
        ContactImpulseLimitBreachedEvent breached;
        breached.m_type = 2;
        breached.m_constraint = &m_contactConstraint;
        breached.m_contactPointProperties = &toi.m_properties;
        breached.m_contactPoint = &toi.m_contactPoint;
        if (m_worldListeners)
            WorldCallbackUtil::fireContactImpulseLimitBreached(*m_worldListeners, &breached, 1);
        return;
    }

    // Negative: that body, moving on as it did, would run into the other one as it now moves.
    const float sweptA = result.velocityOfSweptA, sweptB = result.velocityOfSweptB;
    EntityCallbackTarget* const a = toi.m_entities[0];
    EntityCallbackTarget* const b = toi.m_entities[1];
    if (sweptA < 0.0f && sweptB < 0.0f) {
        if (canMoveA)
            bodiesToRecollide.push_back(a);
        if (canMoveB)
            bodiesToRecollide.push_back(b);
        return;
    }
    // One is enough: the one with the worse fit, or the one that can move at all.
    const bool recollideA = !canMoveB || (canMoveA && (sweptA < 0.0f && sweptB == 0.0f ? true
                                                       : sweptA == 0.0f && sweptB < 0.0f ? false
                                                                                        : sweptB >= sweptA));
    bodiesToRecollide.push_back(recollideA ? a : b);
}

// --- solver setup ---------------------------------------------------------------------------

// @func 0x0097F4F8 hkpSimpleContactConstraintData::fireCallbacks
void SimpleConstraintContactMgr::fireSolverCallbacks(const SolverStep& step, ContactPointEvent::Type type)
{
    SimpleContactConstraintAtom& atom = *m_contactConstraintData.m_atom;
    ConstraintInternal* const internal = m_contactConstraint.getInternal();
    const bool fullManifold = internal && (internal->callbackRequest & kRequestContactProcess);
    const int numPoints = atom.numContactPoints;
    const auto isImmovable = [](const SolverAccumulator& accumulator) {
        const Vector4& m = accumulator.invMasses;
        return m.x == 0.0f && m.y == 0.0f && m.z == 0.0f && m.w == 0.0f;
    };
    const bool canRespond = !isImmovable(*step.accumulators[0]) || !isImmovable(*step.accumulators[1]);

    for (int i = 0; i < numPoints; ++i) {
        ContactPoint& point = atom.point(i);
        ContactPointProperties& properties = atom.pointProperties(i);
        const bool isNew = properties.m_flags & ContactPointProperties::kIsNew;
        if (!isNew && !fullManifold)
            continue;

        ContactPointEvent event{};
        event.m_bodies[0] = bodyOf(m_entities[0]);
        event.m_bodies[1] = bodyOf(m_entities[1]);
        event.m_contactMgr = this;
        event.m_type = type;
        event.m_contactPoint = &point;
        event.m_contactPointProperties = &properties;
        event.m_firingCallbacksForFullManifold = fullManifold;
        event.m_firstCallbackForFullManifold = i == 0;
        event.m_lastCallbackForFullManifold = i == numPoints - 1;
        event.m_shapeKeyStorage = atom.extendedUserDatas(i);
        event.m_accumulatorA = step.accumulators[0];
        event.m_accumulatorB = step.accumulators[1];
        float separatingVelocity = 0.0f;
        if (isNew) {
            // From the motions: a response to a point before this one may have changed them.
            const auto velocityOf = [&](int side) {
                const auto toHk = [](const Motion::Vec4& v) { return Vector4{v.x, v.y, v.z, 0.0f}; };
                const Motion& motion = *step.motions[side];
                const Vector4 arm = point.position - step.accumulators[side]->centerOfMassInWorld;
                return toHk(motion.m_linearVelocity) + toHk(motion.m_angularVelocity).cross(arm);
            };
            separatingVelocity = point.separatingNormal.dot3(velocityOf(0) - velocityOf(1));
            event.m_separatingVelocity = &separatingVelocity;
        }
        fireContactPoint(event);

        // A listener may have given the point before this one a maximum impulse.
        if (i > 0 && atom.pointProperties(i - 1).m_maxImpulse.value != 0)
            properties.m_flags &= std::uint8_t(~ContactPointProperties::kUsesSolverPath2);
        if (!isNew)
            continue;

        const bool disabled = isIgnored() || (properties.m_flags & ContactPointProperties::kContactIsDisabled);
        if (canRespond && !disabled) {
            respondToNewPoint(step, point, properties, separatingVelocity);
        } else {
            properties.m_impulseApplied = 0.0f;
            properties.m_internalSolverData = 0.0f;
            properties.m_internalDataA = 0.0f;
        }
        properties.m_flags &= std::uint8_t(~ContactPointProperties::kIsNew);
    }
    if (internal)
        internal->callbackRequest &= std::uint8_t(~(kRequestNewContactPoint | kRequestContactProcess));
}

void SimpleConstraintContactMgr::respondToNewPoint(const SolverStep& step, ContactPoint& point,
                                                   ContactPointProperties& properties, float separatingVelocity)
{
    constexpr float kMinRestitutionToBounceNow = 0.3f;
    const float restitution = properties.restitution();
    if (separatingVelocity < -step.contactRestingVelocity && restitution > kMinRestitutionToBounceNow) {
        simple_constraint::CollideParams params;
        params.friction = properties.m_friction.toFloat();
        params.restitution = restitution;
        params.externalSeparatingVelocity = separatingVelocity;
        if (properties.m_maxImpulse.value != 0)
            params.maxImpulse = properties.m_maxImpulse.toFloat();

        // The changes that setInvMassScalingForContact made count as the outermost modifier.
        const ModifierLink* modifiers = m_contactConstraint.getModifiers();
        ContactModifierLink<modifiers::MassChangerModifier> massChanger;
        if (m_responseModifiers.hasModifier(kModifierMassChanger)) {
            massChanger.type = atoms::kModifierMassChanger;
            massChanger.child = const_cast<ModifierLink*>(modifiers);
            massChanger.modifier.factorA = m_responseModifiers.massChanger.factorA;
            massChanger.modifier.factorB = m_responseModifiers.massChanger.factorB;
            modifiers = &massChanger;
        }
        const modifiers::ContactPoint contact{point.position, point.separatingNormal};
        simple_constraint::collideInSolver(modifiers, contact, params, *step.motions[0], *step.motions[1],
                                           *step.accumulators[0], *step.accumulators[1]);
        if (params.impulseLimitBreached && m_worldListeners) {
            ContactImpulseLimitBreachedEvent breached;
            breached.m_constraint = &m_contactConstraint;
            breached.m_contactPointProperties = &properties;
            breached.m_contactPoint = &point;
            WorldCallbackUtil::fireContactImpulseLimitBreached(*m_worldListeners, &breached, 1);
        }
        properties.m_impulseApplied = 0.0f;
        properties.m_internalDataA = 0.0f;
        return;
    }

    const float mass =
        1.0f / (inverseMassOf(bodyOf(m_entities[0])) + inverseMassOf(bodyOf(m_entities[1])) + kSmallestInvMassSum);
    properties.m_impulseApplied = mass * -0.2f * separatingVelocity * (restitution + 1.0f);
    // How far the bounce would take the bodies apart in a sub step, with something on top.
    const float bounceDistance = restitution * separatingVelocity * step.subStepDeltaTime * -1.3f;
    properties.m_internalSolverData = bounceDistance;
    properties.m_internalDataA = restitution > 0.0f ? point.separatingNormal.w - bounceDistance : 0.0f;
}

void SimpleConstraintContactMgr::fireEndOfStepCallbacks(ContactListener& listener, int source)
{
    const auto isAwake = [](const sly::physics::Body* body) { return body && body->IsDynamic() && body->IsActive(); };
    if (!isAwake(bodyOf(m_entities[0])) && !isAwake(bodyOf(m_entities[1])))
        return;
    SimpleContactConstraintAtom& atom = *m_contactConstraintData.m_atom;
    const ConstraintInternal* internal = m_contactConstraint.getInternal();
    const bool fullManifold = internal && (internal->callbackRequest & kRequestContactProcess);
    const int numPoints = atom.numContactPoints;
    for (int i = 0; i < numPoints; ++i) {
        ContactPointProperties& properties = atom.pointProperties(i);
        if (!fullManifold && !(properties.m_flags & ContactPointProperties::kIsNew))
            continue;
        ContactPointEvent event{};
        event.m_source = source;
        event.m_bodies[0] = bodyOf(m_entities[0]);
        event.m_bodies[1] = bodyOf(m_entities[1]);
        event.m_contactMgr = this;
        event.m_type = ContactPointEvent::TypeManifoldAtEndOfStep;
        event.m_contactPoint = &atom.point(i);
        event.m_contactPointProperties = &properties;
        event.m_firingCallbacksForFullManifold = fullManifold;
        event.m_firstCallbackForFullManifold = i == 0;
        event.m_lastCallbackForFullManifold = i == numPoints - 1;
        event.m_shapeKeyStorage = atom.extendedUserDatas(i);
        listener.contactPointCallback(event);
    }
}

// @func 0x009798FC hkpSimpleConstraintContactMgr::collisionResponseBeginCallback
void SimpleConstraintContactMgr::collisionResponseBegin(const modifiers::ContactPoint& contact,
                                                        modifiers::BodyInput& inA, modifiers::BodyVelocity& velA,
                                                        modifiers::BodyInput& inB,
                                                        modifiers::BodyVelocity& velB) const
{
    hk::collisionResponseBegin(m_contactConstraint.getModifiers(), contact, inA, velA, inB, velB);
}

// @func 0x009798D0 hkpSimpleConstraintContactMgr::collisionResponseEndCallback
void SimpleConstraintContactMgr::collisionResponseEnd(const modifiers::ContactPoint& contact, float impulse,
                                                      modifiers::BodyInput& inA, modifiers::BodyVelocity& velA,
                                                      modifiers::BodyInput& inB, modifiers::BodyVelocity& velB) const
{
    hk::collisionResponseEnd(m_contactConstraint.getModifiers(), contact, impulse, inA, velA, inB, velB);
}

} // namespace hk
