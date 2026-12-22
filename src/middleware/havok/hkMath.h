// Havok math compat layer: hkVector4, hkQuaternion, hkRotation, hkTransform and
// hkQsTransform with the operations the game and the rest of the Havok layer use.
// Storage matches Havok's: four floats per vector, rotations as three column vectors.
#pragma once
#include <cstdint>

namespace hk {

struct alignas(16) Vector4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;

    float dot3(const Vector4& o) const { return x * o.x + y * o.y + z * o.z; }
    float dot4(const Vector4& o) const { return dot3(o) + w * o.w; }
    float lengthSquared3() const { return dot3(*this); }
    Vector4 cross(const Vector4& o) const
    {
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x, 0.0f};
    }
    Vector4 operator+(const Vector4& o) const { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    Vector4 operator-(const Vector4& o) const { return {x - o.x, y - o.y, z - o.z, w - o.w}; }
    Vector4 operator*(float s) const { return {x * s, y * s, z * s, w * s}; }
};

// Returns a unit vector perpendicular to `v` (w = 0): the longer of v x X and v x (1, 1, 1).
// NOTE: the name is a guess (hkVector4Util family).
Vector4 calculatePerpendicularNormalizedVector(const Vector4& v);

struct alignas(16) Quaternion {
    Vector4 vec{0.0f, 0.0f, 0.0f, 1.0f}; // (x, y, z) imaginary part, w real part

    void setAxisAngle(const Vector4& axis, float angle);
    void normalize();
    // Spherical interpolation from q0 (t = 0) to q1 (t = 1) along the shortest arc;
    // falls back to a normalized lerp when the two are almost identical.
    void setSlerp(const Quaternion& q0, const Quaternion& q1, float t);
};

struct Rotation;

// General 3x3 matrix (hkMatrix3), stored as three columns (w lanes unused).
struct alignas(16) Matrix3 {
    Vector4 col[3];

    static Matrix3 identity();
    // this = a * b
    void setMul(const Matrix3& a, const Matrix3& b);
    // this = m scaled by s (every element)
    void setMul(float s, const Matrix3& m);
    void add(const Matrix3& m);
    // this += m scaled by s (s applied per lane, as an hkSimdReal / vector)
    void addMul(const Vector4& s, const Matrix3& m);
    void transpose();
    // Inverts in place. Fails (and leaves the matrix unchanged) when |det| <= epsilon^3.
    bool invert(float epsilon);
    // Elementwise comparison of the xyz lanes of every column.
    bool isApproximatelyEqual(const Matrix3& m, float epsilon) const;
    float determinant() const { return col[0].dot3(col[1].cross(col[2])); }
    float getDeterminant() const;
    void setTranspose(const Matrix3& m);
    void sub(const Matrix3& m);
    void mul(float s);
    // this = this * m
    void mul(const Matrix3& m);
    // Rotates the matrix into another basis: this = r * this * r^T.
    void changeBasis(const Rotation& r);
    // Jacobi diagonalisation of a symmetric matrix: this == vectors * diag(values) * vectors^T.
    // False when the off-diagonal part has not dropped below epsilon (relative to the
    // matrix norm) after maxIterations rotations.
    bool diagonalizeSymmetric(Rotation& eigenVectors, Vector4& eigenValues, int maxIterations = 20,
                              float epsilon = 1e-6f) const;
    // this = a^T * b
    void setTransposeMul(const Matrix3& a, const Matrix3& b);
    // this = a * b^T
    void setMulTransposed(const Matrix3& a, const Matrix3& b);
    // The matrix of the cross product with v: (this * x) == v.cross(x).
    void setCrossSkewSymmetric(const Vector4& v);
    // Inverse of a symmetric matrix (inertia tensors); zero when singular.
    void invertSymmetric();
};

// 4x4 matrix (hkMatrix4), four columns.
struct alignas(16) Matrix4 {
    Vector4 col[4];

    Matrix4& operator=(const Matrix4& m);
};

// 3x3 rotation, stored as three columns.
struct alignas(16) Rotation : Matrix3 {

    void set(const Quaternion& q);
    // Columns are unit length and right-handed (col0 x col1 == col2) within `epsilon`.
    bool isOrthonormal(float epsilon) const;
    // Removes accumulated drift by going through a unit quaternion.
    void renormalize();
    Vector4 multiply(const Vector4& v) const
    {
        return col[0] * v.x + col[1] * v.y + col[2] * v.z;
    }
    Vector4 multiplyTransposed(const Vector4& v) const
    {
        return {col[0].dot3(v), col[1].dot3(v), col[2].dot3(v), 0.0f};
    }
};

Quaternion quaternionFromRotation(const Rotation& r);

struct alignas(16) Transform {
    Rotation rotation;
    Vector4 translation;

    void setInverse(const Transform& t);
    void setMul(const Transform& a, const Transform& b);
    void setMulEq(const Transform& b);
    // this = inverse(a) * b
    void setMulInverseMul(const Transform& a, const Transform& b);
    void get4x4ColumnMajor(float* out) const;
    void set4x4ColumnMajor(const float* in);
};

// hkVector4 transform helpers (setRotatedDir, setTransformedPos and their inverses).
Vector4 rotatedDir(const Matrix3& m, const Vector4& v);
Vector4 rotatedInverseDir(const Matrix3& m, const Vector4& v);
Vector4 rotatedDir(const Quaternion& q, const Vector4& v);
Vector4 rotatedInverseDir(const Quaternion& q, const Vector4& v);
Vector4 transformedPos(const Transform& t, const Vector4& v);
Vector4 transformedInversePos(const Transform& t, const Vector4& v);

// hkMatrixDecomposition::Decomposition: an affine 4x4 matrix split into translation,
// rotation, per-axis scale and the remaining skew.
struct MatrixDecomposition {
    Vector4 translation;
    Quaternion rotation;
    Vector4 scale;
    bool hasScale = false;
    bool hasSkew = false;
    bool flips = false; // the matrix mirrors: rotation is that of the X-flipped matrix, scale.x is negated
    Matrix4 scaleAndSkew;
    Matrix4 skew;   // scaleAndSkew with each row divided by its scale
    Rotation basis; // the orthogonal matrix the polar decomposition converged to (mirroring kept)
};

// hkMatrixDecomposition::decomposeMatrix: polar decomposition of `m` (column major
// 4x4 floats).
void decomposeMatrix(const float* m, MatrixDecomposition& out);

struct alignas(16) QsTransform {
    Vector4 translation;
    Quaternion rotation;
    Vector4 scale{1.0f, 1.0f, 1.0f, 1.0f};

    void copyToTransformNoScale(Transform& out) const;
    void setFromTransformNoScale(const Transform& t);
    // Translation, rotation and scale of an arbitrary affine matrix (skew is dropped).
    void set(const float* matrix4ColumnMajor);
    // Composes translation * rotation * scale into a column major 4x4 matrix.
    void get4x4ColumnMajor(float* out) const;
    bool isApproximatelyEqual(const QsTransform& other, float epsilon) const;

    // Finishes a weighted blend: divides translation and scale by each accumulated
    // weight and renormalizes the rotation. Zero weights must not occur.
    Vector4 transformPosition(const Vector4& v) const;
    static void fastRenormalizeBatch(QsTransform* transforms, const float* weights, int count);
};

} // namespace hk
