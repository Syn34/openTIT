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
