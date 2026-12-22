// hkpCollisionDispatcher: agent registration. Each registration writes an agent type into
// the 35x35 shape-type pair tables; pairs whose types have the registered types as
// alternate types (registerAlternateShapeType) get the agent too, so agents for the
// general types must be registered before the specialized ones.
#include "middleware/havok/hkCollisionInput.h"

#include <cstdio>
#include <cstring>

#include "middleware/havok/hkShapeType.h"
#include "middleware/havok/hkString.h"

namespace hk {

namespace {

// The cells a side covers: one type, or every type for kAllShapeTypes.
struct TypeRange {
    int first;
    int end;
};
TypeRange rangeOf(int type)
{
    if (type == CollisionDispatcher::kAllShapeTypes)
        return {0, CollisionDispatcher::kMaxAgentTypes};
    return {type, type + 1};
}

} // namespace

// @func 0x00882280 hkpCollisionDispatcher::internalRegisterCollisionAgent
void CollisionDispatcher::internalRegisterCollisionAgent(AgentTypeTable& table, int agentType, int typeA, int typeB,
                                                         int origA, int origB, DebugTable* debugTable, int priority)
{
    m_agent2Registered = true;

    // Pairs of types that can stand in for these get the agent as well, one step less
    // specialized. They are done first so the direct cells below are written last.
    for (std::size_t i = 0; i < m_shapeInheritance.size(); ++i) {
        const ShapeInheritance inheritance = m_shapeInheritance[i];
        if (inheritance.alternateType == typeA)
            internalRegisterCollisionAgent(table, agentType, inheritance.primaryType, typeB, origA, origB, debugTable,
                                           priority + 1);
        if (inheritance.alternateType == typeB)
            internalRegisterCollisionAgent(table, agentType, typeA, inheritance.primaryType, origA, origB, debugTable,
                                           priority + 1);
    }

    // An ALL side is less specialized than any single type.
    int cellPriority = priority;
    if (typeA == kAllShapeTypes)
        ++cellPriority;
    if (typeB == kAllShapeTypes)
        ++cellPriority;

    const TypeRange rangeA = rangeOf(typeA);
    const TypeRange rangeB = rangeOf(typeB);
    for (int a = rangeA.first; a < rangeA.end; ++a) {
        for (int b = rangeB.first; b < rangeB.end; ++b) {
            table[a][b] = static_cast<std::uint8_t>(agentType);
            if (debugTable == nullptr)
                continue;
            DebugEntry& entry = (*debugTable)[a][b];
            if (m_checkEnabled && entry.priority < cellPriority) {
                // The agent still takes the cell; this only reports the likely mistake.
                char message[1000];
                String::snprintf(message, sizeof(message),
                             "Agent handling types <%s-%s> would override more specialized agent <%s-%s>\n"
                             "Maybe the order of registering your collision agent is wrong, make sure you register "
                             "your alternate type agents first",
                             getShapeTypeName(origA), getShapeTypeName(origB), getShapeTypeName(entry.typeA),
                             getShapeTypeName(entry.typeB));
#ifndef NDEBUG
                std::fputs(message, stderr);
                std::fputc('\n', stderr);
#endif
            }
            entry.typeA = static_cast<std::int8_t>(origA);
            entry.typeB = static_cast<std::int8_t>(origB);
            entry.priority = static_cast<std::int8_t>(cellPriority);
        }
    }
}

// @func 0x00883C40 hkpCollisionDispatcher::registerCollisionAgent
void CollisionDispatcher::registerCollisionAgent(const AgentFuncs& funcs, int typeA, int typeB)
{
    const int agentType = m_numAgent2Types;
    m_agent2Func[agentType] = funcs;
    m_agent2Registered = true;

    internalRegisterCollisionAgent(m_agent3Types, kBridgeAgent3Type, typeA, typeB, typeA, typeB, m_debugAgent3Table, 0);
    internalRegisterCollisionAgent(m_agent2Types, agentType, typeA, typeB, typeA, typeB, m_debugAgent2Table, 0);
    if (funcs.isPredictive) {
        internalRegisterCollisionAgent(m_agent3TypesPred, kBridgeAgent3Type, typeA, typeB, typeA, typeB,
                                       m_debugAgent3TablePred, 0);
        internalRegisterCollisionAgent(m_agent2TypesPred, agentType, typeA, typeB, typeA, typeB,
                                       m_debugAgent2TablePred, 0);
    }
    m_numAgent2Types = agentType + 1;
}

// Stream agents use the same pair tables machinery as the agent2s (the agent3 tables,
// plus the predictive ones when the agent is predictive). A pair of different types is
// registered twice: a flipped copy for (B, A), which the machines call with the bodies
// swapped, then the agent itself for (A, B). reusePreviousEntry registers the cells with
// the last agent3 type instead of adding a new funcs entry.
// @func 0x00882898 hkpCollisionDispatcher::registerAgent3
int CollisionDispatcher::registerAgent3(const Agent3Funcs& funcs, int typeA, int typeB)
{
    m_agent3Registered = true;

    Agent3Funcs entry = funcs;
    entry.ignoreSymmetricVersion = false;
    entry.symmetric = Agent3Funcs::kNotSymmetric;

    auto registerCells = [&](int agentType, int a, int b) {
        internalRegisterCollisionAgent(m_agent3Types, agentType, a, b, a, b, m_debugAgent3Table, 0);
        if (funcs.isPredictive)
            internalRegisterCollisionAgent(m_agent3TypesPred, agentType, a, b, a, b, m_debugAgent3TablePred, 0);
    };

    if (typeA != typeB && !funcs.ignoreSymmetricVersion) {
        const int flippedType = m_numAgent3Types;
        entry.symmetric = Agent3Funcs::kFlippedCopy;
        m_agent3Func[flippedType] = entry;
        m_agent3Registered = true;
        registerCells(flippedType, typeB, typeA);
        m_numAgent3Types = flippedType + 1;
        entry.symmetric = Agent3Funcs::kHasFlippedCopy;
    }

    int agentType = m_numAgent3Types - 1;
    if (!funcs.reusePreviousEntry) {
        agentType = m_numAgent3Types;
        m_agent3Func[agentType] = entry;
        m_numAgent3Types = agentType + 1;
    }
    registerCells(agentType, typeA, typeB);
    return agentType;
}

// @func 0x008835C8 hkpCollisionDispatcher::registerCollisionAgent2
void CollisionDispatcher::registerCollisionAgent2(const AgentFuncs& funcs, int typeA, int typeB)
{
    const int agentType = m_numAgent2Types;
    m_agent2Func[agentType] = funcs;
    m_agent2Registered = true;

    internalRegisterCollisionAgent(m_agent2Types, agentType, typeA, typeB, typeA, typeB, m_debugAgent2Table, 0);
    if (funcs.isPredictive)
        internalRegisterCollisionAgent(m_agent2TypesPred, agentType, typeA, typeB, typeA, typeB,
                                       m_debugAgent2TablePred, 0);
    m_numAgent2Types = agentType + 1;
}

// @func 0x008810E8 hkpCollisionDispatcher::updateHasAlternateType
void CollisionDispatcher::updateHasAlternateType(int primaryType, int alternateType, int depth)
{
    m_hasAlternateType[primaryType] |= m_hasAlternateType[alternateType];
    for (std::size_t i = 0; i < m_shapeInheritance.size(); ++i) {
        const ShapeInheritance inheritance = m_shapeInheritance[i];
        if (inheritance.alternateType == primaryType)
            updateHasAlternateType(inheritance.primaryType, primaryType, depth + 1);
    }
}

// @func 0x00881580 hkpCollisionDispatcher::registerAlternateShapeType
void CollisionDispatcher::registerAlternateShapeType(int primaryType, int alternateType)
{
    // A repeated registration replaces the old one.
    for (std::size_t i = 0; i < m_shapeInheritance.size();) {
        const ShapeInheritance& inheritance = m_shapeInheritance[i];
        if (inheritance.primaryType == primaryType && inheritance.alternateType == alternateType)
            m_shapeInheritance.erase(m_shapeInheritance.begin() + static_cast<std::ptrdiff_t>(i));
        else
            ++i;
    }

    m_hasAlternateType[primaryType] |= m_hasAlternateType[alternateType];
    for (std::size_t i = 0; i < m_shapeInheritance.size(); ++i) {
        const ShapeInheritance inheritance = m_shapeInheritance[i];
        if (inheritance.alternateType == primaryType)
            updateHasAlternateType(inheritance.primaryType, primaryType, 1);
    }
    m_shapeInheritance.push_back({primaryType, alternateType});
}

// @func 0x00881D28 hkpCollisionDispatcher::~hkpCollisionDispatcher (deleting)
// @func 0x00881FF0 hkpCollisionDispatcher::~hkpCollisionDispatcher
CollisionDispatcher::~CollisionDispatcher()
{
    for (DebugTable* table : {m_debugAgent2Table, m_debugAgent2TablePred, m_debugAgent3Table, m_debugAgent3TablePred})
        delete[] table;
    for (auto& row : m_contactMgrFactory)
        for (ReferencedObject* factory : row)
            if (factory)
                factory->removeReference();
}

// @func 0x008809D0 hkpCollisionDispatcher::registerContactMgrFactoryWithAll
void CollisionDispatcher::registerContactMgrFactoryWithAll(ReferencedObject* factory, int responseType)
{
    const auto put = [factory](ReferencedObject*& slot) {
        factory->addReference();
        if (slot)
            slot->removeReference();
        slot = factory;
    };
    for (int other = 0; other < kMaxResponseTypes; ++other) {
        put(m_contactMgrFactory[other][responseType]);
        put(m_contactMgrFactory[responseType][other]);
    }
}

namespace {

// The settings of a TOI quality. The first TOI is looked for once the pair has used up
// `firstShare` of its allowed penetration; the rest of it is spread over the TOIs that may
// follow within the step.
void setToiQuality(CollisionQualityInfo& info, float firstShare, float totalShare, float numTois, float deltaTimeShare,
                   float maxLinearVelocity, std::uint16_t priority)
{
    constexpr float kToiShareOfFirst = 0.5f;    // the TOI is placed at half the search depth ...
    constexpr float kToiShareOfExtra = 0.7f;    // ... and advances a bit slower than it
    info.useContinuousPhysics = true;
    info.minSeparation = -firstShare;
    info.minExtraSeparation = -totalShare / (numTois - 1.0f);
    info.toiSeparation = -firstShare * kToiShareOfFirst;
    info.toiExtraSeparation = -totalShare * kToiShareOfExtra / (numTois - 1.0f);
    info.toiAccuracy = -0.3f * info.toiExtraSeparation;
    info.maxConstraintViolation = -info.minExtraSeparation;
    info.minSafeDeltaTime = 5.0f / maxLinearVelocity;
    info.minAbsoluteSafeDeltaTime = 0.005f / maxLinearVelocity;
    info.minToiDeltaTime = -info.minExtraSeparation * deltaTimeShare / maxLinearVelocity;
    info.constraintPriority = priority;
}

} // namespace

// @func 0x00880AA8 hkpCollisionDispatcher::initCollisionQualityInfo
void CollisionDispatcher::initCollisionQualityInfo(const InitCollisionQualityInfo& input)
{
    m_expectedMinPsiDeltaTime = input.minDeltaTime;
    m_expectedMaxLinearVelocity = input.maxLinearVelocity;

    // How far a resting body falls in one step.
    const float fall = 0.5f * input.gravityLength * input.minDeltaTime * input.minDeltaTime;

    CollisionQualityInfo& psi = m_collisionQualityInfo[kCollisionQualityPsi];
    psi = {};
    psi.keepContact = input.collisionTolerance;
    psi.create4dContact = input.collisionTolerance;
    psi.createContact = input.enableNegativeToleranceToCreateNon4dContacts ? -fall : input.collisionTolerance;
    psi.manifoldTimDistance = input.enableNegativeManifoldTims ? -2.0f * fall : input.collisionTolerance;
    // No TOIs: distances no pair ever reaches.
    psi.minSeparation = psi.minExtraSeparation = -5e19f;
    psi.toiSeparation = psi.toiExtraSeparation = -1e19f;
    psi.toiAccuracy = 5e18f;
    psi.maxConstraintViolation = 3.40282e38f;
    psi.constraintPriority = input.defaultConstraintPriority;
    psi.field_4A = input.field_2B;

    // Everything else starts from it.
    CollisionQualityInfo& fullTolerance = m_collisionQualityInfo[kCollisionQualityFullTolerance];
    fullTolerance = psi;
    fullTolerance.create4dContact = fullTolerance.createContact = fullTolerance.manifoldTimDistance =
        input.collisionTolerance;

    CollisionQualityInfo& simplified = m_collisionQualityInfo[kCollisionQualitySimplifiedToi];
    CollisionQualityInfo& toi = m_collisionQualityInfo[kCollisionQualityToi];
    CollisionQualityInfo& higher = m_collisionQualityInfo[kCollisionQualityToiHigher];
    CollisionQualityInfo& forced = m_collisionQualityInfo[kCollisionQualityToiForced];
    simplified = toi = higher = forced = psi;
    if (input.wantContinuousCollisionDetection) {
        const float speed = input.maxLinearVelocity;
        setToiQuality(simplified, 0.5f, 0.5f, input.numToisTillAllowedPenetrationSimplifiedToi, 2.0f, speed,
                      input.toiConstraintPriority);
        simplified.useSimplifiedToi = true;
        setToiQuality(toi, 0.5f, 0.5f, input.numToisTillAllowedPenetrationToi, 2.0f, speed,
                      input.toiConstraintPriority);
        setToiQuality(higher, 0.5f, 0.5f, input.numToisTillAllowedPenetrationToiHigher, 1.0f, speed,
                      input.toiHigherConstraintPriority);
        setToiQuality(forced, 0.4f, 0.6f, input.numToisTillAllowedPenetrationToiForced, 1.0f, speed,
                      input.toiForcedConstraintPriority);
    }
    // NOTE: the console sets this one whether or not continuous collision is wanted.
    forced.keepContact = input.collisionTolerance;

    // Characters: like the forced TOIs, but contacts are only made when all but touching.
    CollisionQualityInfo& character = m_collisionQualityInfo[kCollisionQualityCharacter];
    character = forced;
    character.create4dContact = 0.01f;
    character.createContact = 0.001f;
    character.manifoldTimDistance = input.collisionTolerance;

    // Bodies nobody can push do not collide with each other, debris only once per step.
    static constexpr std::uint8_t kTable[kMaxCollidableQualities][kMaxCollidableQualities] = {
        // fixed, keyframed, debris, debris toi, moving, critical, bullet, user, character, reporting
        {0, 0, 1, 2, 4, 5, 4, 1, 6, 3},   // fixed
        {0, 0, 1, 1, 3, 3, 3, 1, 3, 3},   // keyframed
        {1, 1, 1, 1, 1, 1, 3, 1, 1, 1},   // debris
        {2, 1, 1, 1, 1, 1, 3, 1, 1, 1},   // debris with simplified TOIs
        {4, 3, 1, 1, 1, 3, 3, 1, 3, 3},   // moving
        {5, 3, 1, 1, 3, 3, 3, 1, 3, 3},   // critical
        {4, 3, 3, 3, 3, 3, 3, 1, 3, 3},   // bullet
        {1, 1, 1, 1, 1, 1, 1, 1, 1, 1},   // user
        {6, 3, 1, 1, 3, 3, 3, 1, 3, 3},   // character
        {3, 3, 1, 1, 3, 3, 3, 1, 3, 3},   // keyframed, reporting
    };
    std::memcpy(m_collisionQualityTable, kTable, sizeof(kTable));
}

} // namespace hk
