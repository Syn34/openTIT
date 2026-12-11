// hkLocalFrame transform accessors (see hkLocalFrame.h).
#include "middleware/havok/hkLocalFrame.h"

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

} // namespace hk
