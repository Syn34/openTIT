// hkVertexFormat: the list of elements (position, normal, uv sets, ...) a mesh vertex
// buffer stores, and the small mesh-primitive helper that goes with it.
#pragma once
#include <cstdint>

namespace hk {

struct VertexFormat {
    static constexpr int kMaxElements = 32;
    static constexpr std::uint8_t kFlagNotShared = 1 << 3;   // each instance needs its own copy

    struct Element {
        std::uint8_t dataType = 0;
        std::uint8_t numValues = 0;
        std::uint8_t usage = 0;
        std::uint8_t subUsage = 0;
        std::uint8_t flags = 0;
        std::uint8_t pad[3] = {};
        // Sort order of elements (hkVertexFormat::Element::operator<).
        bool operator<(const Element& other) const;
    };
    enum DataType : std::uint8_t {
        TypeNone, TypeInt8, TypeUint8, TypeInt16, TypeUint16, TypeInt32, TypeUint32,
        TypeUint8Dword,   // bytes packed in one dword, first value lowest
        TypeArgb32, TypeFloat16, TypeFloat32, TypeVector4
    };
    enum Usage : std::uint8_t {
        UsageNone, UsagePosition, UsageNormal, UsageColor, UsageTangent, UsageBinormal, UsageBlendMatrixIndex,
        UsageBlendWeights,
        UsageBlendWeightsLastImplied,   // the last weight is one minus the stored ones
        UsageTexCoord, UsagePointSize
    };
    // Bytes of one value of a data type.
    static int dataTypeSize(int dataType);
    enum SharingType { AllShared = 0, AllNotShared = 1, Mixed = 2 };

    Element elements[kMaxElements];
    int numElements = 0;                  // +0x100

    VertexFormat& operator=(const VertexFormat& other);
    // @func 0x00A111D0 hkVertexFormat::clear
    void clear() { numElements = 0; }
    // The index of the element with this usage, or -1.
    int findElementIndex(int usage, int subUsage) const;
    // Whether instances of a mesh can share the elements: all, none or some of them.
    SharingType calculateSharingType() const;
    // Appends an element unless the format is full or already has its usage.
    void addElement(const Element& element);
    // Puts the elements in the order of Element::operator<.
    void makeCanonicalOrder();
};

// The format part of hkMemoryMeshVertexBuffer / hkMultipleVertexBuffer (+0x08).
class VertexBufferFormat {
public:
    // @func 0x00A09450 hkMemoryMeshVertexBuffer::getVertexFormat
    // @func 0x00A0A248 hkMultipleVertexBuffer::getVertexFormat
    void getVertexFormat(VertexFormat& formatOut) const { formatOut = m_format; }
    VertexFormat m_format;
};

namespace MeshPrimitiveUtil {
enum PrimitiveType { Unknown = 0, PointList = 1, LineList = 2, TriangleList = 3, TriangleStrip = 4 };
// Index count of `numPrimitives` primitives of the type.
int calculateNumIndices(PrimitiveType type, int numPrimitives);
} // namespace MeshPrimitiveUtil

} // namespace hk
