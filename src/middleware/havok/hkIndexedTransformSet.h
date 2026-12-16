// hkIndexedTransformSet: the bone matrices of a skinned mesh body (and optionally their
// inverses), read and written in index ranges; and the hkMemoryMeshBody entry points
// that forward to the body's set.
#pragma once
#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkMath.h"

namespace hk {

// hkMatrix4
struct Matrix4x4 {
    Vector4 col[4];
};

class IndexedTransformSet {
public:
    void getMatrices(int startIndex, Matrix4x4* matricesOut, int numMatrices) const;
    void setMatrices(int startIndex, const Matrix4x4* matrices, int numMatrices);
    // Identity matrices when the set keeps no inverses.
    void getInverseMatrices(int startIndex, Matrix4x4* matricesOut, int numMatrices) const;

    Array<Matrix4x4> m_matrices;          // +0x08
    Array<Matrix4x4> m_inverseMatrices;   // +0x14
};

// hkMemoryMeshBody's transform set (+0x50).
struct MemoryMeshBodyTransforms {
    IndexedTransformSet* transformSet;

    void getIndexedTransforms(int startIndex, Matrix4x4* matricesOut, int numMatrices) const;
    void setIndexedTransforms(int startIndex, const Matrix4x4* matrices, int numMatrices);
    void getIndexedInverseTransforms(int startIndex, Matrix4x4* matricesOut, int numMatrices) const;
};

} // namespace hk
