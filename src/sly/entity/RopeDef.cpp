// openTIT - Rope definitions: description parser, constructor, factory and
// spawn (0x001B9B70-0x001BB6C4; see ActorDefs.h / RopeEntity.h).
#include "sly/entity/ActorDefs.h"
#include "sly/entity/RopeEntity.h"

#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include "ape/xml/ApeXml.h"
#include "sly/objects/ChainTuning.h"
#include "sly/objects/EntityPlacements.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kTypeBit_Rope = 0x1000;

constexpr uint32_t kElem_Segment = 0xA0702B13u;        // "segment"
constexpr uint32_t kAttr_Def = 0x000107E5u;            // "Def"
constexpr uint32_t kAttr_SegmentScale = 0xAB0FD9F7u;
constexpr uint32_t kAttr_NumSegments = 0x803BA106u;
constexpr uint32_t kAttr_Tension = 0xD5BBD432u;
constexpr uint32_t kAttr_SegmentMass = 0x47926887u;
constexpr uint32_t kAttr_DampingWorld = 0xE42E17D0u;
constexpr uint32_t kAttr_DampingLocal = 0xE392DBA9u;
constexpr uint32_t kAttr_SpringRetract = 0x7EC1E834u;
constexpr uint32_t kAttr_SpringExtend = 0x5A4E2B67u;
constexpr uint32_t kAttr_Thickness = 0x6A0A0754u;
constexpr uint32_t kAttr_Spacing = 0xB2DC7023u;
constexpr uint32_t kAttr_SplineType = 0xFEC0728Bu;
constexpr uint32_t kAttr_SurfaceType = 0x2CC3F147u;
constexpr uint32_t kAttr_Pattern = 0xFBA47770u;

// "SplineType" values (0x00AD1560); entry i is spline type i + 2.
constexpr uint32_t kSplineTypeNames[] = {
    0x00264392u,   // Rail
    0x048C5D70u,   // Point
    0x00258FB8u,   // Pole
    0x03D1DEA1u,   // Chain
    0x002678F2u,   // Rope
    0x1A0D9A75u,   // Zipline
    0x04BA46DEu,   // Swing
    0x0021B872u,   // Hang
    0x040EE6F4u,   // Grind
    0x922FF60Du,   // Spring
    0x04B3D6A7u,   // Sidle
    0x04C5F92Bu,   // Track
    0x3F2F1B0Cu,   // Vehicle
    0xB9E753E3u,   // Stealth
};
// "SurfaceType" values (0x00AD15A4). NOTE: most names are not recovered
// (13 "Water", 16 "Rope", 17 "Chain", 20 "Snow").
constexpr uint32_t kSurfaceTypeNames[] = {
    0x00000000u, 0x52A22276u, 0x00200587u, 0x040EC996u, 0x00011A6Bu, 0x045DB2E7u, 0x0026B884u,
    0x04B90045u, 0x0431D44Cu, 0x936C804Cu, 0x8828C26Cu, 0x3E30D73Du, 0x6C06695Bu, 0x04E8CCF7u,
    0x760F24CBu, 0x03C5B738u, 0x002678F2u, 0x03D1DEA1u, 0x002579AEu, 0x002833AAu, 0x0026E983u,
    0x7457D2F4u, 0x03CEB41Du, 0x00000000u, 0x00000000u,
};
// "Pattern" values (0x00AD1610): Loop, Hold, PingPong, Stretch, EndCap,
// Tile (NOTE: hash match only), Random.
constexpr uint32_t kPatternNames[] = {
    0x0023BEA4u, 0x0021ECBFu, 0x152D006Au, 0xBAA072E5u, 0x7A297917u, 0x00274AAEu, 0x8FA5D8C3u,
};

// Index of `value` in `names`, or -1.
template <size_t N>
int IndexOfName(const uint32_t (&names)[N], uint32_t value)
{
    for (size_t i = 0; i < N; ++i)
        if (names[i] == value)
            return int(i);
    return -1;
}

ape::world::ApeDef* FindGeomDef(uint32_t nameHash)
{
    ape::world::ApeDef** slot = ape::world::GetDefMap(ape::world::kObjType_GeomDef).Find(nameHash);
    return slot ? *slot : nullptr;
}

float TuningDefault(float value, const ape::TuningFloat& tuning)
{
    return value < 0.0f ? tuning.Get() : value;
}
} // namespace

// The defaults the factory (0x001BB6C4) and the parser give a rope
// description: the loader's names, the rope type bit and option flag 1.
RopeDefDesc::RopeDefDesc(const EntityDefDesc& loader)
{
    name = loader.name;
    geomName = loader.geomName;
    templateName = loader.templateName;
    typeBits = kTypeBit_Rope;
    flags[1] = true;
}

// @func 0x001BAFFC RopeDefDesc::Parse
void RopeDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                        const EntityDef* parent)
{
    (void)root;   // only quoted by the warnings (stripped)
    InheritDefDesc(loader, *this);
    flags[1] = true;

    // Defaults: another rope parent's values (a parent of another class only
    // draws a warning).
    RopeDefDesc defaults(loader);
    if (parent && (parent->typeBits & kTypeBit_Rope)) {
        const auto* rope = static_cast<const EntityDefRope*>(parent);
        for (int i = 0; i < EntityDefRope::kMaxSegmentDefs; ++i)
            defaults.segmentDefNames[i] = rope->segmentDefNames[i];
        defaults.segmentScale = rope->segmentScale;
        defaults.tension = rope->tension;
        defaults.segmentMass = rope->segmentMass;
        defaults.dampingWorld = rope->dampingWorld;
        defaults.dampingLocal = rope->dampingLocal;
        defaults.springRetract = rope->springRetract;
        defaults.springExtend = rope->springExtend;
        defaults.thickness = rope->thickness;
        defaults.spacing = rope->spacing;
        defaults.numSegments = rope->numSegments;
        defaults.splineType = rope->SplineType();
        defaults.surfaceType = rope->SurfaceType();
        defaults.pattern = rope->Pattern();
    }

    // Up to eight "segment" elements name the prototypes.
    for (int i = 0; i < EntityDefRope::kMaxSegmentDefs; ++i)
        segmentDefNames[i] = defaults.segmentDefNames[i];
    int index = 0;
    for (ape::xml::XmlElement* segment = elem->FirstChildElement(kElem_Segment); segment;
         segment = segment->NextSiblingElement(kElem_Segment)) {
        if (index >= EntityDefRope::kMaxSegmentDefs)
            break;   // "too many segment definitions" (warning stripped)
        segment->GetHash(kAttr_Def, &segmentDefNames[index], defaults.segmentDefNames[index]);
        ++index;
    }

    const float defaultScale[3] = {defaults.segmentScale.x, defaults.segmentScale.y, defaults.segmentScale.z};
    float scale[3];
    elem->GetVec3(kAttr_SegmentScale, scale, defaultScale);
    segmentScale = ape::Vec3{scale[0], scale[1], scale[2], segmentScale.pad};
    int32_t count = 0;
    elem->GetInt(kAttr_NumSegments, &count, defaults.numSegments);
    numSegments = count;
    elem->GetFloat(kAttr_Tension, &tension, defaults.tension);
    elem->GetFloat(kAttr_SegmentMass, &segmentMass, defaults.segmentMass);
    elem->GetFloat(kAttr_DampingWorld, &dampingWorld, defaults.dampingWorld);
    elem->GetFloat(kAttr_DampingLocal, &dampingLocal, defaults.dampingLocal);
    elem->GetFloat(kAttr_SpringRetract, &springRetract, defaults.springRetract);
    elem->GetFloat(kAttr_SpringExtend, &springExtend, defaults.springExtend);
    elem->GetFloat(kAttr_Thickness, &thickness, defaults.thickness);
    elem->GetFloat(kAttr_Spacing, &spacing, defaults.spacing);

    // The three enumerations are given by name; unknown names warn and keep
    // the default.
    uint32_t value = 0;
    splineType = defaults.splineType;
    if (elem->GetHash(kAttr_SplineType, &value, 0) == ape::xml::kQuery_Ok) {
        const int found = IndexOfName(kSplineTypeNames, value);
        if (found >= 0)
            splineType = uint8_t(found + 2);
    }
    surfaceType = defaults.surfaceType;
    if (elem->GetHash(kAttr_SurfaceType, &value, 0) == ape::xml::kQuery_Ok) {
        const int found = IndexOfName(kSurfaceTypeNames, value);
        if (found >= 0)
            surfaceType = uint8_t(found);
    }
    pattern = defaults.pattern;
    if (elem->GetHash(kAttr_Pattern, &value, 0) == ape::xml::kQuery_Ok) {
        const int found = IndexOfName(kPatternNames, value);
        if (found >= 0)
            pattern = uint8_t(found);
    }
}

// @func 0x001B9B70 EntityDefRope::EntityDefRope
EntityDefRope::EntityDefRope(const RopeDefDesc& desc)
    : EntityDef(desc), segmentScale(desc.segmentScale), numSegments(int16_t(desc.numSegments)),
      packed(uint16_t((desc.splineType << 11) | ((desc.surfaceType & 0x1F) << 6) | (desc.pattern & 7))),
      tension(TuningDefault(desc.tension, objects::g_ropeTension)),
      segmentMass(TuningDefault(desc.segmentMass, objects::g_ropeSegmentMass)),
      dampingWorld(TuningDefault(desc.dampingWorld, objects::g_ropeDampingWorld)),
      dampingLocal(TuningDefault(desc.dampingLocal, objects::g_ropeDampingLocal)),
      springRetract(TuningDefault(desc.springRetract, objects::g_ropeSpringConstRetract)),
      springExtend(TuningDefault(desc.springExtend, objects::g_ropeSpringConstExtend)),
      thickness(desc.thickness), spacing(desc.spacing)
{
    // The prototypes that exist, packed from the front.
    int found = 0;
    for (int i = 0; i < kMaxSegmentDefs; ++i) {
        segmentDefNames[i] = desc.segmentDefNames[i];
        segmentDefs[found] = FindGeomDef(segmentDefNames[i]);
        if (segmentDefs[found])
            ++found;
        // else: "EntityDefRope '%s': Could not find segment prototype def '%s'." (stripped)
    }
    packed = uint16_t((packed & ~0x38u) | (unsigned(found) << 3));
    if (found == 0)
        return;   // "EntityDefRope '%s': No valid segment definitions." (stripped)

    // Segments are as long as the first prototype is high (scaled), plus the
    // spacing on both ends.
    const ape::Aabb& bounds = segmentDefs[0]->GetBounds();
    const float height = (bounds.max.y - bounds.min.y) * segmentScale.y;
    spacingHalf = height * spacing * 0.5f;
    segmentLength = spacingHalf * 2.0f + height;
}

// @func 0x001BB6C4 CreateRopeDef
EntityDef* CreateRopeDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                         const EntityDef* parent)
{
    RopeDefDesc desc(loader);
    desc.Parse(root, elem, loader, parent);
    return new EntityDefRope(desc);
}

// @func 0x001BADD8 EntityDefRope::Spawn
// NOTE: the console passes a global of the entity module (0x00B13880) as the
// description's field 0x28; the port passes null.
Entity* EntityDefRope::Spawn(EntityPlacement* placement)
{
    objects::RopeInstanceDesc desc(-1.0f, -1.0f, 0, 0, InstanceName(placement), this, nullptr, nullptr,
                                   ape::world::kWorldIdentity, ape::world::kWorldUnitScale, false, false, true, true,
                                   false, false, false, false, 0, 0xFF, 0);
    desc.typeBits[1] |= kTypeBit_Rope;
    desc.flags |= EntityInstanceDesc::kDesc_NoObjectSync;
    placement->FillInstanceDesc(desc);
    auto* rope = new RopeEntity(desc);
    rope->OnSpawn();
    return rope;
}

} // namespace entity
} // namespace sly
