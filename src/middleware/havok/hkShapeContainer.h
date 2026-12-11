// hkpShapeContainer: the interface through which collection-like shapes (lists, meshes,
// convex pieces) expose their children, keyed by shape keys. Only the queries the
// ported functions need are modelled; each concrete shape implements its own.
#pragma once
#include <cstdint>

namespace hk {

using ShapeKey = std::uint32_t;
constexpr ShapeKey kInvalidShapeKey = 0xFFFFFFFFu;

class Shape;
// Scratch storage a container may build a temporary child shape in (hkpShapeBuffer).
struct ShapeBuffer {
    alignas(16) std::uint8_t data[512];
};

class ShapeContainer {
public:
    virtual ~ShapeContainer() = default;
    // Counts the keys by walking them; containers that know their size override this.
    virtual int getNumChildShapes() const;
    virtual ShapeKey getFirstKey() const = 0;
    virtual ShapeKey getNextKey(ShapeKey key) const = 0;
    virtual std::uint32_t getCollisionFilterInfo(ShapeKey key) const = 0;
    virtual const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const = 0;
    virtual bool isWeldingEnabled() const { return true; }
};

// hkpShape, as far as the containers need it: shapes that hold children hand out their
// hkpShapeContainer interface.
class Shape {
public:
    virtual ~Shape() = default;
    virtual const ShapeContainer* getContainer() const { return nullptr; }
};

// hkpShapeCollection: a shape that is itself the container of its children.
class ShapeCollection : public Shape, public ShapeContainer {
public:
    const ShapeContainer* getContainer() const override { return this; }
    bool isWeldingEnabled() const override;

protected:
    bool m_disableWelding = false;   // +0x14
};

// hkpExtendedMeshShape: the child count is walked once and remembered.
class ExtendedMeshShape : public ShapeCollection {
public:
    int getNumChildShapes() const override;

private:
    mutable std::int32_t m_cachedNumChildShapes = -1;   // +0xE4, negative until counted
};

// hkpConvexPieceShape: a convex piece standing for a set of triangles of a display
// mesh; its children are those triangles.
class ConvexPieceShape : public Shape, public ShapeContainer {
public:
    const ShapeContainer* getContainer() const override { return this; }
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;

private:
    const Shape* m_displayMesh = nullptr;          // +0x20
    const ShapeKey* m_displayShapeKeys = nullptr;  // +0x24
};

// hkpConvexPieceMeshShape: convex pieces built over a display mesh. Child keys number
// the pieces first, then the triangles that belong to no piece.
class ConvexPieceMeshShape : public ShapeCollection {
public:
    struct StreamData {
        const std::uint32_t* m_convexPieceStream;           // +0x08: per piece: header, then display keys
        const std::uint32_t* m_convexPieceOffsets;          // +0x14: start of each piece in the stream
        std::uint32_t m_numConvexPieceOffsets;              // +0x18
        const std::uint32_t* m_convexPieceSingleTriangles;  // +0x20: display keys of lone triangles
    };

    // A piece reports the filter info of its first display triangle.
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override;

private:
    const StreamData* m_convexPieceStream = nullptr;   // +0x18
    const Shape* m_displayMesh = nullptr;              // +0x1C
};

} // namespace hk
