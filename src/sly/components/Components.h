// openTIT - Entity components built from component descriptions.
//
// Every component derives from entity::EntityComponent (console vtable
// 0x00B1BE30). The base part copies the description's name, owner and type
// and enters the component in the live component registry (0x01056F1C,
// name hash -> component); the destructor takes it out again and drops it
// from the entity update list.
//
// The component factory (0x002635E8, a switch over the description type)
// is in ComponentFactory.cpp; the classes below are the simple component kinds.
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"

#include "ape/container/ApeTSortedMap.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace sly::anim { class AnimController; }

namespace ape::world { class ApeSplineInstance; class ApeObj; }

namespace sly {
namespace components {

using entity::EntityComponent;

// Live components by name hash, in creation order (0x01056F1C, capacity 0x100).
std::vector<std::pair<uint32_t, EntityComponent*>>& LiveComponents();
// Anim maps by name (0x0105AE30, capacity 0x20), filled by the anim map
// loader. NOTE: the value type is the anim system's map object.
ape::ApeTSortedMap<void*>& AnimMaps();

// Common base of the control components (vtable 0x00B1C118): the input
// state the controller fills in each frame.
class ControlComponent : public EntityComponent {
public:
    explicit ControlComponent(const ComponentDesc* desc) : EntityComponent(desc) {}
    ~ControlComponent() override;

    void* DataBlockA() override;
    void* DataBlockB() override;
    // Clears the input record.
    void ResetState() override;
    // Slot 6: actions pressed since the last update become "pressed" (just
    // went down) or stay "held" in the two-bit action states.
    void Update(float dt) override;
    // Slot 16 (+0x40): pad button mask an action (name hash) is bound to; 0
    // when the controller has no such action.
    virtual uint32_t ButtonForAction(uint32_t action) const;

    // The controller's input record (0x30 bytes at +0x20).
    struct Input {
        ape::Vec3 stick{};           // +0x20 left stick (x, 0, y)
        ape::Vec3 move{};            // +0x30 NOTE: the stick turned into world space
        float magnitude = 0.0f;      // +0x40 stick deflection, at most 1
        uint32_t actions[2] = {};    // +0x44 two bits per action (16 per word)
        uint32_t pad = 0;            // +0x4C

        // Bit 0 of an action's pair: the action is held.
        // @func 0x0074BFB0 ControlComponent::Input::IsHeld
        bool IsHeld(uint32_t action) const { return ((actions[action >> 4] >> ((action & 15) * 2)) & 1u) != 0; }
        // Bit 1: the action went down this frame.
        // @func 0x0074BC58 ControlComponent::Input::WentDown
        bool WentDown(uint32_t action) const { return ((actions[action >> 4] >> ((action & 15) * 2)) & 2u) != 0; }
    };
    uint32_t pressed = 0;            // 0x18 bit per action pressed since the last update
    uint32_t field_1C = 0;           // 0x1C
    Input input;                     // 0x20
};

// <ControlAI> (type 6, vtable 0x00B1C1B8, 0x60 bytes): input produced by the
// owner's AI brain.
class ControlAIComponent : public ControlComponent {
public:
    explicit ControlAIComponent(const ControlAIComponentDesc* desc);
    ~ControlAIComponent() override;
    void OnOwnerSpawned(entity::Entity* owner) override;
    void Update(float dt) override;

    uint32_t behavior = 0;           // 0x50 from the description
    void* brain = nullptr;           // 0x54 the owner's AI object (entity +0xF4)
};

// Type 0x23 control component (vtable 0x00B1C518, 0xC0 bytes). NOTE: read
// as the "ControlExt" controller (an externally driven character: the
// element name table points "ControlExt" at no real parser and the
// EntityComp.ControlExt.* tuning belongs to the same module); its input
// block is three 16-byte vectors.
class ControlExtComponent : public ControlComponent {
public:
    explicit ControlExtComponent(const ComponentDesc* desc);
    ~ControlExtComponent() override;
    void OnOwnerSpawned(entity::Entity* owner) override;
    // Slot 6: unless the owner is dead, a spring (stiffness field_AC,
    // damping field_A8, mass field_B0) pulls the owner towards the weighted
    // mean of the player (within field_90, weight field_94 at the centre),
    // its point on the path spline at `pathTime` (weight field_A0) and the
    // midpoint of its two neighbours (weight field_98, not normalised); the
    // path time follows the neighbours, or runs back / forward without
    // them (0x00283888).
    void Update(float dt) override;

    ape::world::ApeSplineInstance* path = nullptr;   // 0x50 NOTE: set from outside
    uint32_t field_54 = 0;           // 0x54
    ape::Vec3 vec60 = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x60
    uint32_t field_70[3] = {};       // 0x70
    float field_7C = 1.0f;           // 0x7C
    ape::Vec3 velocity = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x80
    float field_90 = 10.0f;          // 0x90
    float field_94 = 5.0f;           // 0x94
    float field_98 = 1.0f;           // 0x98
    float field_9C = 1.0f;           // 0x9C
    float field_A0 = 15.0f;          // 0xA0
    float pathTime = 0.0f;           // 0xA4 0..1 along the path
    float field_A8 = 10.0f;          // 0xA8
    float field_AC = 200.0f;         // 0xAC
    float field_B0 = 10.0f;          // 0xB0
    entity::Entity* neighbourA = nullptr;   // 0xB4 NOTE: set from outside
    entity::Entity* neighbourB = nullptr;   // 0xB8
    bool flagBC = false;             // 0xBC bit 31
};

// <AnimMap> (type 0x0E, vtable 0x00B1C628, 0x28 bytes).
class AnimMapComponent : public EntityComponent {
public:
    explicit AnimMapComponent(const AnimMapComponentDesc* desc);
    ~AnimMapComponent() override;
    // Slot 4: nothing to reset.
    // @func 0x00288970 AnimMapComponent::ResetState
    void ResetState() override {}
    // 0x00288974: the clip the map gives `name` in the component's anim set
    // (else in the map's first set); a motion with several clips and random
    // find picks one with the game generator. Null when there is none.
    void* FindClip(uint32_t name) const;

    void* map = nullptr;             // 0x18 anim map registered under the description's map name
    uint32_t animSet = 0;            // 0x1C
    void* tree = nullptr;            // 0x20 anim tree (0x003482B0)
    void* blendMap = nullptr;        // 0x24 blend map (0x00348650)
};

struct JointTwoSolverDef;
struct JointThreeSolverDef;
struct FootSolverDef;
struct LookAtSolverDef;

// <IK> (type 0x11, vtable 0x00B1C7E0, 0x68 bytes): the solvers named by
// the description, resolved in the IK solver registries.
class IKComponent : public EntityComponent {
public:
    explicit IKComponent(const IKComponentDesc* desc);
    ~IKComponent() override;
    // Slot 4: nothing to reset.
    // @func 0x00293934 IKComponent::ResetState
    void ResetState() override {}
    void Update(float dt) override;
    // 0x0029394C: true without an animation controller, else when the
    // controller's flags 0x20 and 0x40 are both set. NOTE: name assumed (the
    // character code asks it before handing the IK work to the component).
    bool CanSolve() const;
    // Registers the described solvers with the owner's animation controller
    // (after the controller changed).
    void RefreshSolvers();

    // The head looks at an entity (0x00293938).
    // @func 0x00293938 IKComponent::HasLookAtTarget
    bool HasLookAtTarget() const { return lookAtTarget != nullptr; }
    // Aims the look-at of `controller` at `target` (none: blend out).
    void AnimLookAtSet(anim::AnimController* controller, entity::Entity* target);

    JointTwoSolverDef* jointTwo[8] = {};       // 0x18
    JointThreeSolverDef* jointThree[8] = {};   // 0x38
    FootSolverDef* foot[2] = {};               // 0x58
    LookAtSolverDef* lookAt = nullptr;         // 0x60
    entity::Entity* lookAtTarget = nullptr;    // 0x64 entity the head looks at
};

// <RadarBlip> (type 0x19, vtable 0x00B1C930, 0x1C bytes).
class RadarBlipComponent : public EntityComponent {
public:
    explicit RadarBlipComponent(const RadarBlipComponentDesc* desc);
    ~RadarBlipComponent() override;
    void Update(float dt) override;

    uint32_t blipType = 0;           // 0x18
};

// Vortex (type 0x27, vtable 0x00B1CBB8, 0x20 bytes).
class VortexComponent : public EntityComponent {
public:
    explicit VortexComponent(const VortexComponentDesc* desc);
    ~VortexComponent() override;
    void Update(float dt) override;

    float radius = 0.0f;             // 0x18
    float strength = 0.0f;           // 0x1C
};

// <Scoring> (type 0x28, vtable 0x00B1CC80, 0x40 bytes).
class ScoringComponent : public EntityComponent {
public:
    explicit ScoringComponent(const ScoringComponentDesc* desc);
    ~ScoringComponent() override;
    void Update(float dt) override;
    // Pops up a "Scoring<n>" copy of the score HUD element over the owner
    // showing `points` (times `multiplier` when above 1); the element then
    // springs towards `endPos` (stiffness `speed`, damping `damp`) after a
    // kick of `startVel` in a random direction plus sideways to its path.
    // Only in levels with level flag bit 20.
    void ShowScore(int points, uint32_t multiplier);

    float score = 0.0f;              // 0x18
    ape::Vec3 endPos = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x20
    float startVel = 0.0f;           // 0x30
    float damp = 0.0f;               // 0x34
    float speed = 0.0f;              // 0x38
    bool triggered = false;          // 0x3C NOTE: role assumed
};

// <Mover> (type 0x1D, vtable 0x00B1CED0, 0xC0 bytes): moves the owner
// through up to eight points, pausing a random time at each.
class MoverComponent : public EntityComponent {
public:
    explicit MoverComponent(const MoverComponentDesc* desc);
    ~MoverComponent() override;
    // Message "AdvanceMover": on to the next point (wrapping around on a looping
    // path, stopping at the last one going forward) after a new random pause.
    void Advance();
    // Slot 6: after the pause, the owner moves towards the current point at
    // `speed` (keeping its rotation); on arrival it is put on the point and,
    // with flag30, goes on to the next one (0x002BA230).
    void Update(float dt) override;

    static constexpr int kMaxPoints = 8;
    uint32_t pathType = 0;           // 0x18
    uint32_t motionType = 0;         // 0x1C
    float speed = 0.0f;              // 0x20
    float pauseDelayMin = 0.0f;      // 0x24
    float pauseDelayMax = 0.0f;      // 0x28
    float pauseTimer = 0.0f;         // 0x2C
    bool flag30 = false;             // 0x30
    bool flag31 = false;             // 0x31
    int32_t pointCount = 0;          // 0x34
    int32_t current = -1;            // 0x38 point being approached (-1 = none)
    ape::Vec3 points[kMaxPoints] = {};   // 0x40 world positions
};

struct InventoryComponentDesc;
struct InventoryItemDesc;

class InventorySlotDesc;

// An entity an inventory entry holds (8-byte records).
struct InventoryHeldItem {
    entity::Entity* entity;          // +0x00
    float scale;                     // +0x04 grows towards the full size after a pickup
};

// The slot description behind each held entity (8-byte records).
struct InventoryHeldSlot {
    const InventorySlotDesc* slot;   // +0x00
    uint32_t field_04;               // +0x04
};

// One live inventory item (0x40 bytes).
struct InventoryEntry {
    // Where the entry's entities attach: a bone of the owner (-1 for none),
    // else this object, else the owner itself.
    int32_t attachBone = -1;                  // +0x00
    ape::world::ApeObj* attachObject = nullptr;   // +0x04
    ape::ApeTArray<InventoryHeldItem> held;   // +0x08
    ape::ApeTArray<InventoryHeldSlot> slots;  // +0x1C one per held entity
    const InventoryItemDesc* item = nullptr;  // +0x30 the item's description
    entity::Entity* entity = nullptr;         // +0x34 the item's own entity
    uint32_t current = 0;                     // +0x38 held entity on show
    // +0x3C bit 7: no held entity is on show (none of them is visible).
    bool noCurrent = true;

    // The held entity on show, or -1.
    int CurrentIndex() const { return noCurrent ? -1 : static_cast<int>(current); }
};

// 0x0026621C: spawns an entity of definition `defName` as the entry's item
// entity and hangs it from `owner` at the item's attach part, offset and
// rotation, shown. Nothing without an owner or a definition name.
void SpawnInventoryItemEntity(InventoryEntry& entry, entity::Entity* owner, uint32_t defName);

// <Inventory> (type 0x12, vtable 0x00B1BF00, 0x38 bytes): the items an
// entity carries (and can drop or have pickpocketed).
class InventoryComponent : public EntityComponent {
public:
    explicit InventoryComponent(const InventoryComponentDesc* desc);
    ~InventoryComponent() override;
    // Slot 6 (first update only, so that an inventory swapped in by a script
    // fills itself too): builds one entry per item description: its attach
    // point, one held entity per slot of its group (loot tables roll; held
    // entities after the first start hidden and at StartScale), and the
    // item's own entity (hash2C instead of hash28 when a loot table dropped
    // something or the item asks for it). Then the interaction becomes
    // available (state 0), or done (4) when nothing is selectable.
    void Update(float dt) override;
    // Slot 12: only the held entity on show is visible; the item's own
    // entity shows when nothing is on show or the shown slot asks for it.
    void SetVisible(bool visible, bool immediate) override;
    // Slot 7: item entities follow the owner's alpha; a freshly held entity
    // grows to full size (then takes the owner's scale again), and a shown
    // slot that asks for it hides the item's own entity.
    void PostUpdate(float dt) override;
    // Slots 14 / 15: passed on to every item entity and held entity.
    void SetAlpha(uint8_t alpha, bool children) override;
    void OnTimeScale(uint32_t value, bool children) override;
    // Remembers that an item of definition `defName` (one of the 18
    // pickpocket item kinds) was stolen in the current profile; the trophies
    // for stealing 10 and 18 kinds (the Award1NumDefs / Award2NumDefs
    // tunings) are given when the count reaches them (0x00268158).
    static void RecordPickpocketedDef(uint32_t defName);
    // Passes the option switch (slot 11) to the ProcAnim components (type
    // 0x0F) of every item entity (0x0026924C).
    void SetItemsOption(bool value);
    // Attribute 0x13163268 of the selected entry's item, 0 without one.
    // NOTE: the attribute's meaning is unknown.
    uint32_t SelectedItemHash30() const;
    // The owner lets go of what it still carries (a dying enemy): every held
    // entity from the selected entry's shown one on is hidden, the entries
    // count as dropped, and coins are thrown from the first entry's group
    // locator; a character owner throws the count range of the first plain
    // slot's group (range B with `fromDeathState`, else range A), scaled by
    // EntityComp.Inventory.CoinIncrease.DeathPercent when player 0 has
    // ability 1 or takedownBonus is set. The interaction component goes to
    // state 4 (0x00268CC8).
    void DropRemaining(bool fromDeathState);
    // World frame entry `index` attaches at (see InventoryEntry), with unit
    // axes when the owner's object is scaled (0x00268FD8).
    ape::Matrix34 EntryAttachFrame(uint32_t index) const;
    // The first entry's attach frame, identity without entries (0x002691A4).
    ape::Matrix34 FirstEntryAttachFrame() const;
    // Takes the next item from the selected entry for `user` (a pickpocket;
    // may be null): the shown held entity is hidden and the slot's
    // definition is spawned at it (thrown towards the user, else placed),
    // with the slot's count range raised by the bolt bonus (Sly with the
    // wrench: bolts instead), by a holder that can use ability 0x35 or by
    // ability 1 of the user's player. Loot-table slots refuse with
    // `refuseLootTables` and record the pickpocketed definition otherwise.
    // Then the next held entity is shown; when the entry runs out, its item
    // entity may be swapped (item hash2C -> hash28) and the last entry
    // puts the interaction into state 4. True when a loot pickup was
    // spawned that counts (0x00268300).
    bool UseItem(entity::Entity* user, bool refuseLootTables);
    // PC: `item` leaves the game on its own, e.g. because its body fell out of
    // the world. The console goes on using what is left of it.
    void ForgetItem(const entity::Entity* item);
    // Whether the selected entry is still within the entry list.
    // @func 0x0074E754 InventoryComponent::HasItemsLeft
    bool HasItemsLeft() const { return selectedEntry < uint32_t(entries.Count()); }

    const InventoryComponentDesc* desc = nullptr;   // 0x18
    ape::ApeTArray<InventoryEntry*> entries;        // 0x1C
    // 0x30 entry whose current held slot decides about hiding its item;
    // the other entries look at their first slot.
    uint32_t selectedEntry = 0;
    bool flag34_31 = false;                         // 0x34 bit 31: the entries were built (first Update)
    bool takedownBonus = false;                     // 0x34 bit 30: the owner went down to the second takedown variant (more coins)
};

} // namespace components
} // namespace sly
