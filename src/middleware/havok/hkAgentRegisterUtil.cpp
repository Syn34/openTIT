// hkpAgentRegisterUtil (see hkAgentRegisterUtil.h).
#include "middleware/havok/hkAgentRegisterUtil.h"

#include "middleware/havok/hkAgent3Bridge.h"
#include "middleware/havok/hkBoxBoxAgent3.h"
#include "middleware/havok/hkBvTreeAgent.h"
#include "middleware/havok/hkConvexListAgent.h"
#include "middleware/havok/hkHeightFieldAgent.h"
#include "middleware/havok/hkIterativeLinearCast.h"
#include "middleware/havok/hkListAgent.h"
#include "middleware/havok/hkMultiSphereAgent.h"
#include "middleware/havok/hkPhantomAgent.h"
#include "middleware/havok/hkPrimitiveAgents.h"
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkListAgent3.h"
#include "middleware/havok/hkPredGskAgent3.h"
#include "middleware/havok/hkPredGskCylinderAgent3.h"

#include <algorithm>
#include <iterator>

namespace hk {

namespace {

// hkcdShapeType values used by the hierarchy. NOTE: names follow Havok 2011.3's
// hkcdShapeType enum order; only the numbers come from the binary.
enum ShapeType : int {
    kSphere = 0x00,
    kCylinder = 0x01,
    kTriangle = 0x02,
    kBox = 0x03,
    kCapsule = 0x04,
    kConvexVertices = 0x05,
    kTriSampledHeightFieldCollection = 0x06,
    kTriSampledHeightFieldBvTree = 0x07,
    kList = 0x08,
    kMopp = 0x09,
    kConvexTranslate = 0x0A,
    kConvexTransform = 0x0B,
    kSampledHeightField = 0x0C,
    kExtendedMesh = 0x0D,
    kCompressedMesh = 0x0F,
    kStaticCompound = 0x10,
    kBvCompressedMesh = 0x11,
    kCollection = 0x12,
    kBvTree = 0x16,
    kConvex = 0x17,
    kConvexPiece = 0x18,
    kTriangleCollection = 0x1B,
    kHeightField = 0x1C,
    kSphereRep = 0x1D,
    kPlane = 0x1F,
};

} // namespace

// NOTE: null on the console until hkpHeightFieldAgent::registerSelf runs, which the game
// always has it do.
RegisterAgentsHook g_registerOptionalAgents = &HeightFieldAgent::registerAgent;   // 0x011E6710

// @func 0x0088CEE8 hkpRegisterAlternateShapeTypes
void registerAlternateShapeTypes(CollisionDispatcher& dispatcher)
{
    // Convex primitives are all convex shapes.
    for (int type : {kSphere, kTriangle, kBox, kCapsule, kCylinder, kConvexVertices, kConvexTranslate,
                     kConvexTransform, kConvexPiece})
        dispatcher.registerAlternateShapeType(type, kConvex);
    // Shape containers that hand out children one by one are collections.
    for (int type : {kTriangleCollection, kList, kExtendedMesh, kCompressedMesh, kTriSampledHeightFieldCollection})
        dispatcher.registerAlternateShapeType(type, kCollection);
    // Containers with their own bounding-volume hierarchy are bv trees.
    for (int type : {kMopp, kStaticCompound, kBvCompressedMesh, kTriSampledHeightFieldBvTree})
        dispatcher.registerAlternateShapeType(type, kBvTree);
    dispatcher.registerAlternateShapeType(kConvex, kSphereRep);
    for (int type : {kPlane, kSampledHeightField})
        dispatcher.registerAlternateShapeType(type, kHeightField);
}

// The order matters: later registrations override earlier ones for the pairs they cover,
// so the general agents come first. Checks are switched off around the registrations
// that knowingly override others.
// @func 0x008807E8 hkpAgentRegisterUtil::registerAllAgents
void registerAllAgents(CollisionDispatcher& dispatcher)
{
    registerAlternateShapeTypes(dispatcher);
    BvAgent::registerAgent(dispatcher);
    MultiSphereAgent::registerAgent(dispatcher);

    dispatcher.setEnableChecks(false);
    BvTreeAgent::registerAgent(dispatcher);
    BvTreeAgent::registerMoppAgent(dispatcher);
    BvTreeStreamAgent::registerAgent(dispatcher);
    BvTreeStreamAgent::registerMoppAgent(dispatcher);
    BvTreeAgent::registerBvCompressedMeshAgent(dispatcher);
    BvTreeAgent::registerStaticCompoundAgent(dispatcher);
    BvTreeAgent3::registerAgent3(dispatcher);
    dispatcher.setEnableChecks(true);

    dispatcher.setEnableChecks(false);
    ShapeCollectionAgent::registerAgent(dispatcher);
    dispatcher.setEnableChecks(true);
    ListAgent::registerAgent(dispatcher);

    dispatcher.setEnableChecks(false);
    ConvexCollectionAgent3::registerAgent3(dispatcher);
    CollectionCollectionAgent3::registerAgent3(dispatcher);
    dispatcher.setEnableChecks(true);

    ConvexListAgent::registerAgent(dispatcher);
    ConvexListAgent3::registerAgent3(dispatcher);

    if (g_registerOptionalAgents)
        g_registerOptionalAgents(dispatcher);

    TransformAgent::registerAgent(dispatcher);
    PhantomAgent::registerAgent(dispatcher);
    GskConvexConvexRegistration::registerAgent(dispatcher);
    PredGskAgent3::registerAgent3(dispatcher, kConvex, kConvex);
    SphereTriangleAgent::registerAgent(dispatcher);
    CapsuleTriangleAgent::registerAgent(dispatcher);
}

// NOTE: the console constructor also stores the collision-quality table (referenced
// eight times) and the null agent2 in slot 0; the port's dispatcher gets its cleared
// tables and null entries from its member initialisers, so only the bridge is left.
// @func 0x00881758 hkpCollisionDispatcher::hkpCollisionDispatcher
std::unique_ptr<CollisionDispatcher> createCollisionDispatcher(bool registerDefaultAgents)
{
    auto dispatcher = std::make_unique<CollisionDispatcher>();
    Agent3Bridge::registerAgent3(*dispatcher);
    if (registerDefaultAgents)
        registerAllAgents(*dispatcher);
    return dispatcher;
}

CollisionDispatcher& getDefaultCollisionDispatcher()
{
    static std::unique_ptr<CollisionDispatcher> s_dispatcher = createCollisionDispatcher(true);
    return *s_dispatcher;
}

// @func 0x009E8550 hkpSpuAgent3 process function to id
int agent3ProcessId(Agent3Funcs::ProcessFunc process)
{
    static constexpr Agent3Funcs::ProcessFunc kProcessFuncs[] = {
        BoxBoxAgent3::process,           CapsuleTriangleAgent3::process,         PredGskAgent3::process,
        PredGskCylinderAgent3::process,  ConvexListAgent3::process,              ListAgent3::process,
        BvTreeAgent3::process,           CollectionCollectionAgent3::process,    ConvexCollectionAgent3::process,
    };
    const auto* const found = std::find(std::begin(kProcessFuncs), std::end(kProcessFuncs), process);
    return found == std::end(kProcessFuncs) ? 0 : int(found - kProcessFuncs) + 1;
}

} // namespace hk
