// hkpAgentRegisterUtil (see hkAgentRegisterUtil.h).
#include "middleware/havok/hkAgentRegisterUtil.h"

#include "middleware/havok/hkAgent3Bridge.h"
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkListAgent3.h"
#include "middleware/havok/hkPredGskAgent3.h"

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
    kMultiSphere = 0x1B,
    kHeightField = 0x1C,
    kSphereRep = 0x1D,
    kPlane = 0x1F,
};

} // namespace

RegisterAgentsHook g_registerOptionalAgents = nullptr;   // 0x011E6710

// @func 0x0088CEE8 hkpRegisterAlternateShapeTypes
void registerAlternateShapeTypes(CollisionDispatcher& dispatcher)
{
    // Convex primitives are all convex shapes.
    for (int type : {kSphere, kTriangle, kBox, kCapsule, kCylinder, kConvexVertices, kConvexTranslate,
                     kConvexTransform, kConvexPiece})
        dispatcher.registerAlternateShapeType(type, kConvex);
    // Shape containers that hand out children one by one are collections.
    for (int type : {kMultiSphere, kList, kExtendedMesh, kCompressedMesh, kTriSampledHeightFieldCollection})
        dispatcher.registerAlternateShapeType(type, kCollection);
    // Containers with their own bounding-volume hierarchy are bv trees.
    for (int type : {kMopp, kStaticCompound, kBvCompressedMesh, kTriSampledHeightFieldBvTree})
        dispatcher.registerAlternateShapeType(type, kBvTree);
    dispatcher.registerAlternateShapeType(kConvex, kSphereRep);
    for (int type : {kPlane, kSampledHeightField})
        dispatcher.registerAlternateShapeType(type, kHeightField);
}

// NOTE: the console registers, in this order, the shape hierarchy, bv agent,
// 0x008D2B90 (agents for type 0x19 against anything), the bv-tree / MOPP /
// bv-compressed-mesh / static-compound agent2 families (0x008B6E10, 0x008BF118,
// 0x008C0E38, 0x008C3158, 0x008B57C8, 0x008C0090), the bv-tree agent3, the shape
// collection agents (0x008C5FA8, 0x008C368C), the collection-vs-convex agent3
// (0x008DD688), the collection-collection agent3, the convex-list agents (0x008CE568),
// the convex-list agent3, the optional hook, the transform agent, the phantom agent
// (0x008D9510), the GSK convex-convex agent (0x008CAD28), the predictive GSK agent3
// for convex/convex and the primitive-specific agents (0x008CB930, 0x008C7354). The
// registrations whose agents the port has not reimplemented are left out; the pairs they
// would serve fall back to the more general agents registered here (or to the null agent).
// Checks are switched off around the registrations that knowingly override others.
// @func 0x008807E8 hkpAgentRegisterUtil::registerAllAgents
void registerAllAgents(CollisionDispatcher& dispatcher)
{
    registerAlternateShapeTypes(dispatcher);
    BvAgent::registerAgent(dispatcher);

    dispatcher.setEnableChecks(false);
    BvTreeAgent3::registerAgent3(dispatcher);
    dispatcher.setEnableChecks(true);

    dispatcher.setEnableChecks(false);
    CollectionCollectionAgent3::registerAgent3(dispatcher);
    dispatcher.setEnableChecks(true);

    ConvexListAgent3::registerAgent3(dispatcher);

    if (g_registerOptionalAgents)
        g_registerOptionalAgents(dispatcher);

    TransformAgent::registerAgent(dispatcher);
    PredGskAgent3::registerAgent3(dispatcher, kConvex, kConvex);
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

} // namespace hk
