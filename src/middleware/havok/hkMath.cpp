// Havok math compat layer (hkVector4, hkQuaternion, hkRotation, hkTransform, hkQsTransform).
#include "middleware/havok/hkMath.h"

#include <cmath>

namespace hk {

namespace {
float invSqrtOrZero(float lenSq) { return lenSq > 0.0f ? 1.0f / std::sqrt(lenSq) : 0.0f; }
bool near3(const Vector4& a, const Vector4& b, float eps)
{
    return std::fabs(a.x - b.x) < eps && std::fabs(a.y - b.y) < eps && std::fabs(a.z - b.z) < eps;
}
} // namespace

// @func 0x007CFF48 hkVector4Util::calculatePerpendicularNormalizedVector
Vector4 calculatePerpendicularNormalizedVector(const Vector4& v)
{
    const Vector4 crossX = v.cross({1.0f, 0.0f, 0.0f, 0.0f});
    const Vector4 crossY = v.cross({0.0f, 1.0f, 0.0f, 0.0f});
    Vector4 p = crossY.lengthSquared3() > crossX.lengthSquared3() ? crossY : crossX;
    p = p * invSqrtOrZero(p.lengthSquared3());
    p.w = 0.0f;
    return p;
}

// @func 0x007D0050 hkQuaternion::setAxisAngle
void Quaternion::setAxisAngle(const Vector4& axis, float angle)
{
    const float half = angle * 0.5f;
    const float s = std::sin(half);
    vec = {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

void Quaternion::normalize() { vec = vec * invSqrtOrZero(vec.dot4(vec)); }

// @func 0x007CEBD8 hkRotation::set(const hkQuaternion&)
void Rotation::set(const Quaternion& q)
{
    const float x = q.vec.x, y = q.vec.y, z = q.vec.z, w = q.vec.w;
    const float x2 = x + x, y2 = y + y, z2 = z + z;
    const float xx = x * x2, yy = y * y2, zz = z * z2;
    const float xy = x * y2, xz = x * z2, yz = y * z2;
    const float wx = w * x2, wy = w * y2, wz = w * z2;
    col[0] = {1.0f - (yy + zz), xy + wz, xz - wy, 0.0f};
    col[1] = {xy - wz, 1.0f - (xx + zz), yz + wx, 0.0f};
    col[2] = {xz + wy, yz - wx, 1.0f - (xx + yy), 0.0f};
}

// @func 0x007CECA0 hkRotation::isOrthonormal
bool Rotation::isOrthonormal(float epsilon) const
{
    for (const Vector4& c : col)
    {
        if (std::fabs(c.lengthSquared3() - 1.0f) > epsilon)
            return false;
    }
    return near3(col[0].cross(col[1]), col[2], epsilon);
}

// @func 0x007CFD18 hkQuaternion::set(const hkRotation&)
Quaternion quaternionFromRotation(const Rotation& r)
{
    // m(row, column)
    auto m = [&r](int row, int column) {
        const Vector4& c = r.col[column];
        return row == 0 ? c.x : (row == 1 ? c.y : c.z);
    };
    float q[4];
    const float trace = m(0, 0) + m(1, 1) + m(2, 2);
    if (trace > 0.0f)
    {
        const float root = std::sqrt(trace + 1.0f);
        const float s = 0.5f / root;
        q[0] = (m(2, 1) - m(1, 2)) * s;
        q[1] = (m(0, 2) - m(2, 0)) * s;
        q[2] = (m(1, 0) - m(0, 1)) * s;
        q[3] = root * 0.5f;
    }
    else
    {
        // Start from the largest diagonal element.
        int i = 0;
        if (m(1, 1) > m(0, 0))
            i = 1;
        if (m(2, 2) > m(i, i))
            i = 2;
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        const float root = std::sqrt(m(i, i) - (m(j, j) + m(k, k)) + 1.0f);
        const float s = 0.5f / root;
        q[i] = root * 0.5f;
        q[3] = (m(k, j) - m(j, k)) * s;
        q[j] = (m(j, i) + m(i, j)) * s;
        q[k] = (m(k, i) + m(i, k)) * s;
    }
    Quaternion out;
    out.vec = {q[0], q[1], q[2], q[3]};
    return out;
}

// @func 0x007CF100 hkTransform::setInverse
void Transform::setInverse(const Transform& t)
{
    const Vector4 c0 = t.rotation.col[0], c1 = t.rotation.col[1], c2 = t.rotation.col[2];
    rotation.col[0] = {c0.x, c1.x, c2.x, 0.0f};
    rotation.col[1] = {c0.y, c1.y, c2.y, 0.0f};
    rotation.col[2] = {c0.z, c1.z, c2.z, 0.0f};
    const Vector4 negT = {-t.translation.x, -t.translation.y, -t.translation.z, 0.0f};
    translation = rotation.multiply(negT);
}

// @func 0x007CF51C hkTransform::setMul
void Transform::setMul(const Transform& a, const Transform& b)
{
    const Transform result{{{a.rotation.multiply(b.rotation.col[0]), a.rotation.multiply(b.rotation.col[1]),
                             a.rotation.multiply(b.rotation.col[2])}},
                           a.rotation.multiply(b.translation) + a.translation};
    *this = result;
}

// @func 0x007CF188 hkTransform::setMulEq
void Transform::setMulEq(const Transform& b) { setMul(Transform(*this), b); }

// @func 0x007CF2CC hkTransform::setMulInverseMul
void Transform::setMulInverseMul(const Transform& a, const Transform& b)
{
    const Rotation& ra = a.rotation;
    const Transform result{{{ra.multiplyTransposed(b.rotation.col[0]), ra.multiplyTransposed(b.rotation.col[1]),
                             ra.multiplyTransposed(b.rotation.col[2])}},
                           ra.multiplyTransposed(b.translation - a.translation)};
    *this = result;
}

// @func 0x007CF3EC hkTransform::get4x4ColumnMajor
void Transform::get4x4ColumnMajor(float* out) const
{
    const Vector4* columns[4] = {&rotation.col[0], &rotation.col[1], &rotation.col[2], &translation};
    for (int c = 0; c < 4; ++c)
    {
        out[c * 4 + 0] = columns[c]->x;
        out[c * 4 + 1] = columns[c]->y;
        out[c * 4 + 2] = columns[c]->z;
        out[c * 4 + 3] = c == 3 ? 1.0f : 0.0f;
    }
}

// @func 0x007CF490 hkTransform::set4x4ColumnMajor
void Transform::set4x4ColumnMajor(const float* in)
{
    Vector4* columns[4] = {&rotation.col[0], &rotation.col[1], &rotation.col[2], &translation};
    for (int c = 0; c < 4; ++c)
        *columns[c] = {in[c * 4 + 0], in[c * 4 + 1], in[c * 4 + 2], c == 3 ? 1.0f : 0.0f};
}

// @func 0x007CF654 hkQsTransform::copyToTransformNoScale
void QsTransform::copyToTransformNoScale(Transform& out) const
{
    out.rotation.set(rotation);
    out.translation = translation;
}

// @func 0x007CF9C0 hkQsTransform::setFromTransformNoScale
void QsTransform::setFromTransformNoScale(const Transform& t)
{
    rotation = quaternionFromRotation(t.rotation);
    translation = t.translation;
    scale = {1.0f, 1.0f, 1.0f, 1.0f};
}

// @func 0x007CFA2C hkQsTransform::isApproximatelyEqual
bool QsTransform::isApproximatelyEqual(const QsTransform& other, float epsilon) const
{
    if (!near3(translation, other.translation, epsilon) || !near3(scale, other.scale, epsilon))
        return false;
    // q and -q are the same rotation: compare against the closer sign.
    const Vector4 q = rotation.vec.dot4(other.rotation.vec) < 0.0f ? rotation.vec * -1.0f : rotation.vec;
    return near3(q, other.rotation.vec, epsilon) && std::fabs(q.w - other.rotation.vec.w) < epsilon;
}

// @func 0x007CF7D0 hkQsTransform::fastRenormalizeBatch
void QsTransform::fastRenormalizeBatch(QsTransform* transforms, const float* weights, int count)
{
    for (int i = 0; i < count; ++i)
    {
        const float inv = 1.0f / weights[i];
        transforms[i].translation = transforms[i].translation * inv;
        transforms[i].scale = transforms[i].scale * inv;
        transforms[i].rotation.normalize();
    }
}

} // namespace hk
