// openTIT - The laser field entity (vtable 0x00B12080 + 0x00B12204 at +0x17C;
// constructor 0x000B2E18, used by the "MineLaserField_Tutorial" set-up).
//
// Only the small virtual overrides in 0x00744358-0x007446A4 are ported:
// any accepted hit trips the field from its idle states (0 and 1) into
// state 2.
#pragma once

#include "sly/entity/EntityInterfaces.h"
#include "sly/entity/ScriptedEntity.h"

namespace sly {
namespace entity {

// Description of laser field definitions (ScriptedEntityDefDesc + 0x48).
struct LaserFieldDefDesc : ScriptedEntityDefDesc {
    using ScriptedEntityDefDesc::ScriptedEntityDefDesc;
    // The scripted attributes, then the field's own; another laser field as
    // `parent` supplies the defaults (0x000C12A8).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    ape::Vec3 halfExtents{};          // +0x7C attribute 0x63662D61 (box of the field's body)
    ape::Vec3 rotation{};             // +0x8C attribute 0xD40C4BEC, radians (degrees in the file)
    ape::Vec3 field_9C{};             // +0x9C attribute 0xD40C4AFE, radians (degrees in the file)
    float field_AC = 0.0f;            // +0xAC attribute 0x1E0DB5B2
    float field_B0 = 0.0f;            // +0xB0 attribute 0x6A396AA4
    float field_B4 = 0.0f;            // +0xB4 attribute 0x21641C05
    float field_B8 = -1.0f;           // +0xB8 attribute 0x43B894DB
    bool field_BC = false;            // +0xBC attribute 0xBA6158CD
    bool field_BD = false;            // +0xBD attribute 0xA499B8DA
    bool playersTrip = false;         // +0xBE attribute 0xF016EED0
};

// Definition of the laser field (vtable 0x00B12048, 0x110 bytes, class bit
// 0x200000; Spawn 0x000C0FE8 needs the entity constructor 0x000B2E18, not
// ported).
class LaserFieldDef : public ScriptedEntityDef {
public:
    // Copies the description; with a physics world and a box size the
    // template body of the field is built (0x000C0B80).
    explicit LaserFieldDef(const LaserFieldDefDesc& desc);
    // Drops the Havok shape it holds.
    ~LaserFieldDef() override;

    ape::Vec3 halfExtents{};          // 0xC0
    ape::Vec3 rotation{};             // 0xD0
    ape::Vec3 field_E0{};             // 0xE0
    void* collisionShape = nullptr;   // 0xF0 template body (counted reference)
    float field_F4 = 0.0f;            // 0xF4
    float field_F8 = 0.0f;            // 0xF8
    float field_FC = 0.0f;            // 0xFC
    float field_100 = -1.0f;          // 0x100
    bool field_104 = false;           // 0x104
    bool field_105 = false;           // 0x105
    bool playersTrip = false;         // 0x106 players touching the field trip it
};
// 0x000C1780.
EntityDef* CreateLaserFieldDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                               const EntityDef* parent);

class LaserFieldEntity : public ScriptedEntity, public EntityInterface17C {
public:
    ~LaserFieldEntity() override;
    // Slot 10: a kill also takes the body out of the world and drops it
    // with its constraints and user properties.
    bool Release(bool kill) override;
    // Slot 36: the field's Havok object (+0x1B0). NOTE: see NOTES on slot 36.
    ape::world::ApeObj* GetRenderObject() override;
    // Physics impacts are ignored; any other accepted hit trips the field.
    void OnHitCategory0(EntityHitRecord& hit) override;
    void OnHitCategory1(EntityHitRecord& hit) override;
    void OnHitCategory2(EntityHitRecord& hit) override;
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;
    // Contact callback (+0x17C slot 5, 0x000C21EC, thunk 0x000C23D4): the
    // contact is disabled; a player touching the field's body trips it from
    // its idle states when the definition says so.
    void Interface17CSlot5(const void* event) override;

    void* body = nullptr;          // 0x1B0 NOTE: cleared by the constructor, set later
    uint32_t field_1B4 = 0;        // 0x1B4 from the definition (+0xF0)
    uint32_t field_1B8 = 0;        // 0x1B8 from the definition (+0xFC)

private:
    void Trip(EntityHitRecord& hit);
};

} // namespace entity
} // namespace sly
