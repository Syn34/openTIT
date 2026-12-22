// Havok math compat layer (hkVector4, hkQuaternion, hkRotation, hkTransform, hkQsTransform).
#include "middleware/havok/hkMath.h"

#include <cfloat>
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
    const Vector4 crossOnes = v.cross({1.0f, 1.0f, 1.0f, 0.0f});
    Vector4 p = crossX.lengthSquared3() > crossOnes.lengthSquared3() ? crossX : crossOnes;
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

// @func 0x007D02B0 hkQuaternion::setSlerp
void Quaternion::setSlerp(const Quaternion& q0, const Quaternion& q1, float t)
{
    float cosTheta = q0.vec.dot4(q1.vec);
    // q and -q are the same rotation: interpolate towards whichever is closer.
    const float sign = cosTheta < 0.0f ? -1.0f : 1.0f;
    cosTheta *= sign;

    if (cosTheta < 0.999f)
    {
        const float theta = std::acos(cosTheta);
        const float invSin = 1.0f / std::sin(theta);
        const float w0 = std::sin((1.0f - t) * theta) * invSin;
        const float w1 = std::sin(t * theta) * invSin * sign;
        vec = q0.vec * w0 + q1.vec * w1;
        return;
    }
    vec = q0.vec * (1.0f - t) + q1.vec * (t * sign);
    normalize();
}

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
        // Only columns that are too long fail here; short ones show up in the cross product.
        if (c.lengthSquared3() - 1.0f > epsilon)
            return false;
    }
    return near3(col[0].cross(col[1]), col[2], epsilon);
}

// @func 0x007CEDE4 hkRotation::renormalize
void Rotation::renormalize()
{
    Quaternion q = quaternionFromRotation(*this);
    q.normalize();
    set(q);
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

// ---- hkMatrix3 / hkMatrix4 ----

Matrix3 Matrix3::identity()
{
    Matrix3 m;
    m.col[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    m.col[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    m.col[2] = {0.0f, 0.0f, 1.0f, 0.0f};
    return m;
}

// @func 0x007F098C hkMatrix3::setMul(const hkMatrix3&, const hkMatrix3&)
// @func 0x007F0430 hkMatrix3::setMul(const hkMatrix3&, const hkMatrix3&) (identical copy)
void Matrix3::setMul(const Matrix3& a, const Matrix3& b)
{
    const Matrix3 lhs = a; // `a` may alias this
    Matrix3 result;
    for (int c = 0; c < 3; ++c)
        result.col[c] = lhs.col[0] * b.col[c].x + lhs.col[1] * b.col[c].y + lhs.col[2] * b.col[c].z;
    *this = result;
}

// @func 0x007F05A4 hkMatrix3::setMul(hkSimdReal, const hkMatrix3&)
void Matrix3::setMul(float s, const Matrix3& m)
{
    for (int c = 0; c < 3; ++c)
        col[c] = m.col[c] * s;
}

// @func 0x007F03E0 hkMatrix3::addMul
void Matrix3::addMul(const Vector4& s, const Matrix3& m)
{
    for (int c = 0; c < 3; ++c)
        col[c] = {col[c].x + m.col[c].x * s.x, col[c].y + m.col[c].y * s.y, col[c].z + m.col[c].z * s.z,
                  col[c].w + m.col[c].w * s.w};
}

// @func 0x007F062C hkMatrix3::add
void Matrix3::add(const Matrix3& m)
{
    for (int c = 0; c < 3; ++c)
        col[c] = col[c] + m.col[c];
}

// @func 0x007F0514 hkMatrix3::transpose
void Matrix3::transpose()
{
    Matrix3 t;
    t.col[0] = {col[0].x, col[1].x, col[2].x, 0.0f};
    t.col[1] = {col[0].y, col[1].y, col[2].y, 0.0f};
    t.col[2] = {col[0].z, col[1].z, col[2].z, 0.0f};
    *this = t;
}

// @func 0x007F085C hkMatrix3::invert
bool Matrix3::invert(float epsilon)
{
    // Rows of the inverse are the cross products of the columns divided by the determinant.
    const Vector4 r0 = col[1].cross(col[2]);
    const Vector4 r1 = col[2].cross(col[0]);
    const Vector4 r2 = col[0].cross(col[1]);
    const float det = col[0].dot3(r0);
    if (!(std::fabs(det) > epsilon * epsilon * epsilon))
        return false;
    const float inv = 1.0f / det;
    col[0] = r0 * inv;
    col[1] = r1 * inv;
    col[2] = r2 * inv;
    transpose();
    return true;
}

// @func 0x007F0ED0 hkMatrix3::isApproximatelyEqual
bool Matrix3::isApproximatelyEqual(const Matrix3& m, float epsilon) const
{
    for (int c = 0; c < 3; ++c)
    {
        if (!near3(col[c], m.col[c], epsilon))
            return false;
    }
    return true;
}

// @func 0x007F17A0 hkMatrix4::operator=
Matrix4& Matrix4::operator=(const Matrix4& m)
{
    for (int c = 0; c < 4; ++c)
        col[c] = m.col[c];
    return *this;
}

// ---- hkMatrixDecomposition ----

// @func 0x007D0D78 hkMatrixDecomposition::decomposeMatrix
void decomposeMatrix(const float* m, MatrixDecomposition& out)
{
    constexpr float kEpsilon = 1.1920929e-7f; // FLT_EPSILON

    Transform affine;
    affine.set4x4ColumnMajor(m);
    out.translation = affine.translation;

    // Polar decomposition: average the matrix with its inverse transpose until it
    // converges to the closest orthogonal matrix.
    Matrix3 q = affine.rotation;
    for (int iteration = 0; iteration < 64; ++iteration)
    {
        Matrix3 inverseTranspose = q;
        if (!inverseTranspose.invert(kEpsilon))
            break;
        inverseTranspose.transpose();
        Matrix3 next = q;
        next.add(inverseTranspose);
        next.setMul(0.5f, next);
        const bool converged = next.isApproximatelyEqual(q, kEpsilon);
        q = next;
        if (converged)
            break;
    }
    for (int c = 0; c < 3; ++c)
        out.basis.col[c] = q.col[c];
    for (Vector4& c : q.col)
        c = c * invSqrtOrZero(c.lengthSquared3());

    // A mirroring matrix gives up its X axis: the flip ends up as a negative X scale.
    out.flips = q.determinant() < 0.0f;
    if (out.flips)
        q.col[0] = q.col[0] * -1.0f;

    Rotation rotation;
    static_cast<Matrix3&>(rotation) = q;
    out.rotation = quaternionFromRotation(rotation);
    out.rotation.normalize();
    // Use the renormalized quaternion's matrix so the residual is computed against
    // exactly the rotation that is reported.
    rotation.set(out.rotation);

    // Scale and skew: what remains after removing the rotation, S = R^T * M.
    Matrix3 rotationInverse = rotation;
    rotationInverse.transpose();
    Matrix3 scaleAndSkew;
    scaleAndSkew.setMul(rotationInverse, affine.rotation);

    out.scale = {scaleAndSkew.col[0].x, scaleAndSkew.col[1].y, scaleAndSkew.col[2].z, 1.0f};
    out.hasScale = std::fabs(out.scale.x - 1.0f) > kEpsilon || std::fabs(out.scale.y - 1.0f) > kEpsilon ||
                   std::fabs(out.scale.z - 1.0f) > kEpsilon;

    // Skew: the residual with each row divided by its scale.
    Matrix3 skew = scaleAndSkew;
    const Vector4 inverseScale = {1.0f / out.scale.x, 1.0f / out.scale.y, 1.0f / out.scale.z, 1.0f};
    for (Vector4& c : skew.col)
        c = {c.x * inverseScale.x, c.y * inverseScale.y, c.z * inverseScale.z, 0.0f};
    out.hasSkew = !skew.isApproximatelyEqual(Matrix3::identity(), kEpsilon);

    for (int c = 0; c < 3; ++c)
    {
        out.scaleAndSkew.col[c] = scaleAndSkew.col[c];
        out.skew.col[c] = skew.col[c];
    }
    out.scaleAndSkew.col[3] = {0.0f, 0.0f, 0.0f, 1.0f};
    out.skew.col[3] = {0.0f, 0.0f, 0.0f, 1.0f};
}

// @func 0x007CFB80 hkQsTransform::set(const hkMatrix4&)
void QsTransform::set(const float* matrix4ColumnMajor)
{
    MatrixDecomposition decomposition;
    decomposeMatrix(matrix4ColumnMajor, decomposition);
    translation = decomposition.translation;
    rotation = decomposition.rotation;
    scale = decomposition.scale;
}

// Two identical copies in the original (hkQsTransform::get4x4ColumnMajor for float and
// for the hkReal-typed overload).
// @func 0x007CF6A8 hkQsTransform::get4x4ColumnMajor
// @func 0x007CFBF0 hkQsTransform::get4x4ColumnMajor (second copy)
void QsTransform::get4x4ColumnMajor(float* out) const
{
    Rotation r;
    r.set(rotation);
    Matrix3 scaling = Matrix3::identity();
    scaling.col[0] = scaling.col[0] * scale.x;
    scaling.col[1] = scaling.col[1] * scale.y;
    scaling.col[2] = scaling.col[2] * scale.z;
    Transform t;
    static_cast<Matrix3&>(t.rotation).setMul(r, scaling);
    t.translation = translation;
    t.get4x4ColumnMajor(out);
}

// -- more hkMatrix3 operations ---------------------------------------------------

// @func 0x007F07D0 hkMatrix3::getDeterminant
float Matrix3::getDeterminant() const { return determinant(); }

// @func 0x007F055C hkMatrix3::setTranspose
void Matrix3::setTranspose(const Matrix3& m)
{
    Matrix3 t = m; // m may alias this
    t.transpose();
    *this = t;
}

// @func 0x007F05E8 hkMatrix3::sub
void Matrix3::sub(const Matrix3& m)
{
    for (int c = 0; c < 3; ++c)
        col[c] = col[c] - m.col[c];
}

// @func 0x007F0670 hkMatrix3::mul(hkSimdReal)
void Matrix3::mul(float s)
{
    for (int c = 0; c < 3; ++c)
        col[c] = col[c] * s;
}

// @func 0x007F0BB4 hkMatrix3::mul(const hkMatrix3&)
void Matrix3::mul(const Matrix3& m) { setMul(*this, m); }

// @func 0x007F06B0 hkMatrix3::setTransposeMul
void Matrix3::setTransposeMul(const Matrix3& a, const Matrix3& b)
{
    Matrix3 at;
    at.setTranspose(a);
    setMul(at, b);
}

// @func 0x007F0A70 hkMatrix3::setMulInverse (orthonormal b: a * b^T)
void Matrix3::setMulTransposed(const Matrix3& a, const Matrix3& b)
{
    Matrix3 bt;
    bt.setTranspose(b);
    setMul(a, bt);
}

// @func 0x007F0CC0 hkMatrix3::changeBasis
void Matrix3::changeBasis(const Rotation& r)
{
    Matrix3 rotated;
    rotated.setMulTransposed(*this, r);
    setMul(r, rotated);
}

// @func 0x007F0FF4 hkMatrix3::diagonalizeSymmetric
bool Matrix3::diagonalizeSymmetric(Rotation& eigenVectors, Vector4& eigenValues, int maxIterations,
                                   float epsilon) const
{
    float a[3][3];   // [row][column]; symmetric
    for (int c = 0; c < 3; ++c) {
        a[0][c] = col[c].x;
        a[1][c] = col[c].y;
        a[2][c] = col[c].z;
    }
    float v[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};   // [column][row]
    float norm2 = 0.0f;
    for (const auto& row : a)
        for (float e : row)
            norm2 += e * e;
    const float limit = epsilon * epsilon * norm2;

    bool converged = false;
    for (int iteration = 0;; ++iteration) {
        const float off2 = 2.0f * (a[0][1] * a[0][1] + a[0][2] * a[0][2] + a[1][2] * a[1][2]);
        converged = off2 <= limit;
        if (converged || iteration >= maxIterations)
            break;
        // Rotate away the largest off-diagonal element (p, q).
        int p = 0, q = 1;
        if (std::fabs(a[0][2]) > std::fabs(a[p][q]))
            q = 2;
        if (std::fabs(a[1][2]) > std::fabs(a[p][q]))
            p = 1, q = 2;
        const float theta = (a[q][q] - a[p][p]) / (2.0f * a[p][q]);
        const float root = std::sqrt(theta * theta + 1.0f);
        const float t = theta >= 0.0f ? 1.0f / (theta + root) : 1.0f / (theta - root);
        const float cosine = 1.0f / std::sqrt(t * t + 1.0f);
        const float sine = t * cosine;
        for (int k = 0; k < 3; ++k) {
            const float kp = a[k][p], kq = a[k][q];
            a[k][p] = cosine * kp - sine * kq;
            a[k][q] = sine * kp + cosine * kq;
        }
        for (int k = 0; k < 3; ++k) {
            const float pk = a[p][k], qk = a[q][k];
            a[p][k] = cosine * pk - sine * qk;
            a[q][k] = sine * pk + cosine * qk;
        }
        for (int k = 0; k < 3; ++k) {
            const float vp = v[p][k], vq = v[q][k];
            v[p][k] = cosine * vp - sine * vq;
            v[q][k] = sine * vp + cosine * vq;
        }
    }
    for (int c = 0; c < 3; ++c)
        eigenVectors.col[c] = {v[c][0], v[c][1], v[c][2], 0.0f};
    eigenValues = {a[0][0], a[1][1], a[2][2], 0.0f};
    return converged;
}

// @func 0x007F0774 hkMatrix3::setCrossSkewSymmetric
void Matrix3::setCrossSkewSymmetric(const Vector4& v)
{
    col[0] = {0.0f, v.z, -v.y, 0.0f};
    col[1] = {-v.z, 0.0f, v.x, 0.0f};
    col[2] = {v.y, -v.x, 0.0f, 0.0f};
}

// For a symmetric matrix the rows of the adjugate are the pairwise cross
// products of the columns.
// @func 0x007F16B8 hkMatrix3::invertSymmetric
void Matrix3::invertSymmetric()
{
    const Vector4 r0 = col[1].cross(col[2]);
    const Vector4 r1 = col[2].cross(col[0]);
    const Vector4 r2 = col[0].cross(col[1]);
    const float det = col[0].dot3(r0);
    const float tiny = FLT_EPSILON * FLT_EPSILON * FLT_EPSILON;
    const float invDet = det > tiny ? 1.0f / det : 0.0f;
    col[0] = r0 * invDet;
    col[1] = r1 * invDet;
    col[2] = r2 * invDet;
}

// -- hkVector4 transform helpers -------------------------------------------------

// @func 0x007D16D0 hkVector4::setRotatedDir(const hkMatrix3&, const hkVector4&)
Vector4 rotatedDir(const Matrix3& m, const Vector4& v)
{
    return m.col[0] * v.x + m.col[1] * v.y + m.col[2] * v.z;
}

// @func 0x007D17E0 hkVector4::setRotatedInverseDir(const hkMatrix3&, const hkVector4&)
Vector4 rotatedInverseDir(const Matrix3& m, const Vector4& v)
{
    return {m.col[0].dot3(v), m.col[1].dot3(v), m.col[2].dot3(v), 0.0f};
}

// v' = 2 * ((w^2 - 1/2) v + (q.v) q + w (q x v)); the inverse flips the cross term.
static Vector4 rotateByQuaternion(const Quaternion& q, const Vector4& v, float crossSign)
{
    const Vector4& qv = q.vec;
    const float w = qv.w;
    const Vector4 r = v * (w * w - 0.5f) + qv * qv.dot3(v) + qv.cross(v) * (w * crossSign);
    return r * 2.0f;
}

// @func 0x007D1758 hkVector4::setRotatedDir(const hkQuaternion&, const hkVector4&)
Vector4 rotatedDir(const Quaternion& q, const Vector4& v) { return rotateByQuaternion(q, v, 1.0f); }

// @func 0x007D1950 hkVector4::setRotatedInverseDir(const hkQuaternion&, const hkVector4&)
Vector4 rotatedInverseDir(const Quaternion& q, const Vector4& v) { return rotateByQuaternion(q, v, -1.0f); }

// @func 0x007D170C hkVector4::setTransformedPos(const hkTransform&, const hkVector4&)
Vector4 transformedPos(const Transform& t, const Vector4& v)
{
    return rotatedDir(t.rotation, v) + t.translation;
}

// @func 0x007D1840 hkVector4::setTransformedInversePos(const hkTransform&, const hkVector4&)
Vector4 transformedInversePos(const Transform& t, const Vector4& v)
{
    return rotatedInverseDir(t.rotation, v - t.translation);
}

// @func 0x007D18B0 hkVector4::setTransformedPos(const hkQsTransform&, const hkVector4&)
Vector4 QsTransform::transformPosition(const Vector4& v) const
{
    const Vector4 scaled{v.x * scale.x, v.y * scale.y, v.z * scale.z, v.w * scale.w};
    return rotatedDir(rotation, scaled) + translation;
}

} // namespace hk
