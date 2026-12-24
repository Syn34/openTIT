// openTIT - <WallClimb> component (type 0x2C, vtable 0x00B1D158 + contact
// listener 0x00B1D1A8, 0x180 bytes; constructor 0x00252980, members
// 0x002CC7F8-0x002D02E0).
//
// Lets a character climb walls: it listens to the contacts of the
// character's rigid body (owner component 0, the physics component) and
// records, each step, in which of eight stick directions (and four
// quadrants) a wall touches the character. Two phantoms sit in the physics
// world with the character's filter word: a sphere of the description's
// radius and a box around the character's shape. The character's climb
// states drive the rest (target, grab and slide queries, 0x002CCFF0..).
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityInterfaces.h"

#include <vector>

namespace sly {
namespace components {

class WallClimbComponent : public entity::EntityComponent, public entity::EntityInterface17C {
public:
    // The description's values (angles in radians), no target, and the two
    // phantoms in the physics world (0x00252980).
    explicit WallClimbComponent(const WallClimbComponentDesc* desc);
    // Stops listening, takes the phantoms out of the world and lets the
    // target go (0x002CC960).
    ~WallClimbComponent() override;

    // Slot 4: no grab timer, listening stops, the target goes (0x002CCD94).
    void ResetState() override;
    // Slot 6: keeps the character's body awake while listening, counts the
    // grab timer down and clears the contact directions (0x002CCCA8).
    void Update(float dt) override;
    // Slot 16 (and listener slot 0): a contact of the character's body that
    // is roughly sideways marks its stick direction and quadrant (0x002CFC08).
    virtual void OnBodyContact(const void* event);
    // Slot 17 (and listener slot 5): a new contact with one of the
    // ignored entities is disabled (0x002CFF18).
    virtual void OnBodyContactAdded(const void* event);
    void OnStep(const void* event) override { OnBodyContact(event); }
    void Interface17CSlot5(const void* event) override { OnBodyContactAdded(event); }

    // The entity being climbed (one reference held) (0x002CC7F8).
    void SetTarget(entity::Entity* target);
    // Listens to the character's body contacts or stops (0x002CC884).
    void SetListening(bool listen);
    // Rumble on the owner's pad when the owner is a player character
    // (0x002CF4A0).
    void Rumble(float strength, float duration);
    // While sliding down a wall: sweeps the character's body down by
    // max(0.5, 2 * vertical speed * dt) and crushes every impact-taking
    // entity it meets (a category 1 hit of 100000 damage), adding it to the
    // ignored list so it is hit once, with a rumble (0x002CF5C0).
    void PushSlideContacts(float dt);

    // Stick direction of a 2D vector: 0 (0, -1), then every 45 degrees
    // anticlockwise to 7; -1 when shorter than the low stick threshold
    // (0x002CDA40).
    static int StickOctant(const float v[2]);
    // Quadrant of a 2D vector: 0 (y < 0), 2 (+x), 4 (+y), 6 (-x); -1 when
    // its squared length is under 0.1 (0x002CDC88).
    static int Quadrant(const float v[2]);
    // Intersection of the 2D segments a0-a1 and b0-b1 (point written to
    // `out` when given); false for parallel or disjoint segments (0x002CCE90).
    static bool SegmentsIntersect(const float a0[2], const float a1[2], const float b0[2], const float b1[2],
                                  float* out);

    // Looks for a climbable wall ahead of a character standing at `position`:
    // two sphere sweeps (0.3 to either side) along the owner's forward axis
    // over the grab (`grab`) or maximum reach must both touch a climbable,
    // roughly vertical surface facing the character; the wall line through
    // the two touch points must face the character within the horizontal
    // angle and cross the forward line. `outPoint` receives the crossing (at
    // the contact reference height), `outNormal` the wall normal; `outLedge`
    // is set when a touched body carries property "ClimbableAttach" and
    // `outSurface` receives the body's surface material (0x002CCFF0).
    bool FindWall(const ape::Vec3& position, bool grab, ape::Vec3* outPoint, ape::Vec3* outNormal,
                  bool* outLedge, uint8_t* outSurface);
    // FindWall from the owner's position (0x002CD91C).
    bool FindWallAhead(bool grab, ape::Vec3* outPoint, ape::Vec3* outNormal, bool* outLedge,
                       uint8_t* outSurface);
    // Whether a body marked climbable overlaps the box around a 30-degree,
    // 8-long fan in front of the owner (0x002D02E0).
    bool WallInReach() const;
    // While the owner climbs (layer 0 state 7): finds the wall again from
    // the owner's position and turns climbFrame's z axis toward the wall (at
    // most pi * dt), its origin offset30.z + 0.1 off the wall plane; the
    // ledge flag and surface of the wall land in wallLedge / wallSurface (0x002CEF30).
    bool RefreshClimbFrame(float dt);
    // Looks sideways for more wall in the direction of quadrant `side` (0 up,
    // 1 -x, 2 down, 3 +x of the owner's frame). A ray that way from the
    // contact reference (offset30.y above the owner's origin) shortens
    // `maxDistance` to the first body it meets; then FindWall (grab reach)
    // is tried from the owner's origin moved along by every 0.5 from
    // `firstStep` on, and three hits found the wall. `outPoint` (moved back
    // down by offset30.y) and `outNormal` are those of the last hit
    // (0x002CDD68).
    bool FindCornerWall(int side, float firstStep, float maxDistance, ape::Vec3* outPoint, ape::Vec3* outNormal);
    // Which quadrants (0 up, 1 left, 2 down, 3 right, see
    // Character::ApplyClimbRootMotion) have climbable wall ahead: a ray
    // along the owner's forward axis (maximum reach + offset30.z) from the
    // contact reference moved offset30.y up / down or offset30.x to either
    // side must hit a body with the climbable property (0x002CE360).
    void ProbeOpenDirections(bool open[4]);
    // A ray from half a unit above the owner down `depth` (the character
    // body's filter word) hits a body owned by something (0x002CEB80).
    bool GroundBelow(float depth);

    float grabAngleH = 0.0f;             // 0x1C
    float grabDistance = 0.0f;           // 0x20
    float maxAngleV = 0.0f;              // 0x24
    float maxAngleH = 0.0f;              // 0x28
    float maxDistance = 0.0f;            // 0x2C
    float stickThreshold = 0.0f;         // 0x30
    ape::Vec3 offset30{};                // 0x40 (y: height of the contact reference above the origin)
    ape::Vec3 offset40{};                // 0x50
    float value50 = 0.0f;                // 0x60
    float value54 = 0.0f;                // 0x64
    float value58 = 0.0f;                // 0x68
    float value60 = 0.0f;                // 0x6C
    float radius = 0.0f;                 // 0x70 sphere phantom radius
    void* spherePhantom = nullptr;       // 0x74
    void* boxPhantom = nullptr;          // 0x78
    ape::Matrix34 climbFrame{};          // 0x80..0xBF the wall frame the character climbs in
    uint32_t field_100 = 0;              // 0x100
    ape::Vec3 field_110{};               // 0x110
    ape::Vec3 field_120{};               // 0x120
    ape::Vec3 field_130{};               // 0x130
    ape::Vec3 field_140{};               // 0x140
    bool wallLedge = false;              // 0x159 the climbed wall is a ledge (FindWall outLedge)
    uint8_t wallSurface = 0;             // 0x15A its surface material
    float grabTimer = -1.0f;             // 0x15C counts down while >= 0
    std::vector<entity::Entity*> ignored;   // 0x160 entities whose new contacts are disabled
    bool octantContacts[8] = {};         // 0x16C this step's walls by stick direction
    bool quadrantContacts[4] = {};       // 0x174 and by quadrant
    // PC: the ones the character model made in this frame's move. It moves the body before Update, where
    // the console's world does it after.
    bool octantMoveContacts[8] = {};
    bool quadrantMoveContacts[4] = {};
    bool listening = false;              // 0x178
    entity::Entity* target = nullptr;    // 0x17C

private:
    // The character's rigid body (null without one).
    void* CharacterBody() const;
};

} // namespace components
} // namespace sly
