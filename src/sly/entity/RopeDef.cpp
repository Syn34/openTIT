// openTIT - Rope definitions: description parser, constructor, factory and
// spawn (0x001B9B70-0x001BB6C4; see ActorDefs.h / RopeEntity.h).
#include "sly/entity/ActorDefs.h"
#include "ape/core/ApeString.h"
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

constexpr uint32_t kElem_Segment = ape::NameHash("segment");
constexpr uint32_t kAttr_Def = ape::NameHash("Def");
constexpr uint32_t kAttr_SegmentScale = ape::NameHash("SegmentScale");
constexpr uint32_t kAttr_NumSegments = ape::NameHash("NumSegments");
constexpr uint32_t kAttr_Tension = ape::NameHash("Tension");
constexpr uint32_t kAttr_SegmentMass = ape::NameHash("SegmentMass");
constexpr uint32_t kAttr_DampingWorld = ape::NameHash("DampingWorld");
constexpr uint32_t kAttr_DampingLocal = ape::NameHash("DampingLocal");
constexpr uint32_t kAttr_SpringRetract = ape::NameHash("SpringRetract");
constexpr uint32_t kAttr_SpringExtend = ape::NameHash("SpringExtend");
constexpr uint32_t kAttr_Thickness = ape::NameHash("thickness");
constexpr uint32_t kAttr_Spacing = ape::NameHash("Spacing");
constexpr uint32_t kAttr_SplineType = ape::NameHash("SplineType");
constexpr uint32_t kAttr_SurfaceType = ape::NameHash("SurfaceType");
constexpr uint32_t kAttr_Pattern = ape::NameHash("Pattern");

// "SplineType" values (0x00AD1560); entry i is spline type i + 2.
constexpr uint32_t kSplineTypeNames[] = {
    ape::NameHash("Rail"),  // Rail
    ape::NameHash("Point"),  // Point
    ape::NameHash("Pole"),  // Pole
    ape::NameHash("Chain"),  // Chain
    ape::NameHash("Rope"),  // Rope
    ape::NameHash("Zipline"),  // Zipline
    ape::NameHash("Swing"),  // Swing
    ape::NameHash("Hang"),  // Hang
    ape::NameHash("Grind"),  // Grind
    ape::NameHash("Spring"),  // Spring
    ape::NameHash("Sidle"),  // Sidle
    ape::NameHash("Track"),  // Track
    ape::NameHash("Vehicle"),  // Vehicle
    ape::NameHash("Stealth"),  // Stealth
};
// "SurfaceType" values (0x00AD15A4). NOTE: most names are not recovered
// (13 "Water", 16 "Rope", 17 "Chain", 20 "Snow").
constexpr uint32_t kSurfaceTypeNames[] = {
    0x00000000u, 0x52A22276u, 0x00200587u, 0x040EC996u, 0x00011A6Bu, ape::NameHash("Metal"), 0x0026B884u,
    ape::NameHash("Stone"), ape::NameHash("Stone_Wet"), 0x936C804Cu, 0x8828C26Cu, ape::NameHash("Wood_Hard"), ape::NameHash("Wood_Bridge"), ape::NameHash("Water"),
    ape::NameHash("Carpet"), 0x03C5B738u, ape::NameHash("Rope"), ape::NameHash("Chain"), 0x002579AEu, 0x002833AAu, ape::NameHash("SNOW"),
    0x7457D2F4u, ape::NameHash("cable"), 0x00000000u, 0x00000000u,
};
// "Pattern" values (0x00AD1610): Loop, Hold, PingPong, Stretch, EndCap,
// Tile (NOTE: hash match only), Random.
constexpr uint32_t kPatternNames[] = {
    ape::NameHash("Loop"), 0x0021ECBFu, ape::NameHash("PingPong"), ape::NameHash("Stretch"), ape::NameHash("EndCap"), 0x00274AAEu, ape::NameHash("Random"),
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
