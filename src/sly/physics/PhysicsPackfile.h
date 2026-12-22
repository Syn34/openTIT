// openTIT - builds the port's physics objects from the Havok objects of a loaded packfile.
//
// The offsets read here are those of the hkClass member tables in the game's executable (Havok 2011.3, 4-byte
// pointers): every class of hkpPhysicsData's world description, bodies, shapes, constraints and motors that the
// console can load. Anything that does not fit - a class nobody knows, an array longer than the file, an index out
// of range - is left out and named in the log, once per kind.
#pragma once

#include "middleware/havok/hkWorldCinfo.h"
#include "sly/anim/HavokPackfile.h"
#include "sly/physics/PhysicsWorld.h"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace hk {
class ConstraintMotor;
class LinearParametricCurve;
class ShapeContainer;
} // namespace hk
namespace hk::constraint {
class ConstraintDataBase;
} // namespace hk::constraint

namespace sly {
namespace physics {

struct PhysicsData;
struct PhysicsSystem;

class PackfileReader {
public:
    // `name`: the file's, for messages. `size`: its bytes, which bound every array in it (0: not known).
    PackfileReader(const char* name, uint32_t size);
    ~PackfileReader();

    // A whole hkpPhysicsData.
    std::unique_ptr<PhysicsData> ReadData(const anim::HkObjectView& source);
    // Any hkpShape, with whatever it is made of. Shapes used more than once are only built once.
    Shape ReadShape(const anim::HkObjectView& shape);
    // An hkpRigidBody (the caller gets the reference), the same one every time it is asked for; null when `source`
    // is none.
    Body* ReadBody(const anim::HkObjectView& source);
    // The joints of an hkpConstraintInstance between bodies read before: one, or one per link of a chain. The
    // caller gets the references.
    std::vector<Constraint*> ReadConstraint(const anim::HkObjectView& instance);
    // An hkpAction between bodies read before; null for kinds that are not made.
    std::unique_ptr<Action> ReadAction(const anim::HkObjectView& action);
    // A position, a transform (three axis columns and the translation) and a hkQsTransform's parts.
    static ape::Vec3 ReadVec3(const anim::HkObjectView& at, uint32_t field);
    static ape::Matrix34 ReadTransform(const anim::HkObjectView& at, uint32_t field);
    // An hkHalf.
    static float ReadHalf(const anim::HkObjectView& at, uint32_t field);

    int NumProblems() const { return m_numProblems; }

private:
    using View = anim::HkObjectView;
    using Place = std::pair<int, uint32_t>;   // section and offset
    struct Quantity {                          // an array that is known to fit
        View data;
        int32_t count = 0;
    };

    // Elements of an hkArray field; none when it cannot be true. `what` names it in the log.
    Quantity ReadArray(const View& at, uint32_t field, uint32_t elementSize, const char* what);
    std::vector<ape::Vec3> ReadPoints(const View& at, uint32_t field, const char* what);
    std::vector<uint16_t> ReadWords(const View& at, uint32_t field, const char* what);
    // Logs a problem, the first time it is seen.
    void Complain(const char* format, ...);

    // PhysicsPackfileShapes.cpp
    Shape BuildShape(const View& shape);
    Shape ChildShape(const View& parent, uint32_t field, const char* cls);
    Shape BuildConvexVertices(const View& shape);
    Shape BuildTriangle(const View& shape);
    Shape BuildMultiSphere(const View& shape);
    Shape BuildPlane(const View& shape);
    Shape BuildChildren(const View& shape, uint32_t field, uint32_t stride, const char* what,
                        const uint32_t* enabledBits);
    Shape BuildSimpleMesh(const View& shape);
    Shape BuildExtendedMesh(const View& shape);
    Shape BuildStorageMesh(const View& shape);
    Shape BuildCompressedMesh(const View& shape);
    Shape BuildBvCompressedMesh(const View& shape);
    Shape BuildStaticCompound(const View& shape);
    Shape BuildHeightField(const View& field, float radius);
    // The triangles and hulls a container hands out for these keys.
    Shape Collect(const hk::ShapeContainer& container, const std::vector<uint32_t>& keys);

    // PhysicsPackfileConstraints.cpp
    struct JointData {
        const hk::constraint::ConstraintDataBase* data = nullptr;
        std::unique_ptr<hk::LinearParametricCurve> path;
        float strength = 1.0f;
    };
    JointData BuildJointData(const View& source);
    hk::ConstraintMotor* ReadMotor(const View& source);
    Constraint* MakeJoint(Body* a, Body* b, JointData joint);
    Body* ConstrainedBody(const View& entity);
    std::vector<Constraint*> ReadChain(const View& instance, const View& data);

    void ReadWorldInfo(const View& source, PhysicsData& out);
    void ReadPhantoms(const View& system, PhysicsSystem& out);

    std::string m_name;
    uint32_t m_size;
    int m_depth = 0;
    int m_numProblems = 0;
    std::set<std::string> m_seenProblems;
    std::map<Place, Shape> m_shapes;
    std::map<Place, Body*> m_bodies;
};

} // namespace physics
} // namespace sly
