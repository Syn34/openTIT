// hkLocalFrame / hkSimpleLocalFrame: named reference frames attached to skeleton bones
// and scene nodes (only the transform accessors are reimplemented).
#pragma once
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"

#include <vector>

namespace hk {

class LocalFrame;

// hkLocalFrameCollector: receives the frames a nearby-frames query finds.
class LocalFrameCollector : public ReferencedObject {
public:
    virtual void addFrame(const LocalFrame* frame, float distance) = 0;
};

class LocalFrame : public ReferencedObject {
public:
    // Reports this frame and its descendants whose origin lies within maxDistance of
    // `target` (given in this frame's parent space).
    virtual void getNearbyFrames(const Vector4& target, float maxDistance, LocalFrameCollector& collector) const = 0;
    virtual void getLocalTransform(Transform& out) const = 0;
    virtual void setLocalTransform(const Transform& t) = 0;
    // The frame's origin in its parent's space.
    virtual void getLocalPosition(Vector4& out) const;
    // The frame's direct children (none by default).
    virtual int getNumChildFrames() const { return 0; }
    virtual LocalFrame* getChildFrame(int index) const
    {
        (void)index;
        return nullptr;
    }
    // Appends every frame below this one, depth first (each child before its own
    // descendants); null children are skipped.
    void getDescendants(std::vector<const LocalFrame*>& descendantsOut) const;
};

class SimpleLocalFrame : public LocalFrame {
public:
    void getLocalTransform(Transform& out) const override;
    void setLocalTransform(const Transform& t) override;
    // @func 0x007EE6A4 hkSimpleLocalFrame::getLocalPosition
    void getLocalPosition(Vector4& out) const override { out = m_transform.translation; }
    void getNearbyFrames(const Vector4& target, float maxDistance, LocalFrameCollector& collector) const override;
    int getNumChildFrames() const override { return int(m_children.size()); }
    LocalFrame* getChildFrame(int index) const override { return m_children[std::size_t(index)]; }

private:
    Transform m_transform;
    std::vector<LocalFrame*> m_children;   // +0x50
};

} // namespace hk
