// openTIT - Prop objects: plain entities with an optional rigid body made
// from their definition's template body, an optional anim script, a
// lifetime and an alpha buffer (console vtable 0x00B123D0 with the contact
// listener at +0x158; definition vtable 0x00B123A0, 0xF0 bytes; code
// 0x000DDA30-0x000DF8B4). Entities of this class carry type bit 70 and fade
// with a character that holds them.
//
// NOTE: the class name is descriptive. On the console it derives from the
// lower entity base (71 virtual slots) rather than from the full Entity;
// slots 71-73 are its own (body sync, body placement and the contact
// callback that also overrides the listener's slot 5).
//
// The constructor (0x000DDCA8), the definition spawn (0x000DE208) and the
// placement copy (0x000DE454) need the entity constructor family and are not
// ported.
#pragma once

#include <type_traits>
#include "sly/entity/Entity.h"
#include "sly/entity/EntityInterfaces.h"
#include "sly/game/Upgrades.h"

namespace ape { class ApeAnimScript; class ApeAnimScriptInstance; }
namespace ape::xml { class XmlElement; }
namespace agl { class AglMaterial; }

namespace sly {
namespace entity {

// Description of PropObjectDef (registry flag 0x40 marks it).
struct PropObjectDefDesc : EntityDefDesc {
    explicit PropObjectDefDesc(const EntityDefDesc& loader);
    // The shared fields from the loader, then the prop's own; another prop
    // object definition as `parent` supplies the defaults (0x000C7104).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    ape::Vec3 bodyOffset{};            // +0x50 attribute 0x63662D61
    uint32_t shapeKind = 0x000101ABu;  // +0x60 attribute 0x095EAE21 ("Box")
    const char* bodyName = "";         // +0x64 "colObjName"
    float mass = 1.0f;                 // +0x68 attribute 0x0023FEF4 (0 or less: fixed)
    float friction = -1.0f;            // +0x6C attribute 0xD9BA76FA
    float field_70 = 1.0f;             // +0x70 attribute 0xCEDD379A
    float field_74 = -1.0f;            // +0x74 attribute 0xE2154ADB
    uint32_t scriptName = 0;           // +0x78 attribute 0xF89FDD94
    uint32_t contactScriptName = 0;    // +0x7C attribute 0x9CFBC6A7
    float lifetime = -1.0f;            // +0x80 attribute 0x43B894DB
    uint32_t navMode = 0x0024A738u;    // +0x84 attribute 0x5B1E4A49 ("None")
    ape::Vec3 navObstacleSize{};       // +0x90 attribute 0x354C5B93
    uint32_t field_A0 = 0;             // +0xA0 attribute 0xC9796122 (hash)
    uint32_t field_A4 = 0;             // +0xA4 attribute 0xDB88854E (hash)
    // +0xA8 bits 31-28: attributes 0x965B0BE7, 0xBA6158CD, 0xA499B8DA, 0xA78B0427.
    uint32_t propDefFlags = 0;
    uint32_t defFlags = 2;             // +0xAC index of attribute 0x00273A5D among four names
};

class PropObjectDef : public EntityDef {
public:
    // Copies the description, looks the two scripts up in the default
    // library and builds the template body (0x000C6648).
    explicit PropObjectDef(const PropObjectDefDesc& desc);
    ~PropObjectDef() override;
    // Slots 4/5: the words at +0xE0/+0xE4. NOTE: meanings unknown.
    // @func 0x007470BC PropObjectDef::DefSlot4
    uint32_t DefSlot4() const override { return field_E0; }
    // @func 0x007470C4 PropObjectDef::DefSlot5
    uint32_t DefSlot5() const override { return field_E4; }
    // Slot 6: the nav mode makes the props static obstacles (same four
    // modes as ActorDef::DefSlot6).
    uint32_t DefSlot6() const override;
    // Slot 7.
    Entity* Spawn(EntityPlacement* placement) override;

    ape::Vec3 bodyOffset{};                  // 0x90
    uint32_t shapeKind = 0;                  // 0xA0
    void* bodyTemplate = nullptr;            // 0xA4 Havok rigid body the instances clone
    float field_A8 = 1.0f;                   // 0xA8
    float field_AC = -1.0f;                  // 0xAC
    ape::ApeAnimScript* script = nullptr;    // 0xB0 default script
    uint32_t scriptName = 0;                 // 0xB4 its name (placements may pick another)
    ape::ApeAnimScript* contactScript = nullptr;   // 0xB8 started when the body touches something
    float lifetime = -1.0f;                  // 0xBC seconds, negative: forever
    uint32_t navMode = 0;                    // 0xC0 nav mode hash (see ActorDef)
    ape::Vec3 navObstacleSize{};             // 0xD0
    uint32_t field_E0 = 0;                   // 0xE0 (returned by slot 4)
    uint32_t field_E4 = 0;                   // 0xE4 (returned by slot 5)
    uint32_t propDefFlags = 0;               // 0xE8 bits 28-31 (bit 31: a contact callback on the body)
    uint32_t defFlags = 0;                   // 0xEC bits 0-1 become entity flags 22-23
};
// Factory of PropObjectDef (element 0xEBE54755, 0x000C77E4).
EntityDef* CreatePropObjectDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                               const EntityDef* parent);

// Instance description of prop objects (base description + 0x18 bytes).
struct PropObjectInstanceDesc : EntityInstanceDesc {
    using EntityInstanceDesc::EntityInstanceDesc;
    // 0x90 script variable values from the placement (TextField records,
    // 0x4C bytes; any of them makes the entity hand its placement to the script).
    ape::ApeTArray<TextField> scriptValues{16, nullptr, true};
    uint32_t scriptName = 0;            // 0xA4 script to run (the definition's by default)
};

class PropObjectEntity : public Entity, public EntityInterface17C {
public:
    // 0x000DDCA8.
    explicit PropObjectEntity(const PropObjectInstanceDesc& desc);
    // Flags (+0x178).
    enum PropFlags : uint32_t {
        kProp_ScriptOneShot   = 1u << 28,    // the script is dropped once it finishes
        kProp_Contact         = 1u << 29,    // the body touched something this frame
        kProp_SpawnPending    = 1u << 30,    // run the script's "Spawn" state next update
        kProp_UsePlacement    = 1u << 31,    // hand the placement values to the script
    };

    // Frees the alpha buffer.
    ~PropObjectEntity() override;
    // Slot 36: the rigid body (see NOTES on slot 36).
    ape::world::ApeObj* GetRenderObject() override;
    void OnSpawn() override;                                   // slot 2
    bool Update(float dt) override;                            // slot 4
    bool PostUpdate(float dt) override;                        // slot 5
    bool Release(bool kill) override;                          // slot 10
    void SetTransform(const ape::Matrix34& m) override;        // slot 21
    void SetFlag80(bool on, int part = -1) override;           // slot 23
    void SetTimeScale(uint32_t value, bool children) override; // slot 32
    void SetVelocity(const ape::Vec3& velocity) override;      // slot 34
    ape::Vec3 GetVelocity() override;                          // slot 35
    void OnSuspend() override;                                 // slot 60
    void OnResume() override;                                  // slot 61
    // @func 0x00747398 PropObjectEntity::GetAnimScript
    void* GetAnimScript() override { return script; }          // slot 68
    // Slot 71: the entity follows a simulated body.
    virtual void SyncFromBody();
    // Slot 72: the body follows the entity.
    virtual void PlaceBody();
    // Slot 73 / listener slot 5: a contact point was added; the update
    // starts the definition's contact script and the listener hears of it.
    void Interface17CSlot5(const void* event) override;

    // Replacement materials of the geometry's mesh parts while a holder
    // crossfades (one per part, `count` entries, copied; kept until the fade
    // ends). Ignored while a set is already held.
    void SetAlphaBuffer(agl::AglMaterial* const* materials, int count);
    // NOTE: transitional overload for callers that still pass the material
    // pointers packed into 32-bit words; remove once the CrossfadeCommand
    // passes the material array directly.
    template <typename Word, typename = std::enable_if_t<std::is_same_v<Word, uint32_t>>>
    void SetAlphaBuffer(const Word* materialWords, int wordCount)
    {
        SetAlphaBuffer(reinterpret_cast<agl::AglMaterial* const*>(materialWords),
                       int(wordCount * sizeof(uint32_t) / sizeof(agl::AglMaterial*)));
    }
    // Opacity while faded with a holder: `fading` keeps the alpha buffer
    // and forces LOD field 6 (the old value is restored when it ends).
    void SetFadeAlpha(bool fading, uint8_t alpha, bool immediate);
    void ApplyFadeBuffer();

    const PropObjectDef* Def() const { return static_cast<const PropObjectDef*>(def); }

    void* body = nullptr;                            // 0x15C
    ape::ApeAnimScriptInstance* script = nullptr;    // 0x160
    float age = 0.0f;                                // 0x164
    uint8_t alpha = 0xFF;                            // 0x16C
    int32_t savedLodField = 0;                       // 0x170
    agl::AglMaterial** alphaBuffer = nullptr;        // 0x174 owned replacement material per mesh part
    uint32_t propFlags = 0;                          // 0x178 PropFlags
};

} // namespace entity
} // namespace sly
