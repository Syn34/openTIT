// NavPower helpers ported in round 13: owned heap blocks, resizable record buffers,
// optional-object release and small accessors.
#pragma once
#include "middleware/navpower/NavReplayIdMap.h"

#include <cstdint>

#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::area { struct Area; }

namespace navpower::r13 {

// Heap block that may or may not be owned by its holder.
struct OwnedBlock {
    void* data_0;
    uint32_t size_4;
    bool owned_8;
    // Frees the block when owned, then forgets it.
    void Release();
};

// Buffer of 40-byte records that only grows: Reserve drops the old storage (contents are
// not kept) when more than the current capacity is needed.
struct RecordBuffer40 {
    void* data_0;
    uint32_t pad_4;
    int32_t capacity_8;
    void Reserve(int32_t count);
};


// Ring of nodes linked through next_14, each pointing at an entry whose field_18 is a
// signed state: true when every entry of the ring is non-negative.

void ClearWord(uint32_t* word);

// Upper bound for a client supplied jump speed. NOTE: 0x011AE7BC +0x0C
extern float g_maxDefaultJumpSpeed;



// 0x18-byte serialized record led by a swappable header.
struct SwappableRecord18 {
    r8::SwappableHeader header;
    uint32_t extra_10[2];
};
// Copies the record and brings the copy into native byte order.
void CopyInNativeOrder(const SwappableRecord18* src, SwappableRecord18* dst);

// Distance from p to the segment a-b (the parameter is clamped to the segment; a tiny
// epsilon keeps degenerate segments finite).
float DistancePointToSegment(const small::Vec3& p, const small::Vec3& a, const small::Vec3& b);
struct Segment {
    small::Vec3 a, b;
};
float SqDistancePointToSegment(const small::Vec3& p, const Segment& seg);
float DistancePointToSegment(const small::Vec3& p, const Segment& seg);
float DistancePointToSegment(const small::Vec3& p, const Segment& seg);
// Closest point of segment a-b to p. Returns 8 when it is the start point, 4 when it is the
// end point, 0 when it lies inside the segment.
int32_t ClosestPointOnSegmentClassified(const small::Vec3& p, const small::Vec3& a, const small::Vec3& b,
                                        small::Vec3* out);
// axis * dot(v, axis) + dot(v, axis x c) * (axis x d): re-expresses v in the frame spanned
// by the axis and the two cross products (NOTE: used to carry vectors between link frames).
small::Vec3 ReframeAroundAxis(const small::Vec3& v, const small::Vec3& axis, const small::Vec3& c,
                              const small::Vec3& d);

// Plane {normal, d}: true when p lies on the inner side (dot(p, n) - d >= -tolerance) of
// every plane.
struct Plane {
    small::Vec3 normal;
    float d;
};
bool InsideAllPlanes(const small::Vec3& p, const Plane* planes, int32_t count, float tolerance);

// Nav area polygon (same record as area::Area / small3::Polygon); bits 24..30 of shape_2C
// give the index of the third vertex used for the face normal.
struct AreaPolygon : small3::Polygon {
    small::Vec3 ComputeNormal() const;  // unit normal of (v1 - v0) x (vk - v0), zero if degenerate
    void Transform(const small3::Mat44& m);  // center and every vertex
    // Index of the vertex farthest from the line through the polygon (FarthestPointFromLine).
    int32_t FarthestVertexFromLine() const;
};

// Optional convex region bounded by three planes (+0x14), active when the flag at +0 is set.
struct PlaneRegion {
    bool enabled_0;
    small::Vec3 centre_4;  // sphere around the region (areas outside it are not even visited)
    float radius_10;
    Plane planes_14[3];
    // True when the region is active and `p` lies outside it.
    bool Excludes(const small::Vec3& p, float tolerance) const;
};

// Aligned allocation through the installed allocator callback: alignment 1 << (flags & 31)
// (at least 8); flag 0x40 zero-fills. The requested size and the alignment padding are
// stored in the two words before the returned block.
using AllocFn = void* (*)(int32_t size, int32_t userData);
extern AllocFn g_alignedAllocFn;     // NOTE: 0x00F8E328
extern int32_t g_alignedAllocUser;   // NOTE: 0x011D8858
void* AlignedAlloc(uint32_t size, uint32_t flags);

// Owner of a singly linked chain of heap children (linked through +0x14, destroyed through
// their virtual deleting destructor) and one heap array.

// Three heap arrays released together (last first).

// Unit vector of an axis direction: 0 +X, 1 +Y, 2 +Z, 3 -X, 4 -Y, 5 -Z (others: +Z).
small::Vec3 AxisDirection(uint32_t index);

// Segment a-b clipped against the planes (inside: dot(p, n) >= d), skipping plane
// `skipIndex`: true when part of the segment survives every plane.
bool SegmentInsidePlanes(const small::Vec3& a, const small::Vec3& b, const Plane* planes, int32_t count,
                         int32_t skipIndex);

// Area-chain owner built as a copy of an area list (the original stores 32-bit area
// pointer words; the port stores real pointers).
struct WordArray {
    const area::Area* const* areas;
    int32_t count;
};
extern uint32_t g_wordArrayCategory;  // NOTE: 0x011AD23C, default allocation category
struct CopiedWordArray : r8::BufferOwnerF2C2C0 {
    uint32_t category_10;
    uint8_t flag_14;
    explicit CopiedWordArray(const WordArray& src);
    const area::Area* const* Areas() const { return static_cast<const area::Area* const*>(buffer_4.data); }
    int32_t Count() const { return static_cast<int32_t>(buffer_4.count); }
};

// Collector of NavPower warnings (vtable 0x00F2C428), the default error sink: each warning is
// printed and the first 20 are kept as {heap copy of the text, time} entries.
struct WarningLog : small3::TextSink {
    struct Entry {
        void* block;  // heap copy of the warning text (char*)
        float time;   // system time when the warning came in
    };
    r8::HeapBuffer entries_4;  // Entry elements
    ~WarningLog() override;
    void Write(const char* text, int length) override;
    // Grows the storage to `capacity` entries (texts move along).
    void Reserve(uint32_t capacity);
    // Appends a copy of `entry` (its text is duplicated).
    void PushBack(const Entry& entry);
};
WarningLog* NewWarningLog();

// Index (>= 2) of the point farthest from the line through points[0] and points[1];
// 0 when there are only two points.
int32_t FarthestPointFromLine(const small::Vec3* points, int32_t count);


// Objects whose destructors only release their heap-array members.
struct EmptyBaseF2C750 {
    virtual ~EmptyBaseF2C750() = default;
};
// Replay maps of the mover module (vtable 0x00F2C740): replay id -> mover / repulsor.
struct MoverReplayMaps : EmptyBaseF2C750 {
    replay::ReplayIdMap movers_4;
    replay::ReplayIdMap repulsors_14;
    ~MoverReplayMaps() override;
    static void operator delete(void* p) { small::FreeNavObject(p); }
};
// (TwinBufferOwners is r23::FrameHistory.)

// True when a resource header (read in the other byte order when `foreignOrder`) carries
// a supported format version (0x25 or 0x26).
bool IsSupportedResourceVersion(bool foreignOrder, const r8::SwappableHeader2& header);



}  // namespace navpower::r13
