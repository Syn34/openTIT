// openTIT - Draw buckets: the render items of one kind (opaque, translucent,
// decals ...) collected for a render target, sorted by a 32-bit key and
// drawn through their materials' techniques.
//
// A bucket holds (key, item) pairs, a list of callbacks run before its items
// and one run after them, and the stencil write mask its draws use. The
// console keeps several bucket classes (vtables 0x00B233E4..0x00B23CA4)
// that differ in how they compute keys and draw; the shared parts are here.
#pragma once

#include "agl/AglRenderTarget.h"
#include "agl/gpu/GpuTypes.h"

#include <cstdint>
#include <vector>

namespace agl {

class AglMaterial;
class AglTechnique;
struct AglRenderItem;
struct AglShader;

struct AglBucketEntry {
    uint32_t key;
    AglRenderItem* item;
};

class AglDrawBucket {
public:
    explicit AglDrawBucket(uint32_t capacity = 0x1000, const char* name = nullptr);
    virtual ~AglDrawBucket();

    // Slot 0 (shared by every bucket class): empties the item list for the
    // next frame (the storage is kept).
    virtual void Clear();

    // Slot 1: adds an item with its sort key.
    virtual void Add(AglRenderItem* item, uint32_t key);
    // Slot 2: queues a scene item. 'requestKey' is the draw request's
    // (sort bias << 8 | bucket index); each bucket class turns the item into
    // its own sort key. The plain bucket adds the item with key 0.
    virtual void AddItem(AglRenderItem* item, uint32_t requestKey = 0);
    // Slot 3: sorts the items by key. A bucket that overflowed its capacity
    // drops all of its items for this frame.
    virtual void Sort();
    // Slot 4: runs the "before" callbacks, draws the items and runs the
    // "after" callbacks.
    virtual void Draw();

    // Ends the item list with a terminator that sorts last.
    void Terminate();
    // Stable byte-wise radix sort used for large buckets.
    void RadixSort();

    uint32_t Count() const { return static_cast<uint32_t>(m_items.size()); }
    const char* Name() const { return m_name; }
    // (Re)sizes the item storage for 'capacity' items.
    void SetCapacity(uint32_t capacity);

    std::vector<AglBucketEntry> m_items;    // 0x04 begin / 0x08 cursor
    uint8_t m_flags = 0;                    // 0x0C bit 7: bucket disabled
    uint8_t m_stencilWriteMask = 0;         // 0x0D
    const char* m_name = nullptr;           // 0x10 "Opaque", "Translucent0", ...
    AglRenderCallbackList m_before;         // 0x14
    AglRenderCallbackList m_after;          // 0x58
    uint32_t m_capacity = 0;                // 0x9C
    uint32_t m_peakCount = 0;               // 0xA0
    // NOTE: 0xA4 holds the storage size in bytes (not modelled).
    uint8_t m_debugColor[4] = {};           // 0xA8 colour from the engine table (agl/AglColors.h),
                                            // set by CreateSceneBuckets; nothing reads it

protected:
    // The before / after callbacks of a bucket whose Draw does its own item
    // loop.
    void RunBeforeCallbacks() const { m_before.Run(); }
    void RunAfterCallbacks() const { m_after.Run(); }
    bool HasItems() const { return !m_items.empty() && m_items.front().item; }
};

// Opaque geometry (vtable 0x00B23410: Opaque, PostShadow1/2, PostPrim,
// Occluder, MotionTrail, ThermalVision): sorted front to back in coarse
// distance steps, then by material, texture and mesh to save state changes.
class AglOpaqueBucket : public AglDrawBucket {
public:
    using AglDrawBucket::AglDrawBucket;
    void AddItem(AglRenderItem* item, uint32_t requestKey = 0) override;
};

// Blended geometry (vtable 0x00B23434: Panorama, PreShadow, Translucent0-2,
// Effects1; the UI bucket's class 0x00B23480 behaves the same): sorted back
// to front by view depth plus the request's sort bias.
class AglTranslucentBucket : public AglDrawBucket {
public:
    using AglDrawBucket::AglDrawBucket;
    void AddItem(AglRenderItem* item, uint32_t requestKey = 0) override;
};

// Blended geometry that must not see its own back layers (vtable
// 0x00B23458, "ZTranslucent"): every run of items with the same key first
// lays down its depth with colour writes off, then draws normally against it.
class AglZTranslucentBucket : public AglTranslucentBucket {
public:
    using AglTranslucentBucket::AglTranslucentBucket;
    void Draw() override;

private:
    void DrawWithDepthPrepass();
};

// Screen space effects that sample the frame behind them (vtable
// 0x00B23CA8: WaterResolve, ScreenWarp; 0xC0 bytes on the console). Their
// items first mark their pixels in destination alpha, then the screen
// rectangles they cover are copied into the frame copy texture and the items
// are drawn reading it. Only drawn when the view asks for screen effects
// (render target field_100 bit 3).
class AglScreenEffectBucket : public AglTranslucentBucket {
public:
    using AglTranslucentBucket::AglTranslucentBucket;
    void Draw() override;

    // Colour written into destination alpha by the mask pass (vertex
    // constant 4, +0xB0; alpha defaults to 1).
    ape::Vec4 maskColor = { 0.0f, 0.0f, 0.0f, 1.0f };

private:
    void DrawMask();
    void DrawItems();
};

// Screen rectangle, in pixels, of the bounding sphere of a render item's
// mesh (all zero for an empty sphere).
void ItemScreenRect(const AglRenderItem* item, float* x0, float* y0, float* x1, float* y1);

// Creates the renderer's draw buckets and registers them as scene buckets
// 0..16 (bucket capacities from EngineConfig +0x1AC..).
void CreateSceneBuckets();
// Largest bucket capacity (0x010DDAD8).
uint32_t LargestBucketCapacity();

// Draw state shared by the item loop: the material and technique last
// applied (0x010DC840 / 0x010DC844).
struct AglItemDrawState {
    AglMaterial* material = nullptr;
    AglTechnique* technique = nullptr;
    uint32_t field_8 = 0;                   // 0x010DC848 NOTE: cleared with the others, use unknown
};
AglItemDrawState& GetItemDrawState();

// Last blend and depth words applied from a material (0x010DD598 /
// 0x010DD5A0); anything that changes that state behind the material code
// resets them.
void InvalidateMaterialStateCache();
// Sets the blend / depth / cull state directly and records it in that cache
// (the draw list replay does this for its state packets).
void SetBlendStateCached(bool enable, gpu::BlendFactor src, gpu::BlendFactor dst, gpu::BlendEquation equation);
void SetDepthStateCached(gpu::CompareFunc func, bool write);
// 'cullFrontFace' is the culled face (0 = no culling), as in AglMaterial.
void SetCullStateCached(uint16_t cullFrontFace);
// Binds a technique's vertex program (when it changes) and marks its
// fragment program for the next draw.
void BindTechniquePrograms(const AglShader* technique);
// Applies a material's fixed-function state (skipped when it matches the
// cache) and begins 'technique' with it (the class's first technique when
// null).
void ApplyMaterial(AglMaterial* material, AglTechnique* technique);

// Draws one render item with the technique its material selects (or the
// render target's override technique).
void DrawRenderItem(AglRenderItem* item);
// Item stencil set-up of a bucket: draws write their reference into the
// bits of 'writeMask' (stencil test always passes).
void BeginBucketDraw(uint8_t writeMask);
// Ends the current technique and restores the default stencil state.
void EndBucketDraw();
// Number of buckets drawn so far (0x010C5A6C); per-bucket caches compare
// against it.
uint32_t BucketDrawCounter();
// The frame copy texture: the colour target copied into the display image,
// at most once per bucket draw (the copy is cached until the counter moves).
const AglTextureImage* FrameCopyImage();

} // namespace agl
