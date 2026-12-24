// openTIT - The level parameters parser (0x00481A88 and its element
// readers 0x0047F108-0x00481828).
#include "sly/game/LevelParams.h"
#include "sly/game/AlterEgoParams.h"
#include "ape/world/ApeInstances.h"
#include <algorithm>

#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"
#include "sly/entity/Abilities.h"

#include <cmath>
#include <cstring>

namespace sly {

using ape::xml::XmlElement;

namespace {

// Child elements of "LevelParams".
constexpr uint32_t kElem_WindowSilhouette = ape::NameHash("WindowSilhouette");
constexpr uint32_t kElem_Radar = ape::NameHash("Radar");
constexpr uint32_t kElem_Mechanic = ape::NameHash("Mechanic");
constexpr uint32_t kElem_Headline = ape::NameHash("headline");
constexpr uint32_t kElem_AnimSets = 0xD965639Eu;    // NOTE: name unknown
constexpr uint32_t kElem_Player = ape::NameHash("player");
constexpr uint32_t kElem_Character = ape::NameHash("character");
constexpr uint32_t kElem_Sequence = ape::NameHash("Sequence");
constexpr uint32_t kElem_Layer = ape::NameHash("Layer");
constexpr uint32_t kElem_Set = ape::NameHash("SET");
constexpr uint32_t kElem_Group = ape::NameHash("Group");
constexpr uint32_t kElem_Abilities = ape::NameHash("Abilities");

constexpr uint32_t kAttr_Name = ape::NameHash("Name");
constexpr uint32_t kAttr_Camera = ape::NameHash("camera");
constexpr uint32_t kAttr_Type = ape::NameHash("type");

// Mechanic types.
constexpr uint32_t kMech_Hideout = ape::NameHash("Hideout");
constexpr uint32_t kMech_SystemCracker = ape::NameHash("SystemCracker");
constexpr uint32_t kMech_AlterEgo = ape::NameHash("AlterEgo");
constexpr uint32_t kMech_2 = ape::NameHash("Marble");

// Boolean attributes of the flag word +0x15C4, by bit.
struct FlagAttribute {
    uint32_t name;
    uint32_t bit;
};
constexpr FlagAttribute kFlagAttributes[] = {
    {0x6260931Du, 31}, {0x34C40D74u, 30}, {0xB6BFA0BEu, 29}, {0xB865B3C5u, 28},
    {0xF7D706D9u, 27}, {0x2A535E79u, 26}, {0x35AD9F0Bu, 24}, {0x23CDEDD0u, 25},
    {0x0D091614u, 23}, {0x434B9649u, 22}, {ape::NameHash("DoScoring"), 21}, {ape::NameHash("ContinueScoring"), 20},
};

void ReadFlag(XmlElement* element, uint32_t name, uint32_t bit, uint32_t& flags)
{
    bool value = (flags >> bit) & 1;
    element->GetBool(name, &value, value);
    flags = value ? (flags | (1u << bit)) : (flags & ~(1u << bit));
}

// A "Group" of a SET: its animations, its points and its settings; false
// without animations or name.
// @func 0x0047F588 ParseAnimGroup
bool ParseAnimGroup(ape::xml::XmlDocument&, XmlElement* element, LevelParams::AnimGroup& out)
{
    constexpr uint32_t kElem_Anim = ape::NameHash("geometry");
    constexpr uint32_t kElem_Point = ape::NameHash("DeathTrigger");
    constexpr float kDegToRad = 0.017453292f;
    static const float kZero[3] = {0.0f, 0.0f, 0.0f};
    static const uint32_t kPointFlags[7] = {ape::NameHash("isAabb"), ape::NameHash("ForceDeath"), ape::NameHash("ForceRewind"), 0x945416B0u,
                                            0xF1D47360u, 0x6BDA9D05u, 0xF403C89Eu};
    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid())
            continue;
        if (child->GetNameHash() == kElem_Anim) {
            uint32_t anim = 0;
            if (child->GetHash(ape::NameHash("Instance"), &anim, 0) == ape::xml::kQuery_Ok && anim != 0)
                out.anims.push_back(anim);
        } else if (child->GetNameHash() == kElem_Point) {
            LevelParams::AnimGroupPoint point;
            float position[3];
            child->GetVec3(ape::NameHash("halfSize"), position, kZero);
            if (position[0] == 0.0f && position[1] == 0.0f && position[2] == 0.0f)
                continue;
            point.position = {position[0], position[1], position[2], 0.0f};
            float second[3];
            child->GetVec3(ape::NameHash("offset"), second, kZero);
            point.field_10 = {second[0], second[1], second[2], 0.0f};
            child->GetHash(ape::NameHash("DeathType"), &point.deathType, point.deathType);
            child->GetFloat(ape::NameHash("DamageAmount"), &point.damageAmount, point.damageAmount);
            for (int i = 0; i < 7; ++i)
                child->GetBool(kPointFlags[i], &point.flags[i], point.flags[i]);
            out.points.push_back(point);
        }
    }
    if (out.anims.empty())
        return false;
    element->GetHash(ape::NameHash("Layer"), &out.name, out.name);
    if (out.name == 0)
        return false;
    element->GetHash(ape::NameHash("StartPt"), &out.startPoint, out.startPoint);
    element->GetHash(ape::NameHash("EndPt"), &out.endPoint, out.endPoint);
    // The rotation is given as angles in degrees about x, y and z.
    float angles[3];
    if (element->GetVec3(ape::NameHash("AttachRot"), angles, kZero) == ape::xml::kQuery_Ok) {
        for (float& angle : angles)
            angle *= kDegToRad;
    }
    const float cx = std::cos(angles[0] * 0.5f), sx = std::sin(angles[0] * 0.5f);
    const float cy = std::cos(angles[1] * 0.5f), sy = std::sin(angles[1] * 0.5f);
    const float cz = std::cos(angles[2] * 0.5f), sz = std::sin(angles[2] * 0.5f);
    out.rotation.x = sy * sz * cx + cy * cz * sx;
    out.rotation.y = cz * sy * cx + cy * sz * sx;
    out.rotation.z = cy * sz * cx - cz * sy * sx;
    out.rotation.w = cy * cz * cx - sy * sz * sx;
    element->GetFloat(ape::NameHash("Spacing"), &out.spacing, out.spacing);
    element->GetFloat(ape::NameHash("FadeTime"), &out.fadeTime, out.fadeTime);
    element->GetInt(0x27E760D8u, &out.field_34, out.field_34);
    element->GetFloat(ape::NameHash("StartingDist"), &out.startingDist, out.startingDist);
    return true;
}

void ReadView(XmlElement* element, LevelParams::StationView& view)
{
    element->GetHash(0xD86FA37Cu, &view.field_00, 0);
    element->GetHash(0x6BDF55EFu, &view.field_04, 0);
    element->GetHash(0x9C990F5Du, &view.field_08, 0);
    element->GetHash(0x815D083Cu, &view.field_0C, 0);
}

void CopyString(char* out, size_t size, const char* text)
{
    if (text && text[0] != '\0')
        ape::StrNCopy(out, text, size - 1);
}

// @func 0x00480AE8 ParseHideoutStation
// A station without a "Def" is dropped.
void ParseHideoutStation(XmlElement* element, LevelParams::HideoutMechanic& out)
{
    LevelParams::HideoutStation station;
    element->GetHash(ape::NameHash("Def"), &station.def, 0);
    if (station.def == 0)
        return;
    CopyString(station.field_04, sizeof(station.field_04), element->GetString(ape::NameHash("SpawnDef")));
    CopyString(station.field_86, sizeof(station.field_86), element->GetString(0xE9BDFD43u));
    CopyString(station.field_45, sizeof(station.field_45), element->GetString(0x41FA331Eu));
    element->GetHash(ape::NameHash("SpawnPTStart"), &station.spawnPointStart, 0);
    element->GetHash(0x5745BCC6u, &station.field_CC, 0);
    element->GetHash(0x3B2EA066u, &station.field_D0, 0);
    element->GetHash(0xC1168D61u, &station.field_D4, 0);
    element->GetHash(0xC12B4394u, &station.field_D8, 0);
    element->GetHash(0xEF8AB98Au, &station.field_DC, 0);
    element->GetHash(ape::NameHash("IndicatorObj"), &station.indicatorObj, 0);
    element->GetHash(0x4319F4EFu, &station.field_E8, 0);
    element->GetHash(ape::NameHash("JobObj"), &station.jobObj, 0);
    element->GetHash(0xBF4244BFu, &station.field_F0, 0);
    element->GetHash(0x39B44A1Du, &station.field_F4, 0);
    element->GetBool(ape::NameHash("StartSelected"), &station.startSelected, false);
    element->GetBool(0xF9B989D5u, &station.field_F9, false);
    element->GetBool(0xAE14078Bu, &station.field_FA, false);
    element->GetBool(0x092E4909u, &station.field_FB, true);
    element->GetBool(ape::NameHash("Persistent"), &station.persistent, false);
    // NOTE: the console does not bound the count (ten records fit).
    if (out.stationCount < static_cast<uint32_t>(LevelParams::HideoutMechanic::kMaxStations))
        out.stations[out.stationCount++] = station;
}

// @func 0x00480740 ParseCostumeStation
// Up to eight "Costume" children; each keeps its old values as defaults.
void ParseCostumeStation(XmlElement* element, LevelParams::HideoutMechanic& out)
{
    auto& block = out.costumeSelect;
    ReadView(element, block.view);
    for (XmlElement* child = element->FirstChildElement(ape::NameHash("Costume")); child;
         child = child->NextSiblingElement(ape::NameHash("Costume"))) {
        LevelParams::CostumeEntry& entry = block.costumes[block.count];
        child->GetHash(ape::NameHash("instance"), &entry.instance, entry.instance);
        child->GetHash(0x5A07A589u, &entry.field_04, entry.field_04);
        child->GetHash(0xE6ED234Au, &entry.field_08, entry.field_08);
        child->GetHash(0xBB8E19CAu, &entry.field_0C, entry.field_0C);
        child->GetHash(0xBB8D028Au, &entry.field_10, entry.field_10);
        if (const char* title = child->GetString("uiTitle"))
            ape::StrCopyBounded(entry.uiTitle, title, sizeof(entry.uiTitle));
        if (const char* desc = child->GetString("uiDesc"))
            ape::StrCopyBounded(entry.uiDesc, desc, sizeof(entry.uiDesc));
        child->GetHash(ape::NameHash("EntityDef"), &entry.entityDef, entry.entityDef);
        child->GetHash(ape::NameHash("lockedScript"), &entry.lockedScript, entry.lockedScript);
        child->GetHash(ape::NameHash("unlockedScript"), &entry.unlockedScript, entry.unlockedScript);
        if (++block.count >= LevelParams::HideoutMechanic::kMaxCostumes)
            break;
    }
}

// @func 0x00480574 ParseTreasureStation
// Up to four groups of "treasure" spawners.
void ParseTreasureStation(XmlElement* element, LevelParams::HideoutMechanic& out)
{
    auto& block = out.treasures;
    ReadView(element, block.view);
    int group = 0;
    for (XmlElement* child = element->FirstChildElement(ape::NameHash("TreasureRow"));
         child && group < LevelParams::HideoutMechanic::kTreasureGroups;
         child = child->NextSiblingElement(ape::NameHash("TreasureRow")), ++group) {
        // NOTE: the console bounds the group index here instead of the
        // treasure index, so a group of more than twenty treasures overruns.
        int i = 0;
        for (XmlElement* treasure = child->FirstChildElement(ape::NameHash("treasure"));
             treasure && i < LevelParams::HideoutMechanic::kTreasuresPerGroup;
             treasure = treasure->NextSiblingElement(ape::NameHash("Treasure")), ++i) {
            uint32_t& spawner = block.spawners[group][i];
            treasure->GetHash(ape::NameHash("spawner"), &spawner, spawner);
        }
    }
}

// @func 0x00480E68 ParseHideoutMechanic
void ParseHideoutMechanic(ape::xml::XmlDocument&, XmlElement* element, LevelParams::Mechanic& mechanic)
{
    constexpr uint32_t kElem_LevelSelect = ape::NameHash("LevelSelect");
    constexpr uint32_t kElem_CharacterSelect = ape::NameHash("CharacterSelect");
    constexpr uint32_t kElem_PingPongView = ape::NameHash("PingPongView");
    constexpr uint32_t kElem_Station = ape::NameHash("Selectable");
    constexpr uint32_t kElem_Station9AF3 = ape::NameHash("ArcadeView");
    constexpr uint32_t kElem_CostumeSelect = ape::NameHash("CostumeView");
    constexpr uint32_t kElem_Treasures = 0x8FFEC609u;
    constexpr uint32_t kSly = ape::NameHash("Sly");
    constexpr uint32_t kBentley = ape::NameHash("Bentley");

    LevelParams::HideoutMechanic& out = mechanic.hideout;
    element->GetFloat(0x52265A94u, &out.field_00, 0.0f);
    element->GetHash(0x49E23F80u, &out.field_04, 0);
    element->GetHash(0xC3905B44u, &out.field_08, 0);
    element->GetHash(0x907E07E3u, &out.field_0C, 0);
    out.stationCount = 0;

    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid())
            continue;
        switch (child->GetNameHash()) {
        case kElem_LevelSelect: {
            ReadView(child, out.levelSelect.view);
            static constexpr uint32_t kAttrs[10] = {0x93248323u, 0x0E942BDAu, 0xDB81D879u, 0x85470B15u,
                                                   0x03EC0451u, 0xD0D9B0F0u, 0x5EF64B3Eu, 0xC5A01613u,
                                                   0x928DC2B2u, 0xD8D4CA3Cu};
            for (int i = 0; i < 10; ++i)
                child->GetHash(kAttrs[i], &out.levelSelect.field_10[i], 0);
            break;
        }
        case kElem_CharacterSelect: {
            ReadView(child, out.characterSelect.view);
            static constexpr uint32_t kAttrs[6] = {0x7BB427C9u, 0x48A1D468u, 0x824DD4C6u,
                                                  0x76CC881Fu, 0x43BA34BEu, 0xBC008CB0u};
            for (int i = 0; i < 6; ++i)
                child->GetHash(kAttrs[i], &out.characterSelect.field_10[i], 0);
            break;
        }
        case kElem_PingPongView: {
            auto& s = out.stationBCAA;
            ReadView(child, s.view);
            child->GetHash(ape::NameHash("Player1"), &s.player1, kSly);
            child->GetHash(ape::NameHash("Player2"), &s.player2, kBentley);
            child->GetFloat(ape::NameHash("SpinStrength"), &s.spinStrength, 0.0f);
            child->GetFloat(ape::NameHash("SpeedStrength"), &s.speedStrength, 0.0f);
            child->GetInt(ape::NameHash("maxScore"), &s.maxScore, 3);
            break;
        }
        case kElem_Station:
            ParseHideoutStation(child, out);
            break;
        case kElem_Station9AF3: {
            auto& s = out.station9AF3;
            ReadView(child, s.view);
            child->GetHash(ape::NameHash("InstanceName"), &s.instanceName, s.instanceName);
            child->GetHash(0x0F43FA2Bu, &s.field_1C, 0);
            child->GetHash(0x10B312D6u, &s.field_20, 0);
            child->GetHash(0xCCD3652Eu, &s.field_18, 0);
            child->GetHash(0xD72DF2D3u, &s.field_14, 0);
            break;
        }
        case kElem_CostumeSelect:
            ParseCostumeStation(child, out);
            break;
        case kElem_Treasures:
            ParseTreasureStation(child, out);
            break;
        default:
            break;
        }
    }
    element->GetHash(ape::NameHash("DoorLeft"), &out.doorLeft, 0);
    element->GetHash(ape::NameHash("DoorRight"), &out.doorRight, 0);
}

constexpr uint32_t kElem_Wave = 0x00288AF9u;
constexpr uint32_t kElem_Tag = ape::NameHash("Respawn");
constexpr uint32_t kElem_SpawnEvent = ape::NameHash("Spawn");
constexpr uint32_t kElem_NanoWall = ape::NameHash("NanoWall");
constexpr uint32_t kElem_BlobWall = ape::NameHash("BlobWall");
constexpr uint32_t kElem_Member = ape::NameHash("Entity");

// Reads every child named `name` of `element` with `read`.
template <class Fn>
void ForEachChild(XmlElement* element, uint32_t name, Fn read)
{
    for (XmlElement* child = element->FirstChildElement(name); child; child = child->NextSiblingElement(name))
        read(child);
}

// @func 0x003F0990 ParseAlterEgoMechanic
// The alter ego shooter's waves and tag points. Each wave is placed on the
// mechanic's camera spline at the spot closest to its trigger point, and the
// waves are kept in the order the camera reaches them.
void ParseAlterEgoMechanic(ape::xml::XmlDocument&, XmlElement* element, LevelParams::Mechanic& mechanic)
{
    auto* spline = static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(mechanic.spline, ape::world::kObjType_SplineInstance));
    auto data = std::make_shared<AlterEgoWaves>();

    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (child->GetNameHash() == kElem_Tag) {
            uint32_t tag = 0;
            child->GetHash(ape::NameHash("Point"), &tag, 0);
            data->tags.push_back(tag);
            continue;
        }
        if (child->GetNameHash() != kElem_Wave)
            continue;

        AlterEgoWaveDesc& wave = data->waves.emplace_back();
        child->GetHash(ape::NameHash("Name"), &wave.name, wave.name);
        child->GetHash(ape::NameHash("TriggerSpawn"), &wave.trigger, wave.trigger);
        wave.setsSpeed = true;
        child->GetFloat(ape::NameHash("SpeedMult"), &wave.speed, 1.0f);

        ForEachChild(child, kElem_SpawnEvent, [&](XmlElement* e) {
            wave.events.emplace_back().Parse(e);
        });
        ForEachChild(child, kElem_NanoWall, [&](XmlElement* e) {
            AlterEgoGroupDesc& group = wave.groups.emplace_back();
            e->GetHash(ape::NameHash("Spline"), &group.spline, 0);
            e->GetHash(kElem_Member, &group.entity, 0);
            e->GetInt(ape::NameHash("Number"), &group.count, 10);
        });
        ForEachChild(child, kElem_BlobWall, [&](XmlElement* e) {
            std::vector<uint32_t>& names = wave.formationNames.emplace_back();
            ForEachChild(e, kElem_Member, [&](XmlElement* member) {
                uint32_t name = 0;
                member->GetHash(ape::NameHash("Name"), &name, 0);
                names.push_back(name);
            });
        });
        for (const std::vector<uint32_t>& names : wave.formationNames) {
            gameplay::HackShooterFormationDesc formation;
            formation.names = names.data();
            formation.count = static_cast<int32_t>(names.size());
            wave.formations.push_back(formation);
        }

        if (spline) {
            if (ape::world::ApeObj* trigger = ape::world::FindObject(wave.trigger, ape::world::kObjType_PointInstance)) {
                const ape::Vec3 position = trigger->GetLocal().translation;
                spline->UpdateWorld(false, false);
                wave.splineParam = spline->FindClosestParam(position, nullptr, nullptr);
            }
        }
    }

    // NOTE: the console sorts with an exchange sort (not stable).
    std::stable_sort(data->waves.begin(), data->waves.end(),
                     [](const AlterEgoWaveDesc& a, const AlterEgoWaveDesc& b) { return a.splineParam < b.splineParam; });
    mechanic.alterEgo = std::move(data);
}

} // namespace

// @func 0x0047F108 ParseWindowSilhouette
// Camera, two background colours and up to four characters.
static void ParseWindowSilhouette(XmlElement* element, LevelParams::WindowSilhouette& out)
{
    element->GetHash(ape::NameHash("MeshName"), &out.meshName, out.meshName);
    element->GetHash(ape::NameHash("MatName"), &out.materialName, out.materialName);
    element->GetHash(kAttr_Camera, &out.camera, out.camera);
    element->GetColor(ape::NameHash("BGColor0"), &out.bgColor0, &out.bgColor0);
    element->GetColor(ape::NameHash("BGColor1"), &out.bgColor1, &out.bgColor1);
    XmlElement* child = element->FirstChildElement(kElem_Character);
    for (LevelParams::SilhouetteCharacter& character : out.characters) {
        if (!child)
            break;
        const char* text = nullptr;
        child->GetStringOrNumber(ape::NameHash("LookupName"), &text, "");
        if (text && text[0] != '\0')
            character.text = text;
        child->GetHash(kAttr_Name, &character.name, 0);
        child->GetHash(ape::NameHash("IdleAnim"), &character.idleAnim, 0);
        child->GetHash(ape::NameHash("SpawnPT"), &character.spawnPoint, 0);
        child = child->NextSiblingElement(kElem_Character);
    }
}

// @func 0x0047F310 ParseAnimSequence
// The "SET" steps of a sequence (with a set name) and its name; false
// without steps or name.
static bool ParseAnimSequence(XmlElement* element, LevelParams::AnimSequence& out)
{
    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid() || child->GetNameHash() != kElem_Set)
            continue;
        LevelParams::SequenceStep step;
        child->GetHash(kElem_Set, &step.set, step.set);
        if (step.set == 0)
            continue;
        child->GetFloat(ape::NameHash("duration"), &step.duration, step.duration);
        out.steps.push_back(step);
    }
    if (out.steps.empty())
        return false;
    element->GetHash(kAttr_Name, &out.name, out.name);
    return out.name != 0;
}

// @func 0x0047FCF0 ParseAnimSet
// The groups of a "SET" and its name; false without groups or name.
static bool ParseAnimSet(ape::xml::XmlDocument& document, XmlElement* element, LevelParams::AnimSet& out)
{
    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid() || child->GetNameHash() != kElem_Group)
            continue;
        LevelParams::AnimGroup group;
        if (ParseAnimGroup(document, child, group))
            out.groups.push_back(group);
    }
    if (out.groups.empty())
        return false;
    element->GetHash(kAttr_Name, &out.name, out.name);
    return out.name != 0;
}

// @func 0x0047FFF8 ParseAnimSets
// Layers, SETs and sequences; usable once it has both SETs and sequences.
static void ParseAnimSets(ape::xml::XmlDocument& document, XmlElement* element, LevelParams::AnimSets& out)
{
    element->GetHash(ape::NameHash("StartSequence"), &out.startSequence, out.startSequence);
    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid())
            continue;
        switch (child->GetNameHash()) {
        case kElem_Sequence: {
            LevelParams::AnimSequence sequence;
            if (ParseAnimSequence(child, sequence))
                out.sequences.push_back(std::move(sequence));
            break;
        }
        case kElem_Layer: {
            LevelParams::AnimLayer layer;
            child->GetHash(kAttr_Name, &layer.name, layer.name);
            if (layer.name == 0)
                break;
            child->GetFloat(ape::NameHash("speed"), &layer.speed, layer.speed);
            child->GetInt(ape::NameHash("numSlots"), &layer.count, layer.count);
            if (layer.count == 0)
                break;
            child->GetBool(0x332BE350u, &layer.flag0C, layer.flag0C);
            out.layers.push_back(layer);
            break;
        }
        case kElem_Set: {
            LevelParams::AnimSet set;
            if (ParseAnimSet(document, child, set))
                out.sets.push_back(std::move(set));
            break;
        }
        default:
            break;
        }
    }
    out.valid = !out.sets.empty() && !out.sequences.empty();
}

// @func 0x00481828 ParseMechanic
// The kind named by "type" and its block.
static void ParseMechanic(ape::xml::XmlDocument& document, XmlElement* element, LevelParams& params)
{
    uint32_t type = 0;
    if (element->GetHash(kAttr_Type, &type, 0) != 0)
        return;
    LevelParams::Mechanic& mechanic = params.mechanic;
    switch (type) {
    case kMech_Hideout:
        params.field_1544 = LevelParams::kMechanic_Hideout;
        ParseHideoutMechanic(document, element, mechanic);
        break;
    case kMech_SystemCracker:
        params.field_1544 = LevelParams::kMechanic_SystemCracker;
        element->GetHash(kAttr_Camera, &mechanic.character, 0);
        break;
    case kMech_AlterEgo:
        params.field_1544 = LevelParams::kMechanic_AlterEgo;
        element->GetHash(kElem_Character, &mechanic.character, 0);
        element->GetHash(kAttr_Camera, &mechanic.camera, 0);
        element->GetHash(ape::NameHash("spline"), &mechanic.spline, 0);
        element->GetFloat(ape::NameHash("SpeedMin"), &mechanic.speedMin, 2.0f);
        element->GetFloat(ape::NameHash("SpeedMax"), &mechanic.speedMax, 10.0f);
        element->GetFloat(ape::NameHash("OffsetMin"), &mechanic.offsetMin, 0.05f);
        element->GetFloat(ape::NameHash("offsetMax"), &mechanic.offsetMax, 0.95f);
        element->GetFloat(0x00F35D02u, &mechanic.field_1C, 0.2f);
        element->GetFloat(ape::NameHash("damping"), &mechanic.damping, 0.0f);
        ParseAlterEgoMechanic(document, element, mechanic);
        break;
    case kMech_2:
        params.field_1544 = LevelParams::kMechanic_SparkRunner;
        break;
    default:
        break;
    }
}

// @func 0x00481A88 CreateLevelParams
LevelParams* CreateLevelParams(ape::xml::XmlDocument& document, ape::xml::XmlElement* element)
{
    auto* params = new LevelParams();
    if (const char* headline = element->GetString("headlineString"); headline && headline[0] != '\0')
        ape::StrNCopy(params->headline, headline, 0x20);

    element->GetHash(ape::NameHash("StartLevelScript"), &params->hash1574, params->hash1574);
    element->GetHash(0x9BBEF6A2u, &params->hash1584, params->hash1584);
    element->GetHash(ape::NameHash("EndLevelScript"), &params->hash1580, params->hash1580);
    element->GetHash(0xD50DD913u, &params->hash1578, params->hash1578);
    element->GetHash(ape::NameHash("PreGoalsSetupScript"), &params->hash157C, params->hash157C);
    element->GetHash(ape::NameHash("DestLevel"), &params->destLevel, params->destLevel);
    const uint32_t hashNames[5] = {ape::NameHash("RestartJob"), ape::NameHash("WinJob"), ape::NameHash("QuitJob"), ape::NameHash("QuitEpisode"), ape::NameHash("QuitLevel")};
    for (int i = 0; i < 5; ++i)
        element->GetHash(hashNames[i], &params->hashes158C[i], 0);
    element->GetHash(ape::NameHash("DestObj"), &params->destObj, params->destObj);
    element->GetHash(ape::NameHash("DisguiseOverride"), &params->hash15A4, params->hash15A4);
    element->GetFloat(ape::NameHash("CullDist"), &params->float15A8, params->float15A8);
    element->GetFloat(0xDE2FF597u, &params->float15AC, params->float15AC);
    element->GetFloat(0xE13E6457u, &params->float15B0, params->float15B0);
    element->GetBool(0x08238898u, &params->bool15B4, params->bool15B4);
    element->GetFloat(0xDDFBCF87u, &params->float15B8, params->float15B8);
    element->GetBool(0xE5A96F17u, &params->bool15BC, params->bool15BC);
    element->GetHash(0xFA12E627u, &params->hash15C0, params->hash15C0);
    for (const FlagAttribute& flag : kFlagAttributes)
        ReadFlag(element, flag.name, flag.bit, params->flags);
    bool flag15C8 = params->field_15C8 != 0;
    element->GetBool(ape::NameHash("MidLevel"), &flag15C8, flag15C8);
    params->field_15C8 = flag15C8 ? 1 : 0;
    // NOTE: the console also reads the int attribute 0xC2E2D454 and drops it.
    params->field_15CC = 0;

    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const uint32_t name = child->IsValid() ? child->GetNameHash() : 0;
        switch (name) {
        case kElem_WindowSilhouette:
            params->silhouettes.emplace_back();
            ParseWindowSilhouette(child, params->silhouettes.back());
            break;
        case kElem_Radar: {
            LevelParams::RadarDef radar;
            const uint32_t names[4] = {ape::NameHash("CreateMarker"), 0x36B2F929u, 0xF479AF0Bu, 0xD704CE34u};
            for (int i = 0; i < 4; ++i)
                child->GetBool(names[i], &radar.flags[i], radar.flags[i]);
            params->radar.push_back(radar);
            break;
        }
        case kElem_Mechanic:
            ParseMechanic(document, child, *params);
            break;
        case kElem_Headline: {
            LevelParams::JobHeadline headline;
            child->GetHash(ape::NameHash("jobId"), &headline.jobName, 0);
            if (const char* text = child->GetString("headlineString"); text && text[0] != '\0')
                ape::StrNCopy(headline.text, text, 0x20);
            params->jobHeadlines.push_back(headline);
            break;
        }
        case kElem_AnimSets:
            ParseAnimSets(document, child, params->animSets);
            break;
        case kElem_Player: {
            LevelParams::PlayerDef player;
            if (const char* defName = child->GetString("playerControllableDefName"))
                ape::StrNCopy(player.defName, defName, 0x20);
            child->GetHash(ape::NameHash("playerControllableDefName"), &player.defNameHash, player.defNameHash);
            if (XmlElement* abilities = child->FirstChildElement(kElem_Abilities)) {
                for (int i = 0; i < entity::kAbilityCount; ++i) {
                    bool enabled = false;
                    if (abilities->GetBool(entity::AbilityHash(i), &enabled, false) == 0 && enabled)
                        player.abilities[i >> 5] |= 1u << (i & 31);
                }
            }
            child->GetBool(ape::NameHash("PlayerAI"), &player.flag38, player.flag38);
            child->GetBool(0x68420EF9u, &player.flag39, player.flag39);
            params->players.push_back(player);
            break;
        }
        default:
            // Unknown elements: the console formats a warning with the
            // document path.
            (void)document.GetDocumentPath();
            break;
        }
    }
    return params;
}

} // namespace sly
