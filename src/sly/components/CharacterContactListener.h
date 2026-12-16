// openTIT - the game's character rigid body listener (vtable 0x00B1D3E0).
//
// The PhysicsComponent constructor (0x00261FE0) hangs one of these on its
// hk::CharacterRigidBody. It is Havok's listener except that two characters
// touching each other never get the extra vertical (wall) contact points for
// steep slopes, so characters cannot be stood on as ramps nor pin each other.
#pragma once

#include "middleware/havok/hkCharacterControllers.h"

namespace sly {
namespace components {

class CharacterContactListener : public hk::CharacterRigidBodyListener {
public:
    // A fresh hkReferencedObject: reference count 1.
    CharacterContactListener();
    ~CharacterContactListener() override;

    // Slot 7: the slope pass, skipped against other characters.
    void considerCollisionEntryForSlope(physics::World* world, hk::CharacterRigidBody* character, int self,
                                        physics::SolverContact& contact) override;
};

} // namespace components
} // namespace sly
