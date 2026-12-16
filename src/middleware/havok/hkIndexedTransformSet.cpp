// hkIndexedTransformSet; see hkIndexedTransformSet.h.
#include "middleware/havok/hkIndexedTransformSet.h"

namespace hk {

// @func 0x00A07610 hkIndexedTransformSet::getMatrices
void IndexedTransformSet::getMatrices(int startIndex, Matrix4x4* matricesOut, int numMatrices) const
{
    for (int i = 0; i < numMatrices; ++i)
        matricesOut[i] = m_matrices[startIndex + i];
}

// @func 0x00A07668 hkIndexedTransformSet::setMatrices
void IndexedTransformSet::setMatrices(int startIndex, const Matrix4x4* matrices, int numMatrices)
{
    for (int i = 0; i < numMatrices; ++i)
        m_matrices[startIndex + i] = matrices[i];
}

// @func 0x00A076D0 hkIndexedTransformSet::getInverseMatrices
void IndexedTransformSet::getInverseMatrices(int startIndex, Matrix4x4* matricesOut, int numMatrices) const
{
    if (m_inverseMatrices.size() <= 0) {
        const Matrix4x4 identity{{{1.0f, 0.0f, 0.0f, 0.0f},
                                  {0.0f, 1.0f, 0.0f, 0.0f},
                                  {0.0f, 0.0f, 1.0f, 0.0f},
                                  {0.0f, 0.0f, 0.0f, 1.0f}}};
        for (int i = 0; i < numMatrices; ++i)
            matricesOut[i] = identity;
        return;
    }
    for (int i = 0; i < numMatrices; ++i)
        matricesOut[i] = m_inverseMatrices[startIndex + i];
}

// @func 0x00A07F18 hkMemoryMeshBody::getIndexedTransforms
void MemoryMeshBodyTransforms::getIndexedTransforms(int startIndex, Matrix4x4* matricesOut, int numMatrices) const
{
    transformSet->getMatrices(startIndex, matricesOut, numMatrices);
}

// @func 0x00A07F40 hkMemoryMeshBody::setIndexedTransforms
void MemoryMeshBodyTransforms::setIndexedTransforms(int startIndex, const Matrix4x4* matrices, int numMatrices)
{
    transformSet->setMatrices(startIndex, matrices, numMatrices);
}

// @func 0x00A07EF0 hkMemoryMeshBody::getIndexedInverseTransforms
void MemoryMeshBodyTransforms::getIndexedInverseTransforms(int startIndex, Matrix4x4* matricesOut,
                                                           int numMatrices) const
{
    transformSet->getInverseMatrices(startIndex, matricesOut, numMatrices);
}

} // namespace hk
