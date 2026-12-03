// openTIT - Animated lights: the list of light instances whose intensity is
// driven by a tag set ("IntensityOffset", "IntensityAmplitude",
// "IntensityPeriod", "IntensityVariance", "IntensityRandomStart").
//
// The list is built when a scene finishes loading (SetupLightList), grows
// when animated lights are cloned, and is advanced once per world update.
// Each light remembers its slot in the list (ApeLightInstance::m_animSlot).
//
// Static lights only animate while the camera is near them and they are
// in front of the near plane; within the last 5 units of their link radius
// their animation slows down to a stop.
#pragma once

#include "ape/math/ApeBounds.h"

#include <cstdint>
#include <vector>

namespace ape::world {

class ApeDef;
class ApeLightInstance;

// How the animation time runs over the period.
enum ApeLightAnimMode : int32_t {
    kLightAnim_Loop     = 0,   // ramp from offset to offset + amplitude, then restart
    kLightAnim_PingPong = 1,   // cosine pulse, time runs back and forth
    kLightAnim_Random   = 2,   // blends between random levels, a new one every period
    kLightAnim_Once     = 3,   // ramp once and hold
};

// One animated light (0x50 bytes on the console).
struct ApeLightAnim {
    float linkRadius = 25.0f;          // 0x00 camera distance within which a static light animates
    float linkRadiusSq = 625.0f;       // 0x04
    float fullRateRadiusSq = 400.0f;   // 0x08 (linkRadius - 5)^2: full speed inside
    bool dynamic = false;              // 0x0C bit 7: the light is a dynamic object (always animates)
    Sphere bounds = {};                // 0x10 light bounds when added (global lights: the whole world)
    float time = 0.0f;                 // 0x20
    float period = 0.0f;               // 0x24
    int32_t mode = kLightAnim_Loop;    // 0x28 ApeLightAnimMode
    bool reversing = false;            // 0x2C ping-pong direction
    float variance = 0.0f;             // 0x30 random noise added to the level
    float randomFrom = 0.0f;           // 0x34 kLightAnim_Random: level at the start of the period
    float randomTo = 0.0f;             // 0x38 and at its end
    float offset = 0.0f;               // 0x3C
    float amplitude = 0.0f;            // 0x40
    ApeLightInstance* light = nullptr; // 0x44
    ApeDef* def = nullptr;             // 0x48 the light's definition

    // Moves the animation time on by dt seconds.
    void Advance(float dt);
    // Animated level for the current time (squared intensity, >= 0); draws
    // the noise sample from the game random generator.
    float Evaluate();
    // Advance + Evaluate, then gives the light its new intensity.
    void Apply(float dt);
};

// The level's animated lights (0x01194ED0 on the console; 0x01194EC0
// points at it). `updateMaskBit` selects the bit of the render update
// mask (WorldUpdateMasks::render) that lets the animation run.
struct ApeLightAnimManager {
    std::vector<ApeLightAnim>* list = nullptr;
    uint8_t updateMaskBit = 0;
};
ApeLightAnimManager& GetLightAnimManager();

// True when the light has an animation tag set; with `requireVisible`
// hidden lights are refused. Lights of draw mode 1 never animate.
bool IsAnimatedLight(const ApeLightInstance& light, bool requireVisible);
// Takes the light into the list (when it is animated).
void AddLightToAnimList(ApeLightInstance& light);
// Gives the light's slot back (no-op for lights not in the list).
void RemoveLightFromAnimList(ApeLightInstance& light);

} // namespace ape::world
