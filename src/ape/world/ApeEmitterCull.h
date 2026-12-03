// openTIT - Particle cull box sets handed to emitter instances.
#pragma once

#include "agl/AglParticleEmitter.h"

#include <cstdint>

namespace ape::world {

// A set of particle cull boxes owned by the game (weather kept out of
// interiors). NOTE: the first eight bytes are not read by the world or
// renderer code.
struct ApeEmitterCullList {
    uint32_t field_0 = 0;
    uint32_t field_4 = 0;
    agl::AglParticleCullVolumes volumes;   // +0x08, the emitter's cull volumes
};

} // namespace ape::world
