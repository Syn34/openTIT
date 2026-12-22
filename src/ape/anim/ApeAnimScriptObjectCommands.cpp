// openTIT - Built-in anim script commands that act on world objects.
#include "ape/anim/ApeAnimScriptObjectCommands.h"

#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "ape/level/ApeGuiScript.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/xml/ApeXml.h"
#include "ape/input/ApeInputDevice.h"
#include "ape/world/ApeRegions.h"
#include "agl/AglParticleProps.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglPostProc.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeRenderNode.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeSceneSetup.h"
#include "ape/sys/ApeGeometry.h"

#include <algorithm>
#include <cmath>

namespace ape {

namespace {
constexpr uint32_t kAttrObject = AnimHash("object");
constexpr uint32_t kAttrObjectHash = AnimHash("ObjectHash");
constexpr uint32_t kAttrTarget = AnimHash("Target");
constexpr uint32_t kAttrTargetHash = AnimHash("TargetHash");
constexpr uint32_t kAttrPart = AnimHash("part");
constexpr uint32_t kAttrDef = AnimHash("def");
constexpr uint32_t kAttrDefHash = AnimHash("defHash");
constexpr uint32_t kAttrCloneDef = AnimHash("CloneDef");
constexpr uint32_t kAttrHideDef = AnimHash("HideDef");
constexpr uint32_t kAttrTranslationOnly = AnimHash("TranslationOnly");
constexpr uint32_t kAttrInheritScale = AnimHash("InheritScale");
constexpr uint32_t kAttrLocator = AnimHash("Locator");
constexpr uint32_t kAttrLocatorHash = 0xABA3F684u;    // NOTE: name unknown
constexpr uint32_t kAttrFlag11605B48 = 0x11605B48u;   // NOTE: name unknown
constexpr uint32_t kAttrVisible = AnimHash("visible");
constexpr uint32_t kAttrFromWorld = 0x6334AE6Fu;      // NOTE: name unknown
constexpr uint32_t kAttrFlagF5897C08 = 0xF5897C08u;   // NOTE: name unknown
constexpr uint32_t kAttrSetDirty = AnimHash("SetDirty");
constexpr uint32_t kAttrFov = AnimHash("FOV");
constexpr uint32_t kAttrOcclPlaneHash = 0x3F4EC4ADu;  // NOTE: name unknown
constexpr uint32_t kAttrActive = AnimHash("active");
constexpr uint32_t kAttrEnabled = AnimHash("enabled");
constexpr uint32_t kAttrVar = AnimHash("var");
constexpr uint32_t kAttrRate = AnimHash("rate");
constexpr uint32_t kAttrPlaneDist = AnimHash("PlaneDist");
constexpr uint32_t kAttrBounce = AnimHash("bounce");
constexpr uint32_t kAttrDecay = AnimHash("Decay");
constexpr uint32_t kAttrAmplitude = AnimHash("Amplitude");
constexpr uint32_t kAttrMaterial = AnimHash("Material");
constexpr uint32_t kAttrMaterialHash = AnimHash("materialHash");
constexpr uint32_t kAttrAdd = AnimHash("add");
constexpr uint32_t kAttrColor = AnimHash("Color");
constexpr uint32_t kAttrColorVars[4] = {AnimHash("VarR"), AnimHash("VarG"), AnimHash("VarB"), AnimHash("VarA")};
constexpr uint32_t kAttrFlag54FEB607 = 0x54FEB607u;   // NOTE: name unknown
constexpr uint32_t kAttrEnable = AnimHash("enable");
constexpr uint32_t kAttrResetTime = AnimHash("ResetTime");
constexpr uint32_t kAttrScale = AnimHash("Scale");
constexpr uint32_t kAttrMatrix = AnimHash("matrix");
constexpr uint32_t kAttrAttachField1C = 0xFB888634u;  // NOTE: name unknown
constexpr uint32_t kAttrAttachFlag7 = 0x72C27306u;    // NOTE: name unknown
constexpr uint32_t kAttrAttachFlag6 = 0xE48AEDBDu;    // NOTE: name unknown
constexpr uint32_t kAttrAttachFlag5 = 0xFF40848Eu;    // NOTE: name unknown
constexpr uint32_t kAttrAttachFlag4 = 0x96423570u;    // NOTE: name unknown
constexpr uint32_t kAttrAttachFlag3D = 0x7631EAF5u;   // NOTE: name unknown
constexpr uint32_t kAttrPos[3] = {AnimHash("posX"), AnimHash("posY"), AnimHash("posZ")};
constexpr uint32_t kAttrRot[3] = {AnimHash("rotX"), AnimHash("rotY"), AnimHash("rotZ")};
constexpr uint32_t kAttrLocal = AnimHash("local");
constexpr uint32_t kAttrVarPos[3] = {AnimHash("varposX"), AnimHash("varposY"), AnimHash("varposZ")};
constexpr uint32_t kAttrVarRot[3] = {AnimHash("varrotX"), AnimHash("varrotY"), AnimHash("varrotZ")};
constexpr uint32_t kAttrWorld[3] = {AnimHash("worldX"), AnimHash("worldY"), AnimHash("worldZ")};
constexpr uint32_t kAttrVariable = AnimHash("variable");
constexpr uint32_t kAttrFrom = AnimHash("From");
constexpr uint32_t kAttrFromVar = AnimHash("FromVar");
constexpr uint32_t kAttrTo = AnimHash("To");
constexpr uint32_t kAttrToVar = AnimHash("ToVar");
constexpr uint32_t kAttrDuration = AnimHash("Duration");
constexpr uint32_t kAttrDurationVar = AnimHash("DurationVar");
constexpr uint32_t kAttrFlag71B29C0F = 0x71B29C0Fu;   // NOTE: name unknown
constexpr uint32_t kAttrScript = AnimHash("script");

AnimScriptObjectHooks g_objectHooks;

// Visits `object` and, with `children`, its immediate children (the
// console's loop goes to the first child, then along its siblings).
template <typename Fn>
void ForObjectAndChildren(ApeRefCounted* object, bool children, Fn&& fn)
{
    bool inChildren = false;
    while (object) {
        fn(object);
        if (!children)
            return;
        if (inChildren) {
            object = g_objectHooks.nextSibling ? g_objectHooks.nextSibling(object) : nullptr;
        } else {
            inChildren = true;
            object = g_objectHooks.firstChild ? g_objectHooks.firstChild(object) : nullptr;
        }
    }
}

world::ApeObj* WorldObjectOf(ApeRefCounted* object)
{
    return object && g_objectHooks.asWorldObject ? g_objectHooks.asWorldObject(object) : nullptr;
}

agl::AglEmitProperties* EmitterPropertiesOf(ApeRefCounted* object)
{
    return g_objectHooks.emitterProperties ? g_objectHooks.emitterProperties(object) : nullptr;
}

void WarnName(uint32_t nameHash)
{
    (void)TempHexString(nameHash);
}

// "name" given as a hash attribute, else an int attribute with the hash.
uint32_t ReadHashOrInt(xml::XmlElement* element, uint32_t hashAttr, uint32_t intAttr)
{
    uint32_t value = 0;
    if (element->GetHash(hashAttr, &value, 0) == xml::kQuery_Ok)
        return value;
    int32_t intValue = 0;
    element->GetInt(intAttr, &intValue, 0);
    return (uint32_t)intValue;
}

// Object operand given as a string attribute (hashed at load time).
uint32_t ReadObjectName(xml::XmlElement* element)
{
    if (const char* name = element->GetString("object"))
        return HashNameNoCase(name);
    int32_t value = 0;
    element->GetInt(kAttrObjectHash, &value, 0);
    return (uint32_t)value;
}

bool ReadBool(xml::XmlElement* element, uint32_t attr, bool defaultValue)
{
    bool value = defaultValue;
    element->GetBool(attr, &value, defaultValue);
    return value;
}

Vec3 ReadVec3(xml::XmlElement* element, uint32_t attr, const Vec3& defaultValue)
{
    float value[3] = {defaultValue.x, defaultValue.y, defaultValue.z};
    element->GetVec3(attr, value, value);
    return {value[0], value[1], value[2], 0.0f};
}
} // namespace

AnimScriptObjectHooks& GetAnimScriptObjectHooks()
{
    return g_objectHooks;
}

uint32_t ReadObjectOperand(xml::XmlElement* element)
{
    return ReadHashOrInt(element, kAttrObject, kAttrObjectHash);
}

// ---------------------------------------------------------------------------
// SwapDef

// @func 0x004CA4E0 ApeAnimScriptSwapDefCommand::~ApeAnimScriptSwapDefCommand
// @func 0x004CA4F0 ApeAnimScriptSwapDefCommand::~ApeAnimScriptSwapDefCommand (deleting)
ApeAnimScriptSwapDefCommand::~ApeAnimScriptSwapDefCommand() = default;

// @func 0x004CA534 ApeAnimScriptSwapDefCommand::Create
ApeAnimScriptCommand* ApeAnimScriptSwapDefCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptSwapDefCommand();
    command->m_object = ReadObjectOperand(element);
    element->GetHash(kAttrDef, &command->m_def, 0);
    command->m_cloneDef = ReadBool(element, kAttrCloneDef, false);
    return command;
}

// @func 0x004CA668 ApeAnimScriptSwapDefCommand::Execute
void ApeAnimScriptSwapDefCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    world::ApeObj* object = WorldObjectOf(instance->ResolveObject(m_object, false));
    ApeRefCounted* source = instance->ResolveObject(m_def, false);
    if (!object || !object->GetDef())
        return;

    world::ApeDef* def = nullptr;
    if (source) {
        world::ApeObj* sourceObject = WorldObjectOf(source);
        def = sourceObject ? sourceObject->GetDef() : nullptr;
    } else {
        // No such object: a geometry definition of that name.
        def = *world::ApeTDefList<world::ApeGeomDef>::Map().Find(m_def);
    }
    if (!def || def->GetType() != object->GetDef()->GetType())
        return;
    if (m_cloneDef && def->GetType() == world::kObjType_GeomDef) {
        world::ApeGeomDef* clone = static_cast<world::ApeGeomDef*>(def)->Clone();
        object->SetDef(clone);
        clone->Release();   // the object holds its own reference
    } else {
        object->SetDef(def);
    }
}

// @func 0x004CA874 ApeAnimScriptSwapDefCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptSwapDefCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// SetObject

// @func 0x004C1CB8 ApeAnimScriptSetObjectCommand::~ApeAnimScriptSetObjectCommand
// @func 0x004C1CC8 ApeAnimScriptSetObjectCommand::~ApeAnimScriptSetObjectCommand (deleting)
ApeAnimScriptSetObjectCommand::~ApeAnimScriptSetObjectCommand() = default;

// @func 0x004C1D0C ApeAnimScriptSetObjectCommand::Create
ApeAnimScriptCommand* ApeAnimScriptSetObjectCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptSetObjectCommand();
    command->m_object = ReadObjectOperand(element);
    command->m_target = ReadHashOrInt(element, kAttrTarget, kAttrTargetHash);
    element->GetHash(kAttrPart, &command->m_part, 0);
    element->GetBool(kAttrFromWorld, &command->m_fromWorld, false);
    return command;
}

// @func 0x004C1E6C ApeAnimScriptSetObjectCommand::Execute
void ApeAnimScriptSetObjectCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state)
{
    ApeAnimScriptVar* var = instance->FindVar(m_target);
    if (!var) {
        WarnName(m_target);
        return;
    }
    if (var->GetType() != AnimScriptVarType::Object)
        return;
    ApeRefCounted* object = instance->ResolveObject(m_object, m_fromWorld);
    if (!object) {
        WarnName(m_object);
        return;
    }
    if (m_part) {
        ApeRefCounted* part = g_objectHooks.findPart ? g_objectHooks.findPart(object, m_part) : nullptr;
        if (part)
            object = part;
        else
            WarnName(m_part);
    }
    auto* objectVar = static_cast<ApeAnimScriptObjectVar*>(var);
    objectVar->SetObject(object);
    objectVar->SetNotifyObject(false);
}

// @func 0x004C1FDC ApeAnimScriptSetObjectCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptSetObjectCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// SpawnObject

// @func 0x004C1FE4 ApeAnimScriptSpawnObjectCommand::ApeAnimScriptSpawnObjectCommand
ApeAnimScriptSpawnObjectCommand::ApeAnimScriptSpawnObjectCommand(xml::XmlElement* element)
{
    m_def = ReadHashOrInt(element, kAttrDef, kAttrDefHash);
    m_object = ReadObjectOperand(element);
    m_target = ReadHashOrInt(element, kAttrTarget, kAttrTargetHash);
    element->GetHash(kAttrPart, &m_part, 0);
    m_locator = ReadHashOrInt(element, kAttrLocator, kAttrLocatorHash);
    m_cloneDef = ReadBool(element, kAttrCloneDef, m_cloneDef);
    m_hideDef = ReadBool(element, kAttrHideDef, m_hideDef);
    m_translationOnly = ReadBool(element, kAttrTranslationOnly, m_translationOnly);
    m_inheritScale = ReadBool(element, kAttrInheritScale, m_inheritScale);
    m_flag11605B48 = ReadBool(element, kAttrFlag11605B48, m_flag11605B48);
    bool visible = false;
    if (element->GetBool(kAttrVisible, &visible, false) == xml::kQuery_Ok)
        m_visible = visible ? 1 : 0;
}

// @func 0x00794210 ApeAnimScriptSpawnObjectCommand::~ApeAnimScriptSpawnObjectCommand
// @func 0x00794220 ApeAnimScriptSpawnObjectCommand::~ApeAnimScriptSpawnObjectCommand (deleting)
ApeAnimScriptSpawnObjectCommand::~ApeAnimScriptSpawnObjectCommand() = default;

// @func 0x004C2324 ApeAnimScriptSpawnObjectCommand::Create
ApeAnimScriptCommand* ApeAnimScriptSpawnObjectCommand::Create(xml::XmlElement* element) const
{
    return new ApeAnimScriptSpawnObjectCommand(element);
}

namespace {

// Renames the descendants of a spawned object "ch00_<name>", "ch01_<name>"...
struct ChildRenaming {
    world::ApeObj* root;
    uint32_t next;
};

// @func 0x004CF214 RenameSpawnedChild
bool RenameSpawnedChild(world::ApeObj* child, void* arg)
{
    auto* renaming = static_cast<ChildRenaming*>(arg);
    const uint32_t index = renaming->next++;
    child->SetName(TempFormat("ch%02x_%s", index, renaming->root->GetName()), true);
    return true;
}

void RenameSpawnedChildren(world::ApeObj* root)
{
    if (!root->GetFirstChild())
        return;
    ChildRenaming renaming = { root, 0 };
    root->ForEachInHierarchy(RenameSpawnedChild, &renaming, false);
}

// Hierarchy search by name hash (objects without a stored hash compare the
// hash of their name).
struct ChildSearch {
    uint32_t nameHash;
    world::ApeObj* found;
};

bool MatchChildName(world::ApeObj* object, void* arg)
{
    auto* search = static_cast<ChildSearch*>(arg);
    uint32_t hash = object->GetNameHash();
    if (hash != search->nameHash && hash == 0)
        hash = HashNameNoCase(object->GetName());
    if (hash != search->nameHash)
        return true;
    search->found = object;
    return false;
}

// The world object behind an object variable or operand.
world::ApeObj* ResolveWorldObject(ApeAnimScriptInstance* instance, uint32_t name)
{
    ApeAnimScriptVar* var = instance->FindVar(name);
    if (var && var->GetType() == AnimScriptVarType::Object) {
        if (world::ApeObj* object = static_cast<ApeAnimScriptObjectVar*>(var)->GetSceneObject())
            return object;
    }
    return WorldObjectOf(instance->ResolveObject(name, false));
}

world::ApeObj* FindInstanceOfType(uint32_t name, uint32_t type)
{
    world::ApeObj** found = world::GetInstanceMap(type).Find(name);
    return found ? *found : nullptr;
}

world::ApeDef* FindDefOfType(uint32_t name, uint32_t type)
{
    world::ApeDef** found = world::GetDefMap(type).Find(name);
    return found ? *found : nullptr;
}

} // namespace

// @func 0x004C2394 ApeAnimScriptSpawnObjectCommand::SpawnClone
world::ApeObj* ApeAnimScriptSpawnObjectCommand::SpawnClone(ApeAnimScriptInstance* instance, uint32_t name,
                                                           world::ApeObj** sourceCache, world::ApeDef** defCache,
                                                           bool cloneDef, bool hideSource, bool cloneFlag20)
{
    if (!*defCache) {
        // An existing object: the variable of that name, else an instance
        // (geometry, emitter, light, then spline).
        world::ApeObj*& source = *sourceCache;
        if (!source) {
            ApeAnimScriptVar* var = instance->FindVar(name);
            if (var && var->GetType() == AnimScriptVarType::Object)
                source = static_cast<ApeAnimScriptObjectVar*>(var)->GetSceneObject();
        }
        if (!source)
            source = world::FindGeomInstance(name);
        for (uint32_t type : { world::kObjType_EmitterInstance, world::kObjType_LightInstance,
                               world::kObjType_SplineInstance }) {
            if (!source)
                source = FindInstanceOfType(name, type);
        }
        if (source) {
            if (hideSource)
                source->SetVisible(false, false);
            uint32_t flags = world::kClone_Children | world::kClone_04 | world::kClone_NoProcAnim;
            if (cloneDef)
                flags |= world::kClone_Def;
            if (cloneFlag20)
                flags |= 0x20;
            world::ApeObj* clone = source->Clone(flags);
            if (!clone)
                return nullptr;   // NOTE: the console does not check
            clone->SetName(TempFormat("%s_clone", source->GetName()), true);
            RenameSpawnedChildren(clone);
            return clone;
        }
    }

    // A definition (geometry, emitter or spline) to make a new instance of.
    world::ApeDef*& def = *defCache;
    for (uint32_t type : { world::kObjType_GeomDef, world::kObjType_EmitterDef, world::kObjType_SplineDef }) {
        if (!def)
            def = FindDefOfType(name, type);
    }
    if (!def)
        return nullptr;
    world::ApeObj* instanceObject = nullptr;
    if (def->GetType() == world::kObjType_GeomDef)
        instanceObject = world::CreateGeomInstance(def, cloneDef);
    else if (def->GetType() == world::kObjType_EmitterDef)
        instanceObject = world::CreateEmitterInstance(def, cloneDef);
    if (!instanceObject)
        return nullptr;
    instanceObject->SetName(TempFormat("%s_inst", def->GetName()), true);
    RenameSpawnedChildren(instanceObject);
    return instanceObject;
}

// @func 0x004C27E0 ApeAnimScriptSpawnObjectCommand::Execute
void ApeAnimScriptSpawnObjectCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* /*state*/)
{
    ApeAnimScriptVar* var = instance->FindVar(m_object);
    if (!var || var->GetType() != AnimScriptVarType::Object)
        return;
    auto* objectVar = static_cast<ApeAnimScriptObjectVar*>(var);
    if (world::ApeObj* previous = objectVar->GetSceneObject()) {
        if (world::ApeObj* parent = previous->GetParent())
            parent->DetachChild(previous);
        objectVar->SetSceneObject(nullptr);
    }
    objectVar->SetAnimController(nullptr);

    if (m_defCache && m_defCache->GetRefCount() == 0)
        m_defCache = nullptr;
    world::ApeObj* spawned =
        SpawnClone(instance, m_def, &m_sourceCache, &m_defCache, m_cloneDef, m_hideDef, m_flag11605B48);
    if (!spawned)
        return;
    objectVar->SetSceneObject(spawned);
    spawned->Release();   // the variable keeps the only reference
    world::AddToDynamicObjects(spawned, true);

    world::ApeObj* target = m_target ? ResolveWorldObject(instance, m_target) : nullptr;
    if (target) {
        // Placement: the target's world transform, moved onto its bone (or
        // child object) "part" and then onto its locator.
        const Matrix34& targetWorld = target->GetWorld();
        Matrix34 placed = targetWorld;
        if (m_part) {
            if (world::ApeSkeleton* skeleton = target->GetSkeleton()) {
                const int bone = skeleton->FindBone(m_part);
                if (bone != -1)
                    world::Matrix34Mul(placed, *skeleton->bones[bone].model, targetWorld);
            } else {
                ChildSearch search = { m_part, nullptr };
                target->ForEachInHierarchy(MatchChildName, &search, false);
                if (search.found)
                    placed = search.found->GetWorld();
            }
        }
        if (m_locator && target->GetDef()) {
            if (world::ApeLocatorSet* locators = target->GetDef()->m_locators) {
                if (const world::ApeLocator* locator = locators->Find(m_locator)) {
                    const Matrix34 attached = placed;
                    world::Matrix34Mul(placed, locator->transform, attached);
                }
            }
        }
        // Only the position follows the attachment when asked to, or for
        // objects flagged by their instance data.
        if (m_translationOnly || (spawned->m_flags & world::kObjFlag_C0)) {
            placed.xAxis = targetWorld.xAxis;
            placed.yAxis = targetWorld.yAxis;
            placed.zAxis = targetWorld.zAxis;
        }
        if (!m_inheritScale)
            Matrix34NormalizeAxes(placed);
        spawned->SetLocalTransform(placed);
        spawned->UpdateWorld(false, false);
    }

    if (m_visible < 2)
        spawned->SetVisible(m_visible != 0, false);
}

// @func 0x004C30B4 ApeAnimScriptSpawnObjectCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptSpawnObjectCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// SetVisible

// @func 0x004C3DC0 ApeAnimScriptSetVisibleCommand::~ApeAnimScriptSetVisibleCommand
// @func 0x004C3DD0 ApeAnimScriptSetVisibleCommand::~ApeAnimScriptSetVisibleCommand (deleting)
ApeAnimScriptSetVisibleCommand::~ApeAnimScriptSetVisibleCommand() = default;

// @func 0x004C3E14 ApeAnimScriptSetVisibleCommand::Create
ApeAnimScriptCommand* ApeAnimScriptSetVisibleCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptSetVisibleCommand();
    command->m_object = ReadObjectOperand(element);
    element->GetHash(kAttrPart, &command->m_part, 0);
    element->GetBool(kAttrVisible, &command->m_visible, false);
    element->GetBool(kAttrFlagF5897C08, &command->m_flagF5897C08, false);
    element->GetBool(kAttrFromWorld, &command->m_fromWorld, false);
    element->GetBool(kAttrSetDirty, &command->m_setDirty, false);
    return command;
}

// @func 0x004C3F9C ApeAnimScriptSetVisibleCommand::Execute
void ApeAnimScriptSetVisibleCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    if (ApeAnimScriptVar* var = instance->FindVar(m_object)) {
        if (var->GetType() == AnimScriptVarType::Material) {
            auto* materialVar = static_cast<ApeAnimScriptMaterialVar*>(var);
            auto* material = static_cast<agl::AglMaterial*>(materialVar->GetMaterial());
            if (!material && materialVar->GetMaterialName())
                material = agl::FindLiveMaterial(materialVar->GetMaterialName());
            // NOTE: material flag 0x20 is taken to be "drawn".
            if (material) {
                material->flags = uint8_t((material->flags & ~agl::AglMaterial::kFlag_20) |
                                          (m_visible ? agl::AglMaterial::kFlag_20 : 0));
            }
            return;
        }
        if (var->GetType() == AnimScriptVarType::Gui) {
            if (auto* gui = static_cast<ApeGuiObject*>(static_cast<ApeAnimScriptGuiVar*>(var)->Resolve()))
                gui->SetVisible(m_visible);
            return;
        }
    }

    ApeRefCounted* object = instance->ResolveObject(m_object, m_fromWorld);
    if (!object)
        return;
    if (m_part) {
        object = g_objectHooks.findPart ? g_objectHooks.findPart(object, m_part) : nullptr;
        if (!object) {
            WarnName(m_part);
            return;
        }
    }
    if (world::ApeObj* worldObject = WorldObjectOf(object)) {
        worldObject->SetVisible(m_visible, m_flagF5897C08);
        if (m_setDirty)
            worldObject->MarkDirty();
    }
}

// @func 0x004C4334 ApeAnimScriptSetVisibleCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptSetVisibleCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// SetFOV

// @func 0x004C4354 ApeAnimScriptSetFovCommand::~ApeAnimScriptSetFovCommand
// @func 0x004C4364 ApeAnimScriptSetFovCommand::~ApeAnimScriptSetFovCommand (deleting)
ApeAnimScriptSetFovCommand::~ApeAnimScriptSetFovCommand() = default;

// @func 0x004C43B0 ApeAnimScriptSetFovCommand::Create
ApeAnimScriptCommand* ApeAnimScriptSetFovCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptSetFovCommand();
    command->m_object = ReadObjectName(element);
    element->GetFloat(kAttrFov, &command->m_fov, 0.0f);
    return command;
}

// @func 0x004C44BC ApeAnimScriptSetFovCommand::Execute
// Sets the field of view of a camera instance.
void ApeAnimScriptSetFovCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    instance->FindVar(m_object);   // NOTE: looked up and ignored on the console
    ApeRefCounted* object = instance->ResolveObject(m_object, false);
    if (object && g_objectHooks.setCameraFov)
        g_objectHooks.setCameraFov(object, m_fov);
}

// @func 0x004C452C ApeAnimScriptSetFovCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptSetFovCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// Occlusion plane

// @func 0x004C4538 ApeAnimScriptOcclusionPlaneCommand::~ApeAnimScriptOcclusionPlaneCommand
// @func 0x004C4548 ApeAnimScriptOcclusionPlaneCommand::~ApeAnimScriptOcclusionPlaneCommand (deleting)
ApeAnimScriptOcclusionPlaneCommand::~ApeAnimScriptOcclusionPlaneCommand() = default;

// @func 0x004C458C ApeAnimScriptOcclusionPlaneCommand::Create
ApeAnimScriptCommand* ApeAnimScriptOcclusionPlaneCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptOcclusionPlaneCommand();
    if (const char* name = element->GetString("occlPlane")) {
        command->m_plane = HashNameNoCase(name);
    } else {
        int32_t value = 0;
        element->GetInt(kAttrOcclPlaneHash, &value, 0);
        command->m_plane = (uint32_t)value;
    }
    element->GetBool(kAttrActive, &command->m_active, false);
    return command;
}

// @func 0x004C4684 ApeAnimScriptOcclusionPlaneCommand::Execute
// Switches the named occluder quad on or off (quad flag bit 0).
void ApeAnimScriptOcclusionPlaneCommand::Execute(ApeAnimScriptInstance* /*instance*/, ApeAnimScriptState* /*state*/)
{
    world::ApeQuad* quad = world::FindQuad(m_plane);
    if (!quad)
        return;
    if (m_active)
        quad->flags |= 1;
    else
        quad->flags &= uint16_t(~1u);
}

// @func 0x004C46EC ApeAnimScriptOcclusionPlaneCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptOcclusionPlaneCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// Enable object

// @func 0x004CC510 ApeAnimScriptEnableObjectCommand::~ApeAnimScriptEnableObjectCommand
// @func 0x004CC520 ApeAnimScriptEnableObjectCommand::~ApeAnimScriptEnableObjectCommand (deleting)
ApeAnimScriptEnableObjectCommand::~ApeAnimScriptEnableObjectCommand() = default;

// @func 0x004CC564 ApeAnimScriptEnableObjectCommand::Create
ApeAnimScriptCommand* ApeAnimScriptEnableObjectCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptEnableObjectCommand();
    command->m_object = ReadObjectOperand(element);
    element->GetBool(kAttrEnabled, &command->m_enabled, false);
    element->GetBool(kAttrFlagF5897C08, &command->m_flagF5897C08, false);
    return command;
}

// @func 0x004CC704 ApeAnimScriptEnableObjectCommand::Execute
void ApeAnimScriptEnableObjectCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    Apply(instance->ResolveObject(m_object, false), m_enabled);
}

// @func 0x004CC68C ApeAnimScriptEnableObjectCommand::Apply
void ApeAnimScriptEnableObjectCommand::Apply(ApeRefCounted* object, bool enabled) const
{
    ForObjectAndChildren(object, m_flagF5897C08, [enabled](ApeRefCounted* node) {
        if (agl::AglEmitProperties* props = EmitterPropertiesOf(node)) {
            // NOTE: bit 4 of the render flags, set by the constructor.
            props->flags2A = static_cast<uint8_t>((props->flags2A & ~0x10) | (enabled ? 0x10 : 0));
        }
    });
}

// @func 0x004CC74C ApeAnimScriptEnableObjectCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptEnableObjectCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// Object rate

// @func 0x004CC754 ApeAnimScriptObjectRateCommand::~ApeAnimScriptObjectRateCommand
// @func 0x004CC764 ApeAnimScriptObjectRateCommand::~ApeAnimScriptObjectRateCommand (deleting)
ApeAnimScriptObjectRateCommand::~ApeAnimScriptObjectRateCommand() = default;

// @func 0x004CC7B0 ApeAnimScriptObjectRateCommand::Create
ApeAnimScriptCommand* ApeAnimScriptObjectRateCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptObjectRateCommand();
    command->m_object = ReadObjectOperand(element);
    element->GetHash(kAttrVar, &command->m_var, 0);
    element->GetFloat(kAttrRate, &command->m_rate, 0.0f);
    element->GetBool(kAttrFlagF5897C08, &command->m_flagF5897C08, false);
    element->GetBool(kAttrFromWorld, &command->m_fromWorld, false);
    return command;
}

// @func 0x004CC928 ApeAnimScriptObjectRateCommand::Execute
void ApeAnimScriptObjectRateCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    if (m_var != 0) {
        ApeAnimScriptVar* var = instance->FindVar(m_var);
        m_rate = (var && var->GetType() == AnimScriptVarType::Float) ? var->GetFloat() : 0.0f;
    }
    if (m_rate < 0.0f)
        m_rate = 0.0f;
    const float rate = m_rate;
    ForObjectAndChildren(instance->ResolveObject(m_object, m_fromWorld), m_flagF5897C08,
                         [rate](ApeRefCounted* node) {
                             if (agl::AglEmitProperties* props = EmitterPropertiesOf(node))
                                 props->emitRate = rate;
                         });
}

// @func 0x004CCA88 ApeAnimScriptObjectRateCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptObjectRateCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// SetDeflector

// @func 0x004CCA9C ApeAnimScriptSetDeflectorCommand::~ApeAnimScriptSetDeflectorCommand
// @func 0x004CCAAC ApeAnimScriptSetDeflectorCommand::~ApeAnimScriptSetDeflectorCommand (deleting)
ApeAnimScriptSetDeflectorCommand::~ApeAnimScriptSetDeflectorCommand() = default;

// @func 0x004CCAF8 ApeAnimScriptSetDeflectorCommand::Create
ApeAnimScriptCommand* ApeAnimScriptSetDeflectorCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptSetDeflectorCommand();
    command->m_object = ReadObjectOperand(element);
    element->GetFloat(kAttrPlaneDist, &command->m_planeDist, 0.0f);
    element->GetFloat(kAttrBounce, &command->m_bounce, 0.0f);
    return command;
}

// @func 0x004CCC30 ApeAnimScriptSetDeflectorCommand::Execute
void ApeAnimScriptSetDeflectorCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    ApeRefCounted* object = instance->ResolveObject(m_object, false);
    agl::AglEmitProperties* props = EmitterPropertiesOf(object);
    world::ApeObj* emitter = WorldObjectOf(object);
    if (!props || !props->collision || !emitter)
        return;
    // Plane through the emitter's (local) position raised by PlaneDist,
    // facing up: n.p + d = 0.
    const Vec3& position = emitter->GetLocal().translation;
    agl::AglCollisionProperty& collision = *props->collision;
    float* plane = collision.planes[0];
    plane[0] = 0.0f;
    plane[1] = 1.0f;
    plane[2] = 0.0f;
    plane[3] = -(position.y + m_planeDist);
    collision.count = 1;
    collision.bounce = m_bounce;
}

// @func 0x004CCD10 ApeAnimScriptSetDeflectorCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptSetDeflectorCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// Rumble

// @func 0x004C5BD0 ApeAnimScriptRumbleCommand::~ApeAnimScriptRumbleCommand
// @func 0x004C5BE0 ApeAnimScriptRumbleCommand::~ApeAnimScriptRumbleCommand (deleting)
ApeAnimScriptRumbleCommand::~ApeAnimScriptRumbleCommand() = default;

// @func 0x004C5C28 ApeAnimScriptRumbleCommand::Create
ApeAnimScriptCommand* ApeAnimScriptRumbleCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptRumbleCommand();
    if (const char* name = element->GetString("controller"))
        command->m_controller = HashNameNoCase(name);
    element->GetFloat(kAttrDecay, &command->m_decay, 0.0f);
    element->GetFloat(kAttrAmplitude, &command->m_amplitude, 0.0f);
    return command;
}

// @func 0x004C5D38 ApeAnimScriptRumbleCommand::Execute
// Vibrates the pad of the controller variable (or the default pad when the
// operand is not a controller variable).
void ApeAnimScriptRumbleCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* /*state*/)
{
    ApeInputDevice* device = g_objectHooks.defaultRumbleDevice;
    ApeAnimScriptVar* var = instance->FindVar(m_controller);
    if (var && var->GetType() == AnimScriptVarType::Controller)
        device = static_cast<ApeAnimScriptControllerVar*>(var)->GetDevice();
    if (device)
        device->StartRumble(m_amplitude, m_decay, 0);
}

// @func 0x004C5DDC ApeAnimScriptRumbleCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptRumbleCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// SetColor

// @func 0x004C96E4 ApeAnimScriptSetColorCommand::ApeAnimScriptSetColorCommand
ApeAnimScriptSetColorCommand::ApeAnimScriptSetColorCommand(xml::XmlElement* element)
{
    m_object = ReadObjectOperand(element);
    m_material = ReadHashOrInt(element, kAttrMaterial, kAttrMaterialHash);
    element->GetBool(kAttrAdd, &m_add, m_add);
    // NOTE: the default colour is an engine constant (0x01164CA0), assumed white.
    const xml::Color8 white = {0xFF, 0xFF, 0xFF, 0xFF};
    xml::Color8 color = white;
    element->GetColor(kAttrColor, &color, &white);
    m_color[0] = color.r;
    m_color[1] = color.g;
    m_color[2] = color.b;
    m_color[3] = color.a;
    for (int i = 0; i < 4; ++i)
        element->GetHash(kAttrColorVars[i], &m_colorVar[i], 0);
}

// @func 0x004C98D4 ApeAnimScriptSetColorCommand::~ApeAnimScriptSetColorCommand
// @func 0x004C98E4 ApeAnimScriptSetColorCommand::~ApeAnimScriptSetColorCommand (deleting)
ApeAnimScriptSetColorCommand::~ApeAnimScriptSetColorCommand() = default;

// @func 0x004C9928 ApeAnimScriptSetColorCommand::Create
ApeAnimScriptCommand* ApeAnimScriptSetColorCommand::Create(xml::XmlElement* element) const
{
    return new ApeAnimScriptSetColorCommand(element);
}

// @func 0x004C99B0 ApeAnimScriptSetColorCommand::ApplyColor
void ApeAnimScriptSetColorCommand::ApplyColor(ApeAnimScriptInstance* instance, uint8_t color[4])
{
    if (m_colorVar[0] || m_colorVar[1] || m_colorVar[2] || m_colorVar[3]) {
        uint8_t channels[4] = {m_color[0], m_color[1], m_color[2], m_color[3]};
        for (int i = 0; i < 4; ++i) {
            ApeAnimScriptVar* var = instance->FindVar(m_colorVar[i]);
            if (!var || var->GetType() != AnimScriptVarType::Float)
                continue;
            // NOTE: the console clamps the value to 0..255 (not 0..1) before
            // scaling it by 255, so values above 1 wrap around.
            const float value = std::min(std::max(var->GetFloat(), 0.0f), 255.0f);
            channels[i] = static_cast<uint8_t>(static_cast<int>(value * 255.0f));
        }
        for (int i = 0; i < 4; ++i)
            m_color[i] = channels[i];
    }
    for (int i = 0; i < 4; ++i)
        color[i] = m_add ? static_cast<uint8_t>(color[i] + m_color[i]) : m_color[i];
}
namespace {

// The world layer's renderer mesh handle is the renderer's topology.
const agl::AglTopology* TopologyOf(const world::AglMesh* mesh)
{
    return reinterpret_cast<const agl::AglTopology*>(mesh);
}

// A colour stored as floats (0..1) seen as bytes (truncated).
void FloatColorToBytes(const float* in, uint8_t* out, int channels)
{
    for (int i = 0; i < channels; ++i)
        out[i] = static_cast<uint8_t>(static_cast<int>(in[i] * 255.0f));
}

void BytesToFloatColor(const uint8_t* in, float* out, int channels)
{
    for (int i = 0; i < channels; ++i)
        out[i] = float(in[i]) * (1.0f / 255.0f);
}

} // namespace

// @func 0x004C9D60 ApeAnimScriptSetColorCommand::Execute
void ApeAnimScriptSetColorCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    ApeAnimScriptVar* var = instance->FindVar(m_object);
    if (!var)
        return;

    // Material colours are floats: tint through a byte copy.
    auto tintMaterial = [&](agl::AglMaterial* material) {
        uint8_t color[4];
        FloatColorToBytes(material->color0, color, 4);
        ApplyColor(instance, color);
        BytesToFloatColor(color, material->color0, 4);
    };

    switch (var->GetType()) {
    case AnimScriptVarType::Gui:
        if (auto* gui = static_cast<ApeGuiObject*>(static_cast<ApeAnimScriptGuiVar*>(var)->Resolve())) {
            xml::Color8 color = gui->GetColor();
            uint8_t bytes[4] = {color.r, color.g, color.b, color.a};
            ApplyColor(instance, bytes);
            gui->SetColor(xml::Color8{bytes[0], bytes[1], bytes[2], bytes[3]});
        }
        return;
    case AnimScriptVarType::Material: {
        auto* materialVar = static_cast<ApeAnimScriptMaterialVar*>(var);
        auto* material = static_cast<agl::AglMaterial*>(materialVar->GetMaterial());
        if (!material && materialVar->GetMaterialName())
            material = agl::FindLiveMaterial(materialVar->GetMaterialName());
        if (material)
            tintMaterial(material);
        return;
    }
    case AnimScriptVarType::Object:
        break;
    default:
        return;
    }

    world::ApeObj* object = static_cast<ApeAnimScriptObjectVar*>(var)->GetSceneObject();
    if (!object)
        return;
    if (object->GetType() == world::kObjType_LightInstance) {
        auto* light = static_cast<world::ApeLightInstance*>(object);
        float rgb[3] = {light->m_color.x, light->m_color.y, light->m_color.z};
        // NOTE: the console leaves the alpha byte of its buffer unset.
        uint8_t color[4] = {0, 0, 0, 0xFF};
        FloatColorToBytes(rgb, color, 3);
        ApplyColor(instance, color);
        BytesToFloatColor(color, rgb, 3);
        light->m_color.x = rgb[0];
        light->m_color.y = rgb[1];
        light->m_color.z = rgb[2];
        // NOTE: slot 9 (OnBoundsChanged in the base) lets the light update.
        light->OnBoundsChanged();
        return;
    }
    if (object->GetType() != world::kObjType_GeomInstance)
        return;
    auto* geometry = static_cast<world::ApeGeomInstance*>(object);
    // A named material of the definition's meshes, searched LOD by LOD.
    if (m_material) {
        if (auto* def = static_cast<world::ApeGeomDef*>(geometry->GetDef())) {
            for (uint32_t lod = 0; lod < def->m_lodCount; ++lod) {
                const agl::AglTopology* topology = TopologyOf(def->m_lods[lod].mesh);
                if (!topology)
                    continue;
                for (uint32_t i = 0; i < topology->meshCount; ++i) {
                    agl::AglMaterial* material = topology->meshes[i].material;
                    if (material && material->nameHash == m_material) {
                        tintMaterial(material);
                        return;
                    }
                }
            }
        }
    }
    ApplyColor(instance, geometry->m_color);
}

// @func 0x004CA4D8 ApeAnimScriptSetColorCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptSetColorCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// EnableProcAnim

// @func 0x00793BB4 ApeAnimScriptEnableProcAnimCommand::~ApeAnimScriptEnableProcAnimCommand
// @func 0x007944DC ApeAnimScriptEnableProcAnimCommand::~ApeAnimScriptEnableProcAnimCommand (deleting)
ApeAnimScriptEnableProcAnimCommand::~ApeAnimScriptEnableProcAnimCommand() = default;

// @func 0x004CCD18 ApeAnimScriptEnableProcAnimCommand::Create
ApeAnimScriptCommand* ApeAnimScriptEnableProcAnimCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptEnableProcAnimCommand();
    command->m_object = ReadObjectOperand(element);
    element->GetBool(kAttrFlag54FEB607, &command->m_flag54FEB607, command->m_flag54FEB607);
    if (element->GetBool(kAttrEnable, &command->m_enable, command->m_enable) == xml::kQuery_Ok)
        command->m_hasEnable = true;
    element->GetBool(kAttrResetTime, &command->m_resetTime, command->m_resetTime);
    return command;
}

// @func 0x004CCE6C ApeAnimScriptEnableProcAnimCommand::Execute
void ApeAnimScriptEnableProcAnimCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    world::ApeObj* object = WorldObjectOf(instance->ResolveObject(m_object, m_flag54FEB607));
    world::ApeRenderNode* node = object ? object->GetRenderNode() : nullptr;
    if (!node)
        return;
    if (m_resetTime)
        world::ClearRenderNodeRefs(node);
    if (m_hasEnable) {
        world::ApeRenderNodeBounds* bounds = world::GetRenderNodeBounds(node);
        bounds->flags1C = static_cast<uint8_t>((bounds->flags1C & ~world::kRenderNodeBounds_ProcAnimOff) |
                                               (m_enable ? 0 : world::kRenderNodeBounds_ProcAnimOff));
    }
}

// @func 0x004CCF14 ApeAnimScriptEnableProcAnimCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptEnableProcAnimCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// SetScale

// @func 0x00793B94 ApeAnimScriptSetScaleCommand::~ApeAnimScriptSetScaleCommand
// @func 0x00794454 ApeAnimScriptSetScaleCommand::~ApeAnimScriptSetScaleCommand (deleting)
ApeAnimScriptSetScaleCommand::~ApeAnimScriptSetScaleCommand() = default;

// @func 0x004CB328 ApeAnimScriptSetScaleCommand::Create
ApeAnimScriptCommand* ApeAnimScriptSetScaleCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptSetScaleCommand();
    command->m_object = ReadObjectName(element);
    const Vec3 ones = {1.0f, 1.0f, 1.0f, 0.0f};
    float scale[3] = {1.0f, 1.0f, 1.0f};
    const float defaults[3] = {1.0f, 1.0f, 1.0f};
    if (element->GetVec3(kAttrScale, scale, defaults) == xml::kQuery_Ok) {
        command->m_scale = {scale[0], scale[1], scale[2], 0.0f};
    } else {
        command->m_scale = ones;
        // A single number scales uniformly.
        float uniform = 0.0f;
        if (element->GetFloat(kAttrScale, &uniform, 0.0f) == xml::kQuery_Ok)
            command->m_scale = {uniform, uniform, uniform, 0.0f};
    }
    element->GetBool(kAttrFlagF5897C08, &command->m_flagF5897C08, command->m_flagF5897C08);
    return command;
}

// @func 0x004CB4A0 ApeAnimScriptSetScaleCommand::Execute
// Scales a GUI object (when the operand is a GUI variable) or a world object
// (children too when the flag is set).
void ApeAnimScriptSetScaleCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    ApeAnimScriptVar* var = instance->FindVar(m_object);
    if (var && var->GetType() == AnimScriptVarType::Gui) {
        void* gui = static_cast<ApeAnimScriptGuiVar*>(var)->Resolve();
        if (gui && g_objectHooks.setGuiScale)
            g_objectHooks.setGuiScale(gui, m_scale);
        return;
    }
    ApeRefCounted* object = instance->ResolveObject(m_object, false);
    if (object && g_objectHooks.setObjectScale)
        g_objectHooks.setObjectScale(object, m_scale, m_flagF5897C08);
}

// @func 0x004CB5E8 ApeAnimScriptSetScaleCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptSetScaleCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// SetMatrixVar

// @func 0x004CB094 ApeAnimScriptSetMatrixVarCommand::~ApeAnimScriptSetMatrixVarCommand
// @func 0x004CB0A4 ApeAnimScriptSetMatrixVarCommand::~ApeAnimScriptSetMatrixVarCommand (deleting)
ApeAnimScriptSetMatrixVarCommand::~ApeAnimScriptSetMatrixVarCommand() = default;

// @func 0x004CB0E8 ApeAnimScriptSetMatrixVarCommand::Create
ApeAnimScriptCommand* ApeAnimScriptSetMatrixVarCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptSetMatrixVarCommand();
    element->GetHash(kAttrVariable, &command->m_variable, 0);
    element->GetHash(kAttrObject, &command->m_object, command->m_object);
    return command;
}

// @func 0x004CB1B4 ApeAnimScriptSetMatrixVarCommand::Execute
void ApeAnimScriptSetMatrixVarCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state)
{
    ApeAnimScriptVar* var = instance->FindVar(m_variable);
    if (!var || var->GetType() != AnimScriptVarType::Matrix) {
        WarnName(m_variable);
        return;
    }
    ApeRefCounted* object = instance->ResolveObject(m_object, false);
    if (!object && g_objectHooks.findPointInstance)
        object = g_objectHooks.findPointInstance(m_object);
    Matrix34 transform;
    if (!object || !g_objectHooks.getWorldTransform || !g_objectHooks.getWorldTransform(object, transform)) {
        WarnName(m_object);
        return;
    }
    static_cast<ApeAnimScriptMatrixVar*>(var)->SetMatrix(transform);
}

// @func 0x004CB308 ApeAnimScriptSetMatrixVarCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptSetMatrixVarCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// InterpScale

// @func 0x004CB5F8 ApeAnimScriptInterpScaleCommand::ApeAnimScriptInterpScaleCommand
ApeAnimScriptInterpScaleCommand::ApeAnimScriptInterpScaleCommand(xml::XmlElement* element)
{
    // NOTE: the remaining attributes are only read when "object" was found.
    if (element->GetHash(kAttrObject, &m_object, 0) != xml::kQuery_Ok)
        return;
    const Vec3 ones = {1.0f, 1.0f, 1.0f, 0.0f};
    m_from = ReadVec3(element, kAttrFrom, ones);
    element->GetHash(kAttrFromVar, &m_fromVar, m_fromVar);
    m_to = ReadVec3(element, kAttrTo, ones);
    element->GetHash(kAttrToVar, &m_toVar, m_toVar);
    element->GetFloat(kAttrDuration, &m_duration, m_duration);
    element->GetHash(kAttrDurationVar, &m_durationVar, m_durationVar);
}

// @func 0x004CB784 ApeAnimScriptInterpScaleCommand::~ApeAnimScriptInterpScaleCommand
// @func 0x004CB794 ApeAnimScriptInterpScaleCommand::~ApeAnimScriptInterpScaleCommand (deleting)
ApeAnimScriptInterpScaleCommand::~ApeAnimScriptInterpScaleCommand() = default;

// @func 0x004CB7D8 ApeAnimScriptInterpScaleCommand::Create
ApeAnimScriptCommand* ApeAnimScriptInterpScaleCommand::Create(xml::XmlElement* element) const
{
    return new ApeAnimScriptInterpScaleCommand(element);
}

// @func 0x004CB850 ApeAnimScriptInterpScaleCommand::Execute
void ApeAnimScriptInterpScaleCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state)
{
    ApeAnimScriptVar* var = instance->FindVar(m_object);
    if (!var || var->GetType() != AnimScriptVarType::Object)
        return;
    ApeRefCounted* target = static_cast<ApeAnimScriptObjectVar*>(var)->GetObject();
    if (!target)
        return;

    // The duration variable is read once (while the duration is still 0).
    if (m_duration == 0.0f && m_durationVar != 0) {
        ApeAnimScriptVar* durationVar = instance->FindVar(m_durationVar);
        if (durationVar->GetType() == AnimScriptVarType::Float)
            m_duration = durationVar->GetFloat();
    }
    auto readVec3 = [instance](uint32_t name, const Vec3& fallback) {
        ApeAnimScriptVar* v = instance->FindVar(name);
        if (v && v->GetType() == AnimScriptVarType::Vec3)
            return static_cast<ApeAnimScriptVec3Var*>(v)->GetVec3();
        return fallback;
    };
    const Vec3 from = readVec3(m_fromVar, m_from);
    Vec3 scale = readVec3(m_toVar, m_to);
    const float time = state->GetTime();
    if (m_duration >= 1e-5f && time < m_duration) {
        const float t = time / m_duration;
        scale = {(scale.x - from.x) * t + from.x, (scale.y - from.y) * t + from.y,
                 (scale.z - from.z) * t + from.z, scale.pad};
    }

    world::ApeObj* object = WorldObjectOf(target);
    if (object && object->GetType() == world::kObjType_GeomInstance) {
        const Vec3& current = object->GetScale();
        if (std::fabs(current.x - scale.x) >= 1e-5f || std::fabs(current.y - scale.y) >= 1e-5f ||
            std::fabs(current.z - scale.z) >= 1e-5f)
            object->SetScale(scale, false);
    }
}

// ---------------------------------------------------------------------------
// CreateProcAnim

// @func 0x00793BA4 ApeAnimScriptCreateProcAnimCommand::~ApeAnimScriptCreateProcAnimCommand
// @func 0x00794498 ApeAnimScriptCreateProcAnimCommand::~ApeAnimScriptCreateProcAnimCommand (deleting)
ApeAnimScriptCreateProcAnimCommand::~ApeAnimScriptCreateProcAnimCommand() = default;

// @func 0x004CC0BC ApeAnimScriptCreateProcAnimCommand::Create
ApeAnimScriptCommand* ApeAnimScriptCreateProcAnimCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptCreateProcAnimCommand();
    command->m_object = ReadObjectOperand(element);
    command->m_flag71B29C0F = ReadBool(element, kAttrFlag71B29C0F, false);
    return command;
}

namespace {

// Hierarchy visitor: sets the procedural animation paused flag of every
// object with a render node to *arg.
// @func 0x004CC25C SetProcAnimPausedVisitor
bool SetProcAnimPausedVisitor(world::ApeObj* object, void* arg)
{
    if (world::ApeRenderNode* node = object->GetRenderNode()) {
        const bool paused = *static_cast<const bool*>(arg);
        world::ApeRenderNodeBounds* bounds = world::GetRenderNodeBounds(node);
        bounds->flags1C = static_cast<uint8_t>((bounds->flags1C & ~world::kRenderNodeBounds_ProcAnimOff) |
                                               (paused ? world::kRenderNodeBounds_ProcAnimOff : 0));
    }
    return true;
}

} // namespace

// @func 0x004CC1BC ApeAnimScriptCreateProcAnimCommand::Execute
void ApeAnimScriptCreateProcAnimCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    world::ApeObj* object = WorldObjectOf(instance->ResolveObject(m_object, false));
    if (!object)
        return;
    world::ApeObj* root = object->GetRoot();
    root->ReleaseRenderNodes();
    world::RegisterProcAnims(root);
    bool paused = m_flag71B29C0F;
    object->ForEachInHierarchy(&SetProcAnimPausedVisitor, &paused, true);
}

// @func 0x004CC254 ApeAnimScriptCreateProcAnimCommand::CreateDebugElement
xml::XmlElement* ApeAnimScriptCreateProcAnimCommand::CreateDebugElement() const
{
    return nullptr;
}

// ---------------------------------------------------------------------------
// PlayGuiScript

// @func 0x004CC2D4 ApeAnimScriptPlayGuiScriptCommand::~ApeAnimScriptPlayGuiScriptCommand
// @func 0x004CC2E4 ApeAnimScriptPlayGuiScriptCommand::~ApeAnimScriptPlayGuiScriptCommand (deleting)
ApeAnimScriptPlayGuiScriptCommand::~ApeAnimScriptPlayGuiScriptCommand() = default;

// @func 0x004CC328 ApeAnimScriptPlayGuiScriptCommand::Create
ApeAnimScriptCommand* ApeAnimScriptPlayGuiScriptCommand::Create(xml::XmlElement* element) const
{
    auto* command = new ApeAnimScriptPlayGuiScriptCommand();
    element->GetHash(kAttrScript, &command->m_script, 0);
    element->GetHash(kAttrObject, &command->m_object, 0);
    return command;
}

// @func 0x004CC3F4 ApeAnimScriptPlayGuiScriptCommand::Execute
// Restarts a GUI script on the object of a GUI variable: every script of
// the object is stopped, then `m_script` plays (deleted when it ends).
void ApeAnimScriptPlayGuiScriptCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    if (!m_object)
        return;
    ApeAnimScriptVar* var = instance->FindVar(m_object);
    if (!var || var->GetType() != AnimScriptVarType::Gui)
        return;
    auto* gui = static_cast<ApeGuiObject*>(static_cast<ApeAnimScriptGuiVar*>(var)->Resolve());
    if (!gui)
        return;
    StopGuiScripts("", gui);
    PlayGuiScript(m_script, gui, true, false);
}

// ---------------------------------------------------------------------------
// AttachObject

// @func 0x004B9ED8 ApeAnimScriptAttachObjectCommand::ApeAnimScriptAttachObjectCommand
ApeAnimScriptAttachObjectCommand::ApeAnimScriptAttachObjectCommand() = default;

// @func 0x004C30C8 ApeAnimScriptAttachObjectCommand::ApeAnimScriptAttachObjectCommand(xml)
ApeAnimScriptAttachObjectCommand::ApeAnimScriptAttachObjectCommand(xml::XmlElement* element)
{
    m_hasMatrixVar = element->GetHash(kAttrMatrix, &m_matrixVar, 0) == xml::kQuery_Ok;
    // Each operand is a name hash, or else a raw hash as an int.
    if (element->GetHash(kAttrObject, &m_object, 0) != xml::kQuery_Ok)
        element->GetInt(kAttrObjectHash, reinterpret_cast<int32_t*>(&m_object), 0);
    if (element->GetHash(AnimHash("target"), &m_target, 0) != xml::kQuery_Ok)
        element->GetInt(kAttrTargetHash, reinterpret_cast<int32_t*>(&m_target), 0);
    if (element->GetHash(AnimHash("locator"), &m_locator, 0) != xml::kQuery_Ok)
        element->GetInt(kAttrLocatorHash, reinterpret_cast<int32_t*>(&m_locator), 0);
    element->GetHash(kAttrPart, &m_part, 0);
    element->GetHash(kAttrAttachField1C, &m_field_1C, 0);

    bool value = false;
    element->GetBool(kAttrAttachFlag6, &value, m_flagE48AEDBD);
    m_flagE48AEDBD = value;
    element->GetBool(kAttrAttachFlag5, &value, m_flagFF40848E);
    m_flagFF40848E = value;
    element->GetBool(kAttrAttachFlag4, &value, m_flag96423570);
    m_flag96423570 = value;
    element->GetBool(AnimHash("inheritscale"), &value, m_inheritScale);
    m_inheritScale = value;
    element->GetBool(kAttrAttachFlag7, &value, m_flag72C27306);
    m_flag72C27306 = value;

    float pos[3] = {};
    float rot[3] = {};
    for (int i = 0; i < 3; ++i)
        element->GetFloat(kAttrPos[i], &pos[i], 0.0f);
    for (int i = 0; i < 3; ++i)
        element->GetFloat(kAttrRot[i], &rot[i], 0.0f);
    m_hasWorldX = element->GetFloat(kAttrWorld[0], &m_world[0], 0.0f) == xml::kQuery_Ok;
    m_hasWorldY = element->GetFloat(kAttrWorld[1], &m_world[1], 0.0f) == xml::kQuery_Ok;
    m_hasWorldZ = element->GetFloat(kAttrWorld[2], &m_world[2], 0.0f) == xml::kQuery_Ok;
    element->GetBool(kAttrAttachFlag3D, &value, false);
    m_flag7631EAF5 = value;

    // The angles are given in degrees; they are only converted (and only
    // used) without a matrix variable.
    constexpr float kDegToRad = 0.017453292f;
    for (int i = 0; i < 3; ++i) {
        m_offset[i] = pos[i];
        m_rotation[i] = m_hasMatrixVar ? rot[i] : rot[i] * kDegToRad;
    }
}

namespace {

// Rotation of three Euler angles (radians) as the script commands build
// it: the half angle quaternions of y, z and x multiplied in that order.
Quat EulerQuat(const float angles[3])
{
    const float hx = angles[0] * 0.5f;
    const float hy = angles[1] * 0.5f;
    const float hz = angles[2] * 0.5f;
    const Quat qx = {FastSin(hx), 0.0f, 0.0f, FastCos(hx)};
    const Quat qy = {0.0f, FastSin(hy), 0.0f, FastCos(hy)};
    const Quat qz = {0.0f, 0.0f, FastSin(hz), FastCos(hz)};
    Quat yz;
    Quat q;
    QuatMul(yz, qy, qz);
    QuatMul(q, yz, qx);
    return q;
}

// The object named `nameHash` in a hierarchy (by stored hash, or the hash
// of its name when it has none).
world::ApeObj* FindNamedInHierarchy(world::ApeObj* root, uint32_t nameHash)
{
    struct Search {
        uint32_t nameHash;
        world::ApeObj* found;
    } search{nameHash, nullptr};
    root->ForEachInHierarchy(
        [](world::ApeObj* object, void* arg) {
            auto* s = static_cast<Search*>(arg);
            uint32_t hash = object->GetNameHash();
            if (hash != s->nameHash && hash == 0)
                hash = HashNameNoCase(object->GetName());
            if (hash != s->nameHash)
                return true;
            s->found = object;
            return false;
        },
        &search, false);
    return search.found;
}

} // namespace

// @func 0x004C36D0 ApeAnimScriptAttachObjectCommand::Execute
void ApeAnimScriptAttachObjectCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    world::ApeObj* object = WorldObjectOf(instance->ResolveObject(m_object, false));
    world::ApeObj* target = WorldObjectOf(instance->ResolveObject(m_target, false));
    if (!object || !target)
        return;

    // Offset: the rotation and position, or the matrix variable.
    Matrix34 offset = world::kWorldIdentity;
    if (!m_hasMatrixVar) {
        const Vec3 zero{0.0f, 0.0f, 0.0f, 0.0f};
        Matrix34FromQuat(offset, EulerQuat(m_rotation), zero);
        offset.translation = {m_offset[0], m_offset[1], m_offset[2], offset.translation.pad};
    } else {
        ApeAnimScriptVar* var = instance->FindVar(m_matrixVar);
        if (var && var->GetType() == AnimScriptVarType::Matrix)
            offset = static_cast<ApeAnimScriptMatrixVar*>(var)->GetMatrix();
    }

    // The part: a bone of the target's skeleton, or a sub object.
    uint32_t part = m_part;
    if (m_field_1C) {
        ApeAnimScriptVar* var = instance->FindVar(m_field_1C);
        if (var && var->GetType() == AnimScriptVarType::Int)
            part = uint32_t(var->GetInt());
    }
    int16_t bone = -1;
    world::ApeSkeleton* skeleton = target->GetSkeleton();
    if (part) {
        if (skeleton) {
            bone = int16_t(skeleton->FindBone(part));
        } else if (world::ApeObj* sub = FindNamedInHierarchy(target, part)) {
            target = sub;
        }
    }

    // A locator of the target places the offset (and names the bone).
    if (m_locator && target->GetDef() && target->GetDef()->m_locators) {
        if (const world::ApeLocator* locator = target->GetDef()->m_locators->Find(m_locator)) {
            Matrix34 placed;
            world::Matrix34Mul(placed, offset, locator->transform);
            offset = placed;
            bone = locator->bone;
        }
    }

    object->AddRef();
    if (world::ApeObj* parent = object->GetParent())
        parent->DetachChild(object);
    if (m_flagE48AEDBD || (object->m_flags & world::kObjFlag_C0))
        object->m_xformFlags |= world::kXform_IgnoreParent;
    if (m_flag96423570)
        object->m_xformFlags |= world::kXform_ScaleTranslation;
    else if (m_inheritScale)
        object->m_xformFlags |= world::kXform_InheritScale;
    target->AttachChild(object, bone);
    object->m_local.xAxis = {offset.xAxis.x, offset.xAxis.y, offset.xAxis.z, object->m_local.xAxis.pad};
    object->m_local.yAxis = {offset.yAxis.x, offset.yAxis.y, offset.yAxis.z, object->m_local.yAxis.pad};
    object->m_local.zAxis = {offset.zAxis.x, offset.zAxis.y, offset.zAxis.z, object->m_local.zAxis.pad};
    object->m_local.translation = {offset.translation.x, offset.translation.y, offset.translation.z,
                                   object->m_local.translation.pad};
    object->MarkDirty();
    object->Release();
}

// @func 0x004C3658 ApeAnimScriptAttachObjectCommand::Create
ApeAnimScriptCommand* ApeAnimScriptAttachObjectCommand::Create(xml::XmlElement* element) const
{
    return new ApeAnimScriptAttachObjectCommand(element);
}

// ---------------------------------------------------------------------------
// MoveObject

namespace {

// Rotation part of a MoveObject offset from angles in degrees: the half
// angle quaternions of x, y and z multiplied in that order (the
// translation is kept).
void SetOffsetRotation(Matrix34& offset, const float degrees[3])
{
    constexpr float kDegToRad = 0.017453292f;
    Quat axes[3];
    for (int i = 0; i < 3; ++i) {
        const float half = degrees[i] * kDegToRad * 0.5f;
        axes[i] = {0.0f, 0.0f, 0.0f, FastCos(half)};
        (&axes[i].x)[i] = FastSin(half);
    }
    Quat xy;
    Quat xyz;
    QuatMul(xy, axes[0], axes[1]);
    QuatMul(xyz, xy, axes[2]);
    const Vec3 zero{0.0f, 0.0f, 0.0f, 0.0f};
    Matrix34 rotation;
    Matrix34FromQuat(rotation, xyz, zero);
    offset.xAxis = rotation.xAxis;
    offset.yAxis = rotation.yAxis;
    offset.zAxis = rotation.zAxis;
}

// Value of a float variable, or `fallback` (no variable / not a float).
float FloatVarOr(ApeAnimScriptInstance* instance, uint32_t name, float fallback)
{
    ApeAnimScriptVar* var = instance->FindVar(name);
    return (var && var->GetType() == AnimScriptVarType::Float) ? var->GetFloat() : fallback;
}

void CopyRotation(Matrix34& to, const Matrix34& from)
{
    to.xAxis = {from.xAxis.x, from.xAxis.y, from.xAxis.z, to.xAxis.pad};
    to.yAxis = {from.yAxis.x, from.yAxis.y, from.yAxis.z, to.yAxis.pad};
    to.zAxis = {from.zAxis.x, from.zAxis.y, from.zAxis.z, to.zAxis.pad};
}

void CopyTranslation(Matrix34& to, const Vec3& from)
{
    to.translation = {from.x, from.y, from.z, to.translation.pad};
}

} // namespace

// @func 0x004C4708 ApeAnimScriptMoveObjectCommand::ApeAnimScriptMoveObjectCommand(xml)
ApeAnimScriptMoveObjectCommand::ApeAnimScriptMoveObjectCommand(xml::XmlElement* element)
{
    if (element->GetHash(kAttrObject, &m_object, 0) != xml::kQuery_Ok)
        element->GetInt(kAttrObjectHash, reinterpret_cast<int32_t*>(&m_object), 0);
    m_hasMatrixVar = element->GetHash(kAttrMatrix, &m_matrixVar, 0) == xml::kQuery_Ok;
    m_hasTarget = element->GetHash(AnimHash("target"), &m_target, 0) == xml::kQuery_Ok;
    element->GetBool(kAttrLocal, &m_local, m_local);
    element->GetBool(kAttrAttachFlag6, &m_flagE48AEDBD, m_flagE48AEDBD);

    for (int i = 0; i < 3; ++i)
        if (element->GetFloat(kAttrPos[i], &m_position[i], 0.0f) == xml::kQuery_Ok)
            m_hasPosition = true;
    for (int i = 0; i < 3; ++i)
        if (element->GetFloat(kAttrRot[i], &m_rotation[i], 0.0f) == xml::kQuery_Ok)
            m_hasRotation = true;

    SetOffsetRotation(m_offset, m_rotation);
    m_offset.translation = {m_position[0], m_position[1], m_position[2], 0.0f};

    for (int i = 0; i < 3; ++i)
        if (element->GetHash(kAttrVarPos[i], &m_posVars[i], 0) == xml::kQuery_Ok)
            m_hasPosition = true;
    for (int i = 0; i < 3; ++i)
        if (element->GetHash(kAttrVarRot[i], &m_rotVars[i], 0) == xml::kQuery_Ok)
            m_hasPosition = true;
}

// @func 0x004C4E18 ApeAnimScriptMoveObjectCommand::BuildTransform
void ApeAnimScriptMoveObjectCommand::BuildTransform(ApeAnimScriptInstance* instance, Matrix34& transform)
{
    if (m_posVars[0] || m_posVars[1] || m_posVars[2]) {
        m_offset.translation = {FloatVarOr(instance, m_posVars[0], m_position[0]),
                                FloatVarOr(instance, m_posVars[1], m_position[1]),
                                FloatVarOr(instance, m_posVars[2], m_position[2]), m_offset.translation.pad};
    }
    if (m_rotVars[0] || m_rotVars[1] || m_rotVars[2]) {
        const float degrees[3] = {FloatVarOr(instance, m_rotVars[0], m_rotation[0]),
                                  FloatVarOr(instance, m_rotVars[1], m_rotation[1]),
                                  FloatVarOr(instance, m_rotVars[2], m_rotation[2])};
        SetOffsetRotation(m_offset, degrees);
    }

    // The matrix variable, identity when it is missing.
    auto matrixVar = [&]() -> Matrix34 {
        ApeAnimScriptVar* var = instance->FindVar(m_matrixVar);
        if (var && var->GetType() == AnimScriptVarType::Matrix)
            return static_cast<ApeAnimScriptMatrixVar*>(var)->GetMatrix();
        return world::kWorldIdentity;
    };

    if (m_local) {
        // The change applied on top of the current transform.
        Matrix34 delta = world::kWorldIdentity;
        if (m_hasPosition)
            CopyTranslation(delta, m_offset.translation);
        if (m_hasRotation)
            CopyRotation(delta, m_offset);
        if (m_hasTarget) {
            if (world::ApeObj* target = WorldObjectOf(instance->ResolveObject(m_target, false))) {
                CopyRotation(transform, target->GetLocal());
                CopyTranslation(transform, target->GetLocal().translation);
            }
        } else if (m_hasMatrixVar) {
            delta = matrixVar();
        }
        Matrix34PreMultiply(transform, delta);
        return;
    }

    if (m_hasTarget) {
        if (world::ApeObj* target = WorldObjectOf(instance->ResolveObject(m_target, false))) {
            CopyRotation(transform, target->GetLocal());
            CopyTranslation(transform, target->GetLocal().translation);
        }
    } else if (m_hasMatrixVar) {
        const Matrix34 value = matrixVar();
        CopyRotation(transform, value);
        CopyTranslation(transform, value.translation);
        // Without its scale.
        if (Matrix34HasScale(0.00001f, transform)) {
            Vec3 scale;
            Matrix34GetScale(transform, scale);
            transform.xAxis = {transform.xAxis.x / scale.x, transform.xAxis.y / scale.x, transform.xAxis.z / scale.x,
                               transform.xAxis.pad};
            transform.yAxis = {transform.yAxis.x / scale.y, transform.yAxis.y / scale.y, transform.yAxis.z / scale.y,
                               transform.yAxis.pad};
            transform.zAxis = {transform.zAxis.x / scale.z, transform.zAxis.y / scale.z, transform.zAxis.z / scale.z,
                               transform.zAxis.pad};
        }
    } else {
        if (m_hasPosition)
            CopyTranslation(transform, m_offset.translation);
        if (m_hasRotation)
            CopyRotation(transform, m_offset);
    }
}

// @func 0x004C586C ApeAnimScriptMoveObjectCommand::Execute
void ApeAnimScriptMoveObjectCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    ApeRefCounted* resolved = instance->ResolveObject(m_object, false);
    if (!resolved) {
        // A GUI node instead.
        ApeAnimScriptVar* var = instance->FindVar(m_object);
        if (!var || var->GetType() != AnimScriptVarType::Gui)
            return;
        if (auto* gui = static_cast<ApeGuiObject*>(static_cast<ApeAnimScriptGuiVar*>(var)->Resolve())) {
            Matrix34 transform = gui->GetTransform();
            BuildTransform(instance, transform);
            gui->SetTransform(transform);
        }
        return;
    }
    world::ApeObj* object = WorldObjectOf(resolved);
    if (!object)
        return;
    Matrix34 transform = object->GetLocal();
    BuildTransform(instance, transform);
    Matrix34 local = object->GetLocal();
    if (m_flagE48AEDBD) {
        // Only the position: the rotation is reset.
        CopyRotation(local, world::kWorldIdentity);
    } else {
        CopyRotation(local, transform);
    }
    CopyTranslation(local, transform.translation);
    object->SetLocalTransform(local);
}

// @func 0x004C4D9C ApeAnimScriptMoveObjectCommand::Create
ApeAnimScriptCommand* ApeAnimScriptMoveObjectCommand::Create(xml::XmlElement* element) const
{
    return new ApeAnimScriptMoveObjectCommand(element);
}

// ---------------------------------------------------------------------------
// SetPostProc

namespace {

// Blend factor names of "SrcBlend" / "DestBlend" (GL enums); unknown names
// give 0 (Zero).
uint32_t ParseBlendFactor(const char* name)
{
    static const struct {
        const char* name;
        uint32_t factor;
    } kFactors[] = {
        {"SrcColor", 0x300}, {"DestColor", 0x306}, {"SrcAlpha", 0x302}, {"DestAlpha", 0x304},
        {"InvDestColor", 0x307}, {"InvSrcColor", 0x301}, {"InvSrcAlpha", 0x303}, {"InvDestAlpha", 0x305},
        {"One", 1}, {"Zero", 0},
    };
    for (const auto& entry : kFactors) {
        if (StrICmp(name, entry.name) == 0)
            return entry.factor;
    }
    return 0;
}

// A number attribute that may instead name a variable: the variable's name
// hash is kept when the number is missing (still `unset`).
void ReadNumberOrVar(xml::XmlElement* element, const char* name, float* value, uint32_t* var, float unset)
{
    element->GetFloat(HashNameNoCase(name), value, unset);
    if (*value == unset)
        *var = HashNameNoCase(element->GetString(name));
}

} // namespace

// @func 0x004B9CD8 ApeAnimScriptSetPostProcCommand::ApeAnimScriptSetPostProcCommand
ApeAnimScriptSetPostProcCommand::ApeAnimScriptSetPostProcCommand() = default;

// @func 0x004CCF28 ApeAnimScriptSetPostProcCommand::ApeAnimScriptSetPostProcCommand(xml)
ApeAnimScriptSetPostProcCommand::ApeAnimScriptSetPostProcCommand(xml::XmlElement* element)
{
    m_object = ReadObjectOperand(element);
    if (const char* type = element->GetString("FxType")) {
        static const struct {
            const char* name;
            FxType type;
        } kTypes[] = {
            {"Bloom", kFx_Bloom}, {"DoF", kFx_DoF}, {"Blur", kFx_Blur}, {"Desaturation", kFx_Desaturation},
            {"RadialBlur", kFx_RadialBlur}, {"ScreenWarp", kFx_ScreenWarp},
        };
        for (const auto& entry : kTypes) {
            if (StrICmp(type, entry.name) == 0) {
                m_fxType = entry.type;
                break;
            }
        }
    }
    element->GetBool(AnimHash("enable"), &m_enable, true);
    element->GetInt(AnimHash("numberOfPasses"), &m_passes, 7);
    ReadNumberOrVar(element, "intensity", &m_intensity, &m_intensityVar, -1.0f);
    const char* const tintNames[4] = {"tintR", "tintG", "tintB", "tintA"};
    for (int i = 0; i < 4; ++i)
        ReadNumberOrVar(element, tintNames[i], &m_tint[i], &m_tintVar[i], -1.0f);
    // NOTE: the colours' defaults are uninitialised stack data on the console.
    const xml::Color8 noColor = m_tintColor;
    element->GetColor(AnimHash("tint"), &m_tintColor, &noColor);
    const char* const thresholdNames[3] = {"thresholdR", "thresholdG", "thresholdB"};
    for (int i = 0; i < 3; ++i)
        ReadNumberOrVar(element, thresholdNames[i], &m_threshold[i], &m_thresholdVar[i], -1.0f);
    const xml::Color8 noThreshold = m_thresholdColor;
    element->GetColor(AnimHash("threshold"), &m_thresholdColor, &noThreshold);
    ReadNumberOrVar(element, "startingDistance", &m_startingDistance, &m_startingDistanceVar, -1.0f);
    element->GetInt(AnimHash("times"), &m_times, 0xFF);
    if (m_times == 0xFF)
        m_timesVar = HashNameNoCase(element->GetString("times"));
    ReadNumberOrVar(element, "alphaStart", &m_alphaStart, &m_alphaStartVar, -1.0f);
    ReadNumberOrVar(element, "UVIncrement", &m_uvIncrement, &m_uvIncrementVar, 0.0f);
    element->GetInt(AnimHash("gridDimX"), &m_gridDim[0], 0);
    element->GetInt(AnimHash("gridDimY"), &m_gridDim[1], 0);
    // NOTE: the console reads amplitudeY into the X amplitude as well, so
    // the Y amplitude is never set from the script.
    ReadNumberOrVar(element, "amplitudeX", &m_amplitude[0], &m_amplitudeVar[0], -1.0f);
    ReadNumberOrVar(element, "amplitudeY", &m_amplitude[0], &m_amplitudeVar[1], -1.0f);
    ReadNumberOrVar(element, "frequencyX", &m_frequency[0], &m_frequencyVar[0], -1.0f);
    ReadNumberOrVar(element, "frequencyY", &m_frequency[1], &m_frequencyVar[1], -1.0f);
    // Default: the engine black (0x01164CA8), which the apply step reads
    // as "no colour given".
    const xml::Color8 black = {0x00, 0x00, 0x00, 0xFF};
    element->GetColor(0x911282D5u, &m_color, &black);
    element->GetBool(0xBB15F792u, &m_flagB8, false);
    if (const char* src = element->GetString("SrcBlend"))
        m_srcBlend = ParseBlendFactor(src);
    if (const char* dst = element->GetString("DestBlend"))
        m_dstBlend = ParseBlendFactor(dst);
    if (const char* type = element->GetString("Type")) {
        if (StrICmp(type, "monochrome") == 0)
            m_desatType = 0;
        else if (StrICmp(type, "negative") == 0)
            m_desatType = 1;
        else if (StrICmp(type, "solid") == 0)
            m_desatType = 2;
    }
    if (const char* mode = element->GetString("blendMode")) {
        // The named modes also pick their blend factors.
        if (StrICmp(mode, "blend") == 0) {
            m_blendMode = 2;
            m_srcBlend = 0x302;
            m_dstBlend = 0x303;
        } else if (StrICmp(mode, "opaque") == 0) {
            m_blendMode = 0;
            m_srcBlend = 1;
            m_dstBlend = 0;
        } else if (StrICmp(mode, "additive") == 0) {
            m_blendMode = 3;
            m_srcBlend = 1;
            m_dstBlend = 1;
        } else if (StrICmp(mode, "subtractive") == 0) {
            m_blendMode = 4;
        }
    }
}

// @func 0x004CDC94 ApeAnimScriptSetPostProcCommand::Create
ApeAnimScriptCommand* ApeAnimScriptSetPostProcCommand::Create(xml::XmlElement* element) const
{
    return new ApeAnimScriptSetPostProcCommand(element);
}

float ApeAnimScriptSetPostProcCommand::Resolve(ApeAnimScriptInstance* instance, uint32_t var, float& value) const
{
    if (var != 0) {
        ApeAnimScriptVar* v = instance->FindVar(var);
        if (v && v->GetType() == AnimScriptVarType::TimeFunction)
            value = v->GetFloat();
    }
    return value;
}

// @func 0x004CEF20 ApeAnimScriptSetPostProcCommand::Execute
void ApeAnimScriptSetPostProcCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    agl::AglRenderTarget* view = g_objectHooks.postProcView;
    if (!view || !view->postProc)
        return;   // NOTE: the console's view always exists
    switch (m_fxType) {
    case kFx_ScreenWarp:
        ApplyScreenWarp(instance);
        return;
    case kFx_Desaturation:
        ApplyDesaturation(instance);
        return;
    case kFx_RadialBlur:
        ApplyRadialBlur(instance);
        return;
    case kFx_Bloom:
        ApplyBloom(instance);
        return;
    default:
        break;
    }
    if (m_fxType == kFx_Blur) {
        auto* blur = static_cast<agl::AglBlurBase*>(view->postProc->effects[agl::AglPostProcChain::kBlur]);
        const float intensity = Resolve(instance, m_intensityVar, m_intensity);
        if (intensity != -1.0f)
            blur->amount = std::min(std::max(intensity, 0.0f), 1.0f);
        if (m_passes != 7)
            blur->quality = uint8_t(std::min(std::max(m_passes & 0xFF, 1), 5));
        blur->SetEnabled(m_enable);
    } else if (m_fxType == kFx_DoF) {
        auto* dof = static_cast<agl::AglDofBase*>(view->postProc->effects[agl::AglPostProcChain::kDoF]);
        if (m_passes != 7)
            dof->quality = uint8_t(std::min(std::max(m_passes & 0xFF, 1), 4));
        const float distance = Resolve(instance, m_startingDistanceVar, m_startingDistance);
        if (distance != -1.0f)
            dof->focusDistance = distance;
        dof->SetEnabled(m_enable);
    }
}

// @func 0x004CEB10 ApeAnimScriptSetPostProcCommand::ApplyBloom
void ApeAnimScriptSetPostProcCommand::ApplyBloom(ApeAnimScriptInstance* instance)
{
    auto* bloom = static_cast<agl::AglBloomBase*>(
        g_objectHooks.postProcView->postProc->effects[agl::AglPostProcChain::kBloom]);
    if (m_passes != 7)
        bloom->passes = uint8_t(m_passes);
    Resolve(instance, m_intensityVar, m_intensity);
    for (int i = 0; i < 3; ++i)
        Resolve(instance, m_thresholdVar[i], m_threshold[i]);
    if (m_intensity != -1.0f)
        bloom->intensity = m_intensity;

    // The threshold: the "threshold" colour when it is not black, else the
    // channels given as numbers (the others zero: they start from the
    // engine black, 0x01164CA8).
    uint8_t rgb[3] = {0x00, 0x00, 0x00};
    bool setThreshold = false;
    if (m_thresholdColor.r || m_thresholdColor.g || m_thresholdColor.b) {
        rgb[0] = m_thresholdColor.r;
        rgb[1] = m_thresholdColor.g;
        rgb[2] = m_thresholdColor.b;
        setThreshold = true;
    } else {
        for (int i = 0; i < 3; ++i) {
            if (m_threshold[i] != -1.0f) {
                rgb[i] = uint8_t(int(m_threshold[i] * 255.0f));
                setThreshold = true;
            }
        }
    }
    if (setThreshold) {
        for (int i = 0; i < 3; ++i)
            bloom->threshold[i] = float(rgb[i]) * (1.0f / 255.0f);
    }
    bloom->SetEnabled(m_enable);
}
// @func 0x004CE360 ApeAnimScriptSetPostProcCommand::ApplyRadialBlur
void ApeAnimScriptSetPostProcCommand::ApplyRadialBlur(ApeAnimScriptInstance* instance)
{
    auto* blur = static_cast<agl::AglRadialBlurBase*>(
        g_objectHooks.postProcView->postProc->effects[agl::AglPostProcChain::kRadialBlur]);
    if (m_timesVar != 0) {
        ApeAnimScriptVar* var = instance->FindVar(m_timesVar);
        if (var && var->GetType() == AnimScriptVarType::TimeFunction)
            m_times = int32_t(var->GetFloat());
    }
    Resolve(instance, m_uvIncrementVar, m_uvIncrement);
    Resolve(instance, m_alphaStartVar, m_alphaStart);
    if (m_times != 0xFF)
        blur->times = uint8_t(m_times);
    if (m_uvIncrement != 0.0f)
        blur->uvIncrement = std::min(std::max(m_uvIncrement, 0.0f), 1.0f);
    if (m_alphaStart != -1.0f)
        blur->alphaStart = std::min(std::max(m_alphaStart, 0.0f), 1.0f);
    blur->SetEnabled(m_enable);
}

// @func 0x004CE630 ApeAnimScriptSetPostProcCommand::ApplyDesaturation
void ApeAnimScriptSetPostProcCommand::ApplyDesaturation(ApeAnimScriptInstance* instance)
{
    auto* desat = static_cast<agl::AglDesaturationBase*>(
        g_objectHooks.postProcView->postProc->effects[agl::AglPostProcChain::kDesaturation]);
    const float intensity = Resolve(instance, m_intensityVar, m_intensity);
    if (intensity != -1.0f)
        desat->amount = std::min(std::max(intensity, 0.0f), 1.0f);
    if (m_desatType != 4)
        desat->blendModeA = m_desatType;
    if (m_blendMode != 4)
        desat->blendModeB = uint32_t(m_blendMode);

    // The tint: the "tint" colour when it is not black, else the channels
    // given as numbers (on top of the engine black, 0x01164CA8).
    for (int i = 0; i < 4; ++i)
        Resolve(instance, m_tintVar[i], m_tint[i]);
    uint8_t rgb[3] = {0x00, 0x00, 0x00};
    bool setColor = false;
    if (m_tintColor.r || m_tintColor.g || m_tintColor.b) {
        rgb[0] = m_tintColor.r;
        rgb[1] = m_tintColor.g;
        rgb[2] = m_tintColor.b;
        setColor = true;
    } else {
        for (int i = 0; i < 3; ++i) {
            if (m_tint[i] != -1.0f) {
                rgb[i] = uint8_t(int(m_tint[i] * 255.0f));
                setColor = true;
            }
        }
    }
    if (setColor) {
        for (int i = 0; i < 3; ++i)
            desat->color[i] = float(rgb[i]);
    }
    desat->SetEnabled(m_enable);
}
// @func 0x004CDD30 ApeAnimScriptSetPostProcCommand::ApplyScreenWarp
void ApeAnimScriptSetPostProcCommand::ApplyScreenWarp(ApeAnimScriptInstance* instance)
{
    auto* warp = static_cast<agl::AglScreenWarpEffect*>(
        g_objectHooks.postProcView->postProc->effects[agl::AglPostProcChain::kScreenWarp]);
    for (int i = 0; i < 4; ++i)
        Resolve(instance, m_tintVar[i], m_tint[i]);
    for (int i = 0; i < 2; ++i) {
        Resolve(instance, m_amplitudeVar[i], m_amplitude[i]);
        Resolve(instance, m_frequencyVar[i], m_frequency[i]);
    }

    // Tint as for the desaturation; the alpha only comes from the colour.
    // The channels start from the engine black (0x01164CA8, opaque).
    uint8_t rgba[4] = {0x00, 0x00, 0x00, 0xFF};
    bool setColor = false;
    if (m_tintColor.r || m_tintColor.g || m_tintColor.b) {
        rgba[0] = m_tintColor.r;
        rgba[1] = m_tintColor.g;
        rgba[2] = m_tintColor.b;
        rgba[3] = m_tintColor.a;
        setColor = true;
    } else {
        for (int i = 0; i < 3; ++i) {
            if (m_tint[i] != -1.0f) {
                rgba[i] = uint8_t(int(m_tint[i] * 255.0f));
                setColor = true;
            }
        }
    }
    if (setColor) {
        for (int i = 0; i < 4; ++i)
            warp->color[i] = rgba[i];
    }
    if (m_gridDim[0] != 0 && m_gridDim[1] != 0)
        warp->SetGridSize(uint8_t(m_gridDim[0]), uint8_t(m_gridDim[1]));
    if (m_frequency[0] != -1.0f && m_frequency[1] != -1.0f) {
        warp->strength[0] = m_frequency[0];
        warp->strength[1] = m_frequency[1];
    }
    if (m_amplitude[0] != -1.0f && m_amplitude[1] != -1.0f) {
        warp->amplitude[0] = m_amplitude[0];
        warp->amplitude[1] = m_amplitude[1];
    }
    warp->SetEnabled(m_enable);
}

} // namespace ape
