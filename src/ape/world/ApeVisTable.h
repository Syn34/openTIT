// openTIT - Instance draw records ("visibility table", 0x01193004).
//
// Geometry and emitter instances that are drawn get one 0x80-byte record in
// a shared table: their world transform plus renderer data, and a pointer
// back to the owner. The render node of the owner points at its record.
// Geometry records are taken from the front of the table, emitter records
// from the back, so each kind stays packed; a released record is filled
// with the last record of its kind.
#pragma once

#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace ape::world {

class ApeRenderObj;
class ApeLightInstance;
struct AglLightLink;
struct AglMesh;

// Bits of ApeVisRecord::flags.
enum ApeVisRecordFlags : uint16_t {
    kVisRecord_Visible    = 0x001,
    kVisRecord_HasDef     = 0x002,
    kVisRecord_Dynamic    = 0x004,  // the owner is in the dynamic object list
    kVisRecord_Skeleton   = 0x008,  // the owner has a posed skeleton
    kVisRecord_LightGroup = 0x010,  // the owner has a light group mask
    // NOTE: visible, instance flag 0x10 and a skinned mesh (ApeRenderObj
    // m_flags142 bits 7 and 6); the record then carries the shadow mesh.
    kVisRecord_Shadow     = 0x080,
    // NOTE: both object flags 0xC0, or a per-object draw callback.
    kVisRecord_Custom     = 0x100,
};

struct alignas(16) ApeVisRecord {
    // 0x00: world transform. The console keeps four more values in the
    // fourth lanes of its rows (light link 0x0C, light group mask 0x1C,
    // shadow mesh 0x2C, shadow cull distance 0x3C); they are separate
    // members at the end here.
    Matrix34 world;
    Vec4 bounds = {};               // 0x40 world bounding sphere of the owner
    float halfExtents[3] = {};      // 0x50 half size of the definition box (grown for skeletons)
    uint32_t regionMask = 0;        // 0x5C
    ApeRenderObj* owner = nullptr;  // 0x60 (0xFEEDF00D in a cleared record on the console)
    float drawDistSq = 0.0f;        // 0x64
    float nearFadeDist = 0.0f;      // 0x68 geometry definition's near z fade
    uint16_t nearFadeRange = 0;     // 0x6C fade range / 100 as 0..65535
    uint16_t minNearFadeAlpha = 0;  // 0x6E 0..65535
    // 0x70: switch distances of the first three LODs (geometry), the far
    // cull distance in [0] (emitters) or 1 in [0] without a definition.
    float lodDist[3] = {};
    uint16_t flags = 0;             // 0x7C ApeVisRecordFlags
    uint8_t opacity = 0;             // 0x7E copy of ApeObj::m_opacity
    uint8_t lodCount = 0;           // 0x7F
    AglLightLink* lightLink = nullptr;   // console 0x0C
    uint32_t lightGroupMask = 0;                // console 0x1C
    AglMesh* shadowMesh = nullptr;       // console 0x2C
    float shadowZCullDist = 0.0f;               // console 0x3C
};

struct ApeVisTable {
    std::vector<ApeVisRecord> records;
    uint16_t geomCount = 0;         // 0x01193008: records [0, geomCount) are geometry
    uint16_t emitterNext = 0;       // 0x0119300A: next free emitter record (counts down)
};

// The table, created on first use with EngineConfig +0x154 records (0x1000
// by default).
ApeVisTable& GetVisTable();

// Light records (0x011945A0): 0x40 bytes each, local lights packed at the
// front, ambient and directional lights at the back.
struct alignas(16) ApeLightRecord {
    Sphere bounds = {};             // 0x00 light position and range (zero when the record is set up)
    Vec4 attenuation = {};          // 0x10 copied to the lit objects' light data
    float color[3] = {};            // 0x20
    uint32_t lightGroupMask = 0;    // 0x2C lights only reach objects sharing a bit
    ApeRenderObj* owner = nullptr;  // 0x30
    float fadeDistSq = 0.0f;        // 0x34 definition's fade distance squared
    float fadeScale = 0.0f;         // 0x38 1 / ((2 * fadeDist - fadeRange) * fadeRange)
    uint8_t priority = 0;           // 0x3C higher wins when an object has too many lights
    uint8_t type = 0;               // 0x3D light type (2: point light)
    // 0x3E: bit 7 (kLightRecord_Active) travels with the record and puts
    // the light into the light grid; the rest stays with the slot.
    uint8_t flags3E = 0;
};
constexpr uint8_t kLightRecord_Active = 0x80;

// The local lights sorted into an 8x8 grid over the level (rebuilt by
// UpdateLightLinks, ApeLightLink.h).
struct ApeLightGridCells {
    static constexpr int kSize = 8;
    static constexpr int kMaxEntries = 1024;
    struct Cell {
        uint16_t first = 0;         // index into lights
        uint16_t count = 0;
    };
    Cell cells[kSize][kSize];       // 0x011945B0, [x][z]
    uint16_t lights[kMaxEntries] = {};   // 0x011946B0 light record numbers
    uint32_t stamp = 0;             // 0x01194EB0 g_lightChangeStamp of the last rebuild
};

struct ApeLightTable {
    std::vector<ApeLightRecord> records;
    uint16_t localCount = 0;        // 0x011945A4
    uint16_t globalNext = 0;        // 0x011945A6 (counts down)
    ApeLightGridCells grid;
};
ApeLightTable& GetLightTable();
// Replaces light record 'index' with record 'from' (or clears it).
void MoveLightRecord(uint16_t index, uint16_t from);
// Gives a visible light a record (local lights from the front, the others
// from the back, while there is room) and copies the light's bounds,
// group mask, priority, type, colour, attenuation and fade into it.
void SyncLightRecord(ApeLightInstance& light);

// Frame stamps of the last change to the global (ambient/directional) and
// the local lights (0x010C5A84 and 0x010C5A88), set from the current stamp
// (0x010C5A80, EngineConfig +0x60: the engine frame counter that
// UpdateProcAnims advances) when a light of that kind goes away; the light
// linking (ApeLightLink.cpp) redoes an object's selection when they are
// newer than its own stamp.
extern uint32_t g_lightChangeStamp;
extern uint32_t g_localLightsChanged;
extern uint32_t g_globalLightsChanged;
// Stamp of the last request to re-evaluate every object's lights
// (0x010C5A8C): distant objects refresh their global light data when it
// is newer than their light link stamp.
extern uint32_t g_allLightsChanged;
// Marks all lights as changed now.
void MarkAllLightsChanged();

// Gives a geometry or emitter instance its record (other types get none).
void AllocVisRecord(ApeRenderObj& obj);
// Points the owner's render node at record 'index' (geometry and emitters).
void LinkVisRecord(uint16_t index);
// Replaces record 'index' with record 'from' (or clears it when they are
// the same), keeping the owners' record numbers in step.
void MoveVisRecord(uint16_t index, uint16_t from);
// Releases the record of a geometry or emitter instance.
void ReleaseVisRecord(ApeRenderObj& obj);
// Fills a record from its owner: transform, bounds, flags, fade and LOD
// distances of the definition.
void FillVisRecord(ApeVisRecord& record, ApeRenderObj& obj);
// Gives a geometry or emitter instance its record now (when it is visible
// and has none) and refreshes it.
void RefreshVisRecord(ApeRenderObj& obj);
// OnBoundsChanged of geometry and emitter instances.
void RefreshVisRecordOnBoundsChange(ApeRenderObj& obj);
// Objects whose record is refreshed at the end of the frame (0x0116BD08);
// the object flag 0x0200 marks them while queued.
void QueueVisRecordUpdate(ApeRenderObj& obj);
// Refreshes the records of the queued objects and empties the queue.
void FlushVisRecordUpdates();

} // namespace ape::world
