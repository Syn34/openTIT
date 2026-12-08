// openTIT - Placed world objects: the renderable object base (ApeRenderObj)
// and the six instance types with their level chunk handlers.
//
// Hierarchy:
//   ApeObj -> ApeRenderObj -> ApeGeomInstance, ApeLightInstance,
//                             ApeEmitterInstance, ApeCameraInstance
//   ApeObj -> ApePointInstance, ApeSplineInstance
#pragma once

#include "ape/memory/ApeTArray.h"
#include "ape/memory/ApeTFreeList.h"
#include "ape/world/ApeObj.h"

#include <cstdint>
#include <new>

namespace ape::iff {
struct IffReader;
}

namespace agl { class AglMaterial; class AglRenderTarget; }
namespace ape { class ApeSpline; struct SplinePoint; }

namespace ape::world {

struct AglLightLink;
class ApeSplineDef;
struct ApeEmitterCullList;   // ApeEmitterCull.h

// Level record of a placed instance (0x74 bytes in the file).
struct ApeInstanceRecord {
    ApeObjInstanceData base;   // 0x00
    uint32_t parentHash;       // 0x60
    uint32_t parentPartHash;   // 0x64
    uint32_t pvsHash;          // 0x68 region the object is pinned to (0 for automatic)
    uint32_t lightGroup;       // 0x6C
    uint8_t renderPass;        // 0x70 non-zero: dynamic object
    uint8_t sortOffset;        // 0x71
    uint8_t fogGroup;          // 0x72
};

// Reads the common instance record.
void ReadInstanceRecord(iff::IffReader* reader, ApeInstanceRecord& record);

// Render modes of geometry/emitter instances (from definition flags 0x600).
enum ApeDrawMode : uint8_t {
    kDrawMode_1 = 1,       // NOTE: definition flag 0x200
    kDrawMode_2 = 2,       // NOTE: no flag
    kDrawMode_Named = 3,   // definition flag 0x400; such instances are registered by name
    kDrawMode_Fixed = 4,   // definition flag 0x600; visibility cannot be changed
};

// Render frame bookkeeping shared with the renderer (0x010DDA7C,
// 0x010DDA84, 0x010DDA88 on the console).
extern uint32_t g_renderFrameCounter;
extern uint32_t g_renderWriteBuffer;
extern uint32_t g_renderReadBuffer;

// Offset added to root instances when they are loaded (0x011944E0).
extern Vec3 g_levelInstanceOffset;

// Base of the renderable instances (vtable 0x00B24660).
class ApeRenderObj : public ApeObj {
public:
    explicit ApeRenderObj(uint32_t type);
    ~ApeRenderObj() override;

    // Base "release" of render objects: leaves the dynamic list, detaches
    // the children; the reference count is handled by the instance types.
    void Release() override;
    void OnWorldTransformUpdated(bool moved) override;
    // @func 0x007A9A1C ApeRenderObj::GetSkeleton
    ApeSkeleton* GetSkeleton() override { return m_skeleton; }
    // The render object overrides keep the base behaviour.
    // @func 0x007A9A24 ApeRenderObj::SetDef
    void SetDef(ApeDef* def) override { ApeObj::SetDef(def); }
    // @func 0x007A9A44 ApeRenderObj::SetBoundingRadius
    void SetBoundingRadius(float radius) override { ApeObj::SetBoundingRadius(radius); }
    void SetVisible(bool visible, bool recurse) override;
    // Slot 12: sort offset; slot 13: the byte at 0x0A8 (redraws on change).
    void VirtualSlot12(uint32_t value, bool recurse) override;
    void VirtualSlot13(uint8_t value, bool recurse) override;
    // Debug walk (slot 15); render objects also dump their skeleton.
    void VirtualSlot15(int count, int arg) override;

    void InitRenderFields();
    void InitFromRecord(const ApeInstanceRecord& record);
    void CopyRenderFrom(const ApeRenderObj& other, uint32_t skipMask);

    void SetLightGroupMask(uint32_t mask);
    // Geometry instances only accept a new mask when they already have one.
    bool TrySetLightGroupMask(uint32_t mask);
    // Recomputes the region mask from the world bounds (or resolves a pinned
    // region when `pinned` is set).
    void UpdateRegionMask(bool resolvePinned);
    // Per-object draw callback of geometry instances (other render objects
    // ignore it), applied to the render object children too when 'recurse'
    // is set. The game uses it for the AI highlight (0x0001CC30 installs
    // 0x0001CDA4 with the character as context).
    using RenderCallback = void (*)(ApeRenderObj* object, void* context);
    void SetRenderCallback(uint32_t unused, RenderCallback callback, void* context, bool recurse);
    void SetLodField(uint32_t value);
    bool IsDrawnThisFrame() const;
    // @func 0x007A99F8 ApeRenderObj::SetFrameStamp
    void SetFrameStamp(uint32_t stamp) override { m_frameStamp[g_renderWriteBuffer & 1] = stamp; }
    void RemoveFromDynamicList();
    // Copies the world transform into the draw record (ApeVisTable.h).
    void SyncVisRecord();
    bool IsDynamic() const { return (m_flags141 & 0x02) != 0; }
    uint8_t GetDrawMode() const { return m_drawMode; }

    uint16_t m_visSlot = 0xFFFF;          // 0x11C
    AglLightLink* m_lightLink = nullptr;  // 0x120
    uint32_t m_lightGroupMask = 0;        // 0x124
    int32_t field_128 = -1;
    ApeSkeleton* m_skeleton = nullptr;    // 0x12C
    uint32_t m_frameStamp[2] = {};        // 0x130 per render buffer
    float m_drawDistSq = 0.0f;            // 0x138
    uint8_t m_color[4] = {};              // 0x13C
    uint8_t m_sortOffset = 0;             // 0x140
    uint8_t m_flags141 = 0;               // bit 0 fog group, bit 1 dynamic
    uint8_t m_lodField = 0;               // 6 bits (console bits 18..23 of word 0x140)
    uint8_t m_flags142 = 0;               // bit 7 instance flag 0x10, bit 6 skinned mesh, bit 5 new
    uint8_t m_drawMode = 0;               // 4 bits (console bits 9..12 of word 0x140)
    uint32_t m_regionMask = 0;            // 0x144 (a region name hash while kXform_80 is set)
    uint16_t field_148 = 2;
    RenderCallback m_renderCallback = nullptr;   // 0x14C
    void* m_renderContext = nullptr;             // 0x150
};

// Default RGBA of render objects (0x01164CA0).
extern uint8_t g_defaultObjectColor[4];

// Per-type instance pool and name registration (0x00F8F144.. on the
// console, one static block per type).
template <class T>
class ApeTInstanceList {
public:
    static T* Create()
    {
        void* storage = ApeTListAllocator<T>::GetAllocator().Alloc();
        return storage ? new (storage) T() : nullptr;
    }
    static void SetLoadCallback(void (*callback)(ApeObj*, void*, int), void* arg)
    {
        State().callback = callback;
        State().callbackArg = arg;
    }
    static void RunLoadCallback(T* obj, int phase)
    {
        if (State().callback)
            State().callback(obj, State().callbackArg, phase);
    }
    static void Register(T* obj)
    {
        GetInstanceMap(T::kInstanceType).Add(obj->GetNameHash(), obj);
        obj->SetRegistered(true);
    }
    // Registered instance of the name, or null.
    // @func 0x00772838 ApeTInstanceList<ApePointInstance>::Find
    // @func 0x0074D21C ApeTInstanceList<ApeSplineInstance>::Find
    static T* Find(uint32_t nameHash)
    {
        return static_cast<T*>(*GetInstanceMap(T::kInstanceType).Find(nameHash));
    }
    // @func 0x005A1CE0 ApeTInstanceList<ApeGeomInstance>::Destroy
    // @func 0x005A1E94 ApeTInstanceList<ApeGeomInstance>::Destroy (thunk)
    // @func 0x005A3BEC ApeTInstanceList<ApeLightInstance>::Destroy
    // @func 0x005A3DA0 ApeTInstanceList<ApeLightInstance>::Destroy (thunk)
    // @func 0x005A4F28 ApeTInstanceList<ApeEmitterInstance>::Destroy
    // @func 0x005A50DC ApeTInstanceList<ApeEmitterInstance>::Destroy (thunk)
    // @func 0x005A664C ApeTInstanceList<ApeCameraInstance>::Destroy
    // @func 0x005A72EC ApeTInstanceList<ApePointInstance>::Destroy
    // @func 0x005A89F0 ApeTInstanceList<ApeSplineInstance>::Destroy
    static void Destroy(void* object)
    {
        T* obj = static_cast<T*>(object);
        if (obj->IsRegistered()) {
            ApeTSortedMap<ApeObj*>& map = GetInstanceMap(T::kInstanceType);
            if (*map.Find(obj->GetNameHash()) == obj)
                map.Remove(obj->GetNameHash());
            obj->SetRegistered(false);
        }
        obj->~T();
        ApeTListAllocator<T>::GetAllocator().Free(obj);
    }

private:
    struct StateBlock {
        void (*callback)(ApeObj*, void*, int) = nullptr;
        void* callbackArg = nullptr;
    };
    static StateBlock& State()
    {
        static StateBlock s_state;
        return s_state;
    }
};

class ApeGeomInstance : public ApeRenderObj {
public:
    static constexpr uint32_t kInstanceType = kObjType_GeomInstance;
    ApeGeomInstance() : ApeRenderObj(kInstanceType) {}
    // Gives the draw record back (ApeVisTable.h).
    ~ApeGeomInstance() override;
    void Release() override;
    void SetDef(ApeDef* def) override;
    // Refreshes or queues the draw record, then updates the render node.
    void OnBoundsChanged() override;
    ApeObj* Clone(uint32_t flags) override;
    // Also refreshes the draw distance (last LOD distance plus radius).
    void SetBoundingRadius(float radius) override;
    // NOTE: slot 15 is a debug walk; geometry also dumps its skeleton.
    void VirtualSlot15(int count, int arg) override;
};

// Any live geometry instance with this name hash, registered or not (the
// pool is searched in allocation order); null if none (0x005A1EBC).
ApeGeomInstance* FindAnyGeomInstance(uint32_t nameHash);

class ApeLightInstance : public ApeRenderObj {
public:
    static constexpr uint32_t kInstanceType = kObjType_LightInstance;
    ApeLightInstance() : ApeRenderObj(kInstanceType) {}
    // Gives the light record back (ApeVisTable.h).
    ~ApeLightInstance() override;
    void Release() override;

    // Takes the light parameters of the definition (defaults without one).
    void SetDef(ApeDef* def) override;
    // Copy with the same definition and light parameters; animated copies
    // join the animated light list unless kClone_NoLightSetup is given.
    ApeObj* Clone(uint32_t flags) override;
    // Brings the light record (and the animated light entry of a local
    // light) up to date, then the render node.
    void OnBoundsChanged() override;
    // NOTE: slot 15 is a debug walk; lights also dump their skeleton.
    void VirtualSlot15(int count, int arg) override;

    // Copies of the definition's light parameters (SetDef).
    Vec3 m_color = {1.0f, 1.0f, 1.0f, 0.0f}; // 0x160
    // The scene set-up treats 0 as ambient, 1 as directional and 2 as the
    // lights that span the light grid (local lights); 3 without definition.
    int32_t m_lightType = 3;              // 0x170
    uint32_t m_lightModel = 1;            // 0x174
    float m_intensity = 1.0f;             // 0x178 (the definition's value squared)
    uint8_t m_priority = 0x7F;            // 0x17C
    uint16_t m_animSlot = 0xFFFF;         // 0x17E slot in the animated light list (ApeLightAnim.h)
    float m_atten[3] = {0.0f, 1.0f, 0.0f}; // 0x180
};

class ApeEmitterInstance : public ApeRenderObj {
public:
    static constexpr uint32_t kInstanceType = kObjType_EmitterInstance;
    ApeEmitterInstance() : ApeRenderObj(kInstanceType) {}
    ~ApeEmitterInstance() override;
    void Release() override;
    // Takes the emitter definition: world space emitters follow this
    // instance's world matrix; the draw distance is the emitter's far cull.
    void SetDef(ApeDef* def) override;
    // Refreshes or queues the draw record, then updates the render node.
    void OnBoundsChanged() override;
    // Copies the instance. kClone_Def, or kClone_04 for a world space
    // emitter, gives the copy its own definition (flag 0x20: with its own
    // colour property).
    // Slot 15: the debug walk (children, skeleton dump).
    void VirtualSlot15(int count, int arg) override;
    ApeObj* Clone(uint32_t flags) override;

    // Gives the emitter a set of cull boxes (null for none): particles
    // inside them are not drawn (weather kept out of interiors).
    void SetCullList(const struct ApeEmitterCullList* list);

    // 0x154: the cull box set the emitter uses, copied by Clone.
    const struct ApeEmitterCullList* m_cameraList = nullptr;
};


class ApeCameraInstance : public ApeRenderObj {
public:
    static constexpr uint32_t kInstanceType = kObjType_CameraInstance;
    ApeCameraInstance() : ApeRenderObj(kInstanceType) {}
    // @func 0x007A8D14 ApeCameraInstance::~ApeCameraInstance
    // @func 0x007A9EE4 ApeCameraInstance::~ApeCameraInstance (deleting)
    ~ApeCameraInstance() override = default;
    void Release() override;
    ApeObj* Clone(uint32_t flags) override;
    // @func 0x007A9EE0 ApeCameraInstance::OnWorldTransformUpdated
    void OnWorldTransformUpdated(bool /*moved*/) override {}
    // Takes the definition's field of view and transform.
    void SetDef(ApeDef* def) override;
    // Points a render target through this camera: its view matrix becomes
    // the inverse of the camera's (refreshed) world transform, its field of
    // view the camera's.
    void ApplyToView(agl::AglRenderTarget& view);
    // NOTE: slot 15 is a debug walk; cameras also dump their skeleton.
    void VirtualSlot15(int count, int arg) override;

    float m_fov = 0.0f;                   // 0x154 (from the definition)
};

class ApePointInstance : public ApeObj {
public:
    static constexpr uint32_t kInstanceType = kObjType_PointInstance;
    ApePointInstance() : ApeObj(kInstanceType) {}
    // @func 0x007A9F38 ApePointInstance::~ApePointInstance
    // @func 0x007AA024 ApePointInstance::~ApePointInstance (deleting)
    ~ApePointInstance() override = default;
    void Release() override;
    ApeObj* Clone(uint32_t flags) override;
    // @func 0x007AA128 ApePointInstance::OnWorldTransformUpdated
    void OnWorldTransformUpdated(bool /*moved*/) override {}
    // @func 0x005A6C28 ApePointInstance::VirtualSlot15
    void VirtualSlot15(int count, int arg) override { ApeObj::VirtualSlot15(count, arg); }
};

class ApeSplineInstance : public ApeObj {
public:
    static constexpr uint32_t kInstanceType = kObjType_SplineInstance;
    // Takes a record of the spline property table.
    ApeSplineInstance();
    ~ApeSplineInstance() override;
    // Pushes the bounds to the render node and refreshes the property record.
    void OnBoundsChanged() override;
    // Copies the instance's state into its property record (0x005A782C).
    void SyncProperty();
    // Sets the kind of the spline in its property record.
    void SetKind(uint8_t kind);
    ApeObj* Clone(uint32_t flags) override;
    void Release() override;
    // A moved spline only needs its bounds pushed again.
    // @func 0x005A77F0 ApeSplineInstance::OnWorldTransformUpdated
    void OnWorldTransformUpdated(bool moved) override { OnBoundsChanged(); }
    // @func 0x005A8388 ApeSplineInstance::VirtualSlot15
    void VirtualSlot15(int count, int arg) override { ApeObj::VirtualSlot15(count, arg); }

    // Spline queries in world space (the definition's spline is in the
    // instance's local space). They return the segment found.
    int EvaluatePosition(float t, Vec3& outPos, uint32_t startSegment, bool reverse);
    int EvaluatePosition(float t, Vec3& outPos, bool reverse);
    int EvaluateTangent(float t, Vec3& outTangent, bool reverse);
    int Evaluate(float t, Vec3& outPos, Vec3& outTangent, uint32_t startSegment, bool reverse);
    int Evaluate(float t, Vec3& outPos, Vec3& outTangent, bool reverse);
    float FindClosestParam(const Vec3& worldPoint, uint32_t* outSegment, float* outDistance) const;

    ApeSplineDef* GetSplineDef() const;
    // Debug drawing of the spline with a material and colour; compiled out
    // of the shipped game (the camera debug view still calls it).
    // @func 0x005A8384 ApeSplineInstance::DebugDraw
    void DebugDraw(const agl::AglMaterial* material, const uint8_t color[4]) const
    {
        (void)material;
        (void)color;
    }

    // Kind of the spline from its property record (0x005A8BA8), 0 without one.
    uint8_t GetKind() const;
    // Bit 6 of the property record's flag byte (0x005A8BE4). NOTE: meaning
    // unknown (critters may perch on such a spline under a hidden parent).
    bool GetPropertyFlag6() const;

    // Points the instance at property record 'index' (-1 for none); a
    // procedural animation of the instance that followed the old record
    // follows the new one.
    void SetPropertyIndex(int32_t index);

    // 0x11C index into the spline property table, -1 for none. NOTE: set
    // by the level loader (not ported).
    int32_t m_propertyIndex = -1;
};

// One record of the spline property table (0x0119458C, 0x60 bytes each).
// NOTE: only the two bytes read by the spline queries are named.
// It mirrors the instance for code that walks all splines without touching
// the instances: world transform and bounds, the spline and its points.
struct ApeSplineProperty {
    Matrix34 world;                     // 0x00 the owner's world transform
    Sphere bounds;                      // 0x40 the owner's world bounds
    const ApeSpline* spline = nullptr;  // 0x50 the definition's spline
    const SplinePoint* points = nullptr;  // 0x54
    class ApeSplineInstance* owner = nullptr; // 0x58 instance whose m_propertyIndex points here
    uint16_t pointCount = 0;            // 0x5C
    uint8_t kind = 0;                   // 0x5E
    // 0x5F bit 7: the spline is visible (with its parents); bit 6 NOTE:
    // meaning unknown, makes a spline under a hidden spline count as visible.
    uint8_t flags = 0;
};
// The table (filled by the level loader, not ported).
ApeTArray<ApeSplineProperty>& GetSplinePropertyTable();

// The spline instance closest to `point` among those `filter` accepts (all
// without a filter); its parameter and distance at the closest point go to
// `outParam` / `outDistance` (0x005A8CF8). Null when there is none.
ApeSplineInstance* FindClosestSpline(const Vec3& point, float* outParam, float* outDistance,
                                     bool (*filter)(ApeSplineInstance* spline, void* user), void* user);

// New instances of a definition (one reference each), named after it. A
// geometry instance created with `cloneDef` gets its own copy of the
// definition.
ApeGeomInstance* CreateGeomInstance(ApeDef* def, bool cloneDef);
ApeCameraInstance* CreateCameraInstance(ApeDef* def);
ApePointInstance* CreatePointInstance(ApeDef* def);
ApeSplineInstance* CreateSplineInstance(ApeDef* def);

// Spline searches (filter: optional, returns false to skip a spline).
using ApeSplineFilter = bool (*)(ApeSplineInstance* spline, void* arg);
// Index into `splines` of the spline passing closest to `point` (-1 when
// none qualifies); its parameter and distance go to the optional outputs.
int FindClosestSpline(const ApeTArray<ApeSplineInstance*>& splines, const Vec3& point, float* outParam,
                      float* outDistance, ApeSplineFilter filter, void* filterArg);
// Appends every live spline instance passing within `maxDistance` of
// `point` to `out`; returns how many were added.
int CollectSplinesNear(ApeTArray<ApeSplineInstance*>& out, const Vec3& point, ApeSplineFilter filter,
                       void* filterArg, float maxDistance);
ApeLightInstance* CreateLightInstance(ApeDef* def);
// An emitter instance of 'def', with its own copy of the definition when
// 'cloneDef' is set or the emitter is a world space one.
ApeEmitterInstance* CreateEmitterInstance(ApeDef* def, bool cloneDef);
// Registers the procedural animations of a root object's hierarchy.
void RegisterProcAnims(ApeObj* root);

// First direct child of `object` that is a spline instance, or null.
ApeSplineInstance* FindChildSpline(const ApeObj& object);

// Chunk handlers: the instance chunk (arg: parent object or null) and the
// record chunk inside it (arg: the instance).
int LoadGeomInstanceChunk(iff::IffReader* reader, void* arg);
int LoadLightInstanceChunk(iff::IffReader* reader, void* arg);
int LoadEmitterInstanceChunk(iff::IffReader* reader, void* arg);
int LoadCameraInstanceChunk(iff::IffReader* reader, void* arg);
int LoadPointInstanceChunk(iff::IffReader* reader, void* arg);
int LoadSplineInstanceChunk(iff::IffReader* reader, void* arg);
int LoadGeomInstanceRecordChunk(iff::IffReader* reader, void* arg);
int LoadRenderInstanceRecordChunk(iff::IffReader* reader, void* arg);
int LoadCameraInstanceRecordChunk(iff::IffReader* reader, void* arg);
int LoadPointInstanceRecordChunk(iff::IffReader* reader, void* arg);
int LoadSplineInstanceRecordChunk(iff::IffReader* reader, void* arg);
// Parses nested chunks only when the target is a geometry definition.
int ParseGeomDefChunks(iff::IffReader* reader, void* arg);

} // namespace ape::world
