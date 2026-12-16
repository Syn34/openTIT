// openTIT - the game's character rigid body listener (0x00765DD0-0x00765E94).
#include "sly/components/CharacterContactListener.h"

#include "sly/physics/PhysicsWorld.h"

namespace sly {
namespace components {

// @func 0x00765E7C CharacterContactListener::CharacterContactListener
CharacterContactListener::CharacterContactListener() = default;

// @func 0x0075DC14 CharacterContactListener::~CharacterContactListener
// @func 0x00765E94 CharacterContactListener::~CharacterContactListener (deleting)
CharacterContactListener::~CharacterContactListener() = default;

// @func 0x00765DD0 CharacterContactListener::considerCollisionEntryForSlope
// The console checks the partner's motion type for MOTION_CHARACTER; in the port a
// character's body carries the character rigid body property.
void CharacterContactListener::considerCollisionEntryForSlope(physics::World* world,
                                                               hk::CharacterRigidBody* character, int self,
                                                               physics::SolverContact& contact)
{
    const physics::Body* other = contact.bodies[1 - self];
    if (other && other->HasProperty(hk::kPropertyCharacterRigidBody))
        return;
    hk::CharacterRigidBodyListener::considerCollisionEntryForSlope(world, character, self, contact);
}

} // namespace components
} // namespace sly
