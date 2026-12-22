// hkpConstraintInstance: one constraint between two entities, holding its data object,
// the modifier atoms placed in front of it, its listeners and its solver priority.
// Offsets in comments are the PS3 ones.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkListeners.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkString.h"

namespace sly::physics {
class Body;
} // namespace sly::physics

namespace hk {

class ConstraintInstanceImpl;
struct SimulationIsland;

// What a constraint needs to know about the entities it joins.
class ConstrainedEntity : public ReferencedObject {
public:
    static constexpr std::uint8_t kMotionFixed = 5;

    struct WorldLink* world = nullptr;            // +0x08
    SimulationIsland* simulationIsland = nullptr; // +0xC8
    std::uint8_t motionType = 0;                  // +0xE8 (hkpMotion::MotionType)
    // The port body this entity stands for (on the console the entity is the body), so
    // events built from a constraint can name the bodies. Null when not bound.
    sly::physics::Body* body = nullptr;
    bool isFixed() const { return motionType == kMotionFixed; }
    // The entity's own number; orderings use it so that they do not depend on addresses.
    std::uint32_t uid() const;
    // hkpEntity::clone (console vtable +0x20): an entity of its own around a copy of the
    // body, outside any world. The caller owns the reference.
    virtual ConstrainedEntity* clone() const;

protected:
    bool m_ownsBody = false;   // a clone keeps the reference on the body it made

public:
    ~ConstrainedEntity() override;
};

// The world's single fixed body, which stands in for "the world" in constraints.
// Besides the fixed body it carries what removing a constraint needs: the world's
// constraint listeners, its constraint list (standing in for the island owners) and
// the critical-operation lock that defers the pending-operation flush.
struct WorldListenerLists;
struct WorldLink {
    ConstrainedEntity* fixedRigidBody = nullptr;  // +0x24
    WorldListenerLists* listeners = nullptr;      // +0x120.. (null: no world listeners)
    std::vector<ConstraintInstanceImpl*> constraints;
    int criticalOperationsLockCount = 0;          // +0x8C
    void (*executePendingOperations)(WorldLink*) = nullptr;
    // Asks the world to merge the islands of two entities a new constraint joins
    // (hkpWorldOperationUtil::mergeIslands, run once the critical section ends).
    void (*requestIslandMerge)(WorldLink*, ConstrainedEntity*, ConstrainedEntity*) = nullptr;
    // Takes an action out of the world (hkpWorld::removeActionImmediately).
    void (*removeAction)(WorldLink*, ReferencedObject*) = nullptr;
};

// hkpConstraintBrokenEvent
struct ConstraintBrokenEvent {
    void* world = nullptr;
    ConstraintInstanceImpl* constraintInstance = nullptr;   // +0x04
    float actualImpulse = 0.0f;
    float impulseLimit = 0.0f;
};

// hkpConstraintRepairedEvent
struct ConstraintRepairedEvent {
    void* world = nullptr;
    ConstraintInstanceImpl* constraintInstance = nullptr;   // +0x04
};

// hkpModifierConstraintAtom as the instance sees it: a heap block in a chain.
struct ModifierLink {
    std::uint16_t type = 0;
    std::uint16_t modifierAtomSize = 0;   // +0x10: bytes to free
    std::uint16_t childSize = 0;          // +0x12: bytes of the atoms below
    ModifierLink* child = nullptr;        // +0x14
    bool isModifier() const { return type > 25; }
};

struct ConstraintInternal {
    void* atoms = nullptr;                // +0x0C: the first atom the solver runs
    std::uint16_t atomsSize = 0;          // +0x10
    std::uint8_t callbackRequest = 0;     // +0x12 solver callbacks asked for (bit set)
    std::uint8_t priority = 0;            // +0x13
    // What the solver needs for the constraint: schema bytes, results and temporaries.
    std::uint16_t sizeOfSchemas = 0;      // +0x14
    std::uint16_t numSolverResults = 0;   // +0x16
    std::uint16_t numSolverElemTemps = 0; // +0x18
    std::uint16_t slaveIndex = 0;         // +0x22: place in the other entity's slave list
};

class ConstraintInstanceImpl : public ReferencedObject {
public:
    enum Priority : std::uint8_t { PriorityInvalid = 0, PriorityPsi = 1, PriorityToi = 3 };

    // A constraint between two entities (B may be null: the world's fixed body).
    ConstraintInstanceImpl(ConstrainedEntity* entityA, ConstrainedEntity* entityB,
                           ReferencedObject* data, Priority priority);
    // An empty instance (used for contact constraints, filled in later).
    explicit ConstraintInstanceImpl(Priority priority);
    virtual ~ConstraintInstanceImpl();

    // What a clone does with the constraint data.
    enum class CloningMode : int {
        // Shared, but copied for constraints that hold a body to the world: their pivots are
        // world positions the copy will want to move.
        ShallowIfNotConstrainedToWorld = 0,
        // Copied when the data has motors, so that the copy's can be driven separately.
        DatasWithMotors = 1,
        ForceShallow = 2,
    };
    // The same constraint between two other entities. The copy starts without listeners,
    // modifiers and user data; it keeps the name and the priority. The caller owns it.
    ConstraintInstanceImpl* clone(ConstrainedEntity* newEntityA, ConstrainedEntity* newEntityB,
                                  CloningMode mode) const;

    // hkpEntityListener::entityRemovedCallback: a constraint added to a world leaves it
    // together with either of its entities.
    virtual void entityRemovedCallback(ConstrainedEntity* entity);

    void setPriority(Priority priority);
    // Replaces a missing entity with the world's fixed body (taken from the other one).
    void pointNullsToFixedRigidBody();
    // The reverse, when the world goes away: references to its fixed body are dropped.
    void setFixedRigidBodyPointersToZero(const WorldLink* world);
    bool isConstrainedToWorld() const;
    // The island of the non-fixed entity.
    SimulationIsland* getSimulationIsland() const;

    // hkpWorldConstraintUtil::findModifier: the modifier of `type` in this instance's
    // modifier chain, or null.
    ModifierLink* findModifier(std::uint16_t type) const;
    // hkpWorldConstraintUtil::addModifier: puts `modifier` (its type and size filled in) into
    // the chain in front of the constraint's atoms. An ignore modifier stays first; a moving
    // surface goes last, next to the atoms, so the others wrap it.
    void addModifier(ModifierLink* modifier);
    // hkpWorldConstraintUtil::updateFatherOfMovedAtom: whatever pointed at `oldAtom` (the
    // instance itself, its solver record or the modifier above it) now points at
    // `newAtom`, of `newSize` bytes.
    void updateFatherOfMovedAtom(const void* oldAtom, void* newAtom, std::uint16_t newSize);

    // A contact constraint borrows its data and entities from its contact manager
    // without counting them; the manager clears them before the instance goes.
    void borrowMembers(ReferencedObject* data, ConstrainedEntity* entityA, ConstrainedEntity* entityB)
    {
        m_data = data;
        m_entities[0] = entityA;
        m_entities[1] = entityB;
        m_uid = 0xFFFFFFFFu;   // contact constraints are not numbered
    }
    void forgetUncountedMembers()
    {
        m_data = nullptr;
        m_entities[0] = m_entities[1] = nullptr;
    }

    ConstrainedEntity* entityA() const { return m_entities[0]; }
    ConstrainedEntity* entityB() const { return m_entities[1]; }
    const ReferencedObject* getData() const { return m_data; }
    ConstraintInternal* getInternal() const { return m_internal; }
    const ModifierLink* getModifiers() const { return m_constraintModifiers; }

private:
    void* m_owner = nullptr;                       // +0x08
    ReferencedObject* m_data = nullptr;            // +0x0C
    ModifierLink* m_constraintModifiers = nullptr; // +0x10
    ConstrainedEntity* m_entities[2] = {};         // +0x14
    Priority m_priority = PriorityPsi;             // +0x1C
    bool m_wantRuntime = true;                     // +0x1D
    std::uint8_t m_destructionRemapInfo = 0;       // +0x1E
    std::vector<ConstraintListener*> m_listeners;  // +0x20 (hkSmallArray)
    StringPtr m_name;                              // +0x28
    std::uintptr_t m_userData = 0;                 // +0x2C
    ConstraintInternal* m_internal = nullptr;      // +0x30
    std::uint32_t m_uid = 0xFFFFFFF0u;             // +0x34

    friend void sortConstraintSlavesDeterministically(const ConstrainedEntity&, std::vector<ConstraintInstanceImpl*>&);
    friend void fireConstraintDeleted(ConstraintInstanceImpl* constraint);
    friend void fireConstraintAdded(ConstraintInstanceImpl* constraint);
    friend void fireConstraintRemoved(ConstraintInstanceImpl* constraint);
    friend void fireConstraintBroken(const ConstraintBrokenEvent& event);
    friend void removeConstraintImmediately(WorldLink*, ConstraintInstanceImpl*, bool);
    friend void addConstraintToOwner(WorldLink*, ConstraintInstanceImpl*);
    friend ConstraintInstanceImpl* addConstraintImmediately(WorldLink*, ConstraintInstanceImpl*, bool);
    friend void removeConstraintFromOwner(WorldLink*, ConstraintInstanceImpl*);
    friend void addConstraintToCriticalLockedIsland(WorldLink*, ConstraintInstanceImpl*);
    friend void removeConstraintFromCriticalLockedIsland(WorldLink*, ConstraintInstanceImpl*);
    friend void processPhysicsCommands(WorldLink*, const struct PhysicsCommand*, int);
};

// hkpConstraintChainInstance: a constraint over a chain of entities, stepped by an
// action that keeps all of them in one island.
class ConstraintChainInstanceAction;
class ConstraintChainInstanceImpl : public ConstraintInstanceImpl {
public:
    using ConstraintInstanceImpl::ConstraintInstanceImpl;
    ~ConstraintChainInstanceImpl() override;
    // Losing an entity takes the chain's action and the chain itself out of the world,
    // in one critical section.
    void entityRemovedCallback(ConstrainedEntity* entity) override;

    std::vector<ConstrainedEntity*> m_chainedEntities;         // +0x38 (each referenced)
    ReferencedObject* m_action = nullptr;                      // +0x44
};

// hkpConstraintChainInstanceAction
class ConstraintChainInstanceAction {
public:
    virtual ~ConstraintChainInstanceAction() = default;
    // The action spans every entity of the chain.
    void getEntities(std::vector<ConstrainedEntity*>& entitiesOut) const;
    // Losing one entity removes the whole chain constraint.
    void entityRemovedCallback(ConstrainedEntity* entity);

    ConstraintChainInstanceImpl* m_constraintInstance = nullptr;   // +0x18
};

// hkpEntity::sortConstraintsSlavesDeterministically: orders the constraints that hang on a
// fixed entity (`slaves`, which fill up in whatever order they were added) by constraint
// number, then by the number of the entity at the other end. Movable entities are left alone:
// their constraints belong to one island, which keeps its own order.
void sortConstraintSlavesDeterministically(const ConstrainedEntity& entity,
                                           std::vector<ConstraintInstanceImpl*>& slaves);

// hkpConstraintCallbackUtil::fireConstraintDeleted: tells every listener (last first)
// and drops the listeners that removed themselves.
void fireConstraintDeleted(ConstraintInstanceImpl* constraint);

void fireConstraintAdded(ConstraintInstanceImpl* constraint);
void fireConstraintRemoved(ConstraintInstanceImpl* constraint);
void fireConstraintBroken(const ConstraintBrokenEvent& event);

// hkpWorldOperationUtil::removeConstraintImmediately (implemented with the world).
void removeConstraintImmediately(WorldLink* world, ConstraintInstanceImpl* constraint,
                                 bool fireCallbacks);

// hkpWorldConstraintUtil::addConstraint: the world takes a reference on the constraint
// and files it with the island of its moving entity (asking for the two entities'
// islands to be merged when they differ).
void addConstraintToOwner(WorldLink* world, ConstraintInstanceImpl* constraint);
// hkpWorldConstraintUtil::removeConstraintImmediately: the reverse; drops the reference.
void removeConstraintFromOwner(WorldLink* world, ConstraintInstanceImpl* constraint);

// hkpWorldOperationUtil::addConstraintImmediately: addConstraintToOwner inside a critical
// section, the added callbacks when asked, and the pending operations run at the end.
ConstraintInstanceImpl* addConstraintImmediately(WorldLink* world, ConstraintInstanceImpl* constraint,
                                                 bool fireCallbacks);

// hkpWorldOperationUtil::add/removeConstraintFromCriticalLockedIsland: the same plus the
// world's and the constraint's own added / removed callbacks.
void addConstraintToCriticalLockedIsland(WorldLink* world, ConstraintInstanceImpl* constraint);
void removeConstraintFromCriticalLockedIsland(WorldLink* world, ConstraintInstanceImpl* constraint);

// hkpPhysicsCommand: work a solver job could not do itself (it may not change the
// island's constraint lists), queued for the main thread.
struct PhysicsCommand {
    enum Type : std::uint8_t {
        AddConstraintToLockedIsland = 0,     // + callback request bits to add
        RemoveConstraintFromLockedIsland = 1,
    };
    Type type;
    ConstraintInstanceImpl* constraint;
    std::uint8_t callbackRequest = 0;
};

// hkPhysicsCommandMachineProcess: runs the commands in order (stops at an unknown one).
void processPhysicsCommands(WorldLink* world, const PhysicsCommand* commands, int count);

// hkpSimulationIsland's hkpConstraintOwner side: an island adds and removes constraints
// through the world of the constraint's first entity.
struct IslandConstraintOwner : CollisionConstraintOwner {
    void addConstraintToCriticalLockedIsland(ConstraintInstanceImpl* constraint) override;
    void removeConstraintFromCriticalLockedIsland(ConstraintInstanceImpl* constraint) override;
    void addCallbackRequest(ConstraintInstanceImpl* constraint, int request) override
    {
        if (ConstraintInternal* internal = constraint->getInternal())
            internal->callbackRequest |= std::uint8_t(request);
    }
};

} // namespace hk
