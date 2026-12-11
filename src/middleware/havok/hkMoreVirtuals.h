// More small virtual methods of Havok 2011.3 classes (constraint data tuning setters,
// motion impulses, phantom / vehicle / mesh accessors), attributed via the vtables and
// RTTI names in the EBOOT. Layouts list only the members these methods touch.
#pragma once
#include <cstdint>
#include "middleware/havok/hkMath.h"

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

struct hkpMotion {
    std::uint8_t pad0[0xC0];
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
    void setInertiaDiagonal(const Matrix3& inertia);  // uses the largest diagonal entry
    void setInertiaInvDiagonal(const Matrix3& inertiaInv); // uses the smallest one
    // Sphere-like motions: the inverse inertia is the same in every frame.
    void applyAngularImpulseDiagonal(const Vector4& impulse);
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
