// Game-side copies of Havok's trivial destructors.
//
// Game classes deriving from hkReferencedObject (interfaces with only pure or empty
// virtuals) got their own out-of-line copies of the trivial destructor chain: the
// complete-object destructor just resets the vtable to hkBaseObject's (vtable
// 0x00B13974), and the deleting destructor additionally returns m_memSizeAndFlags
// bytes to the thread heap. On PC each copy is one of the wrappers below, which run
// the real hk::BaseObject / hk::ReferencedObject destructors.
#include "middleware/havok/hkInertiaTensorComputer.h"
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

} // namespace hk::game_copies
