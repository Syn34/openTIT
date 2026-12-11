// hkLocalFrame / hkSimpleLocalFrame: named reference frames attached to skeleton bones
// and scene nodes (only the transform accessors are reimplemented).
#pragma once
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

class LocalFrame : public ReferencedObject {
public:
    virtual void getLocalTransform(Transform& out) const = 0;
    virtual void setLocalTransform(const Transform& t) = 0;
    // The frame's origin in its parent's space.
    void getLocalPosition(Vector4& out) const;
};

class SimpleLocalFrame : public LocalFrame {
public:
    void getLocalTransform(Transform& out) const override;
    void setLocalTransform(const Transform& t) override;

private:
    Transform m_transform;
};

} // namespace hk
