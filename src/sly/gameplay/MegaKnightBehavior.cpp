// openTIT - Mega knight boss behaviour and stamp data (0x00302DA8-0x00303CEC).
#include "sly/gameplay/MegaKnightBehavior.h"

#include "ape/core/ApeString.h"
#include "ape/memory/ApeMem.h"
#include "ape/xml/ApeXml.h"
#include "platform/Platform.h"

#include <cstring>
#include <new>

namespace sly {
namespace gameplay {

namespace {

constexpr uint32_t kHash_Name     = ape::NameHash("Name");
constexpr uint32_t kHash_Sequence = ape::NameHash("Sequence");
constexpr uint32_t kHash_Time     = ape::NameHash("Time");
constexpr uint32_t kHash_Delay    = ape::NameHash("Delay");
constexpr uint32_t kHash_Count    = ape::NameHash("count");
constexpr uint32_t kHash_EaseIn   = ape::NameHash("EaseIn");
constexpr uint32_t kHash_A = 0x41u, kHash_R = 0x52u, kHash_X = 0x58u, kHash_Y = 0x59u;

// Stamp element names.
constexpr uint32_t kStamp_Pause  = ape::NameHash("Pause");
constexpr uint32_t kStamp_Angle  = ape::NameHash("angle");
constexpr uint32_t kStamp_Offset = ape::NameHash("offset");

// Action element names.
constexpr uint32_t kAction_Camera      = ape::NameHash("Camera");
constexpr uint32_t kAction_Move        = ape::NameHash("Missile");
constexpr uint32_t kAction_Count       = 0x651BDBA8u;
constexpr uint32_t kAction_GroundSmash = ape::NameHash("GroundSmash");
constexpr uint32_t kAction_Pause       = ape::NameHash("Pause");
constexpr uint32_t kAction_Laser       = ape::NameHash("Laser");
constexpr uint32_t kAction_StampMove   = ape::NameHash("MissileStamp");

// "Entity.MegaKnight.Laser.DefaultDuration" and "Entity.MegaKnight.Missile.LeadDist".
constexpr float kDefaultLaserTime = 10.0f;
constexpr float kDefaultMoveParam = 5.0f;

// The console copies names unbounded into 32-byte buffers.
void CopyName(char (&dst)[0x20], const char* src)
{
    std::strncpy(dst, src, sizeof dst - 1);
    dst[sizeof dst - 1] = '\0';
}

uint32_t ElementHash(XmlElement* element)
{
    return element->IsValid() ? element->GetNameHash() : 0;
}

} // namespace

// @func 0x00302DA8 MegaKnightStamp::Parse
void MegaKnightStamp::Parse(XmlElement* element)
{
    const uint32_t kind = ElementHash(element);
    if (kind == kStamp_Pause) {
        type = kPause;
    } else if (kind == kStamp_Angle) {
        element->GetFloat(kHash_A, &a, a);
        element->GetFloat(kHash_R, &b, b);
        type = kAngle;
    } else if (kind == kStamp_Offset) {
        element->GetFloat(kHash_X, &a, a);
        element->GetFloat(kHash_Y, &b, b);
        type = kOffset;
    } else {
        plat::Log(plat::LogLevel::Warning, "unknown megaknight stamp type '%u'\n", kind);
    }
    element->GetFloat(kHash_Delay, &delay, delay);
    element->GetBool(0x042B7A7Bu, &flag, flag);
}

// @func 0x00302F14 MegaKnightGroundSmashAction::Parse
void MegaKnightGroundSmashAction::Parse(XmlElement* element)
{
    if (const char* name = element->GetString(kHash_Sequence))
        CopyName(sequence, name);
}

// @func 0x00302F6C MegaKnightLaserAction::Parse
void MegaKnightLaserAction::Parse(XmlElement* element)
{
    element->GetFloat(kHash_Time, &time, kDefaultLaserTime);
}

void MegaKnightMoveParams::Parse(XmlElement* element)
{
    element->GetFloat(0x94A773B8u, &field_30, field_30);
    element->GetFloat(ape::NameHash("fallHeight"), &fallHeight, fallHeight);
    element->GetFloat(0xC687E664u, &field_38, field_38);
    element->GetFloat(0xC3C5F05Bu, &field_3C, field_3C);
    element->GetFloat(0x85AEB11Cu, &field_40, field_40);
    element->GetFloat(ape::NameHash("LeadDist"), &leadDist, leadDist);
}

// @func 0x00302FB0 MegaKnightMoveAction::Parse
void MegaKnightMoveAction::Parse(XmlElement* element)
{
    int32_t ignored = 0;
    element->GetInt(0xF95DFD73u, &ignored, 0);
    field_04 = 0;
    params.Parse(element);
}

// @func 0x003030E8 MegaKnightStampMoveAction::Parse
void MegaKnightStampMoveAction::Parse(XmlElement* element)
{
    element->GetHash(ape::NameHash("StampName"), &target, target);
    element->GetFloat(ape::NameHash("UnitSize"), &unitSize, unitSize);
    element->GetFloat(ape::NameHash("TimeScalar"), &timeScalar, timeScalar);
    element->GetBool(0x78833C19u, &field_64, field_64);
    if (XmlElement* child = element->FirstChildElement())
        stamp.Parse(child);
    params.Parse(element);
}

// @func 0x00303298 MegaKnightCountAction::Parse
void MegaKnightCountAction::Parse(XmlElement* element)
{
    int32_t ignored = 0;
    element->GetInt(kHash_Count, &ignored, 0);
    count = 0;
}

// @func 0x003032EC MegaKnightPauseAction::Parse
void MegaKnightPauseAction::Parse(XmlElement* element)
{
    element->GetFloat(kHash_Time, &time, time);
}

// @func 0x00303328 MegaKnightCameraAction::Parse
void MegaKnightCameraAction::Parse(XmlElement* element)
{
    element->GetHash(kHash_Name, &name, name);
    element->GetFloat(kHash_EaseIn, &easeIn, easeIn);
}

// Reads the name and one action per child element.
// @func 0x0030339C MegaKnightBehavior::Parse
void MegaKnightBehavior::Parse(XmlElement* element)
{
    if (const char* text = element->GetString(kHash_Name))
        CopyName(name, text);
    element->GetHash(kHash_Name, &nameHash, nameHash);
    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid())
            continue;
        MegaKnightAction* action = nullptr;
        switch (child->GetNameHash()) {
        case kAction_Camera: action = new MegaKnightCameraAction(); break;
        case kAction_Move: {
            auto* move = new MegaKnightMoveAction();
            move->params.leadDist = kDefaultMoveParam;
            action = move;
            break;
        }
        case kAction_Count: action = new MegaKnightCountAction(); break;
        case kAction_GroundSmash: action = new MegaKnightGroundSmashAction(); break;
        case kAction_Pause: action = new MegaKnightPauseAction(); break;
        case kAction_Laser: action = new MegaKnightLaserAction(); break;
        case kAction_StampMove: {
            auto* move = new MegaKnightStampMoveAction();
            move->params.leadDist = kDefaultMoveParam;
            action = move;
            break;
        }
        default:
            plat::Log(plat::LogLevel::Warning, "unknown megaknight behavior action '%u'\n",
                      child->GetNameHash());
            continue;
        }
        action->Parse(child);
        actions.PushBack(action);
    }
}

// Reads the name and one stamp per "offset" / "angle" / "Pause" child.
// @func 0x0030386C MegaKnightStampSet::Parse
void MegaKnightStampSet::Parse(XmlElement* element)
{
    const char* text = element->GetString(kHash_Name);
    CopyName(name, text ? text : "NoName");
    element->GetHash(kHash_Name, &nameHash, nameHash);
    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid())
            continue;
        const uint32_t kind = child->GetNameHash();
        if (kind != kStamp_Angle && kind != kStamp_Pause && kind != kStamp_Offset) {
            plat::Log(plat::LogLevel::Warning, "Unknown Stamp Command in stamp: '%s'\n", name);
            continue;
        }
        MegaKnightStamp stamp;
        stamp.Parse(child);
        stamps.PushBack(stamp);
    }
}

// @func 0x00303A4C MegaKnightDef::~MegaKnightDef
// @func 0x00303CEC MegaKnightDef::~MegaKnightDef (deleting)
MegaKnightDef::~MegaKnightDef()
{
    for (MegaKnightCameraDef*& camera : cameras) {
        ape::MemFree(camera);
        camera = nullptr;
    }
    cameras.Clear();
    for (MegaKnightBehavior*& behavior : behaviors) {
        if (!behavior)
            continue;
        for (MegaKnightAction*& action : behavior->actions) {
            delete action;
            action = nullptr;
        }
        delete behavior;
        behavior = nullptr;
    }
    behaviors.Clear();
    for (MegaKnightStampSet*& set : stampSets) {
        delete set;
        set = nullptr;
    }
    stampSets.Clear();
}

} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {

namespace {

constexpr uint32_t kElem_Camera = ape::NameHash("MegaKnightCameraDef");  // NOTE: name unknown (camera records)
constexpr uint32_t kElem_Behavior = ape::NameHash("BEHAVIOR");
constexpr uint32_t kElem_StampSet = ape::NameHash("MissileStamp");
constexpr uint32_t kAttr_Name = ape::NameHash("name");
// The camera record's values (MegaKnightCameraDef::values / easeTime).
constexpr uint32_t kAttr_CameraValues[3] = {0x2A786531u, 0x99F2F517u, 0xABB0AF23u};   // NOTE: names unknown
constexpr uint32_t kAttr_CameraEaseTime = ape::NameHash("EaseInTime");

// The mega knight's description: the actor's.
struct MegaKnightDefDesc : entity::ActorDefDesc {
    explicit MegaKnightDefDesc(const entity::EntityDefDesc& loader) : ActorDefDesc(loader) {}
    // NOTE: the console warns (with the document path) when the parent is
    // not a mega knight definition.
    // @func 0x003078D8 MegaKnightDefDesc::Parse
    void Parse(XmlElement* root, XmlElement* elem, const entity::EntityDefDesc& loader, const entity::EntityDef* parent)
    {
        ActorDefDesc::Parse(root, elem, loader, parent);
    }
};

} // namespace

// @func 0x0030743C MegaKnightDef::LoadLists
void MegaKnightDef::LoadLists(XmlElement* element)
{
    for (XmlElement* child = element->FirstChildElement(kElem_Camera); child;
         child = child->NextSiblingElement(kElem_Camera)) {
        // Camera records are plain blocks freed with MemFree.
        auto* camera = new (ape::MemAlloc(sizeof(MegaKnightCameraDef))) MegaKnightCameraDef();
        if (const char* text = child->GetString(kAttr_Name))
            std::strcpy(camera->nameText, text);
        child->GetHash(kAttr_Name, &camera->name, camera->name);
        for (int i = 0; i < 3; ++i)
            child->GetFloat(kAttr_CameraValues[i], &camera->values[i], camera->values[i]);
        child->GetFloat(kAttr_CameraEaseTime, &camera->easeTime, camera->easeTime);
        cameras.PushBack(camera);
    }
    for (XmlElement* child = element->FirstChildElement(kElem_Behavior); child;
         child = child->NextSiblingElement(kElem_Behavior)) {
        auto* behavior = new MegaKnightBehavior();
        behavior->Parse(child);
        behaviors.PushBack(behavior);
    }
    for (XmlElement* child = element->FirstChildElement(kElem_StampSet); child;
         child = child->NextSiblingElement(kElem_StampSet)) {
        auto* set = new MegaKnightStampSet();
        set->Parse(child);
        stampSets.PushBack(set);
    }
}

// @func 0x00307A78 CreateMegaKnightDef
entity::EntityDef* CreateMegaKnightDef(XmlElement* root, XmlElement* elem, const entity::EntityDefDesc& loader,
                                       const entity::EntityDef* parent)
{
    MegaKnightDefDesc desc(loader);
    desc.Parse(root, elem, loader, parent);
    auto* def = new MegaKnightDef(desc);
    def->LoadLists(elem);
    delete desc.parts;
    return def;
}

} // namespace gameplay
} // namespace sly
