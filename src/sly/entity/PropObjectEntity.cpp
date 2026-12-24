// openTIT - Prop objects (see PropObjectEntity.h).
#include "sly/entity/PropObjectEntity.h"

#include "sly/entity/CharacterHooks.h"
#include "sly/game/GameMath.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/PhysicsHooks.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeBase.h"
#include "ape/memory/ApeMem.h"
#include "ape/world/ApeObj.h"
#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"
#include "sly/entity/EntityDef.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kState_Spawn = ape::NameHash("Spawn");
constexpr uint32_t kState_Despawn = ape::NameHash("Despawn");
constexpr uint32_t kState_Suspend = ape::NameHash("OnCullEnter");
constexpr uint32_t kState_Resume = 0xD5E4206Fu;
constexpr uint32_t kState_Contact = ape::NameHash("Start");
constexpr int32_t kLodField_Faded = 6;

ape::Matrix34 InverseRigid(const ape::Matrix34& m)
{
    ape::Matrix34 inv;
    inv.xAxis = { m.xAxis.x, m.yAxis.x, m.zAxis.x, 0.0f };
    inv.yAxis = { m.xAxis.y, m.yAxis.y, m.zAxis.y, 0.0f };
    inv.zAxis = { m.xAxis.z, m.yAxis.z, m.zAxis.z, 0.0f };
    const ape::Vec3& t = m.translation;
    inv.translation = { -(t.x * m.xAxis.x + t.y * m.xAxis.y + t.z * m.xAxis.z),
                        -(t.x * m.yAxis.x + t.y * m.yAxis.y + t.z * m.yAxis.z),
                        -(t.x * m.zAxis.x + t.y * m.zAxis.y + t.z * m.zAxis.z), 0.0f };
    return inv;
}

bool IsSimulated(void* body)
{
    const uint8_t motion = RigidBodyMotionType(body);
    return motion != kMotionType_Fixed && motion != kMotionType_Keyframed;
}

// Drops a body with its constraints and the game's user properties.
void ReleaseBody(void* body)
{
    if (RigidBodyInWorld(body))
        RigidBodyRemoveFromWorld(body);
    RigidBodyClearUserProperties(body);
    HavokRelease(body);
}
} // namespace

// -- definition loading -------------------------------------------------------------------

namespace {
constexpr uint32_t kRegistry_PropObject = 0x40;
// Names of the four values of attribute 0x00273A5D.
constexpr uint32_t kPropKinds[4] = { ape::NameHash("Friendly"), ape::NameHash("Hostile"), ape::NameHash("Neutral"), ape::NameHash("Boss") };
// Flag attributes for bits 31 down to 28.
constexpr uint32_t kAttr_PropFlags[4] = { 0x965B0BE7u, ape::NameHash("IsAnimated"), ape::NameHash("AnimateOffscreen"), ape::NameHash("NoRespawn") };
} // namespace

PropObjectDefDesc::PropObjectDefDesc(const EntityDefDesc& loader) : EntityDefDesc(0, loader)
{
    registryFlags = kRegistry_PropObject;
}

// @func 0x000C7104 PropObjectDefDesc::Parse
void PropObjectDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                              const EntityDef* parent)
{
    (void)root;   // only the warnings (stripped) quote the document path
    InheritDefDesc(loader, *this);

    PropObjectDefDesc defaults(loader);
    // A parent of another class only earns a warning (stripped).
    if (parent && (parent->registryFlags & kRegistry_PropObject)) {
        const auto* prop = static_cast<const PropObjectDef*>(parent);
        defaults.bodyOffset = prop->bodyOffset;
        defaults.shapeKind = prop->shapeKind;
        if (prop->bodyTemplate) {
            defaults.bodyName = HavokBodyName(prop->bodyTemplate);
            const RigidBodyMaterial material = RigidBodyGetMaterial(prop->bodyTemplate);
            defaults.mass = material.mass;
            defaults.friction = material.friction;
        }
        defaults.field_70 = prop->field_A8;
        defaults.field_74 = prop->field_AC;
        defaults.scriptName = prop->scriptName;
        // NOTE: the console hashes an empty string here, not the script's name.
        defaults.contactScriptName = prop->contactScript ? ape::HashNameNoCase("") : 0;
        defaults.lifetime = prop->lifetime;
        defaults.navMode = prop->navMode;
        defaults.navObstacleSize = prop->navObstacleSize;
        defaults.field_A0 = prop->field_E0;
        defaults.field_A4 = prop->field_E4;
        defaults.propDefFlags = prop->propDefFlags & 0xF0000000u;
    }
    if (!geomName || !*geomName)
        geomName = "";
    if (!templateName || !*templateName)
        templateName = "";

    elem->GetVec3(ape::NameHash("ColSize"), &bodyOffset.x, &defaults.bodyOffset.x);
    elem->GetHash(ape::NameHash("ColShape"), &shapeKind, defaults.shapeKind);
    const char* body = elem->GetString("colObjName");
    bodyName = body ? body : defaults.bodyName;
    elem->GetFloat(ape::NameHash("Mass"), &mass, defaults.mass);
    elem->GetFloat(ape::NameHash("friction"), &friction, defaults.friction);
    elem->GetFloat(ape::NameHash("GravityScalar"), &field_70, defaults.field_70);
    elem->GetFloat(ape::NameHash("maxAngularVelocity"), &field_74, defaults.field_74);
    elem->GetHash(ape::NameHash("ScriptLifetime"), &scriptName, defaults.scriptName);
    elem->GetHash(ape::NameHash("ScriptCollision"), &contactScriptName, defaults.contactScriptName);
    elem->GetFloat(ape::NameHash("LifetimeMax"), &lifetime, defaults.lifetime);
    elem->GetHash(ape::NameHash("ObstacleType"), &navMode, defaults.navMode);
    elem->GetVec3(ape::NameHash("NavObstacleSize"), &navObstacleSize.x, &defaults.navObstacleSize.x);
    elem->GetHash(0xC9796122u, &field_A0, defaults.field_A0);
    elem->GetHash(0xDB88854Eu, &field_A4, defaults.field_A4);
    for (int i = 0; i < 4; ++i) {
        const uint32_t bit = 0x80000000u >> i;
        bool value = false;
        elem->GetBool(kAttr_PropFlags[i], &value, (defaults.propDefFlags & bit) != 0);
        propDefFlags = value ? (propDefFlags | bit) : (propDefFlags & ~bit);
    }
    defFlags = 2;
    uint32_t kind = 0;
    if (elem->GetHash(0x00273A5Du, &kind, 0) == ape::xml::kQuery_Ok) {
        // An unknown name earns a warning (stripped) and keeps the default.
        for (uint32_t i = 0; i < 4; ++i) {
            if (kind == kPropKinds[i]) {
                defFlags = i;
                break;
            }
        }
    }
}

// @func 0x000C6648 PropObjectDef::PropObjectDef
PropObjectDef::PropObjectDef(const PropObjectDefDesc& desc)
    : EntityDef(desc), bodyOffset(desc.bodyOffset), shapeKind(desc.shapeKind), field_A8(desc.field_70),
      field_AC(desc.field_74), scriptName(desc.scriptName), lifetime(desc.lifetime), navMode(desc.navMode),
      navObstacleSize(desc.navObstacleSize), field_E0(desc.field_A0), field_E4(desc.field_A4),
      defFlags(desc.defFlags)
{
    propDefFlags = (propDefFlags & 0x0FFFFFFFu) | (desc.propDefFlags & 0xF0000000u);
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0)) {
        script = library->FindScript(desc.scriptName);
        contactScript = library->FindScript(desc.contactScriptName);
    }
    bodyTemplate = PropObjectDefCreateBody(desc.bodyName, shapeKind, bodyOffset, desc.mass, desc.friction, field_A8, field_AC,
                                           (propDefFlags & 0x80000000u) != 0, navMode);
}

// @func 0x000C77E4 CreatePropObjectDef
EntityDef* CreatePropObjectDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                               const EntityDef* parent)
{
    PropObjectDefDesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    return new PropObjectDef(desc);
}

// @func 0x000DD8A4 PropObjectDef::~PropObjectDef
// @func 0x000DD9B0 PropObjectDef::~PropObjectDef (deleting)
PropObjectDef::~PropObjectDef()
{
    if (bodyTemplate)
        HavokRelease(bodyTemplate);
}

// @func 0x00747180 PropObjectEntity::~PropObjectEntity
// @func 0x007471F8 PropObjectEntity::~PropObjectEntity (deleting)
// @func 0x0074731C PropObjectEntity::~PropObjectEntity (thunk, +0x158)
// @func 0x00747288 PropObjectEntity::~PropObjectEntity (deleting thunk, +0x158)
PropObjectEntity::~PropObjectEntity()
{
    if (alphaBuffer)
        ape::MemFree(alphaBuffer);
}

// @func 0x007473A0 PropObjectEntity::GetRigidBody
void* PropObjectEntity::GetRigidBody() { return body; }

// @func 0x00747064 PropObjectDef::DefSlot6
uint32_t PropObjectDef::DefSlot6() const
{
    switch (navMode) {
    case ape::NameHash("Static"):
    case ape::NameHash("walkable"):
    case ape::NameHash("blocker"):
    case ape::NameHash("Obstacle"):
        return 1;
    default:
        return 0;
    }
}

namespace {
// Body properties of the prop's body. NOTE: names unknown; the second holds
// the entity.
constexpr uint32_t kBodyProp_A734004D = ape::NameHash("OwnerType");
constexpr uint32_t kBodyProp_A734004D_Value = ape::NameHash("Entity");
constexpr uint32_t kBodyProp_Owner = ape::NameHash("OwnerPtr");
constexpr uint32_t kVar_This = ape::NameHash("this");
constexpr uint32_t kVar_Transform = ape::NameHash("Ac9C");  // NOTE: name unknown (matrix variable)

// A script that only reacts to its "Spawn" state: one state, no events and
// no variables beyond a bound "this".
bool IsSpawnOnlyScript(ape::ApeAnimScriptInstance* instance)
{
    ape::ApeAnimScript* script = instance->GetScript();
    if (!script || script->GetStateCount() != 1 || script->GetEventCount() != 0)
        return false;
    const uint32_t vars = script->GetVarCount();
    if (vars > 1 || (vars == 1 && !instance->ResolveObject(kVar_This, false)))
        return false;
    return script->FindState(kState_Spawn) != nullptr;
}
} // namespace

// @func 0x000DDCA8 PropObjectEntity::PropObjectEntity
// Clones the definition's body (named after the world object) and places it,
// then starts the placement's script (the definition's by default) with the
// entity's frame; its "Spawn" state runs on the first update.
PropObjectEntity::PropObjectEntity(const PropObjectInstanceDesc& desc)
    : Entity(desc)
{
    if (desc.scriptValues.Count() != 0)
        propFlags |= kProp_UsePlacement;
    flags = (flags & ~(3u << 22)) | ((Def()->defFlags & 3u) << 22);

    const PropObjectDef* propDef = Def();
    if (propDef->bodyTemplate) {
        body = RigidBodyClone(propDef->bodyTemplate, object ? object->GetName() : "<unknown>");
        PlaceBody();
        RigidBodySetProperty(body, kBodyProp_A734004D, kBodyProp_A734004D_Value);
        RigidBodySetProperty(body, kBodyProp_Owner, reinterpret_cast<uintptr_t>(this));
    }

    ape::ApeAnimScript* source = propDef->script;
    if (desc.scriptName && desc.scriptName != propDef->scriptName) {
        ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0);
        source = library ? library->FindScript(desc.scriptName) : nullptr;
    }
    if (!source)
        return;
    script = StartScript(source, 0, true);
    if (!script)
        return;
    script->SetRemoveWhenFinished(false);
    propFlags |= kProp_SpawnPending;
    ape::ApeAnimScriptVar* var = script->FindVar(kVar_Transform);
    if (var && var->GetType() == ape::AnimScriptVarType::Matrix)
        static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(transform);
    if (IsSpawnOnlyScript(script))
        propFlags |= kProp_ScriptOneShot;
}

// @func 0x000DE208 PropObjectDef::Spawn
// Prop objects are kept out of the state machine (no layers) and carry type
// bit 70; definition flags 30/29 give the description's bits 16/15.
Entity* PropObjectDef::Spawn(EntityPlacement* placement)
{
    PropObjectInstanceDesc desc(-1.0f, -1.0f, 0, 0, InstanceName(placement), this, nullptr, nullptr,
                                ape::world::kWorldIdentity, ape::world::kWorldUnitScale,
                                (propDefFlags & (1u << 30)) != 0, (propDefFlags & (1u << 29)) != 0, false, true,
                                false, false, false, false, 0, 0xFF, 0);
    desc.typeBits[2] |= 0x40;
    desc.scriptName = scriptName;
    placement->FillInstanceDesc(desc);
    auto* entity = new PropObjectEntity(desc);
    entity->OnSpawn();
    return entity;
}

// @func 0x000DE56C PropObjectEntity::OnSpawn
// Like the entity's, but the children are placed directly; the body reports
// its contacts only when someone wants them (a contact script or an AI).
void PropObjectEntity::OnSpawn()
{
    StateMachine::Begin();
    if (renderId == 0 || renderId == 0xFFFFFFFFu)
        renderId = sly::NewCollisionSystemGroup();
    SetRenderId(renderId);
    if (components) {
        for (EntityComponent* component : *components)
            component->OnOwnerSpawned(this);
    }
    UpdateChildTransforms();
    if (!body)
        return;
    if (!Def()->contactScript && !GetComponent0D())
        return;
    RigidBodyAddContactListener(body, static_cast<EntityInterface17C*>(this));
    propFlags &= ~uint32_t(kProp_Contact);
}

// @func 0x000DE8D8 PropObjectEntity::Update
bool PropObjectEntity::Update(float dt)
{
    if (!Entity::Update(dt))
        return false;
    if (propFlags & kProp_Contact) {
        propFlags &= ~uint32_t(kProp_Contact);
        if (def && Def()->contactScript) {
            if (ape::ApeAnimScriptInstance* instance = StartScript(Def()->contactScript, 0, true))
                instance->SetStateAndUpdate(kState_Contact);
        }
    }
    if (propFlags & kProp_SpawnPending) {
        if (script) {
            // NOTE: this class asks for placement flag bit 6 (record +0x0C);
            // the hook applies the scripted entities' test.
            if ((propFlags & kProp_UsePlacement) && object)
                ApplyPlacementToScript(script, object);
            script->SetStateAndUpdate(kState_Spawn);
        }
        propFlags &= ~uint32_t(kProp_SpawnPending);
    }
    if ((propFlags & kProp_ScriptOneShot) && script && script->IsFinished(false)) {
        script->SetRemoveWhenFinished(true);
        script = nullptr;
        propFlags &= ~uint32_t(kProp_ScriptOneShot);
    }
    if (body && !RigidBodyInWorld(body))
        RigidBodyAddToWorld(body, ~0u);
    return true;
}

// @func 0x000DEAE0 PropObjectEntity::PostUpdate
// False once the lifetime is used up.
bool PropObjectEntity::PostUpdate(float dt)
{
    if (!Entity::PostUpdate(dt))
        return false;
    if (body && RigidBodyInWorld(body) && IsSimulated(body))
        SyncFromBody();
    const float lifetime = Def()->lifetime;
    if (lifetime < 0.0f)
        return true;
    age += dt;
    return age < lifetime;
}

// @func 0x000DE6DC PropObjectEntity::Release
bool PropObjectEntity::Release(bool kill)
{
    if (kill) {
        if (script) {
            script->SetActive(true);
            script->SetState(kState_Despawn);
            script->SetRemoveWhenFinished(true);
            script = nullptr;
        }
        if (body)
            ReleaseBody(body);
    }
    return Entity::Release(kill);
}

// @func 0x000DEF4C PropObjectEntity::SetTransform
void PropObjectEntity::SetTransform(const ape::Matrix34& m)
{
    Entity::SetTransform(m);
    PlaceBody();
}

// @func 0x000DDA30 PropObjectEntity::PlaceBody
// The body sits at the template's offset in the entity's frame.
void PropObjectEntity::PlaceBody()
{
    if (!body)
        return;
    ape::Matrix34 placed;
    ape::world::Matrix34Mul(placed, RigidBodyTransform(Def()->bodyTemplate), transform);
    RigidBodySetTransform(body, placed);
}

// @func 0x000DF010 PropObjectEntity::SyncFromBody
void PropObjectEntity::SyncFromBody()
{
    if (!body)
        return;
    const ape::Matrix34 offset = InverseRigid(RigidBodyTransform(Def()->bodyTemplate));
    ape::Matrix34 frame;
    ape::world::Matrix34Mul(frame, offset, RigidBodyTransform(body));
    Entity::SetTransform(frame);
}

// @func 0x000DEE68 PropObjectEntity::SetFlag80
// Hiding takes the body out of the world; showing puts it back where the
// entity is.
void PropObjectEntity::SetFlag80(bool on, int part)
{
    (void)part;
    flags = on ? (flags | kEnt_80) : (flags & ~uint32_t(kEnt_80));
    if (!body || RigidBodyInWorld(body) != on)
        return;
    if (on) {
        RigidBodyRemoveFromWorld(body);
    } else {
        RigidBodyAddToWorld(body, ~0u);
        SetTransform(transform);
    }
}

// @func 0x000DEC64 PropObjectEntity::SetTimeScale
void PropObjectEntity::SetTimeScale(uint32_t value, bool children)
{
    if (script)
        script->SetStateAndUpdate(value);
    Entity::SetTimeScale(value, children);
}

// @func 0x000DED00 PropObjectEntity::SetVelocity
void PropObjectEntity::SetVelocity(const ape::Vec3& v)
{
    if (body && RigidBodyInWorld(body) && IsSimulated(body))
        RigidBodySetLinearVelocity(body, v);
}

// @func 0x000DEDF4 PropObjectEntity::GetVelocity
ape::Vec3 PropObjectEntity::GetVelocity()
{
    return body ? RigidBodyLinearVelocity(body) : ape::Vec3{ 0.0f, 0.0f, 0.0f, 0.0f };
}

// @func 0x000DF500 PropObjectEntity::OnSuspend
void PropObjectEntity::OnSuspend()
{
    Entity::OnSuspend();
    if (script) {
        script->SetStateAndUpdate(kState_Suspend);
        script->SetActive(false);
    }
}

// @func 0x000DF650 PropObjectEntity::OnResume
void PropObjectEntity::OnResume()
{
    Entity::OnResume();
    if (script) {
        script->SetActive(true);
        script->SetState(kState_Resume);
    }
}

// @func 0x000DF7E0 PropObjectEntity::Interface17CSlot5
// @func 0x000DF848 PropObjectEntity::Interface17CSlot5 (thunk, +0x158)
void PropObjectEntity::Interface17CSlot5(const void* event)
{
    propFlags |= kProp_Contact;
    if (listener)
        ListenerOnContact(listener, event);
}

// @func 0x000DF330 PropObjectEntity::SetAlphaBuffer
void PropObjectEntity::SetAlphaBuffer(agl::AglMaterial* const* materials, int count)
{
    if (!materials || alphaBuffer)
        return;
    alphaBuffer = static_cast<agl::AglMaterial**>(
        ape::MemAlloc(static_cast<size_t>(count) * sizeof(agl::AglMaterial*), ape::kMemClass_Default, 0x10));
    for (int i = 0; i < count; ++i)
        alphaBuffer[i] = materials[i];
}

// @func 0x000DF3CC PropObjectEntity::SetFadeAlpha
void PropObjectEntity::SetFadeAlpha(bool fading, uint8_t newAlpha, bool immediate)
{
    if (!fading && alphaBuffer) {
        ape::MemFree(alphaBuffer);
        alphaBuffer = nullptr;
    }
    alpha = newAlpha;
    SetAlpha(newAlpha, false, false, immediate);
    if (fading) {
        const int32_t lod = RenderObjectLodField(object);
        if (lod != kLodField_Faded) {
            savedLodField = lod;
            RenderObjectSetLodField(object, kLodField_Faded);
        }
        return;
    }
    RenderObjectSetLodField(object, savedLodField);
}

// @func 0x000DF4CC PropObjectEntity::ApplyFadeBuffer
void PropObjectEntity::ApplyFadeBuffer()
{
    ObjectApplyAlphaBuffer(object, alphaBuffer, alpha);
}

// Characters fade the prop objects they hold (type bit 70).
void EntitySetFadeAlpha(Entity* entity, bool flag, uint8_t alpha, bool immediate)
{
    static_cast<PropObjectEntity*>(entity)->SetFadeAlpha(flag, alpha, immediate);
}

void EntityApplyFadeBuffer(Entity* entity)
{
    static_cast<PropObjectEntity*>(entity)->ApplyFadeBuffer();
}

} // namespace entity
} // namespace sly
