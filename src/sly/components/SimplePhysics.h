// openTIT - <SimplePhysics> component (type 0x1F, vtable 0x00B1CF80, 0x60
// bytes): a capsule character proxy (radius, height, mass from the
// description) that keeps the owner out of the world geometry.
//
// The constructor (0x00256FD0) builds the capsule shape phantom and the
// hk::CharacterProxy around it.
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"

namespace hk { class CharacterProxy; }
namespace sly { namespace physics { class World; class Phantom; } }

namespace sly {
namespace components {

class SimplePhysicsComponent : public entity::EntityComponent {
public:
    explicit SimplePhysicsComponent(const SimplePhysicsComponentDesc* desc);
    ~SimplePhysicsComponent() override;
    // Slot 4: puts the proxy's phantom in the physics world or takes it out
    // to match the enabled bit.
    void ResetState() override;
    // Slot 6: while in the world, moves the proxy (and its phantom) to the
    // owner's transform.
    void Update(float dt) override;
    // Slots 7 and 8: nothing.
    void PostUpdate(float dt) override;
    void RenderInstance() override;
    // 0x002BC1E0: the capsule's centre relative to the owner (half its
    // height up).
    ape::Vec3 CenterOffset() const;

    enum Flags : uint32_t {
        kFlag_InWorld = 0x80000000u,      // the phantom is in the physics world
        kFlag_Enabled = 0x40000000u,      // "startEnabled"
    };

    physics::World* world = nullptr;      // 0x18 the level's physics world
    hk::CharacterProxy* proxy = nullptr;  // 0x1C
    uint32_t flags = 0;                   // 0x20 Flags
    ape::Vec3 position{};                 // 0x30 owner position at the last update
    float radius = 0.5f;                  // 0x50
    float height = 1.0f;                  // 0x54
    float mass = 0.0f;                    // 0x58
};

} // namespace components
} // namespace sly
