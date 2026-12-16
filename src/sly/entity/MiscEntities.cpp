// openTIT - Small overrides of the vtable-only entity classes (see MiscEntities.h).
#include "sly/entity/ActorDefs.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/game/GameMath.h"
#include "sly/game/SplineKinds.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeTags.h"
#include "sly/entity/MiscEntities.h"
#include "sly/entity/Character.h"
#include "sly/components/PhysicsComponent.h"
#include <algorithm>
#include "ape/world/ApeObj.h"

#include "sly/entity/CharacterHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/SlyGame.h"

#include "ape/anim/ApeAnimScript.h"

namespace sly {
namespace entity {

// @func 0x00761518 RigidEntityB19198::GetStick
bool RigidEntityB19198::GetStick(StickInfo& out) const
{
    out = stick;
    return (groupBits & kRemote_Stuck) != 0;
}

// @func 0x00757B58 RigidEntityB19198::SetLinkedA
void RigidEntityB19198::SetLinkedA(Entity* entity)
{
    if (linkedA)
        linkedA->Release(false);
    linkedA = entity;
    if (entity)
        entity->AddRef();
}

// @func 0x00757C9C RigidEntityB19198::SetLinkedB
void RigidEntityB19198::SetLinkedB(Entity* entity)
{
    if (linkedB)
        linkedB->Release(false);
    linkedB = entity;
    if (entity)
        entity->AddRef();
}

// @func 0x00204B74 RigidEntityB19198::Release
bool RigidEntityB19198::Release(bool kill)
{
    if (kill) {
        if (linkedB)
            linkedB->Release(false);
        linkedB = nullptr;
        if (linkedA)
            linkedA->Release(false);
        linkedA = nullptr;
        if (RigidBodyInWorld(rigidBody))
            RigidBodyRemoveFromWorld(rigidBody);
        for (int i = 0; i < RigidBodyConstraintCount(rigidBody); ++i)
            HavokRelease(RigidBodyConstraint(rigidBody, i));
        RigidBodyClearUserProperties(rigidBody);
        HavokRelease(rigidBody);
    }
    return ScriptedEntity::Release(kill);
}

// @func 0x00208AE8 RigidEntityB19198::CanInteractWith
bool RigidEntityB19198::CanInteractWith(Entity* other, int kind, float* priority)
{
    if (kind < 0 || (kind > 0 && kind != 4))
        return false;
    // Kind 0 needs a partner on some team (flags bits 22-23).
    if (kind == 0 && other && ((other->flags >> 22) & 3) == 0)
        return false;
    return Entity::CanInteractWith(other, kind, priority);
}

// @func 0x00208A68 RigidEntityB19198::Damage
bool RigidEntityB19198::Damage(float amount, Entity* source, uint32_t type)
{
    if (health > 0.0f)
        ScriptedEntity::Damage(amount, source, type);
    return health > 0.0f;
}

// @func 0x002070E8 RigidEntityB19198::GetRenderId
uint32_t RigidEntityB19198::GetRenderId()
{
    if (RigidBodyInWorld(rigidBody))
        return RigidBodyFilterInfo(rigidBody) >> 16;
    return groupBits & 0x00FFFFFFu;
}

// @func 0x00207114 RigidEntityB19198::SetRenderId
void RigidEntityB19198::SetRenderId(uint32_t id)
{
    groupBits = (groupBits & 0xFF000000u) | (id & 0x00FFFFFFu);
    if (RigidBodyInWorld(rigidBody))
        RigidBodySetFilterInfo(rigidBody, (id << 16) | (RigidBodyFilterInfo(rigidBody) & 0x1Fu));
    Entity::SetRenderId(id);
}

// @func 0x002071AC RigidEntityB19198::GetGravityFactor
float RigidEntityB19198::GetGravityFactor()
{
    if (attachParent) {
        const EntityChildLink* link = attachParent->FindChildLink(this);
        return link ? link->restoreBlend : 0.0f;
    }
    return RigidBodyGravityFactor(rigidBody);
}

// @func 0x00207204 RigidEntityB19198::Detached
void RigidEntityB19198::Detached(float gravityFactor)
{
    RigidBodySetGravityFactor(rigidBody, gravityFactor);
    Entity::Detached(gravityFactor);
}

// @func 0x00208BB0 RigidEntityB19198::SetTransform
void RigidEntityB19198::SetTransform(const ape::Matrix34& m)
{
    Entity::SetTransform(m);
    RigidBodySetTransform(rigidBody, m);
}

// @func 0x00206E80 RigidEntityB19198::SetVelocity
void RigidEntityB19198::SetVelocity(const ape::Vec3& velocity)
{
    SetBodyVelocity(rigidBody, velocity);
}

// @func 0x00206F6C RigidEntityB19198::GetVelocity
ape::Vec3 RigidEntityB19198::GetVelocity()
{
    return RigidBodyLinearVelocity(rigidBody);
}

// @func 0x00208D60 RigidEntityB19198::ObjectForCollidable
ape::world::ApeObj* RigidEntityB19198::ObjectForCollidable(const void* collidable, int32_t* bone)
{
    if (rigidBody && CollidableOwnerBody(collidable) == rigidBody) {
        *bone = -1;
        return object;
    }
    return Entity::ObjectForCollidable(collidable, bone);
}

// @func 0x00758FF0 RigidEntityB19198::~RigidEntityB19198
// @func 0x00759038 RigidEntityB19198::~RigidEntityB19198 (deleting)
// @func 0x007591EC RigidEntityB19198::~RigidEntityB19198 (thunk, +0x17C)
// @func 0x00759124 RigidEntityB19198::~RigidEntityB19198 (deleting thunk, +0x17C)
// @func 0x0075919C RigidEntityB19198::~RigidEntityB19198 (thunk, +0x180)
// @func 0x007590AC RigidEntityB19198::~RigidEntityB19198 (deleting thunk, +0x180)
RigidEntityB19198::~RigidEntityB19198() = default;

// @func 0x0075923C RigidEntityB19198::GetRenderObject
ape::world::ApeObj* RigidEntityB19198::GetRenderObject() { return static_cast<ape::world::ApeObj*>(rigidBody); }

// @func 0x00759244 RigidEntityB19198::Slot95
void RigidEntityB19198::Slot95() {}

// @func 0x00759250 RigidEntityB19198::Interface17CSlot6
// @func 0x00759254 RigidEntityB19198::Interface17CSlot6 (thunk, +0x17C)
void RigidEntityB19198::Interface17CSlot6(const void*) {}

// @func 0x00759248 RigidEntityB19198::Interface17CSlot7
// @func 0x0075924C RigidEntityB19198::Interface17CSlot7 (thunk, +0x17C)
void RigidEntityB19198::Interface17CSlot7() {}

// @func 0x00759258 RigidEntityB19198::Interface180Slot6
// @func 0x00759288 RigidEntityB19198::Interface180Slot6 (thunk, +0x180)
void RigidEntityB19198::Interface180Slot6(void* body) { StopListeningTo(body); }

// @func 0x00759438 ScriptedObjectB193C8::~ScriptedObjectB193C8
// @func 0x00759468 ScriptedObjectB193C8::~ScriptedObjectB193C8 (deleting)
ScriptedObjectB193C8::~ScriptedObjectB193C8() = default;

namespace {
constexpr uint32_t kScript_End = 0x00010CBBu;       // "End"
constexpr uint32_t kScript_Suspend = 0xE69B8987u;   // NOTE: names unknown
constexpr uint32_t kScript_Resume = 0xD5E4206Fu;
constexpr int kCallbackList_ScriptedObject = 10;
} // namespace

// @func 0x0020ABD8 ScriptedObjectB193C8::Release
bool ScriptedObjectB193C8::Release(bool kill)
{
    if (kill) {
        UnregisterEntity(kList_B, this);
        if (g_game)
            g_game->RemoveCallback(kCallbackList_ScriptedObject, this, nullptr);
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript)) {
            script->SetState(kScript_End);
            script->SetRemoveWhenFinished(true);
            animScript = nullptr;
        }
        delete field_1B0;
        field_1B0 = nullptr;
        if (field_1A0) {
            field_1A0->Release();
            field_1A0 = nullptr;
        }
    }
    return Entity::Release(kill);
}

// @func 0x0020B95C ScriptedObjectB193C8::SetTimeScale
void ScriptedObjectB193C8::SetTimeScale(uint32_t value, bool children)
{
    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript))
        script->SetStateAndUpdate(value);
    Entity::SetTimeScale(value, children);
}

// @func 0x0020BAC8 ScriptedObjectB193C8::OnSuspend
void ScriptedObjectB193C8::OnSuspend()
{
    Entity::OnSuspend();
    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript)) {
        script->SetStateAndUpdate(kScript_Suspend);
        script->SetActive(false);
    }
}

// @func 0x0020BB2C ScriptedObjectB193C8::OnResume
void ScriptedObjectB193C8::OnResume()
{
    Entity::OnResume();
    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript)) {
        script->SetActive(true);
        script->SetState(kScript_Resume);
    }
}

// @func 0x001A4680 EntityB15028::EntityB15028
EntityB15028::EntityB15028(const objects::BreakableChainInstanceDesc& desc) : Entity(desc)
{
    constexpr uint32_t kVar_PieceFloat = 0xBBBC16FFu;   // NOTE: name unknown
    constexpr uint32_t kTagSet_Spline = 0x922D3BD1u;    // "spline"
    const auto* chainDef = static_cast<const EntityDefB14FD8*>(def);
    EntityDef* pieceDef = FindEntityDef(chainDef->field_A0);
    if (!pieceDef)
        return;

    // Spawn the pieces at the chain's transform; every piece after the first
    // hangs from the previous one (part chainDef->field_A4, the definition's
    // offset and rotation).
    for (uint32_t i = 0; i < desc.pieces.Count(); ++i) {
        Piece piece;
        for (int k = 0; k < 3; ++k)
            piece.values[k] = desc.pieces[i].values[k];

        EntityPlacement placement("", pieceDef, nullptr, desc.transform, ape::world::kWorldUnitScale, true, false, 0);
        piece.entity = pieceDef->Spawn(&placement);

        if (i != 0) {
            EntityChildLink link(piece.entity);
            link.offset = chainDef->field_C0;
            ape::QuatFromEuler(chainDef->angles.x, chainDef->angles.y, chainDef->angles.z, link.rotation);
            link.partName = chainDef->field_A4;
            pieces[i - 1].entity->AttachChild(link);
        }

        auto* script = static_cast<ape::ApeAnimScriptInstance*>(piece.entity->GetAnimScript());
        // The piece's own spline: an object script variable (field_D0)
        // naming a spline instance, else a spline of that name in the
        // piece's object hierarchy.
        if (chainDef->field_D0) {
            if (script) {
                ape::ApeAnimScriptVar* var = script->FindVar(chainDef->field_D0);
                if (var && var->GetType() == ape::AnimScriptVarType::Object) {
                    ape::world::ApeObj* object = static_cast<ape::ApeAnimScriptObjectVar*>(var)->GetSceneObject();
                    if (object && object->GetType() == ape::world::kObjType_SplineInstance)
                        piece.spline = static_cast<ape::world::ApeSplineInstance*>(object);
                }
            }
            if (!piece.spline)
                piece.spline = FindSplineInHierarchy(piece.entity->object, chainDef->field_D0);
        }
        if (script) {
            ape::ApeAnimScriptVar* var = script->FindVar(kVar_PieceFloat);
            if (var && var->GetType() == ape::AnimScriptVarType::Float)
                piece.var = var;
        }
        pieces.PushBack(piece);
    }
    if (pieces.Count() == 0)
        return;

    const ape::Aabb bounds = pieces[0].entity->GetBounds(false);
    pieceLength = bounds.max.y - bounds.min.y;

    // The chain spline: one point per joint, from the chain's position down
    // its local y axis one piece length at a time, straight segments.
    splineDef = ape::world::ApeTDefList<ape::world::ApeSplineDef>::Create();
    ape::world::ApeSplineDefHeader header{};
    ape::StrNCopy(header.name, desc.name ? desc.name : "", 31);
    header.flags = 2;   // no tangent smoothing
    header.numPoints = uint16_t(pieces.Count() + 1);
    splineDef->InitFromHeader(header);

    const ape::Vec3& down = desc.transform.yAxis;
    ape::Vec3 position = desc.transform.translation;
    for (uint32_t i = 0; i <= pieces.Count(); ++i) {
        ape::SplinePoint& point = splineDef->m_spline.GetPoint(i);
        point.position = position;
        point.inTangent = {};
        point.outTangent = {};
        position.x -= pieceLength * down.x;
        position.y -= pieceLength * down.y;
        position.z -= pieceLength * down.z;
        if (i < pieces.Count() && pieces[i].spline)
            pieces[i].spline->SetVisible(false, false);
    }
    splineDef->UpdateBounds(false);

    // The new spline carries the first piece's spline tag set, if any.
    ape::world::ApeTagData* tags = nullptr;
    if (ape::world::ApeSplineInstance* first = pieces[0].spline) {
        const ape::world::ApeTagBlock* block = first->GetTags();
        const int set = ape::world::FindTagSet(block, kTagSet_Spline);
        if (set >= 0)
            tags = block->entries[set];
    }
    spline = CreateTaggedSplineInstance(splineDef, tags);
    splinePieceCount = pieces.Count();
}

// @func 0x00751048 EntityB15028::~EntityB15028
// @func 0x007510B0 EntityB15028::~EntityB15028 (deleting)
EntityB15028::~EntityB15028() = default;

// @func 0x001A60FC EntityB15028::Release
bool EntityB15028::Release(bool kill)
{
    if (kill) {
        if (spline) {
            spline->Release();
            spline = nullptr;
        }
        if (splineDef) {
            splineDef->Release();
            splineDef = nullptr;
        }
    }
    return Entity::Release(kill);
}

namespace {
// Script state each piece state starts in its anim script (console table
// 0x00F64A00).
constexpr uint32_t kPieceScriptStates[4] = {0x002237D4u, 0x8FA5922Du, 0xCE7C29A3u, 0x3C8207B4u};
// Script state a cracking piece below the held one restarts in.
constexpr uint32_t kScript_CrackAgain = 0xFD59E757u;
// Script state of the top piece while a piece regrows.
constexpr uint32_t kScript_TopRegrow = 0x8FDB3CC6u;
// Character type bit of player characters and their state on a spline.
constexpr uint32_t kTypeBit_Character = 3;
constexpr int kCharState_OnSpline = 3;

ape::ApeAnimScriptInstance* PieceScript(Entity* entity)
{
    return static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript());
}
} // namespace

void EntityB15028::EnterPieceState(Piece& piece, int state, float value)
{
    piece.entity->SetState(0, state);
    if (ape::ApeAnimScriptInstance* script = PieceScript(piece.entity)) {
        if (piece.var)
            static_cast<ape::ApeAnimScriptFloatVar*>(piece.var)->SetFloat(value);
        script->SetStateAndUpdate(kPieceScriptStates[state]);
    }
}

// Spline point k of `links` links sits k piece lengths down the chain's
// axis with parameter k / links; points past the end keep parameter 1.
// Riders keep their place on the chain; riders below a cut fall off.
void EntityB15028::ResizeSpline(uint32_t links)
{
    const uint32_t oldLinks = splinePieceCount;
    const ape::Vec3& down = transform.yAxis;
    ape::Vec3 position = transform.translation;
    ape::ApeSpline& path = splineDef->m_spline;
    for (uint32_t k = 0; k < path.GetNumPoints(); ++k) {
        ape::SplinePoint& point = path.GetPoint(k);
        point.position.x = position.x;
        point.position.y = position.y;
        point.position.z = position.z;
        if (k < links) {
            point.param = float(k) / float(links);
            position.x -= pieceLength * down.x;
            position.y -= pieceLength * down.y;
            position.z -= pieceLength * down.z;
        } else {
            point.param = 1.0f;
        }
    }
    splineDef->UpdateBounds(false);

    for (int p = 0; p < g_game->localPlayerCount; ++p) {
        auto* character = static_cast<Character*>(g_game->Player(p).character);
        if (!character || !character->HasTypeBit(kTypeBit_Character) || character->GetState(0) != kCharState_OnSpline)
            continue;
        float t = 0.0f;
        if (character->AttachedSpline(&t, nullptr, nullptr) != spline)
            continue;
        const uint32_t link = std::min(uint32_t(t * float(oldLinks)), oldLinks - 1);
        if (link >= links) {
            // The link the character held is gone: it falls.
            static_cast<components::PhysicsComponent*>(character->GetComponent00())
                ->SetMovementMode(components::kPhysMode_Air);
            character->SetState(0, 1);
        } else {
            character->RetargetSplineT(t * (float(oldLinks) / float(links)), false);
        }
    }
    splinePieceCount = links;
}

// @func 0x001A61BC EntityB15028::Update
bool EntityB15028::Update(float dt)
{
    if (!Entity::Update(dt))
        return false;
    for (uint32_t i = 0; i < pieces.Count(); ++i) {
        Piece& piece = pieces[i];
        if (!piece.entity)
            continue;
        const int state = piece.entity->GetState(0);
        if (state < kPiece_Cracking || state > kPiece_Regrow)
            continue;
        if (piece.entity->TimeInState(0) < piece.values[state - 1])
            continue;
        switch (state) {
        case kPiece_Cracking:
            // The piece breaks, and with it every piece below.
            EnterPieceState(piece, kPiece_Broken, piece.values[1]);
            for (uint32_t j = i + 1; j < pieces.Count(); ++j) {
                Piece& below = pieces[j];
                if (!below.entity)
                    continue;
                const bool shown = below.entity->object && (below.entity->object->m_flags & ape::world::kObjFlag_4000);
                below.entity->SetState(0, kPiece_Broken);
                if (shown && PieceScript(below.entity)) {
                    if (below.var)
                        static_cast<ape::ApeAnimScriptFloatVar*>(below.var)->SetFloat(below.values[1]);
                    PieceScript(below.entity)->SetStateAndUpdate(kPieceScriptStates[kPiece_Broken]);
                }
            }
            ResizeSpline(i);
            return true;
        case kPiece_Broken: {
            if (piece.flags & kPiece_Marked)
                continue;
            Entity* above = i > 0 ? pieces[i - 1].entity : nullptr;
            if (above && above->GetState(0) != kPiece_Intact) {
                // NOTE: the piece above is not whole yet: this piece and
                // the ones below go back to intact without regrowing.
                piece.entity->SetState(0, kPiece_Intact);
                for (uint32_t j = i + 1; j < pieces.Count(); ++j)
                    if (pieces[j].entity)
                        pieces[j].entity->SetState(0, kPiece_Intact);
                continue;
            }
            // Hanging from a whole piece: this one and the ones below are
            // marked to regrow and the spline grows by a link.
            piece.flags |= kPiece_Marked;
            for (uint32_t j = i + 1; j < pieces.Count(); ++j)
                if (pieces[j].entity)
                    pieces[j].flags |= kPiece_Marked;
            ResizeSpline(splinePieceCount + 1);
            return true;
        }
        case kPiece_Regrow:
            EnterPieceState(piece, kPiece_Intact, piece.field_0C);
            return true;
        default:
            break;
        }
    }
    return true;
}

// @func 0x001A6B48 EntityB15028::PostUpdate
bool EntityB15028::PostUpdate(float dt)
{
    if (!Entity::PostUpdate(dt))
        return false;
    for (int p = 0; p < g_game->localPlayerCount; ++p) {
        auto* character = static_cast<Character*>(g_game->Player(p).character);
        if (!character || !(character->flags & kEnt_Alive) || !character->HasTypeBit(kTypeBit_Character) ||
            character->GetState(0) != kCharState_OnSpline)
            continue;
        float t = 0.0f;
        ape::Matrix34 frame;
        if (!spline || splinePieceCount == 0 || character->AttachedSpline(&t, &frame, nullptr) != spline)
            continue;
        const uint32_t held = std::min(uint32_t(t * float(splinePieceCount)), splinePieceCount - 1);
        Piece& piece = pieces[held];
        if (!piece.entity || piece.entity->GetState(0) == kPiece_Cracking)
            continue;
        EnterPieceState(piece, kPiece_Cracking, piece.values[0]);
        for (uint32_t j = held + 1; j < pieces.Count(); ++j) {
            Piece& below = pieces[j];
            below.flags &= ~kPiece_Marked;
            if (!below.entity)
                continue;
            if (below.entity->GetState(0) != kPiece_Cracking)
                below.entity->SetState(0, kPiece_Cracking);
            else if (ape::ApeAnimScriptInstance* script = PieceScript(below.entity))
                script->SetStateAndUpdate(kScript_CrackAgain);
        }
    }

    // One marked piece regrows, once the top piece's animation stops.
    Entity* top = pieces.Count() ? pieces[0].entity : nullptr;
    for (uint32_t i = 0; i < pieces.Count(); ++i) {
        Piece& piece = pieces[i];
        if (!(piece.flags & kPiece_Marked) || !piece.entity || !top)
            continue;
        if (!top->StopAnim(0, false))
            continue;
        piece.flags &= ~kPiece_Marked;
        EnterPieceState(piece, kPiece_Regrow, piece.values[2]);
        if (ape::ApeAnimScriptInstance* script = PieceScript(top))
            script->SetStateAndUpdate(kScript_TopRegrow);
        break;
    }
    return true;
}

} // namespace entity
} // namespace sly
