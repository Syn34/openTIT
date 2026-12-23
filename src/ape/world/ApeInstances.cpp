// openTIT - Placed world objects: render object base and instance types.
#include "platform/Platform.h"
#include "ape/file/ApeFile.h"
#include "ape/core/ApeShift.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeProcAnim.h"
#include "ape/world/ApeRenderNode.h"

#include "agl/AglParticleEmitter.h"

#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeIff.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeEmitterCull.h"
#include "ape/world/ApeLightAnim.h"
#include "ape/world/ApeLightLink.h"
#include "ape/world/ApeRegions.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeVisTable.h"
#include "ape/world/ApeWorldHooks.h"

#include <cfloat>
#include <cstring>
#include <initializer_list>

namespace ape::world {

uint32_t g_renderFrameCounter = 0;
uint32_t g_renderWriteBuffer = 0;
uint32_t g_renderReadBuffer = 0;
Vec3 g_levelInstanceOffset = {0.0f, 0.0f, 0.0f, 0.0f};
uint8_t g_defaultObjectColor[4] = {0xFF, 0xFF, 0xFF, 0xFF};   // engine white, agl::kColorWhite

namespace {

void InvalidateLightLink(AglLightLink* link)
{
    // The light selection is redone at the next light link update.
    InvalidateLightSelection(link);
}

void EnsureLightLink(ApeRenderObj& obj)
{
    if (obj.m_lightGroupMask != 0 && !obj.m_lightLink && g_worldRenderHooks.createLightLink) {
        obj.m_lightLink = g_worldRenderHooks.createLightLink();
        obj.OnBoundsChanged();
    }
}

void FreeLightLink(ApeRenderObj& obj)
{
    if (obj.m_lightLink) {
        if (g_worldRenderHooks.freeLightLink)
            g_worldRenderHooks.freeLightLink(obj.m_lightLink);
        obj.m_lightLink = nullptr;
    }
}

// Leaves the dynamic list (render objects only) and detaches the children.
void ShutdownInstance(ApeObj* obj)
{
    const uint32_t type = obj->GetType();
    if (type >= kObjType_FirstInstance && type < kObjType_EndRenderable)
        static_cast<ApeRenderObj*>(obj)->RemoveFromDynamicList();
    for (ApeObj* child = obj->GetFirstChild(); child;) {
        ApeObj* next = child->GetNextSibling();
        obj->DetachChild(child);
        child = next;
    }
}

// Shared body of the instance Release() implementations.
template <class T>
void ReleaseInstance(T* obj)
{
    if (!obj->DropRef())
        return;
    ShutdownInstance(obj);
    obj->ApeBase::Release();
    DeferDestroy(obj, &ApeTInstanceList<T>::Destroy);
}

// Instance chunk: create, parse the nested record (and children), then
// either offset a root instance or attach it to its parent.
template <class T>
T* LoadInstance(iff::IffReader* reader, ApeObj* parent)
{
    T* obj = ApeTInstanceList<T>::Create();
    ApeTInstanceList<T>::RunLoadCallback(obj, 0);
    reader->ParseChunks(obj);
    const uint32_t type = obj->GetType();
    if (!obj->GetDef() && (type == kObjType_GeomInstance || type == kObjType_LightInstance ||
                           type == kObjType_EmitterInstance)) {
        // PC: nothing can be drawn without one, and the console would read through null.
        plat::Log(plat::LogLevel::Warning, "%s: instance '%s' has no definition and is left out\n",
                  reader->file->GetName(), obj->GetName());
        obj->SetSceneSlot(0);
        obj->Release();
        return nullptr;
    }
    ApeTInstanceList<T>::RunLoadCallback(obj, 1);
    if (!parent) {
        obj->m_local.translation.x += g_levelInstanceOffset.x;
        obj->m_local.translation.y += g_levelInstanceOffset.y;
        obj->m_local.translation.z += g_levelInstanceOffset.z;
        obj->MarkDirty();
    } else {
        parent->AttachChild(obj, -1);
    }
    return obj;
}

} // namespace

// --- instance record ------------------------------------------------------------------------

void ReadInstanceRecord(iff::IffReader* reader, ApeInstanceRecord& record)
{
    std::memset(&record, 0, sizeof(record));
    uint8_t chunkVersion = 0, version = 0;
    ApeObjInstanceData& base = record.base;
    reader->ReadU8(&chunkVersion);
    reader->ReadU8(&version);
    reader->ReadVec3(base.xBasis);
    reader->ReadVec3(base.zBasis);
    reader->ReadVec3(base.position);
    reader->ReadVec3(base.scale);
    reader->ReadU32(&base.flags);
    reader->ReadU32(&base.nameHash);
    reader->ReadU32(&base.field_38);   // animHash
    reader->ReadRaw32(base.name);
    reader->ReadU32(&base.defHash);
    reader->ReadU32(&record.parentHash);
    reader->ReadU32(&record.parentPartHash);
    reader->ReadU32(&record.pvsHash);
    reader->ReadU32(&record.lightGroup);
    reader->ReadU8(&record.sortOffset);
    reader->ReadU8(&record.fogGroup);
    reader->ReadU8(&record.renderPass);
}

// --- ApeRenderObj -----------------------------------------------------------------------------

// @func 0x00580708 ApeRenderObj::ApeRenderObj
ApeRenderObj::ApeRenderObj(uint32_t type) : ApeObj(type)
{
    m_visSlot = 0xFFFF;
    InitRenderFields();
    m_flags142 |= 0x20;
}

// @func 0x00580658 ApeRenderObj::InitRenderFields
void ApeRenderObj::InitRenderFields()
{
    m_sortOffset = 0;
    m_lightLink = nullptr;
    m_visSlot = 0xFFFF;
    m_lightGroupMask = 0;
    field_128 = -1;
    m_skeleton = nullptr;
    m_frameStamp[0] = 0;
    m_frameStamp[1] = 0;
    m_flags141 = 0;
    m_lodField = 0;
    m_flags142 = uint8_t((m_flags142 & ~0x40) | 0x80);
    m_drawMode = 0;
    std::memcpy(m_color, g_defaultObjectColor, sizeof(m_color));
    m_regionMask = 0;
    field_148 = 2;
    m_renderCallback = nullptr;
    m_renderContext = nullptr;
}

// @func 0x00580978 ApeRenderObj::~ApeRenderObj
// @func 0x00580AA4 ApeRenderObj::~ApeRenderObj (deleting)
ApeRenderObj::~ApeRenderObj()
{
    FreeLightLink(*this);
    if (m_skeleton) {
        ApeSkeleton::Destroy(m_skeleton);
        m_skeleton = nullptr;
    }
}

// @func 0x00583B48 ApeRenderObj::Release
void ApeRenderObj::Release()
{
    ShutdownInstance(this);
    ApeBase::Release();
}

// @func 0x0057FF98 ApeRenderObj::RemoveFromDynamicList
void ApeRenderObj::RemoveFromDynamicList()
{
    const uint32_t type = GetType();
    if (type < kObjType_FirstInstance || type >= kObjType_EndRenderable || !IsDynamic())
        return;
    if (type != kObjType_GeomInstance && type != kObjType_EmitterInstance)
        return;
    ApeTArray<ApeObj*>& list = GetDynamicObjectList();
    const int index = list.FindLast(this);
    if (index < 0)
        return;
    list.RemoveAtSwap(size_t(index));
    if (type == kObjType_EmitterInstance)
        static_cast<ApeEmitterDef*>(m_def)->m_isDynamic = 0;
}

// @func 0x00580AF0 ApeRenderObj::SetLightGroupMask
void ApeRenderObj::SetLightGroupMask(uint32_t mask)
{
    m_lightGroupMask = mask;
    if (m_lightLink)
        InvalidateLightLink(m_lightLink);
}

// @func 0x00582C10 ApeRenderObj::TrySetLightGroupMask
bool ApeRenderObj::TrySetLightGroupMask(uint32_t mask)
{
    if (GetType() != kObjType_GeomInstance)
        return true;
    if (m_lightGroupMask == 0)
        return false;
    SetLightGroupMask(mask);
    return true;
}

// @func 0x00580B18 ApeRenderObj::InitFromRecord
void ApeRenderObj::InitFromRecord(const ApeInstanceRecord& record)
{
    InitFromInstanceData(record.base);
    const uint32_t flags = record.base.flags;

    m_sortOffset = record.sortOffset;
    m_flags141 = uint8_t((m_flags141 & ~0x03) | (record.fogGroup & 1) | (record.renderPass != 0 ? 0x02 : 0));
    m_flags142 = uint8_t((m_flags142 & 0x7F) | ((flags & 0x10) ? 0x80 : 0));

    const uint32_t type = GetType();
    if (type == kObjType_EmitterInstance || type == kObjType_GeomInstance) {
        m_flags142 &= 0xE1;
        switch (flags & 0x600) {
        case 0x600: m_drawMode = kDrawMode_Fixed; break;
        case 0x400: m_drawMode = kDrawMode_Named; break;
        case 0x200: m_drawMode = kDrawMode_1; m_xformFlags |= kXform_20; break;
        default:    m_drawMode = kDrawMode_2; m_xformFlags |= kXform_20; break;
        }
    }
    if (record.pvsHash != 0) {
        m_regionMask = record.pvsHash;
        m_xformFlags |= kXform_80;
    }

    if (!(flags & 0x100) && !(flags & 0x1000)) {
        if (m_def)
            SetLightGroupMask(m_def->field_68);
    } else {
        SetLightGroupMask(record.lightGroup);
    }
    if (flags & 0x1000)
        m_xformFlags |= kXform_02;
    if (flags & 0x2000)
        m_xformFlags |= kXform_01;
    EnsureLightLink(*this);
}

// @func 0x00581B34 ApeRenderObj::CopyRenderFrom
void ApeRenderObj::CopyRenderFrom(const ApeRenderObj& other, uint32_t skipMask)
{
    CopyFrom(other, skipMask);
    if (!(skipMask & 0x40))
        m_lightGroupMask = other.m_lightGroupMask;
    field_128 = other.field_128;
    std::memcpy(m_color, other.m_color, sizeof(m_color));
    m_sortOffset = other.m_sortOffset;
    m_lodField = other.m_lodField;
    m_flags141 = uint8_t((m_flags141 & ~0x03) | (other.m_flags141 & 0x03));
    m_flags142 = uint8_t((other.m_flags142 & 0x80) | (m_flags142 & 0x61));
    m_drawMode = other.m_drawMode;
    if (m_drawMode == kDrawMode_1 || m_drawMode == kDrawMode_2)
        m_xformFlags |= kXform_20;

    if (other.m_skeleton) {
        if (!m_skeleton)
            m_skeleton = ApeSkeleton::Create(other.m_skeleton->def);
        m_skeleton->CopyPose(*other.m_skeleton);
    }

    if (other.m_lightGroupMask == 0)
        FreeLightLink(*this);
    else
        EnsureLightLink(*this);

    if (!(skipMask & kCopy_SkipTransform))
        m_regionMask = other.m_regionMask;
}

// @func 0x00582C6C ApeRenderObj::UpdateRegionMask
void ApeRenderObj::UpdateRegionMask(bool resolvePinned)
{
    if (!g_regionSet)
        return;
    ApeRegionSet& set = *g_regionSet;
    uint32_t mask;
    if (!(m_xformFlags & kXform_80)) {
        if (resolvePinned) {
            mask = set.ComputeObjectMask(*this);
        } else {
            Aabb box;
            AabbTransform(box, m_def->m_bounds, m_world);
            mask = ComputeRegionMask(set, box);
        }
    } else {
        if (!resolvePinned)
            return;
        const ApeRegion* region = FindRegionByNameHash(set, m_regionMask);
        mask = region ? BitMask(region->id & 0x3F) : 0;
    }
    if (m_regionMask != mask) {
        m_regionMask = mask;
        OnBoundsChanged();
    }
}

// @func 0x00582ED0 ApeRenderObj::OnWorldTransformUpdated
void ApeRenderObj::OnWorldTransformUpdated(bool moved)
{
    OnBoundsChanged();
    if (moved)
        UpdateRegionMask(false);
}

// @func 0x00583C04 ApeRenderObj::SetRenderCallback
void ApeRenderObj::SetRenderCallback(uint32_t unused, RenderCallback callback, void* context, bool recurse)
{
    if (GetType() == kObjType_GeomInstance) {
        m_renderCallback = callback;
        m_renderContext = context;
    }
    if (!recurse)
        return;
    for (ApeObj* child = m_firstChild; child; child = child->GetNextSibling()) {
        const uint32_t type = child->GetType();
        if (type >= kObjType_FirstInstance && type < kObjType_EndRenderable)
            static_cast<ApeRenderObj*>(child)->SetRenderCallback(unused, callback, context, recurse);
    }
}

// @func 0x00583CC8 ApeRenderObj::SetVisible
void ApeRenderObj::SetVisible(bool visible, bool recurse)
{
    bool changed = false;
    if (m_drawMode != kDrawMode_Fixed) {
        const bool wasVisible = IsVisible();
        if (visible)
            m_flags |= kObjFlag_Visible;
        else
            m_flags &= ~kObjFlag_Visible;
        changed = wasVisible != visible;
    }
    if (recurse) {
        for (ApeObj* child = m_firstChild; child; child = child->GetNextSibling())
            child->SetVisible(visible, recurse);
    }
    if (changed)
        OnBoundsChanged();
}

// @func 0x00583DC8 ApeRenderObj::VirtualSlot12
void ApeRenderObj::VirtualSlot12(uint32_t value, bool recurse)
{
    m_sortOffset = uint8_t(value);
    if (recurse) {
        for (ApeObj* child = m_firstChild; child; child = child->GetNextSibling())
            child->VirtualSlot12(value, recurse);
    }
}

// @func 0x00583E54 ApeRenderObj::SetLodField
void ApeRenderObj::SetLodField(uint32_t value)
{
    if (m_lodField == (value & 0x3F))
        return;
    m_lodField = uint8_t(value & 0x3F);
    OnBoundsChanged();
}

// @func 0x00583EB8 ApeRenderObj::IsDrawnThisFrame
bool ApeRenderObj::IsDrawnThisFrame() const
{
    return g_renderFrameCounter <= m_frameStamp[g_renderReadBuffer & 1];
}

// @func 0x00583EF0 ApeRenderObj::VirtualSlot13
void ApeRenderObj::VirtualSlot13(uint8_t value, bool recurse)
{
    if (m_byteA8 != value) {
        m_byteA8 = value;
        OnBoundsChanged();
    }
    if (recurse) {
        for (ApeObj* child = m_firstChild; child; child = child->GetNextSibling())
            child->VirtualSlot13(value, recurse);
    }
}

// --- instance types ---------------------------------------------------------------------------

// @func 0x005A1EBC FindAnyGeomInstance
ApeGeomInstance* FindAnyGeomInstance(uint32_t nameHash)
{
    ApeGeomInstance* found = nullptr;
    ApeTListAllocator<ApeGeomInstance>::GetAllocator().ForEach([&](ApeGeomInstance* instance) {
        if (!found && instance->GetNameHash() == nameHash)
            found = instance;
    });
    return found;
}

// @func 0x005A02B0 ApeGeomInstance::Release
void ApeGeomInstance::Release()
{
    ReleaseInstance(this);
}

// @func 0x005A22FC ApeLightInstance::Release
void ApeLightInstance::Release()
{
    // The last reference also gives the slot in the animated light list back.
    if (GetRefCount() <= 1)
        RemoveLightFromAnimList(*this);
    ReleaseInstance(this);
}

// @func 0x005A3F18 ApeEmitterInstance::Release
void ApeEmitterInstance::Release()
{
    ReleaseInstance(this);
}

// @func 0x005A44A4 ApeEmitterInstance::SetDef
void ApeEmitterInstance::SetDef(ApeDef* def)
{
    auto worldSpace = [](const ApeEmitterDef* emitterDef) {
        return (emitterDef->m_particleDef->flags2A & agl::kEmitFlag_WorldSpace) != 0;
    };
    // The previous definition's emitter stops following this instance.
    if (auto* previous = static_cast<ApeEmitterDef*>(m_def); previous && worldSpace(previous))
        previous->m_particleBuffer->SetTransform(nullptr);
    ApeObj::SetDef(def);
    // NOTE: the console does not check for a null definition.
    auto* emitterDef = static_cast<ApeEmitterDef*>(m_def);
    if (!emitterDef)
        return;
    if (worldSpace(emitterDef))
        emitterDef->m_particleBuffer->AttachTransform(&m_world);
    const float farDistance = emitterDef->m_particleDef->emitterFarCull;
    m_drawDistSq = farDistance * farDistance;
    OnBoundsChanged();
}

// @func 0x005A58C8 ApeCameraInstance::Release
void ApeCameraInstance::Release()
{
    ReleaseInstance(this);
}

// --- creation and cloning ---------------------------------------------------------------------

namespace {

// Names an instance after its definition.
void NameAfterDef(ApeObj& obj, ApeDef* def)
{
    obj.SetName(def->GetName(), true);
}

// Clones the children of `source` and attaches the copies to `copy`.
void CloneChildren(ApeObj& copy, const ApeObj& source, uint32_t flags)
{
    if (!(flags & kClone_Children))
        return;
    for (ApeObj* child = source.GetFirstChild(); child; child = child->GetNextSibling()) {
        ApeObj* childCopy = child->Clone(flags);
        if (!childCopy)
            continue;
        copy.AttachChild(childCopy, -1);
        childCopy->Release();
    }
}

void FinishRootClone(ApeObj& copy, const ApeObj& source, uint32_t flags)
{
    if (!source.GetParent() && !(flags & kClone_NoProcAnim))
        RegisterProcAnims(&copy);
}

} // namespace

// @func 0x005A05E8 CreateGeomInstance
ApeGeomInstance* CreateGeomInstance(ApeDef* def, bool cloneDef)
{
    ApeGeomInstance* obj = ApeTInstanceList<ApeGeomInstance>::Create();
    bool ownsDef = false;
    if (def && cloneDef) {
        def = static_cast<ApeGeomDef*>(def)->Clone();
        ownsDef = true;
    }
    obj->SetDef(def);
    NameAfterDef(*obj, def);
    obj->m_lightGroupMask = def->field_68;
    if (obj->m_lightLink)
        InvalidateLightLink(obj->m_lightLink);
    EnsureLightLink(*obj);
    // The instance holds its own reference to the copied definition.
    if (ownsDef)
        def->Release();
    return obj;
}

// @func 0x005A59AC CreateCameraInstance
ApeCameraInstance* CreateCameraInstance(ApeDef* def)
{
    ApeCameraInstance* obj = ApeTInstanceList<ApeCameraInstance>::Create();
    obj->SetDef(def);
    return obj;
}

// @func 0x005A68EC CreatePointInstance
ApePointInstance* CreatePointInstance(ApeDef* def)
{
    ApePointInstance* obj = ApeTInstanceList<ApePointInstance>::Create();
    obj->SetDef(def);
    NameAfterDef(*obj, def);
    return obj;
}

// @func 0x005A2BA8 CreateLightInstance
ApeLightInstance* CreateLightInstance(ApeDef* def)
{
    ApeLightInstance* obj = ApeTInstanceList<ApeLightInstance>::Create();
    obj->SetDef(def);
    NameAfterDef(*obj, def);
    obj->m_lightGroupMask = def->field_68;
    if (obj->m_lightLink)
        InvalidateLightLink(obj->m_lightLink);
    EnsureLightLink(*obj);
    return obj;
}

// @func 0x005A3FFC CreateEmitterInstance
ApeEmitterInstance* CreateEmitterInstance(ApeDef* def, bool cloneDef)
{
    ApeEmitterInstance* obj = ApeTInstanceList<ApeEmitterInstance>::Create();
    obj->m_cameraList = nullptr;
    // A world space emitter follows its instance, so instances cannot share it.
    ApeEmitterDef* ownDef = nullptr;
    if (def) {
        auto* emitterDef = static_cast<ApeEmitterDef*>(def);
        if (cloneDef || (emitterDef->m_particleDef->flags2A & agl::kEmitFlag_WorldSpace)) {
            ownDef = emitterDef->Clone(false);
            def = ownDef;
        }
    }
    obj->SetDef(def);
    NameAfterDef(*obj, def);
    obj->m_lightGroupMask = def->field_68;
    if (obj->m_lightLink)
        InvalidateLightLink(obj->m_lightLink);
    EnsureLightLink(*obj);
    if (ownDef)
        ownDef->Release();
    return obj;
}

// @func 0x005A7CB4 CreateSplineInstance
ApeSplineInstance* CreateSplineInstance(ApeDef* def)
{
    ApeSplineInstance* obj = ApeTInstanceList<ApeSplineInstance>::Create();
    obj->SetDef(def);
    NameAfterDef(*obj, def);
    return obj;
}

// @func 0x005A0394 RegisterProcAnims
// A new root hierarchy (a copy) gets nodes for its animated objects, hidden
// ones included, and its world transforms are brought up to date.
void RegisterProcAnims(ApeObj* root)
{
    if (root->GetParent() || !GetProcAnimManager().table)
        return;
    ProcAnimCandidates list;
    list.includeHidden = true;
    list.objects.reserve(0x20);
    list.groupSizes.reserve(0x20);
    CollectProcAnimCandidates(*root, list);
    if (list.objects.empty())
        return;
    GetProcAnimManager().BuildNodes(list, true);
    root->MarkDirty();
    RefreshProcAnimHierarchyScaled(*root);
}

// @func 0x005A089C ApeGeomInstance::Clone
ApeObj* ApeGeomInstance::Clone(uint32_t flags)
{
    ApeGeomInstance* copy;
    if (flags & kClone_Def) {
        ApeGeomDef* defCopy = static_cast<ApeGeomDef*>(m_def)->Clone();
        copy = CreateGeomInstance(defCopy, false);
        defCopy->Release();
        copy->CopyRenderFrom(*this, kCopy_SkipDef);
    } else {
        copy = CreateGeomInstance(m_def, false);
        copy->CopyRenderFrom(*this, 0);
    }
    CloneChildren(*copy, *this, flags);
    FinishRootClone(*copy, *this, flags);
    return copy;
}
// @func 0x005A3448 ApeLightInstance::OnBoundsChanged
void ApeLightInstance::OnBoundsChanged()
{
    SyncLightRecord(*this);
    std::vector<ApeLightAnim>* anims = GetLightAnimManager().list;
    if (anims && m_animSlot != 0xFFFF && m_lightType == 2)
        (*anims)[m_animSlot].bounds = m_worldBounds;
    ApeObj::OnBoundsChanged();
}

// @func 0x005A2E50 ApeLightInstance::Clone
ApeObj* ApeLightInstance::Clone(uint32_t flags)
{
    ApeLightInstance* copy = CreateLightInstance(m_def);
    copy->CopyRenderFrom(*this, 0);
    copy->m_lightType = m_lightType;
    copy->m_color.x = m_color.x;
    copy->m_color.y = m_color.y;
    copy->m_color.z = m_color.z;
    copy->m_lightModel = m_lightModel;
    copy->m_intensity = m_intensity;
    copy->m_priority = m_priority;
    copy->m_atten[0] = m_atten[0];
    copy->m_atten[1] = m_atten[1];
    copy->m_atten[2] = m_atten[2];
    CloneChildren(*copy, *this, flags);
    FinishRootClone(*copy, *this, flags);
    if (!(flags & kClone_NoLightSetup))
        AddLightToAnimList(*copy);
    return copy;
}

// @func 0x005A4890 ApeEmitterInstance::SetCullList
void ApeEmitterInstance::SetCullList(const ApeEmitterCullList* list)
{
    m_cameraList = list;
    auto* def = static_cast<ApeEmitterDef*>(GetDef());
    def->m_particleBuffer->SetCullVolumes(list ? &list->volumes : nullptr);
}

// @func 0x005A42D0 ApeEmitterInstance::Clone
ApeObj* ApeEmitterInstance::Clone(uint32_t flags)
{
    auto* emitterDef = static_cast<ApeEmitterDef*>(m_def);
    const bool worldSpace = (emitterDef->m_particleDef->flags2A & agl::kEmitFlag_WorldSpace) != 0;
    ApeEmitterInstance* copy;
    if (((flags & kClone_04) && worldSpace) || (flags & kClone_Def)) {
        ApeEmitterDef* defCopy = emitterDef->Clone((flags & 0x20) != 0);
        copy = CreateEmitterInstance(defCopy, false);
        defCopy->Release();
        copy->CopyRenderFrom(*this, kCopy_SkipDef);
    } else {
        copy = CreateEmitterInstance(m_def, false);
        copy->CopyRenderFrom(*this, 0);
    }
    copy->m_cameraList = m_cameraList;
    CloneChildren(*copy, *this, flags);
    FinishRootClone(*copy, *this, flags);
    return copy;
}

// @func 0x005A5B28 ApeCameraInstance::Clone
ApeObj* ApeCameraInstance::Clone(uint32_t flags)
{
    ApeCameraInstance* copy = CreateCameraInstance(m_def);
    copy->CopyRenderFrom(*this, 0);
    CloneChildren(*copy, *this, flags);
    return copy;
}

// @func 0x005A7E80 ApeSplineInstance::Clone
ApeObj* ApeSplineInstance::Clone(uint32_t flags)
{
    ApeSplineInstance* copy;
    if (flags & kClone_Def) {
        ApeSplineDef* defCopy = GetSplineDef()->Clone();
        copy = CreateSplineInstance(defCopy);
        defCopy->Release();
        copy->CopyFrom(*this, 1);
    } else {
        copy = CreateSplineInstance(m_def);
        copy->CopyFrom(*this, 0);
    }
    copy->SetKind(GetKind());
    CloneChildren(*copy, *this, flags);
    FinishRootClone(*copy, *this, flags);
    return copy;
}

// @func 0x005A6B28 ApePointInstance::Clone
ApeObj* ApePointInstance::Clone(uint32_t flags)
{
    ApePointInstance* copy = CreatePointInstance(m_def);
    copy->CopyFrom(*this, 0);
    CloneChildren(*copy, *this, flags);
    return copy;
}

// @func 0x005A14A0 ApeGeomInstance::SetBoundingRadius
void ApeGeomInstance::SetBoundingRadius(float radius)
{
    ApeObj::SetBoundingRadius(radius);
    const ApeGeomDef* def = static_cast<const ApeGeomDef*>(m_def);
    const float drawDist = def->m_lods[def->m_lodCount - 1].switchDist + def->GetSphere().w;
    m_drawDistSq = drawDist * drawDist;
    OnBoundsChanged();
}

// @func 0x005842E4 ApeRenderObj::VirtualSlot15
void ApeRenderObj::VirtualSlot15(int count, int arg)
{
    ApeObj::VirtualSlot15(count, arg | 1);
    if (count > 0 && GetSkeleton())
        DumpSkeleton(GetSkeleton(), count - 1);
}

// @func 0x005A0BCC ApeGeomInstance::VirtualSlot15
void ApeGeomInstance::VirtualSlot15(int count, int arg)
{
    // NOTE: at depth 0 the console only fetches the object and definition
    // names (stripped debug output).
    if (count < 1)
        return;
    ApeObj::VirtualSlot15(count - 1, arg | 1);
    if (count - 1 > 0 && GetSkeleton())
        DumpSkeleton(GetSkeleton(), count - 2);
}

// @func 0x005A2FDC ApeLightInstance::SetDef
void ApeLightInstance::SetDef(ApeDef* def)
{
    ApeObj::SetDef(def);
    if (!def) {
        m_lightType = 3;
        m_color = kWorldUnitScale;
        m_lightModel = 1;
        m_intensity = 1.0f;
        m_priority = 0x7F;
        m_atten[0] = 0.0f;
        m_atten[1] = 1.0f;
        return;
    }
    const ApeLightDef* light = static_cast<const ApeLightDef*>(def);
    m_lightType = int32_t(light->m_lightType);
    m_color = light->m_color;
    m_lightModel = light->m_lightModel;
    m_intensity = light->m_intensity * light->m_intensity;
    m_priority = light->m_priority;
    for (int i = 0; i < 3; ++i)
        m_atten[i] = light->m_atten[i];
}

// @func 0x005A30CC ApeLightInstance::VirtualSlot15
void ApeLightInstance::VirtualSlot15(int count, int arg)
{
    // NOTE: at depth 0 the console only fetches the object name (stripped
    // debug output).
    if (count < 1)
        return;
    ApeObj::VirtualSlot15(count - 1, arg | 1);
    if (count - 1 > 0 && GetSkeleton())
        DumpSkeleton(GetSkeleton(), count - 2);
}

// @func 0x005A458C ApeEmitterInstance::VirtualSlot15
void ApeEmitterInstance::VirtualSlot15(int count, int arg)
{
    // NOTE: at depth 0 (and at -1 for an emitter drawn this frame) the
    // console only fetches the names of the emitter, the instance and the
    // definition (stripped debug output).
    if (count < 1)
        return;
    ApeObj::VirtualSlot15(count - 1, arg | 1);
    if (count - 1 > 0 && GetSkeleton())
        DumpSkeleton(GetSkeleton(), count - 2);
}

// @func 0x005A5C28 ApeCameraInstance::SetDef
void ApeCameraInstance::SetDef(ApeDef* def)
{
    if (def == m_def)
        return;
    ApeObj::SetDef(def);
    if (!m_def)
        return;
    const ApeCameraDef* camera = static_cast<const ApeCameraDef*>(m_def);
    m_fov = camera->m_fov;
    m_local = camera->m_transform;
    MarkDirty();
}

// @func 0x005A5EA0 ApeCameraInstance::ApplyToView
void ApeCameraInstance::ApplyToView(agl::AglRenderTarget& view)
{
    UpdateWorld(false, false);
    // The world transform is orthonormal: the inverse is the transposed
    // rotation and the translation taken through it.
    const Matrix34& world = GetWorld();
    Matrix34 inverse{};
    inverse.xAxis = { world.xAxis.x, world.yAxis.x, world.zAxis.x, 0.0f };
    inverse.yAxis = { world.xAxis.y, world.yAxis.y, world.zAxis.y, 0.0f };
    inverse.zAxis = { world.xAxis.z, world.yAxis.z, world.zAxis.z, 0.0f };
    const Vec3& t = world.translation;
    inverse.translation = { -(t.x * inverse.xAxis.x + t.y * inverse.yAxis.x + t.z * inverse.zAxis.x),
                            -(t.x * inverse.xAxis.y + t.y * inverse.yAxis.y + t.z * inverse.zAxis.y),
                            -(t.x * inverse.xAxis.z + t.y * inverse.yAxis.z + t.z * inverse.zAxis.z), 0.0f };
    view.SetViewMatrix(inverse);
    view.SetFov(m_fov);
}

// @func 0x005A5DC0 ApeCameraInstance::VirtualSlot15
void ApeCameraInstance::VirtualSlot15(int count, int arg)
{
    ApeObj::VirtualSlot15(count, arg | 1);
    if (count > 0 && GetSkeleton())
        DumpSkeleton(GetSkeleton(), count - 1);
}

// @func 0x005A6808 ApePointInstance::Release
void ApePointInstance::Release()
{
    ReleaseInstance(this);
}

// @func 0x005A7A54 ApeSplineInstance::Release
void ApeSplineInstance::Release()
{
    ReleaseInstance(this);
}

// A geometry definition with a skeleton gives the instance a posed copy;
// the draw distance covers the last LOD.
// @func 0x005A0A28 ApeGeomInstance::SetDef
void ApeGeomInstance::SetDef(ApeDef* def)
{
    if (def == m_def)
        return;
    ApeObj::SetDef(def);
    ApeGeomDef* geomDef = static_cast<ApeGeomDef*>(m_def);
    if (!geomDef) {
        m_drawDistSq = 0.0f;
        m_flags142 &= ~0x40;
        OnBoundsChanged();
        return;
    }
    if (geomDef->m_skeletonDef && !GetSkeleton()) {
        ApeSkeleton* skeleton = ApeSkeleton::Create(geomDef->m_skeletonDef);
        if (m_skeleton != skeleton) {
            if (m_skeleton)
                ApeSkeleton::Destroy(m_skeleton);
            m_skeleton = skeleton;
            OnBoundsChanged();
        }
    }
    // Bit 6: the first LOD's mesh was marked as a shadow caster when it was
    // loaded (AglTopology::SetFlags, bit 7).
    const auto* mesh = reinterpret_cast<const agl::AglTopology*>(geomDef->m_lods[0].mesh);
    m_flags142 = uint8_t((m_flags142 & ~0x40) | (mesh && (mesh->flags & 0x80) ? 0x40 : 0));
    const float reach = geomDef->m_lods[geomDef->m_lodCount > 0 ? geomDef->m_lodCount - 1 : 0].switchDist +
                        geomDef->m_sphere.w;
    m_drawDistSq = reach * reach;
    OnBoundsChanged();
}

// --- spline instance queries ---------------------------------------------------------------

namespace {

Vec3 ToWorldPoint(const Vec3& p, const Matrix34& m)
{
    return {p.x * m.xAxis.x + p.y * m.yAxis.x + p.z * m.zAxis.x + m.translation.x,
            p.x * m.xAxis.y + p.y * m.yAxis.y + p.z * m.zAxis.y + m.translation.y,
            p.x * m.xAxis.z + p.y * m.yAxis.z + p.z * m.zAxis.z + m.translation.z, p.pad};
}

Vec3 ToWorldVector(const Vec3& v, const Matrix34& m)
{
    return {v.x * m.xAxis.x + v.y * m.yAxis.x + v.z * m.zAxis.x,
            v.x * m.xAxis.y + v.y * m.yAxis.y + v.z * m.zAxis.y,
            v.x * m.xAxis.z + v.y * m.yAxis.z + v.z * m.zAxis.z, v.pad};
}

} // namespace

ApeSplineDef* ApeSplineInstance::GetSplineDef() const
{
    return static_cast<ApeSplineDef*>(m_def);
}

ApeTArray<ApeSplineProperty>& GetSplinePropertyTable()
{
    // Path followers keep pointers into the table: it is sized once (0x400
    // records, as on the console) so that it never moves.
    static ApeTArray<ApeSplineProperty> s_table(0x400);
    return s_table;
}

// @func 0x005A74A8 ApeSplineInstance::ApeSplineInstance
ApeSplineInstance::ApeSplineInstance() : ApeObj(kInstanceType)
{
    ApeSplineProperty record;
    record.world = kWorldIdentity;
    record.bounds = kWorldEmptySphere;
    record.owner = this;
    m_propertyIndex = int32_t(GetSplinePropertyTable().Add(record));
}

// @func 0x005A782C ApeSplineInstance::SyncProperty
void ApeSplineInstance::SyncProperty()
{
    if (m_propertyIndex == -1)
        return;
    ApeSplineProperty& record = GetSplinePropertyTable()[size_t(m_propertyIndex)];
    record.world = m_world;
    record.bounds = m_worldBounds;
    if (const ApeSplineDef* def = GetSplineDef())
        record.spline = &def->m_spline;
    if (record.spline) {
        record.points = record.spline->GetPoints();
        record.pointCount = uint16_t(record.spline->GetNumPoints() & 0x7FFF);
    }
    // Visible when the instance is and its parent is a visible non-spline,
    // or a spline while flag 6 is set.
    bool visible = false;
    if (IsVisible()) {
        const ApeObj* parent = m_parent;
        if (!parent)
            visible = true;
        else if (parent->GetType() != kObjType_SplineInstance)
            visible = parent->IsVisible();
        else
            visible = (record.flags & 0x40) != 0;
    }
    record.flags = uint8_t((record.flags & 0x7F) | (visible ? 0x80 : 0));
}

// @func 0x005A79A4 ApeSplineInstance::OnBoundsChanged
void ApeSplineInstance::OnBoundsChanged()
{
    ApeObj::OnBoundsChanged();
    SyncProperty();
}

// @func 0x005A7B38 ApeSplineInstance::SetKind
void ApeSplineInstance::SetKind(uint8_t kind)
{
    SyncProperty();
    GetSplinePropertyTable()[size_t(m_propertyIndex)].kind = kind;
}

// Gives up the instance's property record: the last record takes its slot.
// @func 0x005A7680 ApeSplineInstance::~ApeSplineInstance
// @func 0x005A77A4 ApeSplineInstance::~ApeSplineInstance (deleting)
ApeSplineInstance::~ApeSplineInstance()
{
    if (m_propertyIndex == -1)
        return;
    ApeTArray<ApeSplineProperty>& table = GetSplinePropertyTable();
    const size_t index = size_t(m_propertyIndex);
    table.RemoveAtSwap(index);
    if (index < table.Count()) {
        if (ApeSplineInstance* moved = table[index].owner)
            moved->SetPropertyIndex(m_propertyIndex);
    }
    m_propertyIndex = -1;
}

// The instance's record moved to slot `index`: followers of the path point at
// the new place. The old slot may already be past the end of the table.
// @func 0x005A8C30 ApeSplineInstance::SetPropertyIndex
void ApeSplineInstance::SetPropertyIndex(int32_t index)
{
    ApeTArray<ApeSplineProperty>& table = GetSplinePropertyTable();
    const ApeSplineProperty* previous =
        m_propertyIndex >= 0 && table.Count() != 0 ? &table[0] + m_propertyIndex : nullptr;
    const ApeSplineProperty* next = index >= 0 && size_t(index) < table.Count() ? &table[size_t(index)] : nullptr;
    m_propertyIndex = index;
    const ApeRenderNode* node = GetRenderNodeOf(*this);
    if (!node || !node->field_88 || !previous)
        return;
    ApeSplineAnim* spline = node->field_88;
    for (const ApeSplineProperty** record : { &spline->followed, &spline->aim }) {
        if (*record == previous)
            *record = next;
    }
}

// @func 0x005A8BA8 ApeSplineInstance::GetKind
uint8_t ApeSplineInstance::GetKind() const
{
    if (m_propertyIndex == -1)
        return 0;
    return GetSplinePropertyTable()[size_t(m_propertyIndex)].kind;
}

// @func 0x005A8BE4 ApeSplineInstance::GetPropertyFlag6
bool ApeSplineInstance::GetPropertyFlag6() const
{
    if (m_propertyIndex == -1)
        return false;
    return (GetSplinePropertyTable()[size_t(m_propertyIndex)].flags & 0x40) != 0;
}

// @func 0x005A8CF8 FindClosestSpline
// Every spline instance alive in the pool is considered, newest first; ties
// keep the earlier one.
ApeSplineInstance* FindClosestSpline(const Vec3& point, float* outParam, float* outDistance,
                                     bool (*filter)(ApeSplineInstance* spline, void* user), void* user)
{
    ApeTFreeList<ApeSplineInstance>& pool = ApeTListAllocator<ApeSplineInstance>::GetAllocator();
    ApeSplineInstance* best = nullptr;
    float bestDistance = 3.4028235e38f;
    float bestParam = 0.0f;
    for (ApeFreeList::Node* node = pool.First(); node; node = node->next) {
        auto* spline = static_cast<ApeSplineInstance*>(ApeFreeList::NodeData(node));
        if (filter && !filter(spline, user))
            continue;
        float distance = 0.0f;
        const float param = spline->FindClosestParam(point, nullptr, &distance);
        if (distance < bestDistance) {
            bestDistance = distance;
            bestParam = param;
            best = spline;
        }
    }
    if (outParam)
        *outParam = bestParam;
    if (outDistance)
        *outDistance = bestDistance;
    return best;
}

// @func 0x005A81CC ApeSplineInstance::EvaluatePosition
int ApeSplineInstance::EvaluatePosition(float t, Vec3& outPos, uint32_t startSegment, bool reverse)
{
    const int segment = GetSplineDef()->m_spline.EvaluatePosition(t, outPos, startSegment, reverse);
    outPos = ToWorldPoint(outPos, m_world);
    return segment;
}

// @func 0x00592748 ApeSplineInstance::EvaluatePosition
int ApeSplineInstance::EvaluatePosition(float t, Vec3& outPos, bool reverse)
{
    const int segment = GetSplineDef()->m_spline.EvaluatePosition(t, outPos, reverse);
    outPos = ToWorldPoint(outPos, m_world);
    return segment;
}

// @func 0x005A8034 ApeSplineInstance::EvaluateTangent
int ApeSplineInstance::EvaluateTangent(float t, Vec3& outTangent, bool reverse)
{
    const int segment = GetSplineDef()->m_spline.EvaluateTangent(t, outTangent, reverse);
    outTangent = ToWorldVector(outTangent, m_world);
    return segment;
}

// @func 0x005A8284 ApeSplineInstance::Evaluate
int ApeSplineInstance::Evaluate(float t, Vec3& outPos, Vec3& outTangent, uint32_t startSegment, bool reverse)
{
    const int segment = GetSplineDef()->m_spline.Evaluate(t, outPos, outTangent, startSegment, reverse);
    outPos = ToWorldPoint(outPos, m_world);
    outTangent = ToWorldVector(outTangent, m_world);
    return segment;
}

// @func 0x005A80D8 ApeSplineInstance::Evaluate
int ApeSplineInstance::Evaluate(float t, Vec3& outPos, Vec3& outTangent, bool reverse)
{
    const int segment = GetSplineDef()->m_spline.Evaluate(t, outPos, outTangent, reverse);
    outPos = ToWorldPoint(outPos, m_world);
    outTangent = ToWorldVector(outTangent, m_world);
    return segment;
}

// @func 0x005927FC ApeSplineInstance::FindClosestParam
float ApeSplineInstance::FindClosestParam(const Vec3& worldPoint, uint32_t* outSegment, float* outDistance) const
{
    Vec3 local;
    Matrix34InvTransformPoint(local, worldPoint, m_world);
    return GetSplineDef()->m_spline.FindClosestParam(local, outSegment, outDistance);
}

namespace {

// Distance from `point` to the spline of a spline instance (searched in
// the instance's local space) and the parameter of the closest point.
float SplineDistance(const ApeSplineInstance& spline, const Vec3& point, float& outParam)
{
    Vec3 local;
    Matrix34InvTransformPoint(local, point, spline.GetWorld());
    float distance = 0.0f;
    const auto* def = static_cast<const ApeSplineDef*>(spline.GetDef());
    outParam = def->m_spline.FindClosestParam(local, nullptr, &distance);
    return distance;
}

} // namespace

// @func 0x005A8F60 FindClosestSpline
int FindClosestSpline(const ApeTArray<ApeSplineInstance*>& splines, const Vec3& point, float* outParam,
                      float* outDistance, ApeSplineFilter filter, void* filterArg)
{
    int best = -1;
    float bestDistance = FLT_MAX;
    float bestParam = 0.0f;
    for (uint32_t i = 0; i < splines.Count(); ++i) {
        ApeSplineInstance* spline = splines[i];
        if (!spline || (filter && !filter(spline, filterArg)))
            continue;
        float param;
        const float distance = SplineDistance(*spline, point, param);
        if (distance < bestDistance) {
            best = int(i);
            bestDistance = distance;
            bestParam = param;
        }
    }
    if (outParam)
        *outParam = bestParam;
    if (outDistance)
        *outDistance = bestDistance;
    return best;
}

// @func 0x005A90F8 CollectSplinesNear
int CollectSplinesNear(ApeTArray<ApeSplineInstance*>& out, const Vec3& point, ApeSplineFilter filter,
                       void* filterArg, float maxDistance)
{
    int added = 0;
    ApeTListAllocator<ApeSplineInstance>::GetAllocator().ForEach([&](ApeSplineInstance* spline) {
        if (filter && !filter(spline, filterArg))
            return;
        float param;
        if (SplineDistance(*spline, point, param) < maxDistance) {
            out.PushBack(spline);
            ++added;
        }
    });
    return added;
}

// --- chunk handlers --------------------------------------------------------------------------

// Geometry instances are only registered by name in the "named" draw mode.
// @func 0x005A1614 LoadGeomInstanceChunk
int LoadGeomInstanceChunk(iff::IffReader* reader, void* arg)
{
    ApeGeomInstance* obj = LoadInstance<ApeGeomInstance>(reader, static_cast<ApeObj*>(arg));
    if (!obj)
        return 1;
    obj->m_flags142 &= ~0x20;
    if (obj->GetDrawMode() == kDrawMode_Named)
        ApeTInstanceList<ApeGeomInstance>::Register(obj);
    return 1;
}

// @func 0x005A358C LoadLightInstanceChunk
int LoadLightInstanceChunk(iff::IffReader* reader, void* arg)
{
    ApeLightInstance* obj = LoadInstance<ApeLightInstance>(reader, static_cast<ApeObj*>(arg));
    if (!obj)
        return 1;
    ApeTInstanceList<ApeLightInstance>::Register(obj);
    return 1;
}

// @func 0x005A4918 LoadEmitterInstanceChunk
int LoadEmitterInstanceChunk(iff::IffReader* reader, void* arg)
{
    ApeEmitterInstance* obj = LoadInstance<ApeEmitterInstance>(reader, static_cast<ApeObj*>(arg));
    if (!obj)
        return 1;
    ApeTInstanceList<ApeEmitterInstance>::Register(obj);
    return 1;
}

// @func 0x005A600C LoadCameraInstanceChunk
int LoadCameraInstanceChunk(iff::IffReader* reader, void* arg)
{
    ApeCameraInstance* obj = LoadInstance<ApeCameraInstance>(reader, static_cast<ApeObj*>(arg));
    if (!obj)
        return 1;
    ApeTInstanceList<ApeCameraInstance>::Register(obj);
    return 1;
}

// @func 0x005A6C48 LoadPointInstanceChunk
int LoadPointInstanceChunk(iff::IffReader* reader, void* arg)
{
    ApePointInstance* obj = LoadInstance<ApePointInstance>(reader, static_cast<ApeObj*>(arg));
    if (!obj)
        return 1;
    ApeTInstanceList<ApePointInstance>::Register(obj);
    return 1;
}

// @func 0x005A83A8 LoadSplineInstanceChunk
int LoadSplineInstanceChunk(iff::IffReader* reader, void* arg)
{
    ApeSplineInstance* obj = LoadInstance<ApeSplineInstance>(reader, static_cast<ApeObj*>(arg));
    if (!obj)
        return 1;
    ApeTInstanceList<ApeSplineInstance>::Register(obj);
    return 1;
}

// Geometry instances without a definition get a shared placeholder
// definition with the default mesh as its only LOD.
// @func 0x005A1A08 LoadGeomInstanceRecordChunk
int LoadGeomInstanceRecordChunk(iff::IffReader* reader, void* arg)
{
    ApeGeomInstance* obj = static_cast<ApeGeomInstance*>(arg);
    ApeInstanceRecord record;
    ReadInstanceRecord(reader, record);
    obj->InitFromRecord(record);
    if (!obj->GetDef()) {
        static ApeGeomDef* s_placeholder = nullptr;   // 0x00F889FC
        if (!s_placeholder) {
            s_placeholder = ApeTDefList<ApeGeomDef>::Create();
            ApeGeomLod& lod = s_placeholder->m_lods[s_placeholder->m_lodCount++];
            lod.mesh = g_worldRenderHooks.getDefaultMesh ? g_worldRenderHooks.getDefaultMesh() : nullptr;
            if (lod.mesh)   // held for good, like the definition
                reinterpret_cast<agl::AglTopology*>(lod.mesh)->AddRef();
            lod.switchDist = 50.0f;
        }
        obj->SetDef(s_placeholder);
    }
    return 1;
}

// Light and emitter instances.
// @func 0x005A39A8 LoadRenderInstanceRecordChunk
// @func 0x005A4CE4 LoadRenderInstanceRecordChunk (copy 2)
int LoadRenderInstanceRecordChunk(iff::IffReader* reader, void* arg)
{
    ApeInstanceRecord record;
    ReadInstanceRecord(reader, record);
    static_cast<ApeRenderObj*>(arg)->InitFromRecord(record);
    return 1;
}

// @func 0x005A63D4 LoadCameraInstanceRecordChunk
int LoadCameraInstanceRecordChunk(iff::IffReader* reader, void* arg)
{
    ApeRenderObj* obj = static_cast<ApeRenderObj*>(arg);
    ApeInstanceRecord record;
    ReadInstanceRecord(reader, record);
    obj->InitFromRecord(record);
    if (!obj->GetDef())
        obj->SetDef(nullptr);
    return 1;
}

// @func 0x005A7070 LoadPointInstanceRecordChunk
int LoadPointInstanceRecordChunk(iff::IffReader* reader, void* arg)
{
    ApeObj* obj = static_cast<ApeObj*>(arg);
    ApeInstanceRecord record;
    ReadInstanceRecord(reader, record);
    obj->InitFromInstanceData(record.base);
    if (!obj->GetDef())
        obj->SetDef(ApePointDef::GetDefault());
    return 1;
}

// @func 0x005A8774 LoadSplineInstanceRecordChunk
int LoadSplineInstanceRecordChunk(iff::IffReader* reader, void* arg)
{
    ApeObj* obj = static_cast<ApeObj*>(arg);
    ApeInstanceRecord record;
    ReadInstanceRecord(reader, record);
    obj->InitFromInstanceData(record.base);
    if (!obj->GetDef())
        obj->SetDef(ApeSplineDef::GetDefault());
    return 1;
}

// @func 0x005A9420 ParseGeomDefChunks
int ParseGeomDefChunks(iff::IffReader* reader, void* arg)
{
    ApeBase* target = static_cast<ApeBase*>(arg);
    const bool isGeomDef = target->GetType() == kObjType_GeomDef;
    if (isGeomDef)
        reader->ParseChunks(arg);
    return isGeomDef;
}

// @func 0x004A22A4 FindChildSpline
ApeSplineInstance* FindChildSpline(const ApeObj& object)
{
    for (ApeObj* child = object.GetFirstChild(); child; child = child->GetNextSibling())
        if (child->GetType() == kObjType_SplineInstance)
            return static_cast<ApeSplineInstance*>(child);
    return nullptr;
}

} // namespace ape::world
