// The alter ego (hacking shooter) part of a level's mechanic block: the
// waves the shooter plays along its camera spline and the tag points.
#pragma once

#include "sly/gameplay/MinigameClasses.h"

#include <cstdint>
#include <vector>

namespace sly {

// A spline-following spawn group of a wave (element "NanoWall", 12 bytes).
struct AlterEgoGroupDesc {
    uint32_t spline = 0;     // +0x00 attribute 0x922D3BD1
    uint32_t entity = 0;     // +0x04 attribute 0x7A30D7E3
    int32_t count = 10;      // +0x08 attribute 0x89EBCF49
};

// One wave (element 0x00288AF9, 0x30 bytes on the console). It mirrors
// gameplay::HackShooterWaveDesc with owned storage.
struct AlterEgoWaveDesc {
    uint32_t name = 0;                // +0x00 attribute 0x0024728B
    uint32_t trigger = 0;             // +0x04 attribute 0xA19D58C3: point whose spot on the camera spline starts the wave
    float splineParam = 0.0f;         // +0x08 that spot's spline parameter
    bool setsSpeed = true;            // +0x18
    float speed = 1.0f;               // +0x1C attribute "SpeedMult"
    std::vector<AlterEgoGroupDesc> groups;                         // +0x10 / +0x20
    std::vector<gameplay::HackShooterEventDesc> events;            // +0x0C / +0x24 element 0x04B6FB5B
    std::vector<std::vector<uint32_t>> formationNames;             // element "BlobWall", names 0x7A30D7E3
    std::vector<gameplay::HackShooterFormationDesc> formations;    // +0x14 / +0x28 views of formationNames
};

struct AlterEgoWaves {
    std::vector<AlterEgoWaveDesc> waves;   // +0x24 / +0x28, sorted by splineParam
    std::vector<uint32_t> tags;            // +0x2C / +0x30 element 0x6C345908, attribute 0x048C5D70
    // PC: `waves` as the minigame takes them (made by CreateAlterEgoGame; the
    // console has one wave record for both).
    std::vector<gameplay::HackShooterWaveDesc> views;
};

} // namespace sly
