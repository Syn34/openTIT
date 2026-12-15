// hkaDefaultAnimationControl track queries and extracted-motion delta. A control plays
// one animation through its binding; when a second binding (e.g. a partial or mirrored
// one) is attached it takes over the track mapping queries.
#pragma once

#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkMath.h"

namespace hk {

// hkaAnimationBinding / hkaAnimation members the control reads.
struct AnimationView : AnimationExtractedMotion {
    int numberOfTransformTracks = 0;   // +0x10
};
struct AnimationBindingView {
    const AnimationView* animation = nullptr;          // +0x0C
    const std::int16_t* transformTrackToBoneIndices = nullptr;   // +0x10
    int numTransformTrackToBoneIndices = 0;            // +0x14
};
struct OverrideBindingView {
    const std::int16_t* transformTrackToBoneIndices = nullptr;   // +0x24
    int numTransformTracks = 0;                        // +0x28
};

class DefaultAnimationControl {
public:
    virtual ~DefaultAnimationControl() = default;

    int getNumTransformTracks() const;
    const std::int16_t* getTransformTrackToBoneIndices() const;
    int getNumTransformTrackToBoneIndices() const;

    // The root motion over the next `deltaTime`: identity when there is no animation
    // or it carries no extracted motion.
    void getExtractedMotionDeltaReferenceFrame(float deltaTime, QsTransform& deltaMotionOut) const;

    // The local time and loop count `deltaTime` from now (console vtable slot 5).
    virtual void getFutureTime(float deltaTime, float& localTimeOut, int& loopsOut) const = 0;

protected:
    float m_localTime = 0.0f;                          // +0x08
    const AnimationBindingView* m_binding = nullptr;   // +0x28
    const OverrideBindingView* m_overrideBinding = nullptr;   // +0x90
};

} // namespace hk
