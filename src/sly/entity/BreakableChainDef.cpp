// openTIT - Breakable chain definitions: description parser, constructor and
// factory (0x001A44E0-0x001A5AD8; see ActorDefs.h).
#include "sly/entity/ActorDefs.h"
#include "ape/core/ApeString.h"
#include "sly/entity/MiscEntities.h"
#include "sly/objects/EntityPlacements.h"
#include "ape/world/ApeBase.h"

#include "ape/xml/ApeXml.h"

#include <algorithm>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kTypeBit_BreakableChain = 0x400;
constexpr uint32_t kElem_Piece = ape::NameHash("Piece");
constexpr float kDegToRad = 0.017453292f;
} // namespace

// @func 0x001A54A8 BreakableChainDefDesc::Parse
// NOTE: the console copies the parent's pieces into its defaults but never
// uses them, so pieces are not inherited; and it tests the definition
// element's own name (not each child's) against the piece element, so piece
// elements only count when the definition element carries that name. Both
// are kept.
void BreakableChainDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                  const EntityDefDesc& loader, const EntityDef* parent)
{
    (void)root;   // only used for the warning about a parent of another class (stripped)
    InheritDefDesc(loader, *this);
    BreakableChainDefDesc defaults;
    if (parent && (parent->typeBits & kTypeBit_BreakableChain)) {
        const auto* chain = static_cast<const BreakableChainDef*>(parent);
        defaults.field_60 = chain->field_A0;
        defaults.field_64 = chain->field_A4;
        defaults.field_90 = chain->field_D0;
    }
    elem->GetHash(ape::NameHash("pieceDef"), &field_60, defaults.field_60);
    elem->GetHash(0x93257D06u, &field_64, defaults.field_64);
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    float vec[3];
    if (elem->GetVec3(0x04BF2E44u, vec, zero) == 0)
        angles = ape::Vec3{vec[0] * kDegToRad, vec[1] * kDegToRad, vec[2] * kDegToRad, 0.0f};
    else
        angles = ape::Vec3{vec[0], vec[1], vec[2], 0.0f};
    elem->GetVec3(0x5E4680E6u, vec, zero);
    field_80 = ape::Vec3{vec[0], vec[1], vec[2], 0.0f};
    elem->GetHash(0x3918A366u, &field_90, defaults.field_90);

    int32_t pieceCount = 0;
    if (elem->GetInt(ape::NameHash("NumPieces"), &pieceCount, 0) == 0 && pieceCount > 0) {
        records.Clear();
        for (int32_t i = 0; i < pieceCount; ++i)
            records.PushBack(BreakableChainDef::Record{});
    }

    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (elem->GetNameHash() != kElem_Piece)
            continue;
        int32_t index = 0;
        if (child->GetInt(ape::NameHash("index"), &index, 0) != 0)
            continue;
        if (index < 1 || index > int32_t(records.Count()))
            continue;   // "BreakableChain Piece index is out of range from [1-%i]!" (stripped)
        BreakableChainDef::Record& piece = records[size_t(index - 1)];
        float value;
        if (child->GetFloat(ape::NameHash("TimeRampup"), &value, piece.timeRampUp) == 0)
            piece.timeRampUp = std::max(value, 0.0f);
        if (child->GetFloat(0xEABE8E36u, &value, piece.field_04) == 0)
            piece.field_04 = std::max(value, 0.0f);
        if (child->GetFloat(ape::NameHash("TimeRampdown"), &value, piece.timeRampDown) == 0)
            piece.timeRampDown = std::max(value, 0.0f);
    }
}

// @func 0x001A44E0 BreakableChainDef::BreakableChainDef
BreakableChainDef::BreakableChainDef(const BreakableChainDefDesc& desc)
    : EntityDef(desc), field_A0(desc.field_60), field_A4(desc.field_64), angles(desc.angles),
      field_C0(desc.field_80), field_D0(desc.field_90)
{
    for (const Record& piece : desc.records)
        records.PushBack(piece);
}

// @func 0x001A51E8 BreakableChainDef::Spawn
Entity* BreakableChainDef::Spawn(EntityPlacement* placement)
{
    // NOTE: the console passes a module global (0x00B15018) as field_28.
    objects::BreakableChainInstanceDesc desc(-1.0f, -1.0f, 4, 0x80, InstanceName(placement), this, nullptr, "",
                                             ape::world::kWorldIdentity, ape::world::kWorldUnitScale, false, false,
                                             false, true, false, false, false, false, 0, 0xFF, 0);
    desc.typeBits[0] |= kTypeBit_BreakableChain;
    for (const Record& record : records)
        desc.pieces.PushBack(objects::BreakableChainPiece{{record.timeRampUp, record.field_04, record.timeRampDown}});
    placement->FillInstanceDesc(desc);
    auto* chain = new BreakableChain(desc);
    chain->OnSpawn();
    return chain;
}

// @func 0x001A5AD8 CreateBreakableChainDef
EntityDef* CreateBreakableChainDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                   const EntityDefDesc& loader, const EntityDef* parent)
{
    BreakableChainDefDesc desc;
    desc.typeBits = kTypeBit_BreakableChain;
    desc.name = loader.name;
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    return new BreakableChainDef(desc);
}

} // namespace entity
} // namespace sly
