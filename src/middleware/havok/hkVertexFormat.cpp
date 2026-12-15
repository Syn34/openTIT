// hkVertexFormat; see hkVertexFormat.h.
#include "middleware/havok/hkVertexFormat.h"

namespace hk {

// @func 0x00A111DC hkVertexFormat::Element::operator<
bool VertexFormat::Element::operator<(const Element& other) const
{
    // NOTE: as on the console: a larger usage still compares its sub-usage.
    return usage < other.usage || subUsage < other.subUsage;
}

// @func 0x00A11220 hkVertexFormat::operator=
VertexFormat& VertexFormat::operator=(const VertexFormat& other)
{
    numElements = other.numElements;
    for (int i = 0; i < numElements; ++i)
        elements[i] = other.elements[i];
    return *this;
}

// @func 0x00A11108 hkVertexFormat::findElementIndex
int VertexFormat::findElementIndex(int usage, int subUsage) const
{
    for (int i = 0; i < numElements; ++i)
        if (elements[i].usage == usage && elements[i].subUsage == subUsage)
            return i;
    return -1;
}

// @func 0x00A11168 hkVertexFormat::calculateSharingType
VertexFormat::SharingType VertexFormat::calculateSharingType() const
{
    int shared = 0;
    for (int i = 0; i < numElements; ++i)
        if (elements[i].flags & kFlagShared)
            ++shared;
    if (shared == 0)
        return AllNotShared;
    return shared == numElements ? AllShared : Mixed;
}

// @func 0x00A112B8 hkVertexFormat::addElement
void VertexFormat::addElement(const Element& element)
{
    if (numElements >= kMaxElements)
        return;
    if (findElementIndex(element.usage, element.subUsage) >= 0)
        return;
    elements[numElements++] = element;
}

// @func 0x00A0E8A8 hkMeshPrimitiveUtil::calculateNumIndices
int MeshPrimitiveUtil::calculateNumIndices(PrimitiveType type, int numPrimitives)
{
    switch (type) {
    case PointList: return numPrimitives;
    case LineList: return numPrimitives * 2;
    case TriangleList: return numPrimitives * 3;
    case TriangleStrip: return numPrimitives + 2;
    default: return 0;
    }
}

} // namespace hk
