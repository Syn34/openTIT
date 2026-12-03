// openTIT - <BallRoll> component (type 0x2D, vtable 0x00B1D1E0, 0x50 bytes;
// constructor 0x00252258, members 0x002D0BA0-0x002D2F3C): the character
// balances on a rolling ball ("Entity.Character.Move.Special.Ball.*").
//
// While active the component owns a dynamic sphere body ("<owner>_ball")
// that the stick spins (torque or a target rolling speed, see the Mode
// tuning), plays the ball walk/run clips on the owner by the direction the
// ball rolls relative to the character, keeps a rolling sound going and
// poses the ball bone (and an optional ball entity) from the body. Hits on
// entities send them an impact; the ball drops out when the character
// leaves it. The contact listener interface sits at +0x18 (vtable
// 0x00B1D230).
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityInterfaces.h"

#include "ape/math/ApeMath.h"

namespace sly {
namespace audio { struct SoundName; }
namespace objects { struct PhysicsBody; }
namespace components {

class BallRollComponent : public entity::EntityComponent, public entity::EntityInterface17C {
public:
    explicit BallRollComponent(const BallRollComponentDesc* desc);
    ~BallRollComponent() override;

    // Slot 4: the ball goes away.
    void ResetState() override;
    // Slot 6: steering, heading, clips and the rolling sound.
    void Update(float dt) override;
    // Slot 7: drops the ball when the character is no longer over it, else
    // places the ball entity and queues the bone pose.
    void PostUpdate(float dt) override;
    // Slot 16 (interface slot 5): a contact point of the ball appeared
    // (impact on entities, impact sound, contact bookkeeping).
    virtual void OnContactPointAdded(const void* event);
    // Slot 17 (interface slot 6): a contact point went away.
    virtual void OnContactPointRemoved(const void* event);

    void Interface17CSlot5(const void* event) override { OnContactPointAdded(event); }
    void Interface17CSlot6(const void* event) override { OnContactPointRemoved(event); }

    // Puts the ball under the character (body in the world at the owner's
    // position, facing its heading) or takes it away (0x002D0BA0).
    void SetActive(bool on);
    bool IsActive() const { return active; }
    // Heading of the ball's motion, smoothed (radians about y).
    float Heading() const { return smoothedHeading; }
    // 0x002D2660: where the riding character goes: turned to the smoothed
    // heading, standing on top of the ball (body position raised by the
    // radius) with Entity.Character.Move.Special.Ball.CharOffset applied and
    // its physics component's offset taken out.
    ape::Matrix34 RiderFrame() const;

    // Clip direction indices (the ball clip table 0x00AD56A4).
    enum Direction : uint8_t {
        kDir_Idle = 0,
        kDir_Walk = 1,   // + 0..3: front, back, left, right
        kDir_Run  = 5,   // + 0..3
    };

    bool active = false;                    // 0x1C bit 15
    bool grow = false;                      // 0x1C bit 14 (description)
    uint8_t animDirection = kDir_Idle;      // 0x1C bits 10-13
    uint8_t contactCount = 0;               // 0x1C bits 2-9 contact points touching the ball
    int16_t bone = -1;                      // 0x1E ball bone of the owner, -1 for none
    objects::PhysicsBody* body = nullptr;   // 0x20
    entity::Entity* ball = nullptr;         // 0x24 entity showing the ball (optional)
    float radius = 0.0f;                    // 0x28
    float refRadius = 0.0f;                 // 0x2C radius the ball geometry was built for
    float heading = 0.0f;                   // 0x30 direction of the ball's motion
    float smoothedHeading = 0.0f;           // 0x34
    float animTimer = 0.0f;                 // 0x38 time since the clip changed
    audio::SoundName* impactSound = nullptr;   // 0x3C
    audio::SoundName* rollSound = nullptr;     // 0x40
    uint32_t rollVoice = 0;                 // 0x44
    objects::PhysicsBody* contactBody = nullptr;   // 0x48 body the ball last touched
    uint8_t surfaceMaterial = 0;            // 0x4C its surface material

private:
    // World callback (0x002D2900 / 0x002D2190): poses the ball bone of the
    // owner's skeleton from the body.
    static void PoseCallback(void* unused, BallRollComponent* component);
    void PoseBone();
    void StopRollSound();
};

} // namespace components
} // namespace sly
