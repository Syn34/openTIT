// hkpPhantomAgent: the agent for pairs with a hkpPhantomCallbackShape. It produces no
// contacts; creating it tells the phantom shape a collidable entered, cleaning it up
// tells it the collidable left.
#pragma once
#include "middleware/havok/hkCollisionAgents.h"

namespace hk {

struct Collidable;

// hkpPhantomCallbackShape: a shape that only reports overlaps (vtable slots 0x48/0x4C).
class PhantomCallbackShape : public Shape {
public:
    static constexpr int kShapeType = 0x20;   // hkcdShapeType::PHANTOM_CALLBACK
    virtual void phantomEnterEvent(const Collidable& phantom, const Collidable& other,
                                   const CollisionInput& input) = 0;
    virtual void phantomLeaveEvent(const Collidable& phantom, const Collidable& other) = 0;
};

class PhantomAgent : public CollisionAgent {
public:
    void processCollision(const CdBody&, const CdBody&, const ProcessCollisionInput&,
                          ProcessCollisionOutput&) override {}
    // Tells each phantom shape of the pair that the other collidable left, then deletes
    // the agent.
    void cleanup(CollisionConstraintOwner& owner) override;

    // Registers (phantom callback, any) and (any, phantom callback), not flipped.
    static void registerAgent(CollisionDispatcher& dispatcher);
    // Remembers both root collidables and sends the enter events.
    static CollisionAgent* create(const CdBody& a, const CdBody& b, const CollisionInput& input, ContactMgr* mgr);

private:
    const Collidable* m_collidableA = nullptr;              // +0x0C
    const Collidable* m_collidableB = nullptr;              // +0x10
    PhantomCallbackShape* m_phantomShapeA = nullptr;        // +0x14
    PhantomCallbackShape* m_phantomShapeB = nullptr;        // +0x18
    int m_shapeTypeA = 0;                                   // +0x1C
    int m_shapeTypeB = 0;                                   // +0x20
};

} // namespace hk
