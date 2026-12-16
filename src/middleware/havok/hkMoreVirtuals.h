// More small virtual methods of Havok 2011.3 classes (constraint data tuning setters,
// motion impulses, phantom / vehicle / mesh accessors), attributed via the vtables and
// RTTI names in the EBOOT. Layouts list only the members these methods touch.
#pragma once
#include <cstdint>
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkTypeInfo.h"

namespace hk::more {

using Result = int; // hkResult: 0 = HK_SUCCESS

struct hkpStiffSpringConstraintData {
    std::uint8_t pad0[0x44];
    float m_springLength;   // +0x44 (spring atom rest length)
    bool isValid() const;
};

// Piecewise linear curve through m_points; the parameter runs from 0 to numPoints - 1.
struct hkpLinearParametricCurve {
    std::uint8_t pad0[0x20];
    Vector4* m_points;   // +0x20
    std::int32_t m_numPoints;   // +0x24
    float getEnd() const;
};

// cleanup() of agents and contact managers that are owned by nobody but themselves:
// the object deletes itself (a null object is ignored).
void deleteSelf(BaseObject* self);

// hkVersionUtil::getCurrentVersion: the SDK version string stamped into packfiles.
const char* getCurrentVersion();

// hkpMotion::MotionType
enum class MotionType : std::uint8_t {
    Invalid = 0,
    Dynamic = 1,
    SphereInertia = 2,
    BoxInertia = 3,
    Keyframed = 4,
    Fixed = 5,
    ThinBoxInertia = 6,
    Character = 7,
};

struct hkpMotion {
    std::uint8_t pad0[0x8];
    MotionType m_type;                 // +0x08
    std::uint8_t pad9[0x10 - 0x9];
    Rotation m_rotation;               // +0x10: motion state transform rotation
    std::uint8_t pad40[0x60 - 0x40];
    Vector4 m_centerOfMass;            // +0x60: swept transform, current centre of mass
    std::uint8_t pad70[0xC0 - 0x70];
    Vector4 m_inertiaAndMassInv;   // +0xC0: diagonal inverse inertia (xyz), inverse mass (w)
    Vector4 m_linearVelocity;   // +0xD0
    Vector4 m_angularVelocity;   // +0xE0

    void applyLinearImpulse(const Vector4& impulse);
    void applyForce(float deltaTime, const Vector4& force);

    // Sphere and character motions keep one inverse inertia value (in x, y and z);
    // their inertia tensors are diagonal and the same in local and world space.
    void getInertiaSphere(Matrix3& out) const;        // clamps the inverse to epsilon
    void getInertiaCharacter(Matrix3& out) const;     // 0 inverse -> huge inertia
    void getInertiaCharacterUnchecked(Matrix3& out) const;
    void getInertiaInvDiagonal(Matrix3& out) const;
    void getInertiaInvLocalBox(Matrix3& out) const;   // per-axis inverse inertia
    // Box-like motions keep a per-axis inverse inertia in body space.
    void getInertiaLocalBox(Matrix3& out) const;
    void getInertiaInvWorldBox(Matrix3& out) const;   // R * diag * R^T
    void getInertiaWorldBox(Matrix3& out) const;      // R * diag(1 / inverse) * R^T
    void setInertiaLocalBox(const Matrix3& inertia);
    void setInertiaInvLocalBox(const Matrix3& inertiaInv);
    // hkpMotion::setMassInv (the base virtual): the inverse mass lives in w.
    // NOTE: dispatches statically in the port; no motion type overrides it here.
    void setMassInv(float massInv) { m_inertiaAndMassInv.w = massInv; }
    // A zero mass means infinite mass (inverse 0).
    void setMass(float mass);
    // The box motion's version does not guard against a zero mass.
    void setMassBox(float mass);
    void setInertiaDiagonal(const Matrix3& inertia);  // uses the largest diagonal entry
    void setInertiaInvDiagonal(const Matrix3& inertiaInv); // uses the smallest one
    // Sphere-like motions: the inverse inertia is the same in every frame.
    void applyAngularImpulseDiagonal(const Vector4& impulse);
    // applyTorque: the torque over the step as an angular impulse (sphere-like motions).
    void applyTorqueDiagonal(float deltaTime, const Vector4& torque);

    // Box-like motions (box, thin box): the diagonal inverse inertia is in body space,
    // so angular impulses are rotated into it and back out.
    void applyAngularImpulseBox(const Vector4& impulse);
    void applyPointImpulseBox(const Vector4& impulse, const Vector4& point);
    // Sphere-like motions (sphere, character).
    void applyPointImpulseDiagonal(const Vector4& impulse, const Vector4& point);

    // The virtual applyPointImpulse / applyAngularImpulse of the motion's own type.
    void applyPointImpulse(const Vector4& impulse, const Vector4& point);
    void applyAngularImpulse(const Vector4& impulse);
    // applyForce(deltaTime, force, point) and applyTorque(deltaTime, torque): the force
    // or torque over one step as an impulse, through the virtual impulse methods.
    void applyForceAtPoint(float deltaTime, const Vector4& force, const Vector4& point);
    void applyTorque(float deltaTime, const Vector4& torque);
};

// Fixed and keyframed motions have infinite mass: all inertia queries give zero.
struct hkpFixedRigidMotion {
    static void getZeroInertia(Matrix3& out);
};

struct hkpAabbPhantom {
    std::uint8_t pad0[0xA0];
    Vector4 m_aabbMin;   // +0xA0
    Vector4 m_aabbMax;   // +0xB0
    void getAabb(Vector4 out[2]) const;
};

struct hkpPhysicsSystem {
    bool hasContacts() const;
};

struct hkpBvCompressedMeshShape {
    std::uint8_t pad0[0x80];
    std::int32_t m_numPrimitiveKeys;   // +0x80
    std::uint32_t getFirstKey() const;
    // Entered through the hkpShapeContainer base subobject (at +0x14).
    static std::uint32_t getFirstKeyViaContainer(const void* container);
};

// hkaInterleavedUncompressedAnimation: one qs-transform per transform track and one
// float per float track, for every frame, interleaved by frame.
struct hkaInterleavedUncompressedAnimation {
    std::uint8_t pad0[0xC];
    float m_duration;                         // +0x0C
    std::int32_t m_numberOfTransformTracks;   // +0x10
    std::int32_t m_numberOfFloatTracks;       // +0x14
    std::uint8_t pad18[0x28 - 0x18];
    const float* m_transforms;                // +0x28 (hkQsTransform: translation, rotation, scale)
    std::int32_t m_numTransforms;             // +0x2C (size of m_transforms)
    const float* m_floats;                    // +0x34
    std::int32_t m_numFloats;                 // +0x38 (size of m_floats)

    int getNumOriginalFrames() const;
    // The listed float tracks at `time`, blended between the two frames around it
    // (the last frame past the end). Negative or out-of-range track indices leave
    // their output untouched.
    void sampleIndividualFloatTracks(float time, const std::int16_t* tracks, int numTracks, float* out) const;
    // The same for transform tracks (12 floats each: translation, rotation, scale);
    // rotations are blended the short way and renormalised.
    void sampleIndividualTransformTracks(float time, const std::int16_t* tracks, int numTracks, float* out) const;

    // hkaAnimation::samplePartialTracks: the first tracks of each kind at `time`.
    void samplePartialTracks(float time, int maxTransformTracks, float* transformsOut, int maxFloatTracks,
                             float* floatsOut) const;

private:
    // The frame below `time` and the blend towards the next one.
    void frameAndDelta(float time, std::uint32_t& frame, float& delta) const;
    static void blendTransform(const float* a, const float* b, float delta, float* out);
public:
    int getNumDataChunks() const;
    int getMaxSizeOfCombinedDataChunks() const;
};

// hkpRejectChassisListener: overlap listener on a wheel phantom that rejects the
// vehicle's own chassis and anything that is not an entity.
struct hkpRejectChassisListener {
    struct Collidable {
        std::uint8_t pad0[0x18];
        std::int8_t m_broadPhaseType;   // +0x18 (broad-phase handle type; 1 = entity)
    };
    struct CollidableAddedEvent {
        const void* m_phantom;
        const Collidable* m_collidable;
        std::int32_t m_collidableAccept;   // 0 = accept, 1 = reject
    };

    std::uint8_t pad0[0xC];
    const Collidable* m_chassis;   // +0xC

    void collidableAddedCallback(CollidableAddedEvent& event) const;
    // The same, entered through the phantom-overlap-listener base (at +8).
    static void collidableAddedCallbackViaListener(const void* listener, CollidableAddedEvent& event);
};

struct hkpVehicleRayCastWheelCollide {
    struct Phantom {
        std::uint8_t pad0[0x2C];
        std::uint32_t m_collisionFilterInfo;   // +0x2C (collidable's broad-phase handle)
    };
    std::uint8_t pad0[0xC];
    std::uint32_t m_wheelCollisionFilterInfo;   // +0xC
    Phantom* m_phantom;   // +0x10
    void setWheelCollisionFilterInfo(std::uint32_t info);
};

struct hkpVehicleDefaultAerodynamics {
    std::uint8_t pad0[0x8];
    float m_airDensity;   // +0x8
    float m_frontalArea;   // +0xC
    float m_dragCoefficient;   // +0x10
    float m_liftCoefficient;   // +0x14
    float calcLift(float speed) const;
    float calcDrag(float speed) const;
};

// hkpConvexVerticesShape keeps its vertices transposed in blocks of four
// (x0..x3, y0..y3, z0..z3).
struct hkpConvexVerticesShape {
    struct FourVectors { Vector4 x, y, z; };
    std::uint8_t pad0[0x40];
    const FourVectors* m_rotatedVertices;   // +0x40 (array data)

    void getFirstVertex(Vector4& out) const;
};

// hkpCylinderShape: convex radius at +0x10, then the cylinder's own radius.
struct hkpCylinderShape {
    std::uint8_t pad0[0x14];
    float m_cylRadius;   // +0x14

    float getCylinderRadius() const;
};

// hkpConvexPieceMeshShape: one shape key per convex piece and per single triangle of
// its piece stream.
struct hkpConvexPieceMeshShape {
    struct StreamData {
        std::uint8_t pad0[0x18];
        std::int32_t m_numConvexPieceOffsets;      // +0x18 (size of m_convexPieceOffsets)
        std::uint8_t pad1C[0x24 - 0x1C];
        std::int32_t m_numSingleTriangles;         // +0x24 (size of m_convexPieceSingleTriangles)
    };
    std::uint8_t pad0[0x18];
    const StreamData* m_convexPieceStream;   // +0x18

    std::uint32_t getNextKey(std::uint32_t key) const;
};

// hkMemoryMeshBody's shape description object (the member at +0x50).
struct hkMemoryMeshBodyShapeInfo {
    std::uint8_t pad0[0xC];
    std::int32_t m_numSections;   // +0xC
    std::uint8_t pad10[0x2C];
    std::int32_t m_numIndices;   // +0x3C
};

struct hkMemoryMeshBody {
    std::uint8_t pad0[0x50];
    hkMemoryMeshBodyShapeInfo* m_shapeInfo;   // +0x50
    // NOTE: names are guesses from the counts they read.
    int getNumSections() const;
    int getNumIndices() const;
};

struct hkMemoryMeshTexture {
    std::uint8_t pad0[0xC];
    std::uint8_t* m_data;   // +0xC  (hkArray<hkUint8>)
    std::int32_t m_dataSize;   // +0x10
    std::uint32_t m_dataCapacityAndFlags;   // +0x14
    std::int8_t m_format;   // +0x18
    void getData(std::uint8_t*& data, int& size, int& format) const;
    // Points the texture at caller-owned bytes (the array never frees them).
    void setData(std::uint8_t* data, int size, int format);
};

struct hkaDefaultAnimationControl {
    struct Binding {
        std::uint8_t pad0[0x8];
        const void* m_animation;   // +0x8
    };
    std::uint8_t pad0[0x90];
    const Binding* m_binding;   // +0x90
    const void* getAnimation() const;
};

} // namespace hk::more
