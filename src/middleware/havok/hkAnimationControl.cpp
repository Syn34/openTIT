// hkaDefaultAnimationControl; see hkAnimationControl.h.
#include "middleware/havok/hkAnimationControl.h"

namespace hk {

// @func 0x00A4BD88 hkaDefaultAnimationControl::getNumTransformTracks
int DefaultAnimationControl::getNumTransformTracks() const
{
    if (m_overrideBinding)
        return m_overrideBinding->numTransformTracks;
    return m_binding->animation->numberOfTransformTracks;
}

// @func 0x00A4BCE0 hkaDefaultAnimationControl::getTransformTrackToBoneIndices
const std::int16_t* DefaultAnimationControl::getTransformTrackToBoneIndices() const
{
    if (m_overrideBinding)
        return m_overrideBinding->transformTrackToBoneIndices;
    return m_binding->transformTrackToBoneIndices;
}

// @func 0x00A4BDBC hkaDefaultAnimationControl::getNumTransformTrackToBoneIndices
int DefaultAnimationControl::getNumTransformTrackToBoneIndices() const
{
    if (m_overrideBinding)
        return m_overrideBinding->numTransformTracks;
    return m_binding->numTransformTrackToBoneIndices;
}

// @func 0x00A4BA40 hkaAnimationControl::getExtractedMotionDeltaReferenceFrame
void DefaultAnimationControl::getExtractedMotionDeltaReferenceFrame(float deltaTime, QsTransform& deltaMotionOut) const
{
    if (!m_binding || !m_binding->animation->m_extractedMotion) {
        deltaMotionOut = QsTransform{};
        deltaMotionOut.translation = Vector4{};
        return;
    }
    float nextTime = 0.0f;
    int loops = 0;
    getFutureTime(deltaTime, nextTime, loops);
    m_binding->animation->getExtractedMotionDeltaReferenceFrame(m_localTime, nextTime, loops, deltaMotionOut, 0.0f,
                                                                0.0f);
}

} // namespace hk

namespace hk {

// @func 0x00A4B5B8 hkaAnimationControl::~hkaAnimationControl
// @func 0x00A4B3C8 hkaAnimationControl::~hkaAnimationControl (deleting)
// @func 0x00A4B218 hkaAnimationControl::~hkaAnimationControl (base object copy)
AnimationControl::~AnimationControl()
{
    for (AnimationControlListener* listener : m_listeners)
        listener->controlDeletedCallback(this);
}

} // namespace hk

namespace hk {

// @func 0x00A4BB6C hkaDefaultAnimationControl::getFutureTime
void DefaultAnimationControl::getFutureTime(float deltaTime, float& localTimeOut, int& loopsOut) const
{
    const float span = m_binding->animation->duration - m_cropEndAmountLocalTime - m_cropStartAmountLocalTime;
    if (span <= 0.0f) {
        localTimeOut = m_localTime;
        loopsOut = 0;
        return;
    }
    float t = (m_localTime - m_cropStartAmountLocalTime) + deltaTime * m_playbackSpeed;
    int loops = 0;
    if (t > span) {
        loops = int(t / span);
        if (m_maxCycles > 0 && m_overflowCount + std::uint32_t(loops) >= std::uint32_t(m_maxCycles)) {
            t = span;
            loops = int(m_maxCycles - m_overflowCount - 1);
        } else {
            t -= float(loops) * span;
        }
    } else if (t < 0.0f) {
        loops = int(t / span) - 1;
        if (m_maxCycles > 0 && m_underflowCount - std::uint32_t(loops) >= std::uint32_t(m_maxCycles + 1)) {
            t = 0.0f;
            loops = int(m_maxCycles - m_underflowCount);
        } else {
            t -= float(loops) * span;
        }
    }
    localTimeOut = t + m_cropStartAmountLocalTime;
    loopsOut = loops;
}

} // namespace hk

namespace hk {

// @func 0x00A4C7A0 hkaDefaultAnimationControl::~hkaDefaultAnimationControl
// @func 0x00A4C860 hkaDefaultAnimationControl::~hkaDefaultAnimationControl (deleting)
DefaultAnimationControl::~DefaultAnimationControl()
{
    if (m_overrideBinding)
        m_overrideBinding->removeReference();
}

} // namespace hk

namespace hk {

// @func 0x00A4AE80 hkaAnimationControl::removeAnimationControlListener
void AnimationControl::removeAnimationControlListener(AnimationControlListener* listener)
{
    for (std::size_t i = 0; i < m_listeners.size(); ++i) {
        if (m_listeners[i] == listener) {
            m_listeners[i] = m_listeners.back();
            m_listeners.pop_back();
            return;
        }
    }
}

// @func 0x00A4B064 hkaAnimationControl::addAnimationControlListener
void AnimationControl::addAnimationControlListener(AnimationControlListener* listener)
{
    m_listeners.push_back(listener);
}

// @func 0x00A4AF38 hkaAnimationControl::getExtractedMotionDeltaReferenceFrame (cropped)
void DefaultAnimationControl::getExtractedMotionDeltaReferenceFrame(float deltaTime, QsTransform& deltaMotionOut,
                                                                    float cropStartAmount, float cropEndAmount) const
{
    if (!m_binding || !m_binding->animation->m_extractedMotion) {
        deltaMotionOut = QsTransform{};
        deltaMotionOut.translation = Vector4{};
        return;
    }
    float nextTime = 0.0f;
    int loops = 0;
    getFutureTime(deltaTime, nextTime, loops);
    m_binding->animation->getExtractedMotionDeltaReferenceFrame(m_localTime, nextTime, loops, deltaMotionOut,
                                                                cropStartAmount, cropEndAmount);
}

// @func 0x00A42508 ExtractedMotionAdjust::apply (frame change of extracted motion)
void ExtractedMotionAdjust::apply(const QsTransform& in, QsTransform& out) const
{
    const Vector4& t = frame.translation;
    const Vector4& s = frame.scale;
    out.translation = {t.x + s.x * in.translation.x, t.y + s.y * in.translation.y,
                       t.z + s.z * in.translation.z, t.w + s.w * in.translation.w};
    const Vector4& q = frame.rotation.vec;
    const Vector4& r = in.rotation.vec;
    const Vector4 xyz = r * q.w + q * r.w + q.cross(r);
    out.rotation.vec = {xyz.x, xyz.y, xyz.z, q.w * r.w - q.dot3(r)};
    out.scale = in.scale;
}

// @func 0x00A4C538 hkaDefaultAnimationControl::getExtractedMotionDeltaReferenceFrame
void DefaultAnimationControl::getExtractedMotionDeltaReferenceFrameCropped(float deltaTime,
                                                                           QsTransform& deltaMotionOut) const
{
    QsTransform delta;
    getExtractedMotionDeltaReferenceFrame(deltaTime, delta, m_cropStartAmountLocalTime, m_cropEndAmountLocalTime);
    if (m_overrideBinding && m_overrideBinding->motionAdjust)
        m_overrideBinding->motionAdjust->apply(delta, deltaMotionOut);
    else
        deltaMotionOut = delta;
}

} // namespace hk
