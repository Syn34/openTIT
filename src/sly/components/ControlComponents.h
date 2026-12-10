// openTIT - Control components built by code (factory types 5, 7-12): the
// player's pad controller, a vehicle controller, a radar controller and the
// three scripted controllers that drive a character through a state
// machine.
#pragma once

namespace ape::world { class ApeSplineInstance; class ApeObj; }

#include "sly/components/Components.h"
#include "sly/gameplay/StateMachine.h"

namespace sly {
namespace components {

// Description of the code-built controllers that take a value (+0x14,
// 0x18 bytes). The modules that build one on the stack each carry their own
// copy of its destructor (character 0x00B1431C, vehicles 0x00B1B990 and
// 0x00B1BBF0).
struct ControlComponentDesc : entity::ComponentDesc {
    ~ControlComponentDesc() override;
    uint32_t value = 0;              // +0x14 NOTE: the pad / player index for the pad controllers
};

// A description built by code without parameters of its own (0x14 bytes;
// character 0x00B1433C, vehicles 0x00B1B9A0).
struct CodeComponentDesc : entity::ComponentDesc {
    ~CodeComponentDesc() override;
};

// 0x0027C348: which way a stick direction points relative to `frame`:
// 0 along its z axis, 1 along x, 2 against z, 3 against x (the axis with the
// larger share wins). `moving` tells whether `magnitude` reached
// `threshold`; 0 when it did not.
uint32_t StickQuadrant(const ape::Vec3& direction, float magnitude, float threshold, const ape::Matrix34& frame,
                       bool& moving);

// Action name -> pad button bindings of a controller.
struct ActionBinding {
    uint32_t action;                 // name hash ("Jump", "Shoot", ...)
    uint32_t button;                 // pad button mask
};

// Type 5 (vtable 0x00B1C168, 0x60 bytes): the pad of a local player.
// NOTE: read as "ControlPlayer" from the element table and its 31 actions.
class ControlPlayerComponent : public ControlComponent {
public:
    explicit ControlPlayerComponent(const ControlComponentDesc* desc)
        : ControlComponent(desc), pad(desc->value) {}
    ~ControlPlayerComponent() override;
    // Slot 6: unless a time source has taken over the game clock, reads
    // the pad's left stick (also turned into a ground-plane direction seen
    // from the main view's camera) and the action buttons the player may
    // use; then the base update for the actions pressed from outside
    // (0x0027C478).
    void Update(float dt) override;
    uint32_t ButtonForAction(uint32_t action) const override;
    // Lets the player use every action again, or none (0x0027C8C8).
    void EnableAllActions(bool enable);
    // Lets the player use one action (name hash of the action table) or not
    // (0x0027C914); unknown actions are ignored.
    void EnableAction(uint32_t action, bool enable);
    // Lets the pad drive the controller or not (sequences lock it while
    // they play).
    // @func 0x0027C98C ControlPlayerComponent::SetInputEnabled
    void SetInputEnabled(bool enable) { inputLocked = !enable; }

    uint32_t pad = 0;                // 0x50
    uint32_t disabledActions = 0;    // 0x54 bit per action of the table the player may not use
    bool inputLocked = false;        // 0x58 NOTE: read by the (unported) pad update
};

// Type 7 (vtable 0x00B1C208, 0x50 bytes): a controller with no input source
// of its own (input written by others).
class ControlPassiveComponent : public ControlComponent {
public:
    explicit ControlPassiveComponent(const entity::ComponentDesc* desc) : ControlComponent(desc) {}
    ~ControlPassiveComponent() override;
};

// Type 9 (vtable 0x00B1C2D8, 0x60 bytes): the pad driving a vehicle.
class ControlVehicleComponent : public ControlComponent {
public:
    explicit ControlVehicleComponent(const ControlComponentDesc* desc)
        : ControlComponent(desc), pad(desc->value) {}
    ~ControlVehicleComponent() override;
    // Slot 6: the input cleared, then (unless a time source has taken over
    // the game clock) the pad's left stick, mapped from the square onto the
    // circle and turned into a ground-plane direction seen from the main
    // view's camera, and the vehicle actions (0x0027E508).
    void Update(float dt) override;
    uint32_t ButtonForAction(uint32_t action) const override;

    uint32_t pad = 0;                // 0x50
};

// Type 11 (vtable 0x00B1C3A8, 0x60 bytes): a pad controller whose only
// action is the radar.
class ControlRadarComponent : public ControlComponent {
public:
    explicit ControlRadarComponent(const ControlComponentDesc* desc)
        : ControlComponent(desc), pad(desc->value) {}
    ~ControlRadarComponent() override;
    // Slot 6: like the vehicle controller, with the radar action only
    // (0x0027FCB8).
    void Update(float dt) override;
    uint32_t ButtonForAction(uint32_t action) const override;

    uint32_t pad = 0;                // 0x50
};

// Base of the scripted controllers: a control component with a state
// machine (+0x50; a second base class on the console) whose messages go to
// slot 17.
class ControlScriptedComponent : public ControlComponent {
public:
    ControlScriptedComponent(const entity::ComponentDesc* desc, uint16_t layers, uint32_t dataSize)
        : ControlComponent(desc), machine(this, layers, dataSize) {}
    using Message = gameplay::StateMachine::Message;
    // Slot 17 (+0x44): a message of the state machine.
    virtual bool OnStateMessage(const Message& message) { (void)message; return true; }

    // The state machine part: forwards every message to the component.
    class Machine : public gameplay::StateMachine {
    public:
        Machine(ControlScriptedComponent* owner, uint16_t layers, uint32_t dataSize)
            : gameplay::StateMachine(layers, dataSize, 0), component(owner) {}
        bool OnMessage(const Message& message) override { return component->OnStateMessage(message); }
        ControlScriptedComponent* component;
    };
    Machine machine;                 // 0x50

    // State data of layer 0 while following a spline (state 2 of the A and
    // B controllers), filled by whoever starts the state. NOTE: the console
    // keeps 32-bit fields (spline +0x00, parameter +0x04, magnitude +0x08,
    // direction +0x0C).
    struct SplineFollowState {
        ape::world::ApeSplineInstance* spline;
        float param;
        float magnitude;        // input magnitude while following
        int32_t direction;      // < 0: towards the spline's start
    };

protected:
    // The state a message is about: the new state of an enter message of
    // layer 0, else layer 0's current state. Update messages clear the input
    // first; they stop when the owner has no health left.
    int MessageState(const Message& message, bool* ownerDead);
    // The spline-follow state's update (both controllers carry their own
    // copy): the input points along the ground towards the point the owner
    // reaches on the spline this frame at its speed; at the spline's end the
    // state goes back to 0 (false).
    bool FollowSpline(const Message& message);
    // The jump states' launch (A and B state 3): ballistic arc onto `to`,
    // jump clip, owner in its jump state (extra bits for its jump flags).
    void LaunchOwnerTo(const ape::Vec3& to, uint32_t extraJumpFlags);
    // The jump states' end: body velocities cleared, back to state 0 (false).
    bool FinishJump();
};

// Type 8 (vtable 0x00B1C258, state machine 0x00B1C2A8, 0x70 bytes; two
// layers of 0x30 bytes of state data).
class ControlScriptedA : public ControlScriptedComponent {
public:
    explicit ControlScriptedA(const entity::ComponentDesc* desc) : ControlScriptedComponent(desc, 2, 0x30) {}
    ~ControlScriptedA() override;
    // @func 0x0076380C ControlScriptedA::Update
    void Update(float dt) override { machine.Update(dt); }
    bool OnStateMessage(const Message& message) override;

private:
public:
    // State data of layer 0 while walking to a point (state 1), filled by
    // whoever starts the state. NOTE: 32-bit fields on the console.
    struct MoveToState {
        ape::world::ApeObj* target;   // +0x00 walks to its local position
        float magnitude;              // +0x04 input magnitude while walking
        bool run;                     // +0x08 holds action 3 while walking
        uint8_t pad09[3];
        float lastDistance;           // +0x0C distance of the previous frame (0: none)
        bool restoreOwner;            // +0x10 on arrival: components and body back on, control handed back
        bool toAI;                    // +0x11 ... to the AI controller (else the controller in charge)
    };

private:
    // Walks the owner to the target point on the ground plane; it arrives
    // within a quarter metre, within this frame's step, or when it starts
    // moving away inside the last metre: the input stops, the owner is
    // optionally restored, and the state goes back to 0 (false) (0x0027DEA8).
    bool State1(const Message& message);
public:
    // State data of layer 0 while jumping to a point (state 3) or climbing
    // a spline to a point (state 4). NOTE: 32-bit fields on the console
    // (target +0x00, start/goal parameters +0x04/+0x08, flag +0x21).
    struct JumpToState {
        ape::world::ApeObj* target;   // lands on / climbs to its local position
        float startParam;             // state 4: owner's spline parameter on entry
        float goalParam;              // state 4: parameter closest to the target
        bool jumpFlag;                // state 3: copied into bit 20 of the owner's jump flags
    };
private:
    // Follows the spline of the state data at the owner's speed (0x0027DB68).
    bool State2(const Message& message);
    // Launches the owner on a ballistic jump onto the target (horizontal
    // speed ControlExt.JumpVel), puts it in its jump state and waits for it
    // to land or catch something; the body's velocities are then cleared
    // and the state goes back to 0 (0x0027D6E8).
    bool State3(const Message& message);
    // While the owner rides a spline (its state 3), pushes the stick up or
    // down the spline until the owner's parameter passes the one closest to
    // the target (kept clear of the ends by half the owner's collision
    // height on rope/pole splines); otherwise or then back to 0 (0x0027D340).
    bool State4(const Message& message);
};

// Type 10 (vtable 0x00B1C328, state machine 0x00B1C378, 0x70 bytes; two
// layers of 0x20 bytes of state data).
class ControlScriptedB : public ControlScriptedComponent {
public:
    explicit ControlScriptedB(const entity::ComponentDesc* desc) : ControlScriptedComponent(desc, 2, 0x20) {}
    ~ControlScriptedB() override;
    // @func 0x00763A6C ControlScriptedB::Update
    void Update(float dt) override { machine.Update(dt); }
    bool OnStateMessage(const Message& message) override;

private:
    // Drives the owning wheeled vehicle (type bit 75) to the target point of
    // the state data (ControlScriptedA::MoveToState, of which the target,
    // last distance and restore flag are used): full throttle (action 1),
    // steering toward the point (proportional while nearly facing it, then
    // limited by the turn the wheelbase allows at the current speed and the
    // speed-dependent steering limit); arrival as for the A controller, the
    // pad is handed back when the restore flag is set (0x0027F630).
    bool State1(const Message& message);
    // Follows a spline like the A controller's state 2 (0x0027F2C0).
    bool State2(const Message& message);
    // Jumps onto the target like the A controller's state 3 (no extra jump
    // flag, done only once the owner is back on its feet) (0x0027EE70).
    bool State3(const Message& message);
};

// Type 12 (vtable 0x00B1C3F8, state machine 0x00B1C444, no layers): updates
// like a plain controller; its state machine ignores every message.
class ControlScriptedC : public ControlScriptedComponent {
public:
    explicit ControlScriptedC(const entity::ComponentDesc* desc) : ControlScriptedComponent(desc, 0, 0) {}
    ~ControlScriptedC() override;
    // Slot 17 is the shared "true" stub (0x007435B8).
    bool OnStateMessage(const Message&) override { return true; }
};

} // namespace components
} // namespace sly
