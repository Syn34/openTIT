// openTIT - Connects the anim script module to the world objects, the GUI and
// the frame clock.
//
// The script module reaches these systems through small hook tables so that it
// does not depend on them. Object references of scripts are always world
// objects (ApeObj); the console calls their methods directly.
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptObjectCommands.h"
#include "ape/anim/ApeAnimScriptVars.h"

#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"

namespace ape {

namespace {

world::ApeObj* AsWorldObject(ApeRefCounted* object)
{
    return dynamic_cast<world::ApeObj*>(object);
}

// Any camera, geometry, light or emitter instance of that name, else the
// level's spline instance.
ApeRefCounted* FindWorldObject(uint32_t nameHash)
{
    if (world::ApeObj* object = world::FindInstance(nameHash, 0))
        return object;
    return world::FindObject(nameHash, world::kObjType_SplineInstance);
}

ApeRefCounted* FindPointInstance(uint32_t nameHash)
{
    return world::FindObject(nameHash, world::kObjType_PointInstance);
}

// The object of that name in the hierarchy of `object` (itself included).
struct PartSearch {
    uint32_t name;
    world::ApeObj* found;
};
ApeRefCounted* FindPart(ApeRefCounted* object, uint32_t partHash)
{
    world::ApeObj* root = AsWorldObject(object);
    if (!root)
        return nullptr;
    PartSearch search{partHash, nullptr};
    root->ForEachInHierarchy(
        [](world::ApeObj* candidate, void* arg) {
            auto* s = static_cast<PartSearch*>(arg);
            // Objects without a stored hash are compared by name.
            const uint32_t name =
                candidate->GetNameHash() ? candidate->GetNameHash() : HashNameNoCase(candidate->GetName());
            if (name == s->name)
                s->found = candidate;
            return s->found == nullptr;
        },
        &search, true);
    return search.found;
}

bool GetWorldTransform(ApeRefCounted* object, Matrix34& out)
{
    const world::ApeObj* worldObject = AsWorldObject(object);
    if (!worldObject)
        return false;
    out = worldObject->GetWorld();
    return true;
}

bool SetCameraFov(ApeRefCounted* object, float fov)
{
    auto* camera = dynamic_cast<world::ApeCameraInstance*>(object);
    if (!camera)
        return false;
    camera->m_fov = fov;
    return true;
}

void SetObjectScale(ApeRefCounted* object, const Vec3& scale, bool recurse)
{
    if (world::ApeObj* worldObject = AsWorldObject(object))
        worldObject->SetScale(scale, recurse);
}

void SetGuiScale(void* guiObject, const Vec3& scale)
{
    static_cast<ApeGuiObject*>(guiObject)->SetScale(scale);
}

ApeRefCounted* FirstChild(ApeRefCounted* object)
{
    const world::ApeObj* worldObject = AsWorldObject(object);
    return worldObject ? worldObject->GetFirstChild() : nullptr;
}

ApeRefCounted* NextSibling(ApeRefCounted* object)
{
    const world::ApeObj* worldObject = AsWorldObject(object);
    return worldObject ? worldObject->GetNextSibling() : nullptr;
}

agl::AglEmitProperties* EmitterProperties(ApeRefCounted* object)
{
    auto* emitter = dynamic_cast<world::ApeEmitterInstance*>(object);
    auto* def = emitter ? static_cast<world::ApeEmitterDef*>(emitter->GetDef()) : nullptr;
    return def ? def->m_particleDef : nullptr;
}

void* FindGuiNode(uint32_t nameHash, void* parent)
{
    return FindGuiChild(nameHash, static_cast<ApeGuiObject*>(parent));
}

// The instance that owned an object variable died: the object leaves its
// parent (the spawned objects of a script go away with it).
void DetachReleasedObject(ApeRefCounted* object)
{
    world::ApeObj* worldObject = AsWorldObject(object);
    if (worldObject && worldObject->GetParent())
        worldObject->GetParent()->DetachChild(worldObject);
}

const char* ObjectName(ApeRefCounted* object)
{
    const world::ApeObj* worldObject = AsWorldObject(object);
    return worldObject ? worldObject->GetName() : "";
}

} // namespace

void InstallAnimScriptWorldHooks()
{
    GetAnimScriptHooks().findWorldObject = &FindWorldObject;

    AnimScriptVarHooks& vars = GetAnimScriptVarHooks();
    vars.findGuiNode = &FindGuiNode;
    vars.onObjectReleasedByScript = &DetachReleasedObject;
    vars.getObjectName = &ObjectName;
    vars.getScriptClock = [] { return GetFrameClock().totalTime; };

    AnimScriptObjectHooks& objects = GetAnimScriptObjectHooks();
    objects.findPart = &FindPart;
    objects.getWorldTransform = &GetWorldTransform;
    objects.findPointInstance = &FindPointInstance;
    objects.setCameraFov = &SetCameraFov;
    objects.setObjectScale = &SetObjectScale;
    objects.setGuiScale = &SetGuiScale;
    objects.asWorldObject = &AsWorldObject;
    objects.firstChild = &FirstChild;
    objects.nextSibling = &NextSibling;
    objects.emitterProperties = &EmitterProperties;
}

} // namespace ape
