#include "middleware/havok/hkMoreVirtuals.h"

namespace hk::more {

// @func 0x00910358 hkpStiffSpringConstraintData::isValid
bool hkpStiffSpringConstraintData::isValid() const { return m_springLength > 0.0f; }

// @func 0x0090D3A0 hkpLinearParametricCurve::getEnd
float hkpLinearParametricCurve::getEnd() const { return float(m_numPoints - 1); }

// @func 0x00922C50 hkpMotion::applyLinearImpulse
void hkpMotion::applyLinearImpulse(const Vector4& impulse)
{
    m_linearVelocity = m_linearVelocity + impulse * m_inertiaAndMassInv.w;
}

// @func 0x00923764 hkpCharacterMotion::applyAngularImpulse
// @func 0x00924408 hkpSphereMotion::applyAngularImpulse
void hkpMotion::applyAngularImpulseDiagonal(const Vector4& impulse)
{
    const Vector4& inv = m_inertiaAndMassInv;
    m_angularVelocity = m_angularVelocity + Vector4{inv.x * impulse.x, inv.y * impulse.y,
                                                    inv.z * impulse.z, inv.w * impulse.w};
}

// One body serves getInertiaLocal / getInertiaWorld / getInertiaInvLocal /
// getInertiaInvWorld of hkpFixedRigidMotion (inherited by hkpKeyframedRigidMotion and
// hkpMaxSizeMotion).
// @func 0x00923F4C hkpFixedRigidMotion::getInertiaLocal
// @func 0x00923E70 hkpFixedRigidMotion::getInertiaWorld
// @func 0x00923F84 hkpFixedRigidMotion::getInertiaInvLocal
// @func 0x00923F68 hkpFixedRigidMotion::getInertiaInvWorld
void hkpFixedRigidMotion::getZeroInertia(Matrix3& out)
{
    for (Vector4& c : out.col)
        c = Vector4{0.0f, 0.0f, 0.0f, 0.0f};
}

// @func 0x00924BDC hkpAabbPhantom::getAabb
void hkpAabbPhantom::getAabb(Vector4 out[2]) const
{
    out[0] = m_aabbMin;
    out[1] = m_aabbMax;
}

// @func 0x0092BFF8 hkpPhysicsSystem::hasContacts
bool hkpPhysicsSystem::hasContacts() const { return false; }

// Key 0 unless the mesh has no primitives (HK_INVALID_SHAPE_KEY).
// @func 0x009C56B0 hkpBvCompressedMeshShape::getFirstKey
std::uint32_t hkpBvCompressedMeshShape::getFirstKey() const
{
    return m_numPrimitiveKeys == 0 ? 0xFFFFFFFFu : 0u;
}

// The wheel ray phantom (when created) uses the same filter info.
// @func 0x00A0114C hkpVehicleRayCastWheelCollide::setWheelCollisionFilterInfo
void hkpVehicleRayCastWheelCollide::setWheelCollisionFilterInfo(std::uint32_t info)
{
    m_wheelCollisionFilterInfo = info;
    if (m_phantom)
        m_phantom->m_collisionFilterInfo = info;
}

// Lift magnitude 0.5 * density * liftCoefficient * frontalArea * speed^2.
// @func 0x009F5BC0 hkpVehicleDefaultAerodynamics::calcLift
float hkpVehicleDefaultAerodynamics::calcLift(float speed) const
{
    return 0.5f * m_airDensity * m_liftCoefficient * m_frontalArea * speed * speed;
}

// @func 0x00A07E68 hkMemoryMeshBody::getNumSections
int hkMemoryMeshBody::getNumSections() const { return m_shapeInfo ? m_shapeInfo->m_numSections : 0; }

// @func 0x00A07FA0 hkMemoryMeshBody::getNumIndices
int hkMemoryMeshBody::getNumIndices() const { return m_shapeInfo ? m_shapeInfo->m_numIndices : 0; }

// @func 0x00A091E0 hkMemoryMeshTexture::getData
void hkMemoryMeshTexture::getData(std::uint8_t*& data, int& size, int& format) const
{
    data = m_data;
    size = m_dataSize;
    format = m_format;
}

// @func 0x00A09204 hkMemoryMeshTexture::setData
void hkMemoryMeshTexture::setData(std::uint8_t* data, int size, int format)
{
    constexpr std::uint32_t kDontDeallocate = 0x80000000u;
    m_data = data;
    m_dataSize = size;
    m_dataCapacityAndFlags = std::uint32_t(size) | kDontDeallocate;
    m_format = static_cast<std::int8_t>(format);
}

// NOTE: slot 15; reads the bound animation through the control's binding.
// @func 0x00A4BB4C hkaDefaultAnimationControl::getAnimation
const void* hkaDefaultAnimationControl::getAnimation() const
{
    return m_binding ? m_binding->m_animation : nullptr;
}


namespace {
constexpr float kRealEpsilon = 1.1920929e-7f; // HK_REAL_EPSILON
constexpr float kRealHigh = 1.8446726e19f;    // HK_REAL_HIGH

void setDiagonal(Matrix3& out, float d)
{
    out.col[0] = Vector4{d, 0.0f, 0.0f, 0.0f};
    out.col[1] = Vector4{0.0f, d, 0.0f, 0.0f};
    out.col[2] = Vector4{0.0f, 0.0f, d, 0.0f};
}

float maxOf3(float a, float b, float c)
{
    float m = a > b ? a : b;
    return m > c ? m : c;
}

float minOf3(float a, float b, float c)
{
    float m = a < b ? a : b;
    return m < c ? m : c;
}
} // namespace

// @func 0x0092442C hkpSphereMotion::applyForce
// @func 0x0092385C hkpCharacterMotion::applyForce
// @func 0x00923264 hkpBoxMotion::applyForce
void hkpMotion::applyForce(float deltaTime, const Vector4& force)
{
    m_linearVelocity = m_linearVelocity + force * (deltaTime * m_inertiaAndMassInv.w);
}

// @func 0x009242B0 hkpSphereMotion::getInertiaLocal
// @func 0x00924638 hkpSphereMotion::getInertiaWorld
void hkpMotion::getInertiaSphere(Matrix3& out) const
{
    const float inv = m_inertiaAndMassInv.x;
    setDiagonal(out, 1.0f / (inv > kRealEpsilon ? inv : kRealEpsilon));
}

// @func 0x00923B4C hkpCharacterMotion::getInertiaLocal
void hkpMotion::getInertiaCharacter(Matrix3& out) const
{
    const float inv = m_inertiaAndMassInv.x;
    setDiagonal(out, inv == 0.0f ? kRealHigh : 1.0f / inv);
}

// @func 0x00923B18 hkpCharacterMotion::getInertiaWorld
void hkpMotion::getInertiaCharacterUnchecked(Matrix3& out) const
{
    setDiagonal(out, 1.0f / m_inertiaAndMassInv.x);
}

// @func 0x0092460C hkpSphereMotion::getInertiaInvLocal
// @func 0x009245E0 hkpSphereMotion::getInertiaInvWorld
// @func 0x00923AEC hkpCharacterMotion::getInertiaInvLocal
// @func 0x00923AC0 hkpCharacterMotion::getInertiaInvWorld
void hkpMotion::getInertiaInvDiagonal(Matrix3& out) const
{
    setDiagonal(out, m_inertiaAndMassInv.x);
}

// @func 0x009242F0 hkpSphereMotion::setInertiaLocal
// @func 0x009238CC hkpCharacterMotion::setInertiaLocal
void hkpMotion::setInertiaDiagonal(const Matrix3& inertia)
{
    const float maxInertia = maxOf3(inertia.col[0].x, inertia.col[1].y, inertia.col[2].z);
    const float inv = maxInertia > 0.0f ? 1.0f / maxInertia : 0.0f;
    m_inertiaAndMassInv.x = m_inertiaAndMassInv.y = m_inertiaAndMassInv.z = inv;
}

// @func 0x0092446C hkpSphereMotion::setInertiaInvLocal
// @func 0x0092389C hkpCharacterMotion::setInertiaInvLocal
void hkpMotion::setInertiaInvDiagonal(const Matrix3& inertiaInv)
{
    const float inv = minOf3(inertiaInv.col[0].x, inertiaInv.col[1].y, inertiaInv.col[2].z);
    m_inertiaAndMassInv.x = m_inertiaAndMassInv.y = m_inertiaAndMassInv.z = inv;
}

// @func 0x00923340 hkpBoxMotion::getInertiaInvLocal
void hkpMotion::getInertiaInvLocalBox(Matrix3& out) const
{
    out.col[0] = Vector4{m_inertiaAndMassInv.x, 0.0f, 0.0f, 0.0f};
    out.col[1] = Vector4{0.0f, m_inertiaAndMassInv.y, 0.0f, 0.0f};
    out.col[2] = Vector4{0.0f, 0.0f, m_inertiaAndMassInv.z, 0.0f};
}

} // namespace hk::more
