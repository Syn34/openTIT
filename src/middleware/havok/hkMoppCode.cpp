// The MOPP interpreters; see hkMoppCode.h.
//
// The console has five separate virtual machines (box query, box query with a limit, ray
// with an output, ray with a collector, ray bundle, swept box), each a copy of the same
// decoding switch. Here one decoder turns an instruction into a small description and two
// walkers act on it: BoxWalker for overlap queries and SegmentWalker for every cast.
#include "middleware/havok/hkMoppCode.h"

#include <algorithm>
#include <cassert>
#include <cmath>

#include "middleware/havok/hkConvexShape.h"

namespace hk::mopp {

namespace {

// --- instruction decoding -------------------------------------------------------------

struct Instruction {
    enum Kind {
        End,
        Rescale,        // zoom in: the node's 8 bits now cover a 1 / 2^shift part
        Split,          // two branches, below `leftMax` and above `rightMin`
        Bounds,         // nothing lives outside [low, high] on `axis`
        PreciseBounds,  // the same with 24-bit root coordinates
        Leaf,
        SetKeyOffset,
        AddKeyOffset,
        Continue,       // jumps, padding, terminal properties
    };
    Kind kind = End;
    // Split: the direction, a sum of axes with signs (0 = the axis is not part of it).
    int direction[3] = {0, 0, 0};
    int numAxes = 0;
    int leftMax = 0, rightMin = 0;
    const std::uint8_t* left = nullptr;
    // Bounds
    int axis = 0;
    int low = 0, high = 0;
    // Rescale
    int shift = 0;
    int origin[3] = {0, 0, 0};
    // Leaf / key offset
    std::uint32_t key = 0;
    // Where the code goes on (Split: the right branch).
    const std::uint8_t* next = nullptr;
};

std::uint32_t read16(const std::uint8_t* p) { return std::uint32_t(p[0]) << 8 | p[1]; }
std::uint32_t read24(const std::uint8_t* p) { return std::uint32_t(p[0]) << 16 | read16(p + 1); }
std::uint32_t read32(const std::uint8_t* p) { return std::uint32_t(p[0]) << 24 | read24(p + 1); }

// Codes built in chunks (for streaming to an SPU) start with this marker. Their leaves
// report which 512-byte chunk they were found in next to a chunk-local key.
constexpr std::uint8_t kChunkedCodeMarker = 0x0D;
constexpr int kChunkShift = 9;

class Program {
public:
    explicit Program(const MoppCode& code) : m_code(code.data), m_chunked(code.data[0] == kChunkedCodeMarker) {}

    const std::uint8_t* start() const { return m_code; }
    // The key a leaf reports: (chunk << 8 | key) in chunked code.
    ShapeKey leafKey(std::uint32_t key, std::uint32_t chunkOffset) const
    {
        return m_chunked ? (chunkOffset >> kChunkShift) << 8 | key : key;
    }
    // Decodes the instruction at `pc`; a jump to another chunk updates `chunkOffset`.
    Instruction decode(const std::uint8_t* pc, std::uint32_t& chunkOffset) const;

private:
    const std::uint8_t* m_code;
    bool m_chunked;
};

Instruction Program::decode(const std::uint8_t* pc, std::uint32_t& chunkOffset) const
{
    // The split directions of opcodes 0x13..0x1C.
    static constexpr int kDirections[10][3] = {{0, 1, 1},  {0, 1, -1}, {1, 0, 1},  {1, 0, -1}, {1, 1, 0},
                                               {1, -1, 0}, {1, 1, 1},  {1, 1, -1}, {1, -1, 1}, {1, -1, -1}};
    Instruction in;
    const int op = pc[0];
    const std::uint8_t* args = pc + 1;
    in.kind = Instruction::Continue;

    if (op == 0x00) {
        in.kind = Instruction::End;
    } else if (op <= 0x04) {
        in.kind = Instruction::Rescale;
        in.shift = op;
        for (int i = 0; i < 3; ++i)
            in.origin[i] = args[i];
        in.next = pc + 4;
    } else if (op == 0x05) {
        in.next = pc + 2 + args[0];
    } else if (op == 0x06) {
        in.next = pc + 3 + read16(args);
    } else if (op == 0x07) {
        in.next = pc + 4 + read24(args);
    } else if (op == 0x08) {
        in.next = pc + 5 + read32(args);
    } else if (op == 0x09) {
        in.kind = Instruction::AddKeyOffset;
        in.key = args[0];
        in.next = pc + 2;
    } else if (op == 0x0A) {
        in.kind = Instruction::AddKeyOffset;
        in.key = read16(args);
        in.next = pc + 3;
    } else if (op == 0x0B) {
        in.kind = Instruction::SetKeyOffset;
        in.key = read32(args);
        in.next = pc + 5;
    } else if (op == 0x0C) {
        chunkOffset = read16(args) << kChunkShift;
        in.next = m_code + chunkOffset;
    } else if (op == 0x70) {
        chunkOffset = read32(args);
        in.next = m_code + chunkOffset;
    } else if (op == kChunkedCodeMarker) {
        in.next = pc + 5;
    } else if (op >= 0x10 && op <= 0x1C) {
        in.kind = Instruction::Split;
        int numNegative = 0;
        if (op <= 0x12) {
            in.direction[op - 0x10] = 1;
            in.numAxes = 1;
        } else {
            for (int i = 0; i < 3; ++i) {
                in.direction[i] = kDirections[op - 0x13][i];
                in.numAxes += in.direction[i] != 0;
                numNegative += in.direction[i] < 0;
            }
        }
        // The planes are stored squeezed into 8 bits: undo the scale, and shift
        // directions with negative axes back down to where they start.
        in.leftMax = args[0] * in.numAxes - 255 * numNegative;
        in.rightMin = args[1] * in.numAxes - 255 * numNegative;
        in.left = pc + 4;
        in.next = pc + 4 + args[2];
    } else if (op >= 0x20 && op <= 0x22) {
        // Both halves meet at one plane.
        in.kind = Instruction::Split;
        in.direction[op - 0x20] = 1;
        in.numAxes = 1;
        in.rightMin = args[0];
        in.leftMax = args[0] + 1;
        in.left = pc + 3;
        in.next = pc + 3 + args[1];
    } else if (op >= 0x23 && op <= 0x25) {
        in.kind = Instruction::Split;
        in.direction[op - 0x23] = 1;
        in.numAxes = 1;
        in.leftMax = args[0];
        in.rightMin = args[1];
        in.left = pc + 7 + read16(args + 2);
        in.next = pc + 7 + read16(args + 4);
    } else if (op >= 0x26 && op <= 0x28) {
        in.kind = Instruction::Bounds;
        in.axis = op - 0x26;
        in.low = args[0];
        in.high = args[1];
        in.next = pc + 3;
    } else if (op >= 0x29 && op <= 0x2B) {
        in.kind = Instruction::PreciseBounds;
        in.axis = op - 0x29;
        in.low = int(read24(args));
        in.high = int(read24(args + 3));
        in.next = pc + 7;
    } else if (op >= 0x30 && op <= 0x53) {
        in.kind = Instruction::Leaf;
        in.key = op < 0x50 ? std::uint32_t(op - 0x30)
               : op == 0x50 ? args[0]
               : op == 0x51 ? read16(args)
               : op == 0x52 ? read24(args)
                            : read32(args);
    } else if (op >= 0x60 && op <= 0x6B) {
        // Terminal properties (8, 16 or 32 bits each): no query of the game reads them.
        in.next = pc + (op < 0x64 ? 2 : op < 0x68 ? 3 : 5);
    } else {
        assert(!"unknown MOPP instruction");
        in.kind = Instruction::End;
    }
    return in;
}

constexpr float kRootScale = 1.0f / 65536.0f;   // 24-bit code space to the root's 8 bits

// --- box queries -----------------------------------------------------------------------

// Inclusive integer bounds; `hi` is one past the last touched cell in node space.
struct IntBox {
    int lo[3];
    int hi[3];
};

class BoxWalker {
public:
    BoxWalker(const MoppCode& code, const float (&min)[3], const float (&max)[3], std::vector<ShapeKey>& hits)
        : m_program(code), m_hits(hits)
    {
        for (int i = 0; i < 3; ++i) {
            m_box.lo[i] = int(min[i]) - 1;
            m_box.hi[i] = int(max[i]) + 1;
        }
    }

    void run()
    {
        if (!m_program.start())
            return;
        Node root;
        for (int i = 0; i < 3; ++i) {
            root.box.lo[i] = m_box.lo[i] >> 16;
            root.box.hi[i] = (m_box.hi[i] >> 16) + 1;
        }
        walk(m_program.start(), root, 0);
    }

private:
    struct Node {
        IntBox box;
        int origin[3] = {0, 0, 0};
        int shift = 0;
        std::uint32_t keyOffset = 0;
    };

    // Zooms into the part of the node starting at `origin`: the box is taken from its
    // full-precision version again, so no accuracy is lost on the way down.
    void rescale(Node& node, const Instruction& in) const
    {
        node.shift += in.shift;
        for (int i = 0; i < 3; ++i) {
            node.origin[i] = (node.origin[i] + in.origin[i]) << in.shift;
            node.box.lo[i] = (m_box.lo[i] >> (16 - node.shift)) - node.origin[i];
            node.box.hi[i] = (m_box.hi[i] >> (16 - node.shift)) - node.origin[i] + 1;
        }
    }

    // @func 0x009B8BD8 hkpMoppObbVirtualMachine::queryMoppRecursive
    void walk(const std::uint8_t* pc, Node node, std::uint32_t chunkOffset)
    {
        for (;;) {
            const Instruction in = m_program.decode(pc, chunkOffset);
            pc = in.next;
            switch (in.kind) {
            case Instruction::End:
                return;
            case Instruction::Leaf:
                m_hits.push_back(m_program.leafKey(node.keyOffset + in.key, chunkOffset));
                return;
            case Instruction::Rescale:
                rescale(node, in);
                break;
            case Instruction::SetKeyOffset:
                node.keyOffset = in.key;
                break;
            case Instruction::AddKeyOffset:
                node.keyOffset += in.key;
                break;
            case Instruction::Bounds:
                if (node.box.hi[in.axis] < in.low || in.high <= node.box.lo[in.axis])
                    return;
                break;
            case Instruction::PreciseBounds:
                if (m_box.hi[in.axis] < in.low || in.high < m_box.lo[in.axis])
                    return;
                break;
            case Instruction::Split: {
                int lo = 0, hi = 0;   // the box's extent along the split direction
                for (int i = 0; i < 3; ++i) {
                    if (in.direction[i] > 0) {
                        lo += node.box.lo[i];
                        hi += node.box.hi[i];
                    } else if (in.direction[i] < 0) {
                        lo -= node.box.hi[i];
                        hi -= node.box.lo[i];
                    }
                }
                const bool intoLeft = lo < in.leftMax;
                const bool intoRight = hi > in.rightMin;
                if (!intoLeft && !intoRight)
                    return;
                if (intoLeft && intoRight)
                    walk(in.left, node, chunkOffset);
                else if (intoLeft)
                    pc = in.left;
                break;
            }
            case Instruction::Continue:
                break;
            }
        }
    }

    Program m_program;
    IntBox m_box;   // 24-bit code space
    std::vector<ShapeKey>& m_hits;
};

// --- casts -----------------------------------------------------------------------------

struct Point {
    float v[3];
};

Point lerp(const Point& a, const Point& b, float t)
{
    Point p;
    for (int i = 0; i < 3; ++i)
        p.v[i] = a.v[i] + (b.v[i] - a.v[i]) * t;
    return p;
}

// NumRays segments going down the tree together. At a split each segment is cut at the
// planes, and the half most of them reach first is searched first; what is found there
// (an early-out fraction) then shortens them for the other half.
template <int NumRays>
class SegmentWalker {
public:
    // `margin`: half extents of the box moved along the segments (zero for rays).
    SegmentWalker(const MoppCode& code, const Vector4* from, const Vector4* to, const Vector4& margin,
                  float initialEarlyOut, CastVisitor& visitor)
        : m_code(code), m_program(code), m_from(from), m_to(to), m_visitor(visitor)
    {
        m_margin[0] = margin.x;
        m_margin[1] = margin.y;
        m_margin[2] = margin.z;
        for (float& earlyOut : m_earlyOut)
            earlyOut = initialEarlyOut;
    }

    void run(int activeRays)
    {
        if (!m_program.start() || !activeRays)
            return;
        Node root;
        root.scale = m_code.scale * kRootScale;
        for (int i = 0; i < 3; ++i)
            root.margin[i] = m_margin[i] * root.scale;
        Segments segments;
        segments.active = activeRays;
        for (int r = 0; r < NumRays; ++r) {
            segments.start[r] = toNode(root, m_from[r]);
            segments.end[r] = toNode(root, m_to[r]);
        }
        walk(m_program.start(), root, segments, 0);
    }

private:
    struct Node {
        float origin[3] = {0.0f, 0.0f, 0.0f};
        float margin[3];
        float scale = 1.0f;   // world to node
        std::uint32_t keyOffset = 0;
    };
    struct Segments {
        Point start[NumRays];
        Point end[NumRays];
        int active = 0;
    };

    Point toNode(const Node& node, const Vector4& p) const
    {
        return {{(p.x - m_code.offset.x) * node.scale - node.origin[0],
                 (p.y - m_code.offset.y) * node.scale - node.origin[1],
                 (p.z - m_code.offset.z) * node.scale - node.origin[2]}};
    }

    static void rescale(Node& node, Segments& segments, const Instruction& in)
    {
        const float zoom = float(1 << in.shift);
        for (int i = 0; i < 3; ++i) {
            const float origin = float(in.origin[i]);
            for (int r = 0; r < NumRays; ++r) {
                segments.start[r].v[i] = (segments.start[r].v[i] - origin) * zoom;
                segments.end[r].v[i] = (segments.end[r].v[i] - origin) * zoom;
            }
            node.origin[i] = (node.origin[i] + origin) * zoom;
            node.margin[i] *= zoom;
        }
        node.scale *= zoom;
    }

    // Cuts the segments down to low <= x[axis] <= high; false when none is left.
    static bool clipToBounds(Segments& segments, int axis, float low, float high)
    {
        for (int r = 0; r < NumRays; ++r) {
            if (!(segments.active & (1 << r)))
                continue;
            Point& start = segments.start[r];
            Point& end = segments.end[r];
            const float a = start.v[axis], b = end.v[axis];
            if (low > std::max(a, b) || high < std::min(a, b)) {
                segments.active &= ~(1 << r);
                continue;
            }
            const Point oldStart = start, oldEnd = end;
            const bool forward = a < b;
            if ((a - high) * (b - high) < 0.0f)
                (forward ? end : start) = lerp(oldStart, oldEnd, (a - high) / (a - b));
            if ((a - low) * (b - low) < 0.0f)
                (forward ? start : end) = lerp(oldStart, oldEnd, (a - low) / (a - b));
        }
        return segments.active != 0;
    }

    static float along(const Instruction& in, const Point& p)
    {
        return in.direction[0] * p.v[0] + in.direction[1] * p.v[1] + in.direction[2] * p.v[2];
    }

    // How far the moving box reaches beyond its centre along a split direction. The
    // console multiplies diagonal margins by the number of axes; that only makes the
    // cast visit a few more leaves, so it is kept.
    static float marginAlong(const Instruction& in, const Node& node)
    {
        float margin = 0.0f;
        for (int i = 0; i < 3; ++i) {
            if (in.direction[i] != 0)
                margin += node.margin[i];
        }
        return margin * float(in.numAxes);
    }

    // Splits `segments` between the branches. Returns the branch to follow, after
    // having searched the other one if both are reached; null when nothing remains.
    const std::uint8_t* split(const Instruction& in, const Node& node, Segments& segments, std::uint32_t chunkOffset)
    {
        const float margin = marginAlong(in, node);
        const float leftMax = float(in.leftMax) + margin;
        const float rightMin = float(in.rightMin) - margin;

        float a[NumRays], b[NumRays];   // the segments' ends along the split direction
        int inLeft = 0, inRight = 0, forward = 0, numActive = 0, numForward = 0;
        for (int r = 0; r < NumRays; ++r) {
            const int bit = 1 << r;
            if (!(segments.active & bit))
                continue;
            a[r] = along(in, segments.start[r]);
            b[r] = along(in, segments.end[r]);
            if (a[r] >= rightMin || b[r] >= rightMin)
                inRight |= bit;
            if (a[r] <= leftMax || b[r] <= leftMax)
                inLeft |= bit;
            ++numActive;
            if (b[r] > a[r]) {
                forward |= bit;
                ++numForward;
            }
        }
        if (!inRight)
            return in.left;
        if (!inLeft)
            return in.next;

        Segments left = segments, right = segments;
        left.active = inLeft;
        right.active = inRight;
        for (int r = 0; r < NumRays; ++r) {
            const int bit = 1 << r;
            if (!(segments.active & bit))
                continue;
            const Point& start = segments.start[r];
            const Point& end = segments.end[r];
            if ((a[r] - leftMax) * (b[r] - leftMax) < 0.0f)
                (forward & bit ? left.end[r] : left.start[r]) = lerp(start, end, (a[r] - leftMax) / (a[r] - b[r]));
            if ((a[r] - rightMin) * (b[r] - rightMin) < 0.0f)
                (forward & bit ? right.start[r] : right.end[r]) = lerp(start, end, (a[r] - rightMin) / (a[r] - b[r]));
        }

        const bool leftFirst = 2 * numForward >= numActive;
        walk(leftFirst ? in.left : in.next, node, leftFirst ? left : right, chunkOffset);

        Segments& rest = leftFirst ? right : left;
        for (int r = 0; r < NumRays; ++r) {
            const int bit = 1 << r;
            if (!(rest.active & bit) || m_earlyOut[r] >= 1.0f)
                continue;
            const Vector4 end = m_from[r] + (m_to[r] - m_from[r]) * m_earlyOut[r];
            rest.end[r] = toNode(node, end);
            // A segment that ran towards this branch and is now cut off before it is done.
            if (in.numAxes == 1 && leftFirst == ((forward & bit) != 0)) {
                const float reached = along(in, rest.end[r]);
                if (leftFirst ? reached < rightMin : reached > leftMax)
                    rest.active &= ~bit;
            }
        }
        segments = rest;
        return segments.active ? (leftFirst ? in.next : in.left) : nullptr;
    }

    // @func 0x009B5120 hkpMoppLongRayVirtualMachine::queryRayOnTree
    // @func 0x009BB600 hkpMoppRayBundleVirtualMachine::queryRayOnTree
    // @func 0x009B27F8 hkpMoppAabbCastVirtualMachine::queryRayOnTree
    void walk(const std::uint8_t* pc, Node node, Segments segments, std::uint32_t chunkOffset)
    {
        while (pc) {
            const Instruction in = m_program.decode(pc, chunkOffset);
            switch (in.kind) {
            case Instruction::End:
                return;
            case Instruction::Leaf:
                m_visitor.visitLeaf(m_program.leafKey(node.keyOffset + in.key, chunkOffset), segments.active,
                                    m_earlyOut);
                return;
            case Instruction::Rescale:
                rescale(node, segments, in);
                break;
            case Instruction::SetKeyOffset:
                node.keyOffset = in.key;
                break;
            case Instruction::AddKeyOffset:
                node.keyOffset += in.key;
                break;
            case Instruction::Bounds:
                if (!clipToBounds(segments, in.axis, float(in.low) - node.margin[in.axis],
                                  float(in.high) + node.margin[in.axis]))
                    return;
                break;
            case Instruction::PreciseBounds: {
                const float codeToNode = node.scale / m_code.scale;
                const float origin = node.origin[in.axis];
                if (!clipToBounds(segments, in.axis, float(in.low) * codeToNode - origin - node.margin[in.axis],
                                  float(in.high) * codeToNode - origin + node.margin[in.axis]))
                    return;
                break;
            }
            case Instruction::Split:
                pc = split(in, node, segments, chunkOffset);
                continue;
            case Instruction::Continue:
                break;
            }
            pc = in.next;
        }
    }

    const MoppCode& m_code;
    Program m_program;
    const Vector4* m_from;
    const Vector4* m_to;
    float m_margin[3];
    float m_earlyOut[NumRays];
    CastVisitor& m_visitor;
};

} // namespace

// --- entry points ----------------------------------------------------------------------

// @func 0x009BA708 hkpMoppObbVirtualMachine::queryObb
void queryObb(const MoppCode& code, const Transform& obbToMopp, const Vector4& halfExtents, float tolerance,
              std::vector<ShapeKey>& hits)
{
    const Vector4* col = obbToMopp.rotation.col;
    const float extent[3] = {
        std::fabs(col[0].x * halfExtents.x) + std::fabs(col[1].x * halfExtents.y) + std::fabs(col[2].x * halfExtents.z) + tolerance,
        std::fabs(col[0].y * halfExtents.x) + std::fabs(col[1].y * halfExtents.y) + std::fabs(col[2].y * halfExtents.z) + tolerance,
        std::fabs(col[0].z * halfExtents.x) + std::fabs(col[1].z * halfExtents.y) + std::fabs(col[2].z * halfExtents.z) + tolerance,
    };
    const Vector4 center = obbToMopp.translation - code.offset;
    const float c[3] = {center.x, center.y, center.z};
    float min[3], max[3];
    for (int i = 0; i < 3; ++i) {
        min[i] = (c[i] - extent[i]) * code.scale;
        max[i] = (c[i] + extent[i]) * code.scale;
    }
    BoxWalker(code, min, max, hits).run();
}

// @func 0x009B98B0 hkpMoppObbVirtualMachine::queryAabb
void queryAabb(const MoppCode& code, const Aabb& aabb, std::vector<ShapeKey>& hits)
{
    const float min[3] = {(aabb.min.x - code.offset.x) * code.scale, (aabb.min.y - code.offset.y) * code.scale,
                          (aabb.min.z - code.offset.z) * code.scale};
    const float max[3] = {(aabb.max.x - code.offset.x) * code.scale, (aabb.max.y - code.offset.y) * code.scale,
                          (aabb.max.z - code.offset.z) * code.scale};
    BoxWalker(code, min, max, hits).run();
}

// The console has this once for a closest-hit output and once for a collector; what
// differs is the visitor.
// @func 0x009B7748 hkpMoppLongRayVirtualMachine::queryLongRay (closest hit)
// @func 0x009B6370 hkpMoppLongRayVirtualMachine::queryLongRay (collector)
void castRay(const MoppCode& code, const Vector4& from, const Vector4& to, float earlyOut, CastVisitor& visitor)
{
    SegmentWalker<1>(code, &from, &to, Vector4{}, earlyOut, visitor).run(1);
}

// @func 0x009BCF78 hkpMoppRayBundleVirtualMachine::queryRayBundle
void castRayBundle(const MoppCode& code, const Vector4 (&from)[4], const Vector4 (&to)[4], int activeRays,
                   CastVisitor& visitor)
{
    SegmentWalker<4>(code, from, to, Vector4{}, 1.0f, visitor).run(activeRays & 0xF);
}

// @func 0x009B3B68 hkpMoppAabbCastVirtualMachine::aabbCast
void castAabb(const MoppCode& code, const Vector4& from, const Vector4& to, const Vector4& halfExtents,
              CastVisitor& visitor)
{
    SegmentWalker<1>(code, &from, &to, halfExtents, 1.0f, visitor).run(1);
}

} // namespace hk::mopp
