// Game-side copies of Havok's trivial destructors.
//
// Game classes deriving from hkReferencedObject (interfaces with only pure or empty
// virtuals) got their own out-of-line copies of the trivial destructor chain: the
// complete-object destructor just resets the vtable to hkBaseObject's (vtable
// 0x00B13974), and the deleting destructor additionally returns m_memSizeAndFlags
// bytes to the thread heap. On PC each copy is one of the wrappers below, which run
// the real hk::BaseObject / hk::ReferencedObject destructors.
#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkDefaultError.h"
#include "middleware/havok/hkInertiaTensorComputer.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkStaticState.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk::game_copies {

// Complete-object destructor of a game subclass with a trivial destructor.
// @func 0x00749064 hkBaseObject::~hkBaseObject (inlined copy)
// @func 0x00748A20 hkBaseObject::~hkBaseObject (copy, vtable 0x00B13CB8)
// @func 0x00748A30 hkBaseObject::~hkBaseObject (copy, vtable 0x00B13CD0)
// @func 0x007499E4 hkBaseObject::~hkBaseObject (copy, vtable 0x00B140F4)
// @func 0x007499F4 hkBaseObject::~hkBaseObject (copy)
// @func 0x00749A04 hkBaseObject::~hkBaseObject (copy)
// @func 0x007594C8 hkBaseObject::~hkBaseObject (copy, vtable 0x00B19AA4)
// @func 0x007594D8 hkBaseObject::~hkBaseObject (copy)
// @func 0x007594E8 hkBaseObject::~hkBaseObject (copy)
// @func 0x0075BEC0 hkBaseObject::~hkBaseObject (copy, vtable 0x00B1B6C0)
// @func 0x0075BED0 hkBaseObject::~hkBaseObject (copy, vtable 0x00B1B6DC)
// @func 0x0075C044 hkBaseObject::~hkBaseObject (copy)
// @func 0x0075D378 hkBaseObject::~hkBaseObject (copy, vtable 0x00B1B6A4)
// @func 0x0075FF10 hkBaseObject::~hkBaseObject (copy, vtable 0x00B1D410)
// @func 0x0076BE7C hkBaseObject::~hkBaseObject (copy)
// @func 0x0076D690 hkBaseObject::~hkBaseObject (copy, vtable 0x00B1F58C)
// @func 0x00786A08 hkBaseObject::~hkBaseObject (copy, vtable 0x00B21A4C)
void DestroyTrivial(BaseObject* object)
{
    object->BaseObject::~BaseObject();
}

// Complete-object destructor of a game hkpShapeCollection subclass (vtable
// 0x00F202B8): the shape and its hkpShapeContainer interface (+0x10) both
// have trivial destructors, so only the vtables are reset.
// @func 0x00749D24 hkpShapeCollection subclass ~dtor (trivial copy)
void DestroyTrivialShapeCollection(BaseObject* object)
{
    object->BaseObject::~BaseObject();
}

// Deleting destructor of a non-heap hkBaseObject: destroys, frees nothing.
// @func 0x00749074 hkBaseObject::~hkBaseObject (deleting copy, no free)
void DestroyTrivialIfPresent(BaseObject* object)
{
    if (object)
        object->BaseObject::~BaseObject();
}

// Deleting destructor of a game interface deriving from hkReferencedObject with a
// trivial destructor (vtables 0x00B1B6A0, 0x00B1B6BC, 0x00B1B6D8, 0x00B21A48 are
// abstract: their next slot is __cxa_pure_virtual).
// @func 0x007491DC hkReferencedObject subclass deleting dtor (vtable 0x00B13CB8)
// @func 0x00749248 hkReferencedObject subclass deleting dtor (vtable 0x00B13CD0)
// @func 0x0074E9E8 hkReferencedObject subclass deleting dtor (vtable 0x00B140F4)
// @func 0x00759CBC hkReferencedObject subclass deleting dtor (vtable 0x00B19AA4)
// @func 0x0075D388 hkReferencedObject subclass deleting dtor (vtable 0x00B1B6A4, abstract)
// @func 0x0075D3F4 hkReferencedObject subclass deleting dtor (vtable 0x00B1B6C0, abstract)
// @func 0x0075D460 hkReferencedObject subclass deleting dtor (vtable 0x00B1B6DC, abstract)
// @func 0x00762A40 hkReferencedObject subclass deleting dtor (vtable 0x00B1D410)
// @func 0x00770784 hkReferencedObject subclass deleting dtor (vtable 0x00B1F58C)
// @func 0x00788318 hkReferencedObject subclass deleting dtor (vtable 0x00B21A4C, abstract)
void DeleteTrivialReferenced(ReferencedObject* object)
{
    if (object)
        ReferencedObject::deleteWithTrivialDestructor(object);
}

// hkBaseObject::__first_virtual_table_function__: an empty virtual that only
// anchors the vtable (game-side copy used by the game's action/collector classes).
// @func 0x00746B8C hkBaseObject::__first_virtual_table_function__
void FirstVirtualTableFunction(BaseObject*)
{
}

// hkError's section markers do nothing in the base class (the abstract hkError vtable
// 0x00B21A48 emitted with the game's own error reporter; hkDefaultError overrides both).
// @func 0x00788310 hkError::sectionBegin
void ErrorSectionBegin(DefaultError*, int /*id*/, const char* /*description*/)
{
}
// @func 0x00788314 hkError::sectionEnd
void ErrorSectionEnd(DefaultError*)
{
}

// An empty virtual of hkpVehicleWheelCollide, emitted with the game's vehicle set-up (the
// slot after setWheelCollisionFilterInfo; the ray cast collider does not override it).
// NOTE: its Havok name is not known.
// @func 0x0075D4CC hkpVehicleWheelCollide::slot (after setWheelCollisionFilterInfo)
void VehicleWheelCollideUnusedSlot(void*)
{
}

// Two hkpShape base-class defaults the linker placed among the game's trigger code;
// they sit in every shape vtable (hkpShapeBase, hkpShape, the compressed mesh shape
// and the game's own shape at 0x00B19AA4). Both answer "nothing": slot 4 reports a
// zero size/flag and slot 15 (just before getMaximumProjection) returns no object.
// NOTE: Havok slot names are inferred from position only.
// @func 0x00759C2C hkpShape::slot4
int ShapeSlot4Default(const ReferencedObject*) { return 0; }
// @func 0x00759C34 hkpShape::slot15
const void* ShapeSlot15Default(const ReferencedObject*) { return nullptr; }

// hkpPhantomOverlapListener (vtable 0x00B194F8): a 4-byte pure interface with the
// collidableAdded/collidableRemoved callbacks and a virtual destructor. The
// destructor only rewinds the vtable; the deleting one returns its 4 bytes to the
// thread heap.
struct PhantomOverlapListener {
    virtual void collidableAddedCallback(const void* event) = 0;
    virtual void collidableRemovedCallback(const void* event) = 0;
    virtual ~PhantomOverlapListener();
    static void operator delete(void* p) { ::operator delete(p); }
};
// @func 0x00759C3C hkpPhantomOverlapListener::~hkpPhantomOverlapListener
// @func 0x00759C4C hkpPhantomOverlapListener::~hkpPhantomOverlapListener (deleting)
PhantomOverlapListener::~PhantomOverlapListener() = default;

// hkMassProperties' constructor, emitted for the game's rigid body setup (the
// targetable minigame figure): volume, mass, centre of mass and inertia tensor all
// start at zero.
// @func 0x0074E3AC hkMassProperties::hkMassProperties
void InitMassProperties(MassProperties& properties)
{
    properties = MassProperties();
}

// hkpSimpleMeshShape's complete-object destructor, emitted for the game's mesh
// colliders (vtable 0x00F1E2B0, container interface 0x00F1E318): frees the
// material-index, triangle and vertex arrays, then rewinds to hkBaseObject.
// On PC the shape's own destructor releases its storage.
// @func 0x0074B0A0 hkpSimpleMeshShape::~hkpSimpleMeshShape (copy)
void DestroySimpleMeshShape(SimpleMeshShape* shape)
{
    shape->~SimpleMeshShape();
}

// hkDefaultError's destructor as the game emitted it for its own error reporter
// (vtables 0x00F18D98 and 0x00B21B00): frees the section-id stack and the
// disabled-id map, then rewinds to hkBaseObject.
// @func 0x00786F88 hkDefaultError::~hkDefaultError (copy, vtable 0x00F18D98)
// @func 0x007876C8 hkDefaultError::~hkDefaultError (copy, vtable 0x00B21B00)
void DestroyDefaultError(DefaultError* error)
{
    error->~DefaultError();
}

// The deleting variant: destroys, then returns m_memSizeAndFlags bytes to the
// thread heap (null-safe).
// @func 0x0078885C hkDefaultError::~hkDefaultError (deleting copy)
void DeleteDefaultError(DefaultError* error)
{
    if (error)
        delete error;
}

// hkProductFeatures registrations of the optional components the game links in
// besides the two simulations (see sly::HavokProductFeaturesInit). Each links its
// component into hkRegisterCheckUtil's list and installs the component's factory
// function pointer. The port's physics creates its broad phase, agents and
// simulation directly, so only the registration (the record of what the product
// uses) carries over; the factories they install are noted per function.
namespace {
void linkComponent(OptionalComponent& component)
{
    RegisterCheckUtil::getInstance().registerComponent(component);
}
} // namespace

// Installs hkpHeightFieldAgent's agent registration (0x0085F670).
// @func 0x0085F3C0 hkpHeightFieldAgent::registerSelf
void registerHeightFieldAgent() { linkComponent(hkpHeightFieldAgentComponent); }

// Installs the multi-threaded simulation's world factories (0x0094BA28 / 0x00959B48);
// the PC world steps single-threaded, so the continuous simulation serves both.
// @func 0x00955694 hkpMultiThreadedSimulation::registerSelf
void registerMultiThreadedSimulation() { linkComponent(hkpMultiThreadedSimulationComponent); }

// Installs the accurate inertia tensor computer (0x009DD120) in place of the
// approximate one; hk::InertiaTensorComputer is the exact computer on PC already.
// @func 0x009DD0EC hkpAccurateInertiaTensorComputer::registerSelf
void registerAccurateInertiaTensorComputer() { linkComponent(hkpAccurateInertiaTensorComputerComponent); }

// Installs hkp3AxisSweep's broad-phase factory (0x008752D8).
// @func 0x008680E0 hkp3AxisSweep::registerSelf
void register3AxisSweep() { linkComponent(hkp3AxisSweepComponent); }

// Installs the tree broad phase's factories (0x00988C40 / 0x009939D8).
// @func 0x00987BA4 hkpTreeBroadPhase::registerSelf
void registerTreeBroadPhase() { linkComponent(hkpTreeBroadPhaseComponent); }

// The five registrations above in hkProductFeatures::initialize's order.
void registerGameProductFeatures()
{
    registerHeightFieldAgent();
    registerMultiThreadedSimulation();
    registerAccurateInertiaTensorComputer();
    register3AxisSweep();
    registerTreeBroadPhase();
}

// Vehicle component destructors the game emitted for its vehicles. Each class is seen
// as the members it owns behind the hkReferencedObject header; the complete destructor
// releases them, the deleting one then returns m_memSizeAndFlags bytes to the heap.
namespace {
struct VehicleObjectHeader {
    const void* vtable;
    std::uint16_t memSizeAndFlags;
    std::int16_t referenceCount;
};
// hkpVehicleSuspension::SuspensionWheelParameters (hardpoint, direction, length).
struct SuspensionWheelParameters {
    float hardpointCs[4];
    float directionCs[4];
    float length;
    float pad[3];
};
struct VehicleSuspensionImage {
    VehicleObjectHeader header;
    Array<SuspensionWheelParameters> wheelParams;  // +0x08
};
struct VehicleDefaultSteeringImage {
    VehicleObjectHeader header;
    float maxSteeringAngle;
    float maxSpeedFullSteeringAngle;
    Array<std::uint8_t> doesWheelSteer;  // +0x10 (hkBool)
};
} // namespace

// @func 0x0075BEE0 hkpVehicleSuspension::~hkpVehicleSuspension (copy)
void DestroyVehicleSuspension(void* object)
{
    static_cast<VehicleSuspensionImage*>(object)->~VehicleSuspensionImage();
}

// @func 0x0075D4D0 hkpVehicleSuspension::~hkpVehicleSuspension (deleting copy)
void DeleteVehicleSuspension(void* object)
{
    auto* image = static_cast<VehicleSuspensionImage*>(object);
    const int size = image->header.memSizeAndFlags;
    image->~VehicleSuspensionImage();
    MemoryRouter::getInstance().heap().blockFree(object, size);
}

// @func 0x0075BFA0 hkpVehicleDefaultSteering::~hkpVehicleDefaultSteering (copy)
void DestroyVehicleDefaultSteering(void* object)
{
    static_cast<VehicleDefaultSteeringImage*>(object)->~VehicleDefaultSteeringImage();
}

} // namespace hk::game_copies
