// hkpWeldingUtility: the angle table behind triangle welding. Each mesh triangle edge
// stores a 5-bit code for the angle to its neighbour (31 = no neighbour data); the
// table turns a code into the ranges of contact normals that are accepted as they are
// and the normals a contact is snapped to otherwise.
#pragma once
#include <cstdint>

namespace hk {

struct WeldingUtility {
    // hkpWeldingUtility::WeldingType
    enum WeldingType : std::uint8_t {
        WeldingTypeAnticlockwise = 0,
        WeldingTypeClockwise = 4,
        WeldingTypeTwoSided = 5,
        WeldingTypeNone = 6
    };
    // The code meaning "this edge has no welding information".
    static constexpr int kNoWeldingCode = 31;
    static constexpr int kNumAngles = 31;

    // One row per edge code (0x18 bytes, as on the console).
    struct SinCosTableEntry {
        float cosAccept0;   // the neighbour's normal direction around the edge
        float sinAccept0;
        float cosSnap0;     // snapping limits towards the neighbour / the back face
        float cosSnap1;
        float cosAccept1;   // the triangle's back face (-1, 0)
        float sinAccept1;
    };

    // Fills the table: code i stands for the edge angle i * pi / 15 - pi; the snap
    // limits widen the neighbour's angle by edgeNormalSnapDeltaAngle and stop
    // triangleNormalSnapDeltaAngle short of the back face.
    static void initWeldingTable(float edgeNormalSnapDeltaAngle, float triangleNormalSnapDeltaAngle);
    // The row of `code`; the table is set up with Havok's default world angles on first
    // use if nothing initialised it.
    static const SinCosTableEntry& entry(int code);
    // The code for the angle by which the neighbour's normal is turned away from the triangle's, over
    // their common edge: positive on a ridge, zero on flat ground, negative in a valley.
    static int codeOf(float angle);

    // hkpWorldCinfo defaults (snapCollisionToConvexEdgeThreshold / ...ConcaveEdge...).
    static constexpr float kDefaultEdgeSnapAngle = 0.524f;
    static constexpr float kDefaultTriangleSnapAngle = 0.698f;
};

} // namespace hk
