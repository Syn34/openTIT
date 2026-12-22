// hkaDefaultAnimationControl track queries and extracted-motion delta. A control plays
// one animation through its binding; when a second binding (e.g. a partial or mirrored
// one) is attached it takes over the track mapping queries.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

// hkaAnimationBinding / hkaAnimation members the control reads.
struct AnimationView : AnimationExtractedMotion {
    float duration = 0.0f;             // +0x0C
    int numberOfTransformTracks = 0;   // +0x10
};
struct AnimationBindingView {
    const AnimationView* animation = nullptr;          // +0x0C
    const std::int16_t* transformTrackToBoneIndices = nullptr;   // +0x10
    int numTransformTrackToBoneIndices = 0;            // +0x14
};
// The fixed frame change an override binding applies to extracted motion (a
// QsTransform kept at +0x40 of the object the binding points to; NOTE: the class is
// not named in the binary, the mirrored-skeleton bindings are its likely users).
struct ExtractedMotionAdjust {
    std::uint8_t header[0x40];
    QsTransform frame;   // +0x40

    // out: translation = frame.translation + frame.scale * in.translation (per axis),
    // rotation = frame.rotation * in.rotation, scale = in.scale.
    void apply(const QsTransform& in, QsTransform& out) const;
};
struct OverrideBindingView : ReferencedObject {
    const ExtractedMotionAdjust* motionAdjust = nullptr;          // +0x08
    const std::int16_t* transformTrackToBoneIndices = nullptr;   // +0x24
    int numTransformTracks = 0;                        // +0x28
};

class AnimationControl;

// hkaAnimationControlListener: told when a control goes away.
class AnimationControlListener {
public:
    virtual void controlDeletedCallback(AnimationControl* control) = 0;
    virtual ~AnimationControlListener() = default;
};

// hkaAnimationControl: per-track weights and the listeners of a playing animation.
class AnimationControl {
public:
    // Every listener hears about the deletion (in registration order) before the
    // listener list and the weight arrays go.
    virtual ~AnimationControl();
    // Takes a listener off the list (the last one fills its slot).
    void removeAnimationControlListener(AnimationControlListener* listener);
    void addAnimationControlListener(AnimationControlListener* listener);

    std::vector<std::uint8_t> m_transformTrackWeights;    // +0x10
    std::vector<std::uint8_t> m_floatTrackWeights;        // +0x1C
    std::vector<AnimationControlListener*> m_listeners;   // +0x2C
};

class DefaultAnimationControl : public AnimationControl {
public:
    // Drops the override binding's reference and the default listener list.
    ~DefaultAnimationControl() override;

    int getNumTransformTracks() const;
    const std::int16_t* getTransformTrackToBoneIndices() const;
    int getNumTransformTrackToBoneIndices() const;

    // The root motion over the next `deltaTime`: identity when there is no animation
    // or it carries no extracted motion.
    void getExtractedMotionDeltaReferenceFrame(float deltaTime, QsTransform& deltaMotionOut) const;
    // The same with the animation's ends cropped by the given amounts (hkaAnimationControl's
    // version, which the cropping controls call with their crop values).
    void getExtractedMotionDeltaReferenceFrame(float deltaTime, QsTransform& deltaMotionOut, float cropStartAmount,
                                               float cropEndAmount) const;

    // hkaDefaultAnimationControl's version: cropped by the control's own crop amounts,
    // then passed through the override binding's frame change when there is one.
    void getExtractedMotionDeltaReferenceFrameCropped(float deltaTime, QsTransform& deltaMotionOut) const;

    // The local time and loop count `deltaTime` from now (console vtable slot 5).
    // Within the cropped span the time wraps around; with a cycle limit it stops at
    // the end (or start) once the limit would be passed.
    virtual void getFutureTime(float deltaTime, float& localTimeOut, int& loopsOut) const;

protected:
    float m_localTime = 0.0f;                          // +0x08
    const AnimationBindingView* m_binding = nullptr;   // +0x28
    float m_playbackSpeed = 1.0f;                      // +0x40
    std::uint32_t m_overflowCount = 0;                 // +0x44
    std::uint32_t m_underflowCount = 0;                // +0x48
    int m_maxCycles = -1;                              // +0x4C
    float m_cropStartAmountLocalTime = 0.0f;           // +0x7C
    float m_cropEndAmountLocalTime = 0.0f;             // +0x80
    std::vector<void*> m_defaultListeners;             // +0x84 (hkaDefaultAnimationControlListener*)
    const OverrideBindingView* m_overrideBinding = nullptr;   // +0x90 (counted)
};

} // namespace hk
