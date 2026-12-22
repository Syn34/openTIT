// hkpWorldExtension: helper objects a world owns while they are attached (collision
// callback util, end-of-step util, ...). Each kind has a fixed id; several clients may
// share one extension, which counts its attachments and is removed with the last one.
// The port's sly::physics::World has no extension list, so the registry is kept here,
// per world.
#pragma once
#include <cstdint>

#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkWorldListeners.h"

namespace sly::physics {
class World;
} // namespace sly::physics

namespace hk {

enum : int {
    kWorldExtensionCollisionCallback = 1001,   // HK_WORLD_EXTENSION_COLLISION_CALLBACK
};

class WorldExtension : public ReferencedObject {
public:
    explicit WorldExtension(int id);
    ~WorldExtension() override = default;

    // Called when the extension joins / leaves a world.
    virtual void performAttachments(sly::physics::World* world) {}
    virtual void performDetachments(sly::physics::World* world) {}

    int id() const { return m_id; }
    sly::physics::World* world() const { return m_world; }

    void addAttachment() { ++m_attachCount; }
    // Returns the number of attachments left.
    int removeAttachment() { return --m_attachCount; }

private:
    friend void addWorldExtension(sly::physics::World* world, WorldExtension* extension);
    friend void removeWorldExtension(sly::physics::World* world, WorldExtension* extension);
    friend void forgetWorldExtensions(sly::physics::World* world);

    sly::physics::World* m_world = nullptr;
    int m_id;
    std::uint16_t m_attachCount = 0;
};

// The world's extension with this id, or null.
WorldExtension* findWorldExtension(const sly::physics::World* world, int id);
// The world takes a reference and the extension performs its attachments.
void addWorldExtension(sly::physics::World* world, WorldExtension* extension);
// Detaches and releases the extension.
void removeWorldExtension(sly::physics::World* world, WorldExtension* extension);
// The world is going: detaches and releases every extension.
void forgetWorldExtensions(sly::physics::World* world);

// hkpCollisionCallbackUtil: the extension that makes a world report collision-added /
// removed events to contact listeners. The PC world reports them anyway; the object only
// keeps the attachment bookkeeping of its clients.
class CollisionCallbackUtil : public WorldExtension, public ConstraintListener {
public:
    CollisionCallbackUtil() : WorldExtension(kWorldExtensionCollisionCallback) {}

    // Joining a world registers the util as a constraint listener and its end-of-step
    // part as a post-simulation listener; leaving undoes both.
    void performAttachments(sly::physics::World* world) override;
    void performDetachments(sly::physics::World* world) override;

    // hkpCollisionCallbackUtil::requireCollisionCallbackUtil / releaseCollisionCallbackUtil:
    // attach to (creating if needed) / detach from the world's instance.
    static void require(sly::physics::World* world);
    static void release(sly::physics::World* world);

private:
    // The place of the end-of-step part (hkEndOfStepCallbackUtil.h) in the world's lists.
    // NOTE: the port's world reports contacts directly and does not run it.
    struct EndOfStepListener : WorldPostSimulationListener {};
    EndOfStepListener m_endOfStepListener;
};

} // namespace hk
