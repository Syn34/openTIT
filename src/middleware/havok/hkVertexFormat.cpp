// hkVertexFormat; see hkVertexFormat.h.
#include "middleware/havok/hkVertexFormat.h"

#include "middleware/havok/hkAlgorithm.h"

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
    int notShared = 0;
    for (int i = 0; i < numElements; ++i)
        if (elements[i].flags & kFlagNotShared)
            ++notShared;
    if (notShared == 0)
        return AllShared;
    return notShared == numElements ? AllNotShared : Mixed;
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

int VertexFormat::dataTypeSize(int dataType)
{
    static constexpr std::uint8_t kSizes[] = {0, 1, 1, 2, 2, 4, 4, 1, 4, 2, 4, 16};
    return dataType >= 0 && dataType < int(sizeof kSizes) ? kSizes[dataType] : 0;
}

namespace {
// @func 0x00A11390 hkAlgorithm::quickSortRecursive<hkVertexFormat::Element>
void sortElements(VertexFormat::Element* elements, int lo, int hi)
{
    quickSortRecursive(elements, lo, hi,
                       [](const VertexFormat::Element& a, const VertexFormat::Element& b) { return a < b; });
}
} // namespace

// @func 0x00A11E90 hkVertexFormat::makeCanonicalOrder
void VertexFormat::makeCanonicalOrder()
{
    // Already strictly ascending formats are left alone.
    bool ordered = true;
    for (int i = 0; i + 1 < numElements && ordered; ++i) {
        const Element& a = elements[i];
        const Element& b = elements[i + 1];
        ordered = a.usage < b.usage || (a.usage == b.usage && a.subUsage < b.subUsage);
    }
    if (!ordered)
        sortElements(elements, 0, numElements - 1);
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
