// Masked parameter blocks shared by sound instances and the boomrang synth interface.
#pragma once

#include <cstdint>

namespace snd {

// A tagged vector parameter (the tag word is copied along with the three components).
struct TaggedVec3 {
    int32_t tag;
    float x, y, z;
};

// Positional / effect parameters (0xB4 bytes on PS3). `mask` says which groups were set;
// merging a block copies only the groups whose bit is set and accumulates the mask.
// NOTE: names are guesses from the layout; the groups are 3D emitter/listener values.
struct PositionalParams {
    enum : uint32_t {
        kVec0 = 1u << 0,      // vec_4
        kVec1 = 1u << 1,      // vec_14
        kVec2 = 1u << 2,      // vec_24
        kVec3 = 1u << 3,      // vec_34
        kPair = 1u << 4,      // pair_44
        kFloats50 = 1u << 5,  // floats_50
        kInts5C = 1u << 6,    // ints_5C
        kGain = 1u << 7,      // gain_68
        kVec4 = 1u << 8,      // vec_6C
        kFloat7C = 1u << 9,   // field_7C
        kTables = 1u << 10,   // field_80 and the four 3-entry tables
    };

    uint32_t mask;
    TaggedVec3 vec_4;
    TaggedVec3 vec_14;
    TaggedVec3 vec_24;
    TaggedVec3 vec_34;
    struct {
        float a, b;
        int32_t c;
    } pair_44;
    float floats_50[3];
    int32_t ints_5C[3];
    float gain_68;
    TaggedVec3 vec_6C;
    float field_7C;
    int32_t field_80;
    int32_t ints_84[3];
    int32_t ints_90[3];
    float floats_9C[3];
    float floats_A8[3];
};

}  // namespace snd
