#include "middleware/havok/hkMoreVirtuals.h"

#include <cmath>
#include <initializer_list>

namespace hk::more {

// @func 0x00910358 hkpStiffSpringConstraintData::isValid
bool hkpStiffSpringConstraintData::isValid() const { return m_springLength > 0.0f; }

// @func 0x0090D3A0 hkpLinearParametricCurve::getEnd
float hkpLinearParametricCurve::getEnd() const { return float(m_numPoints - 1); }

// @func 0x008F10B4 hkpGskBaseAgent::cleanup
// @func 0x00979754 hkpSimpleConstraintContactMgr::cleanup
// @func 0x0097D5D8 hkpReportContactMgr::cleanup
void deleteSelf(BaseObject* self) { delete self; }

// @func 0x0080EE30 hkVersionUtil::getCurrentVersion
const char* getCurrentVersion() { return "hk_2011.3.0-r1"; }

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

// @func 0x009237F4 hkpCharacterMotion::applyTorque
// @func 0x00924334 hkpSphereMotion::applyTorque
void hkpMotion::applyTorqueDiagonal(float deltaTime, const Vector4& torque)
{
    applyAngularImpulseDiagonal(torque * deltaTime);
}

// @func 0x009235B0 hkpBoxMotion::applyAngularImpulse
void hkpMotion::applyAngularImpulseBox(const Vector4& impulse)
{
    Vector4 local = m_rotation.multiplyTransposed(impulse);
    local = Vector4{local.x * m_inertiaAndMassInv.x, local.y * m_inertiaAndMassInv.y,
                    local.z * m_inertiaAndMassInv.z, 0.0f};
    m_angularVelocity = m_angularVelocity + m_rotation.multiply(local);
}

// @func 0x00922E20 hkpBoxMotion::applyPointImpulse
void hkpMotion::applyPointImpulseBox(const Vector4& impulse, const Vector4& point)
{
    applyLinearImpulse(impulse);
    const Vector4 arm = point - m_centerOfMass;
    applyAngularImpulseBox(arm.cross(impulse));
}

// @func 0x0092449C hkpSphereMotion::applyPointImpulse
// @func 0x00923910 hkpCharacterMotion::applyPointImpulse
void hkpMotion::applyPointImpulseDiagonal(const Vector4& impulse, const Vector4& point)
{
    applyLinearImpulse(impulse);
    const Vector4 arm = point - m_centerOfMass;
    applyAngularImpulseDiagonal(arm.cross(impulse));
}

void hkpMotion::applyPointImpulse(const Vector4& impulse, const Vector4& point)
{
    switch (m_type) {
    case MotionType::SphereInertia:
    case MotionType::Character:
        applyPointImpulseDiagonal(impulse, point);
        break;
    case MotionType::BoxInertia:
    case MotionType::ThinBoxInertia:
    case MotionType::Dynamic:
        applyPointImpulseBox(impulse, point);
        break;
    default:
        break;   // keyframed and fixed motions ignore impulses
    }
}

void hkpMotion::applyAngularImpulse(const Vector4& impulse)
{
    switch (m_type) {
    case MotionType::SphereInertia:
    case MotionType::Character:
        applyAngularImpulseDiagonal(impulse);
        break;
    case MotionType::BoxInertia:
    case MotionType::ThinBoxInertia:
    case MotionType::Dynamic:
        applyAngularImpulseBox(impulse);
        break;
    default:
        break;
    }
}

// @func 0x00922F80 hkpBoxMotion::applyForce (at a point)
// @func 0x0092439C hkpSphereMotion::applyForce (at a point)
// @func 0x00923788 hkpCharacterMotion::applyForce (at a point)
void hkpMotion::applyForceAtPoint(float deltaTime, const Vector4& force, const Vector4& point)
{
    applyPointImpulse(force * deltaTime, point);
}

// @func 0x00922F18 hkpBoxMotion::applyTorque
void hkpMotion::applyTorque(float deltaTime, const Vector4& torque)
{
    applyAngularImpulse(torque * deltaTime);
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

// @func 0x009C56A8 hkpBvCompressedMeshShape::getFirstKey (thunk via hkpShapeContainer)
std::uint32_t hkpBvCompressedMeshShape::getFirstKeyViaContainer(const void* container)
{
    constexpr int kContainerOffset = 0x14;
    const auto* shape = reinterpret_cast<const hkpBvCompressedMeshShape*>(
        static_cast<const char*>(container) - kContainerOffset);
    return shape->getFirstKey();
}

// Frames = stored transforms per transform track (or floats per float track when the
// animation has no transform tracks).
// @func 0x00A59A48 hkaInterleavedUncompressedAnimation::getNumOriginalFrames
int hkaInterleavedUncompressedAnimation::getNumOriginalFrames() const
{
    if (m_numberOfTransformTracks != 0)
        return m_numTransforms / m_numberOfTransformTracks;
    return m_numFloats / m_numberOfFloatTracks;
}

void hkaInterleavedUncompressedAnimation::frameAndDelta(float time, std::uint32_t& frame, float& delta) const
{
    const int numFrames = getNumOriginalFrames();
    const float position = time / m_duration * float(numFrames - 1);
    frame = std::uint32_t(position);
    if (frame <= std::uint32_t(numFrames - 2)) {
        delta = position - float(frame);
        delta = delta < 0.0f ? 0.0f : (delta > 1.0f ? 1.0f : delta);
    } else {
        frame = std::uint32_t(numFrames - 2);
        delta = 1.0f;
    }
}

// @func 0x00A59E08 hkaInterleavedUncompressedAnimation::sampleIndividualFloatTracks
void hkaInterleavedUncompressedAnimation::sampleIndividualFloatTracks(float time, const std::int16_t* tracks,
                                                                      int numTracks, float* out) const
{
    std::uint32_t frame;
    float delta;
    frameAndDelta(time, frame, delta);
    const float* row = m_floats + frame * std::uint32_t(m_numberOfFloatTracks);
    const float* next = row + m_numberOfFloatTracks;
    for (int i = 0; i < numTracks; ++i) {
        const int track = tracks[i];
        if (track < 0 || track >= m_numberOfFloatTracks)
            continue;
        out[i] = (1.0f - delta) * row[track] + delta * next[track];
    }
}

// @func 0x00A5A7C0 hkaInterleavedUncompressedAnimation::sampleIndividualTransformTracks
void hkaInterleavedUncompressedAnimation::sampleIndividualTransformTracks(float time, const std::int16_t* tracks,
                                                                          int numTracks, float* out) const
{
    constexpr int kFloatsPerTransform = 12;
    std::uint32_t frame;
    float delta;
    frameAndDelta(time, frame, delta);
    const int rowFloats = m_numberOfTransformTracks * kFloatsPerTransform;
    const float* row = m_transforms + frame * std::uint32_t(rowFloats);
    const float* next = row + rowFloats;
    for (int i = 0; i < numTracks; ++i, out += kFloatsPerTransform) {
        const int track = tracks[i];
        if (track < 0 || track >= m_numberOfTransformTracks)
            continue;
        blendTransform(row + track * kFloatsPerTransform, next + track * kFloatsPerTransform, delta, out);
    }
}

// Translation (0-3) and scale (8-11) blend linearly; the rotation (4-7) is blended
// towards b's hemisphere and renormalised.
void hkaInterleavedUncompressedAnimation::blendTransform(const float* a, const float* b, float delta, float* out)
{
    for (int k : {0, 1, 2, 3, 8, 9, 10, 11})
        out[k] = a[k] + (b[k] - a[k]) * delta;
    float dot = 0.0f;
    for (int k = 4; k < 8; ++k)
        dot += a[k] * b[k];
    const float wb = dot < 0.0f ? -delta : delta;
    const float wa = 1.0f - delta;
    float lengthSq = 0.0f;
    for (int k = 4; k < 8; ++k) {
        out[k] = a[k] * wa + b[k] * wb;
        lengthSq += out[k] * out[k];
    }
    const float inv = lengthSq > 0.0f ? 1.0f / std::sqrt(lengthSq) : 0.0f;
    for (int k = 4; k < 8; ++k)
        out[k] *= inv;
}

// The first `maxTransformTracks` transforms and `maxFloatTracks` floats at `time`:
// past the end the last stored frame is copied exactly, otherwise the two frames
// around `time` are blended.
// @func 0x00A5A280 hkaInterleavedUncompressedAnimation::samplePartialTracks
void hkaInterleavedUncompressedAnimation::samplePartialTracks(float time, int maxTransformTracks, float* transformsOut,
                                                              int maxFloatTracks, float* floatsOut) const
{
    constexpr int kFloatsPerTransform = 12;
    if (time >= m_duration) {
        const float* lastTransforms =
            m_transforms + (m_numTransforms - m_numberOfTransformTracks) * kFloatsPerTransform;
        for (int i = 0; i < maxTransformTracks * kFloatsPerTransform; ++i)
            transformsOut[i] = lastTransforms[i];
        const float* lastFloats = m_floats + (m_numFloats - m_numberOfFloatTracks);
        for (int i = 0; i < maxFloatTracks; ++i)
            floatsOut[i] = lastFloats[i];
        return;
    }

    std::uint32_t frame;
    float delta;
    frameAndDelta(time, frame, delta);
    if (m_numberOfTransformTracks > 0) {
        const int rowFloats = m_numberOfTransformTracks * kFloatsPerTransform;
        const float* row = m_transforms + frame * std::uint32_t(rowFloats);
        for (int i = 0; i < maxTransformTracks; ++i)
            blendTransform(row + i * kFloatsPerTransform, row + rowFloats + i * kFloatsPerTransform, delta,
                           transformsOut + i * kFloatsPerTransform);
    }
    if (m_numberOfFloatTracks > 0) {
        const float* row = m_floats + frame * std::uint32_t(m_numberOfFloatTracks);
        const float* next = row + m_numberOfFloatTracks;
        for (int i = 0; i < maxFloatTracks; ++i)
            floatsOut[i] = (1.0f - delta) * row[i] + delta * next[i];
    }
}

// The header chunk, plus one chunk for the transforms and one for the floats when the
// animation has such tracks.
// @func 0x00A599A0 hkaInterleavedUncompressedAnimation::getNumDataChunks
int hkaInterleavedUncompressedAnimation::getNumDataChunks() const
{
    int chunks = 1;
    if (m_numberOfTransformTracks != 0)
        ++chunks;
    if (m_numberOfFloatTracks > 0)
        ++chunks;
    return chunks;
}

// Two frames' worth of transforms (0x30 bytes each, 0x60 per track) and the float block
// padded to 16 bytes, plus a 64-byte header.
// NOTE: the float part reserves 8 bytes per track and 0x1F of slack before aligning,
// as the original does.
// @func 0x00A599D4 hkaInterleavedUncompressedAnimation::getMaxSizeOfCombinedDataChunks
int hkaInterleavedUncompressedAnimation::getMaxSizeOfCombinedDataChunks() const
{
    const int transformBytes = m_numberOfTransformTracks * 0x60 + 0x40;
    const int floatBytes = (m_numberOfFloatTracks * 8 + 0x1F) & ~0xF;
    return transformBytes + floatBytes;
}

// @func 0x00A01F34 hkpRejectChassisListener::collidableAddedCallback
void hkpRejectChassisListener::collidableAddedCallback(CollidableAddedEvent& event) const
{
    constexpr std::int8_t kEntityType = 1;
    if (event.m_collidable != m_chassis && event.m_collidable->m_broadPhaseType == kEntityType)
        return;
    event.m_collidableAccept = 1;
}

// @func 0x00A01F2C hkpRejectChassisListener::collidableAddedCallback (thunk via phantom overlap listener)
void hkpRejectChassisListener::collidableAddedCallbackViaListener(const void* listener,
                                                                  CollidableAddedEvent& event)
{
    constexpr int kListenerOffset = 8;
    reinterpret_cast<const hkpRejectChassisListener*>(static_cast<const char*>(listener) - kListenerOffset)
        ->collidableAddedCallback(event);
}

// Drag opposes the motion: -0.5 * density * dragCoefficient * frontalArea * |v| * v.
// @func 0x009F5B90 hkpVehicleDefaultAerodynamics::calcDrag
float hkpVehicleDefaultAerodynamics::calcDrag(float speed) const
{
    const float speedAbs = speed < 0.0f ? -speed : speed;
    return speed * (m_airDensity * -0.5f * m_dragCoefficient * m_frontalArea * speedAbs);
}

// @func 0x0089ECA8 hkpCylinderShape::getCylinderRadius
float hkpCylinderShape::getCylinderRadius() const { return m_cylRadius; }

// @func 0x0089DA60 hkpConvexVerticesShape::getFirstVertex
void hkpConvexVerticesShape::getFirstVertex(Vector4& out) const
{
    const FourVectors& block = m_rotatedVertices[0];
    out = Vector4{block.x.x, block.y.x, block.z.x, 0.0f};
}

// @func 0x008A2EA8 hkpConvexPieceMeshShape::getNextKey
std::uint32_t hkpConvexPieceMeshShape::getNextKey(std::uint32_t key) const
{
    const std::int32_t next = std::int32_t(key) + 1;
    const std::int32_t count = m_convexPieceStream->m_numConvexPieceOffsets +
                               m_convexPieceStream->m_numSingleTriangles;
    return next < count ? std::uint32_t(next) : 0xFFFFFFFFu;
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

// The per-axis inertia, the inverse clamped away from zero (to FLT_MIN).
// @func 0x00922FEC hkpBoxMotion::getInertiaLocal
void hkpMotion::getInertiaLocalBox(Matrix3& out) const
{
    constexpr float kMinInverse = 2.2253124e-38f;
    auto inertiaOf = [](float inv) { return 1.0f / (inv > kMinInverse ? inv : kMinInverse); };
    out.col[0] = Vector4{inertiaOf(m_inertiaAndMassInv.x), 0.0f, 0.0f, 0.0f};
    out.col[1] = Vector4{0.0f, inertiaOf(m_inertiaAndMassInv.y), 0.0f, 0.0f};
    out.col[2] = Vector4{0.0f, 0.0f, inertiaOf(m_inertiaAndMassInv.z), 0.0f};
}

// @func 0x00923404 hkpBoxMotion::getInertiaInvWorld
void hkpMotion::getInertiaInvWorldBox(Matrix3& out) const
{
    Matrix3 scaled;
    scaled.col[0] = m_rotation.col[0] * m_inertiaAndMassInv.x;
    scaled.col[1] = m_rotation.col[1] * m_inertiaAndMassInv.y;
    scaled.col[2] = m_rotation.col[2] * m_inertiaAndMassInv.z;
    out.setMulTransposed(scaled, m_rotation);
}

// The world-space inertia: the per-axis inertia (inverse clamped to at least
// FLT_EPSILON, 2^-23) rotated into the world frame.
// @func 0x009232A4 hkpBoxMotion::getInertiaWorld
void hkpMotion::getInertiaWorldBox(Matrix3& out) const
{
    constexpr float kMinInverse = 1.1920929e-7f;
    auto inertiaOf = [](float inv) { return 1.0f / (inv > kMinInverse ? inv : kMinInverse); };
    Matrix3 scaled;
    scaled.col[0] = m_rotation.col[0] * inertiaOf(m_inertiaAndMassInv.x);
    scaled.col[1] = m_rotation.col[1] * inertiaOf(m_inertiaAndMassInv.y);
    scaled.col[2] = m_rotation.col[2] * inertiaOf(m_inertiaAndMassInv.z);
    out.setMulTransposed(scaled, m_rotation);
}

// Only the diagonal of the given tensor is used; the inverse mass is kept.
// @func 0x009231E4 hkpBoxMotion::setInertiaLocal
void hkpMotion::setInertiaLocalBox(const Matrix3& inertia)
{
    m_inertiaAndMassInv.x = 1.0f / inertia.col[0].x;
    m_inertiaAndMassInv.y = 1.0f / inertia.col[1].y;
    m_inertiaAndMassInv.z = 1.0f / inertia.col[2].z;
}

// @func 0x0092317C hkpBoxMotion::setInertiaInvLocal
void hkpMotion::setInertiaInvLocalBox(const Matrix3& inertiaInv)
{
    m_inertiaAndMassInv.x = inertiaInv.col[0].x;
    m_inertiaAndMassInv.y = inertiaInv.col[1].y;
    m_inertiaAndMassInv.z = inertiaInv.col[2].z;
}

// @func 0x0092289C hkpMotion::setMass
void hkpMotion::setMass(float mass)
{
    setMassInv(mass == 0.0f ? 0.0f : 1.0f / mass);
}

// @func 0x00922DD8 hkpBoxMotion::setMass
void hkpMotion::setMassBox(float mass)
{
    setMassInv(1.0f / mass);
}

} // namespace hk::more
