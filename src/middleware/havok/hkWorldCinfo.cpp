// hkpWorldCinfo (see hkWorldCinfo.h).
#include "middleware/havok/hkWorldCinfo.h"
#include "middleware/havok/hkReferencedObject.h"

#include <initializer_list>

namespace hk {

// Files written before a member existed store 0 / -1 there; those get the defaults.
// @func 0x0093FB34 hkpWorldCinfo::hkpWorldCinfo
WorldCinfo::WorldCinfo() = default;

// @func 0x0093FA88 hkpWorldCinfo::hkpWorldCinfo(hkFinishLoadedObjectFlag)
WorldCinfo::WorldCinfo(FinishLoading, bool finishing)
{
    if (!finishing)
        return;
    if (m_contactRestingVelocity == 0.0f)
        m_contactRestingVelocity = 1.0f;
    if (m_maxEntriesPerToiMidphaseCollideTask == -1)
        m_maxEntriesPerToiMidphaseCollideTask = 4;
    if (m_maxEntriesPerToiNarrowphaseCollideTask == -1)
        m_maxEntriesPerToiNarrowphaseCollideTask = 6;
}

// Soft / medium / hard pair tau 0.3 / 0.6 / 0.9 with damping 0.9 / 1.0 / 1.1.
// @func 0x0093F940 hkpWorldCinfo::setupSolverInfo
void WorldCinfo::setupSolverInfo(SolverType type)
{
    struct Preset {
        float tau;
        float damp;
    };
    static constexpr Preset kSoft{0.3f, 0.9f};
    static constexpr Preset kMedium{0.6f, 1.0f};
    static constexpr Preset kHard{0.9f, 1.1f};

    Preset preset;
    int iterations;
    switch (type) {
    case SolverType2ItersSoft: preset = kSoft; iterations = 2; break;
    case SolverType2ItersMedium: preset = kMedium; iterations = 2; break;
    case SolverType2ItersHard: preset = kHard; iterations = 2; break;
    case SolverType4ItersSoft: preset = kSoft; iterations = 4; break;
    case SolverType4ItersMedium: preset = kMedium; iterations = 4; break;
    case SolverType4ItersHard: preset = kHard; iterations = 4; break;
    case SolverType8ItersSoft: preset = kSoft; iterations = 8; break;
    case SolverType8ItersMedium: preset = kMedium; iterations = 8; break;
    case SolverType8ItersHard: preset = kHard; iterations = 8; break;
    default: return;
    }
    m_solverTau = preset.tau;
    m_solverDamp = preset.damp;
    m_solverIterations = iterations;
}

// @func 0x0093FAF8 hkpWorldCinfo::setBroadPhaseWorldSize
void WorldCinfo::setBroadPhaseWorldSize(float size)
{
    const float half = size * 0.5f;
    m_broadPhaseWorldAabbMin = {-half, -half, -half, -half};
    m_broadPhaseWorldAabbMax = {half, half, half, half};
}

void WorldCinfo::addReferencesToMembers()
{
    for (ReferencedObject* member : { m_collisionFilter, m_convexListFilter, m_memoryWatchDog })
        if (member)
            member->addReference();
}

void WorldCinfo::releaseReferencedMembers()
{
    for (ReferencedObject** member : { &m_memoryWatchDog, &m_convexListFilter, &m_collisionFilter }) {
        if (*member)
            (*member)->removeReference();
        *member = nullptr;
    }
}

} // namespace hk
