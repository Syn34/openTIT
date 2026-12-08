// openTIT - Particle cull box sets handed to emitter instances.
#pragma once

#include "agl/AglParticleEmitter.h"
#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace ape::world {

// A box placed in the level that keeps particles out (0x50 bytes).
struct ApeWorldCullBox {
    float halfExtents[4] = {};   // +0x00
    Matrix34 boxToWorld;         // +0x10 axes and centre
};

// A set of particle cull boxes handed to emitters (weather kept out of
// interiors): the level's boxes (0x01193088) and the ones chosen for the
// view being drawn (SelectLevelCullBoxes, ApeVisibility.h), converted for
// the particle test.
struct ApeEmitterCullList {
    std::vector<ApeWorldCullBox> boxes;              // +0x00/+0x04
    std::vector<agl::AglParticleCullBox> selected;   // storage 'volumes' points at
    agl::AglParticleCullVolumes volumes;             // +0x08, the emitter's cull volumes
    float range = 0.0f;                              // +0x10 farther boxes are ignored
};

} // namespace ape::world
