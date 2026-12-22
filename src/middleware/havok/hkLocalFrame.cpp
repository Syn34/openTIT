// hkLocalFrame transform accessors (see hkLocalFrame.h).
#include "middleware/havok/hkLocalFrame.h"

#include <cmath>

namespace hk {

// @func 0x007EE394 hkLocalFrame::getLocalPosition
void LocalFrame::getLocalPosition(Vector4& out) const
{
    Transform t;
    getLocalTransform(t);
    out = t.translation;
}

// @func 0x007EE3F0 hkSimpleLocalFrame::getLocalTransform
void SimpleLocalFrame::getLocalTransform(Transform& out) const { out = m_transform; }

// @func 0x007EE880 hkSimpleLocalFrame::setLocalTransform
void SimpleLocalFrame::setLocalTransform(const Transform& t) { m_transform = t; }

// @func 0x007EE6B8 hkSimpleLocalFrame::getNearbyFrames
void SimpleLocalFrame::getNearbyFrames(const Vector4& target, float maxDistance, LocalFrameCollector& collector) const
{
    const Vector4 offset = target - m_transform.translation;
    const float distance = std::sqrt(offset.dot3(offset));
    if (distance <= maxDistance)
        collector.addFrame(this, distance);
    if (m_children.empty())
        return;
    // The children are placed in this frame's space.
    const Vector4 localTarget = transformedInversePos(m_transform, target);
    for (const LocalFrame* child : m_children)
        child->getNearbyFrames(localTarget, maxDistance, collector);
}

// @func 0x007EE490 hkLocalFrame::getDescendants
void LocalFrame::getDescendants(std::vector<const LocalFrame*>& descendantsOut) const
{
    for (int i = 0; i < getNumChildFrames(); ++i) {
        const LocalFrame* child = getChildFrame(i);
        if (!child)
            continue;
        descendantsOut.push_back(child);
        child->getDescendants(descendantsOut);
    }
}

} // namespace hk
