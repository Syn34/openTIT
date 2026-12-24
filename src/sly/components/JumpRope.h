// openTIT - <JumpRope> component (type 0x21, vtable 0x00B1CB48 + the
// listener interface 0x00B1CB94 at +0x18; 0x90 bytes; constructor
// 0x00256684, code 0x002AF294-0x002B0654).
//
// Makes a spline entity into a rope that sags under whoever stands on it:
// the rope's look is a chain of copies of a piece of geometry, one per
// spline segment; an anchor entity sits on every inner control point. An
// anchor that is stepped on (message "SplineAttach" from it) becomes the rider:
// its point bounces on a damped spring under gravity and the rest of the
// rope runs straight from the end points to it.
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/components/ComponentHooks.h"
#include "sly/entity/Entity.h"
#include "sly/game/GameMessages.h"
#include "ape/memory/ApeTArray.h"

namespace ape::world { class ApeObj; }

namespace sly {
namespace components {

class JumpRopeComponent : public entity::EntityComponent {
public:
    explicit JumpRopeComponent(const JumpRopeComponentDesc* desc);
    ~JumpRopeComponent() override;
    // Slot 4: releases the rope pieces and the anchors (0x002AF294).
    void ResetState() override;
    // Slot 5: nothing to do (0x002B0458).
    void OnOwnerSpawned(entity::Entity* owner) override;
    // Slot 6: the anchors on the first update, the rider's bounce, then the
    // pieces along the segments (0x002AF610).
    void Update(float dt) override;
    // Slot 16 (listener interface slot 2): an anchor was stepped on
    // ("SplineAttach") or the rider left ("SplineDetach").
    virtual void OnListenerMessage(const ListenerMessage& msg);
    // `anchor` is stepped on at `velocity`: it becomes the rider; its point
    // springs back to where the anchor is now (0x002B0480).
    void OnSteppedOn(entity::Entity* anchor, const ape::Vec3& velocity);

    // Listener interface at +0x18 (vtable 0x00B1CB94).
    struct Listener : GameEventListener {
        void OnGameMessage(const entity::EntityMessage& msg) override;
        JumpRopeComponent* outer = nullptr;
    } listener;                                       // 0x18
    ape::ApeTArray<ape::world::ApeObj*> pieces{4};    // 0x20 one per segment
    ape::ApeTArray<entity::Entity*> anchors{4};       // 0x34 one per inner point
    float pieceLength = 1.0f;                         // 0x48 length of the piece geometry
    entity::Entity* rider = nullptr;                  // 0x4C the anchor stepped on
    ape::Vec3 velocity{};                             // 0x50 of the rider's point
    ape::Vec3 rest{};                                 // 0x60 where the rider's point springs to (spline space)
    float mass = 10.0f;                               // 0x70
    float damping = 3.0f;                             // 0x74
    float stiffness = 80.0f;                          // 0x78
    uint32_t anchorDef = 0;                           // 0x7C definition of the anchors
    bool started = false;                             // 0x80 anchors spawned
};

} // namespace components
} // namespace sly
