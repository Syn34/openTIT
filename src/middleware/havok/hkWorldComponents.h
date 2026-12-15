// Small helper objects an hkpWorld creates for itself: the simulation driver, the
// time-overflow maintenance manager, the time-of-impact resource manager, the contact
// manager factories and the entity-entity broad-phase listener. Only their construction
// and the state they keep are modelled; the stepping itself lives in sly::physics::World.
#pragma once

#include "middleware/havok/hkBroadPhaseListeners.h"
#include "middleware/havok/hkReferencedObject.h"

#include <cstdint>

namespace sly::physics {
class World;
} // namespace sly::physics

namespace hk {

// hkpSimulation: the single-threaded step driver.
class Simulation : public ReferencedObject {
public:
    explicit Simulation(sly::physics::World* world);

    std::uint32_t m_determinismCheckFrameCounter = 0;
    sly::physics::World* m_world = nullptr;
    std::uint8_t m_lastProcessingStep = 1;    // INTEGRATE
    float m_currentTime = 0.0f;
    float m_currentPsiTime = 0.0f;
    float m_simulateUntilTime = -1.0f;        // no limit
    float m_frameMarkerPsiSnap = 1.0e-4f;
    std::uint32_t m_previousStepResult = 0;   // HK_STEP_RESULT_SUCCESS
};

// hkpDefaultWorldMaintenanceMgr: rebases the simulation clock before float precision
// runs out (it resets time once it passes the maximum).
class DefaultWorldMaintenanceMgr : public ReferencedObject {
public:
    DefaultWorldMaintenanceMgr();
    // Starts the world's clock at the minimum allowed time.
    void init(Simulation& simulation) const;

    float m_minAllowedTimeValue;
    float m_maxAllowedTimeValue;
};

// hkpDefaultToiResourceMgr: scratch memory for continuous (TOI) collision handling.
class DefaultToiResourceMgr : public ReferencedObject {
public:
    // hkpToiResources: the solver settings and scratch buffer of one TOI event.
    struct ToiResources {
        int numToiSolverIterations;
        int numForcedToiFinalSolverIterations;
        int maxNumActiveRigidBodiesInSubspace;
        int maxNumConstraintsInSubspace;
        int minPriorityToProcess;
        int maxNumEntities;
        void* scratchPad;
        int scratchPadSize;
        const std::uint8_t* priorityClassMap;
        const float* priorityClassRatios;
    };

    DefaultToiResourceMgr();

    // beginToiAndSetupResources: takes the scratch pad from the thread's solver
    // allocator (it may come back larger than asked for) and fills in the default
    // solver limits.
    int beginToiAndSetupResources(ToiResources& resources);
    // Returns 0 (HK_SUCCESS).
    // endToiAndFreeResources: returns the scratch pad.
    void endToiAndFreeResources(const ToiResources& resources);

    int m_scratchPadSize = 0;   // +0x08 what the last begin actually got
    int m_scratchPadCapacity;   // +0x0C
};

// hkpSimpleConstraintContactMgr::Factory / hkpReportContactMgr::Factory: create the
// contact managers of new collision pairs for their world.
class SimpleConstraintContactMgrFactory : public ReferencedObject {
public:
    explicit SimpleConstraintContactMgrFactory(sly::physics::World* world);
    sly::physics::World* m_world;
};

class ReportContactMgrFactory : public ReferencedObject {
public:
    explicit ReportContactMgrFactory(sly::physics::World* world);
    sly::physics::World* m_world;
};

// hkpEntityEntityBroadPhaseListener: creates collision agents for overlapping entities.
class EntityEntityBroadPhaseListener : public ReferencedObject, public BroadPhaseListener {
public:
    explicit EntityEntityBroadPhaseListener(sly::physics::World* world);
    // NOTE: the port's world manages body pairs itself; the pair callbacks are not routed here.
    void addCollisionPair(const BroadPhaseHandlePair&) override {}
    void removeCollisionPair(const BroadPhaseHandlePair&) override {}

    sly::physics::World* m_world;
};

} // namespace hk
