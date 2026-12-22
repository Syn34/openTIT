// Replay playback of the NavPower system records (category kCategorySystem): spaces and
// resource images are re-created from the log and kept in the system replay tables
// (spaces::SpaceTable) under their logged identity, so later records can name them.
#include <cstring>
#include <new>
#include <vector>

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavReplayRead.h"
#include "middleware/navpower/NavResources.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSpaces.h"

namespace navpower::spaces {

namespace {
// The handle forms the public API takes are all views of a SharedRef slot.
api::SpaceRef* const* AsSpaceHandle(const SharedRef& ref) { return reinterpret_cast<api::SpaceRef* const*>(&ref); }
WeakProxy* const* AsWeakHandle(const SharedRef& ref) { return reinterpret_cast<WeakProxy* const*>(&ref); }

void ReleaseRef(SharedRef& ref) { ref.Release(); }
}  // namespace

// @func 0x00A774A8 ReplayResourceList::PushBack
void ReplayResourceList::PushBack(const ReplayResource& entry) {
    if (count == capacity) {
        const int32_t grown = capacity == 0 ? 1 : capacity * 2;
        auto* storage = static_cast<ReplayResource*>(r8::Memory().Allocate(uint32_t(grown) * sizeof(ReplayResource), category));
        for (int32_t i = 0; i < count; ++i) {
            storage[i] = {data[i].image_0, data[i].loggedImage_4, {nullptr}};
            storage[i].space_8.InitFrom(data[i].space_8);
            ReleaseRef(data[i].space_8);
        }
        r8::Memory().Free(data);
        data = storage;
        capacity = grown;
    }
    ReplayResource& slot = data[count++];
    slot = {entry.image_0, entry.loggedImage_4, {nullptr}};
    slot.space_8.InitFrom(entry.space_8);
}

// @func 0x0067EA60 SpaceTable::~SpaceTable
// @func 0x0067E8AC SpaceTable::~SpaceTable  (deleting destructor)
SpaceTable::~SpaceTable() {
    auto release = [](SharedRef& ref) { ref.Release(); };
    if (resources_4) {
        for (int32_t i = resources_4->count - 1; i >= 0; --i) release(resources_4->data[i].space_8);
        if (resources_4->data) r8::Memory().Free(resources_4->data);
        r8::Memory().Free(resources_4);
    }
    for (int32_t i = count_C - 1; i >= 0; --i) release(entries_8[i].ref);
    if (entries_8) r8::Memory().Free(entries_8);
}
void SpaceTable::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x00A777D0 SpaceTable::ReserveSpaces
void SpaceTable::ReserveSpaces(int32_t capacity) {
    if (capacity <= capacity_10) return;
    auto* storage = static_cast<SpaceEntry*>(r8::Memory().Allocate(uint32_t(capacity) * sizeof(SpaceEntry), category_14));
    for (int32_t i = 0; i < count_C; ++i) {
        storage[i] = {entries_8[i].id, {nullptr}};
        storage[i].ref.InitFrom(entries_8[i].ref);
        ReleaseRef(entries_8[i].ref);
    }
    r8::Memory().Free(entries_8);
    entries_8 = storage;
    capacity_10 = capacity;
}

// @func 0x00A77AB0 SpaceTable::PushSpace
void SpaceTable::PushSpace(const SpaceEntry& entry) {
    if (count_C == capacity_10) {
        // `entry` may live in the table: copy it before the storage moves.
        SpaceEntry copy{entry.id, {nullptr}};
        copy.ref.InitFrom(entry.ref);
        ReserveSpaces(capacity_10 == 0 ? 1 : capacity_10 * 2);
        entries_8[count_C] = {copy.id, {nullptr}};
        entries_8[count_C++].ref.InitFrom(copy.ref);
        ReleaseRef(copy.ref);
        return;
    }
    entries_8[count_C] = {entry.id, {nullptr}};
    entries_8[count_C++].ref.InitFrom(entry.ref);
}

namespace {

// @func 0x0067E6AC StopSystemReplay
// End of playback: every resource added by the replay is removed (and its copy freed), then
// every space it created is destroyed.
void StopSystemReplay() {
    SpaceTable& table = *System()->table_50;
    ReplayResourceList& resources = *table.resources_4;
    for (int32_t i = 0; i < resources.count; ++i) {
        RemoveResource(resources.data[i].space_8, reinterpret_cast<uint32_t*>(resources.data[i].image_0));
        r8::Memory().Free(resources.data[i].image_0);
    }
    for (int32_t i = resources.count - 1; i >= 0; --i) ReleaseRef(resources.data[i].space_8);
    r8::Memory().Free(resources.data);
    resources.data = nullptr;
    resources.count = resources.capacity = 0;

    for (int32_t i = 0; i < table.count_C; ++i) DestroySpace(AsWeakHandle(table.entries_8[i].ref));
    for (int32_t i = table.count_C - 1; i >= 0; --i) ReleaseRef(table.entries_8[i].ref);
    r8::Memory().Free(table.entries_8);
    table.entries_8 = nullptr;
    table.count_C = table.capacity_10 = 0;
}

// @func 0x0067EFC0 DecodeSystemRecord
bool DecodeSystemRecord(uint16_t type, uint32_t, replay::ReplaySource* source, void*) {
    replay::RecordReader& r = *source;
    SpaceTable& table = *System()->table_50;
    auto readU32 = [&](const char* name, uint32_t hex = 0) {
        uint32_t value = 0;
        r.ReadU32(name, &value, hex);
        return value;
    };
    auto readInt = [&](const char* name) {
        int32_t value = 0;
        r.ReadInt(name, &value);
        return value;
    };
    auto readBool = [&](const char* name) {
        bool value = false;
        r.ReadBool(name, &value);
        return value;
    };
    auto readFloat = [&](const char* name) {
        float value = 0;
        r.ReadFloat(name, &value);
        return value;
    };
    auto readVec3 = [&](const char* name) {
        Vec3 value{};
        r.ReadVec3(name, &value);
        return value;
    };
    auto space = [&](const char* name = "spaceID") -> const SharedRef& {
        return FindSpaceRef(static_cast<int32_t>(readU32(name)));
    };

    switch (type) {
    case 0: api::EnableBatchProbeProcessing(readBool("enable")); return true;
    case 1: readInt("arraySize"); return true;  // read past
    case 2: {
        const int32_t count = readInt("numRequests");
        std::vector<replay::ProbeRequest> requests(count > 0 ? size_t(count) : 0);
        for (replay::ProbeRequest& q : requests) {
            r.BeginStruct("ProbeRequest");
            r.BeginStruct("CollideData");
            r.ReadU64("m_probeUserData", &q.probeUserData, 1);
            r.EndStruct();
            r.ReadVec3("m_startPos", &q.startPos);
            r.ReadVec3("m_endPos", &q.endPos);
            r.ReadBool("m_collided", &q.collided);
            r.ReadVec3("m_collidePos", &q.collidePos);
            r.ReadInt("m_requestID", &q.requestId);
            r.EndStruct();
        }
        api::SupplyProbeResults(requests.data(), count);
        return true;
    }
    case 3: {
        const SharedRef& target = space();
        replay::ResourceOffset offset{};
        const small3::QuatWxyz identity = r23::QuatFromForwardUp({1, 0, 0}, {0, 1, 0});
        std::memcpy(offset.rotation, &identity, sizeof offset.rotation);
        offset.position = readVec3("position_offset");
        r.ReadRotation("rotation_offset", reinterpret_cast<replay::Rotation*>(offset.rotation));
        r.ReadInt("layer_offset", &offset.layer);
        const uint32_t logged = readU32("image_ptr", 1);
        const uint32_t size = readU32("image_size");
        auto* image = static_cast<uint8_t*>(r8::Memory().Allocate(size, r8::g_listCategory));
        r.ReadBlob(image, size);
        ReplayResource entry{image, logged, {nullptr}};
        entry.space_8.InitFrom(target);
        table.resources_4->PushBack(entry);
        AddResource(target, reinterpret_cast<uint32_t*>(image), &offset);
        ReleaseRef(entry.space_8);
        return true;
    }
    case 4: {
        const SharedRef& target = space();
        const uint32_t logged = readU32("image_ptr", 1);
        ReplayResourceList& resources = *table.resources_4;
        for (int32_t i = 0; i < resources.count; ++i) {
            if (resources.data[i].loggedImage_4 != logged) continue;
            RemoveResource(target, reinterpret_cast<uint32_t*>(resources.data[i].image_0));
            r8::Memory().Free(resources.data[i].image_0);
            for (int32_t j = i; j + 1 < resources.count; ++j) {
                resources.data[j].image_0 = resources.data[j + 1].image_0;
                resources.data[j].loggedImage_4 = resources.data[j + 1].loggedImage_4;
                resources.data[j].space_8.Assign(resources.data[j + 1].space_8);
            }
            ReleaseRef(resources.data[--resources.count].space_8);
            break;
        }
        return true;
    }
    case 5: api::RelocateWorld(readVec3("offset")); return true;
    case 6: r23::CoreSystemSimulate(readFloat("simTime")); return true;
    case 7: readFloat("simTime"); return true;  // read past
    case 8: {
        ReplayCamera camera{};
        camera.position = readVec3("m_cameraPos");
        camera.direction = readVec3("m_cameraDir");
        camera.farClip = readFloat("m_farClipDist");
        camera.fov = readFloat("m_fov");
        r.ReadU8("m_flags", &camera.flags, 0);  // NOTE: field name not in the binary
        if (table.camera_18) table.camera_18(camera);
        return true;
    }
    case 9: {
        const SharedRef& target = space();
        api::SpaceSetPos(AsSpaceHandle(target), readVec3("pos"));
        return true;
    }
    case 10: {
        const SharedRef& target = space();
        replay::Rotation rot{};
        r.ReadRotation("rot", &rot);
        api::SpaceHandleSetRot(target, rot);
        return true;
    }
    case 11: {
        const SharedRef& target = space();
        api::SpaceSetUserData(AsSpaceHandle(target), readU32("userData"));
        return true;
    }
    case 12: {
        const SharedRef& target = space();
        api::SpaceSimulate(AsSpaceHandle(target), readFloat("simTime"));
        return true;
    }
    case 13: {
        const int32_t id = static_cast<int32_t>(readU32("spaceID"));
        refs::RefPtr created = NewSpace();
        SpaceEntry entry{id, {nullptr}};
        entry.ref.InitFrom(created);
        table.PushSpace(entry);
        ReleaseRef(entry.ref);
        created.Release();
        return true;
    }
    case 14: {
        const int32_t id = static_cast<int32_t>(readU32("spaceID"));
        DestroySpace(AsWeakHandle(FindSpaceRef(id)));
        for (int32_t i = 0; i < table.count_C; ++i) {
            if (table.entries_8[i].id != id) continue;
            for (int32_t j = i; j + 1 < table.count_C; ++j) {
                table.entries_8[j].id = table.entries_8[j + 1].id;
                table.entries_8[j].ref.Assign(table.entries_8[j + 1].ref);
            }
            ReleaseRef(table.entries_8[--table.count_C].ref);
            break;
        }
        return true;
    }
    case 15: {
        const uint32_t module = readU32("module");
        api::EnableSPUModule(module, readBool("enable"));
        return true;
    }
    case 16: readBool("spursEnabled"); return true;  // read past (no SPURS on PC)
    case 17: api::EnableAsyncSimulation(readBool("enable")); return true;
    case 18: {  // asynchronous simulation step: read past
        readFloat("simTime");
        replay::AsyncSimSpec spec{false, 0, 3};
        replay::ReadAsyncSimSpec(r, spec);
        return true;
    }
    case 19: readBool("enable"); return true;  // read past
    default: return false;
    }
}

}  // namespace

// @func 0x0067D6EC DestroySpaceTable
void DestroySpaceTable(SpaceTable* table) { delete table; }

// @func 0x0067EBF4 CreateSystemReplayModule
SpaceTable* CreateSystemReplayModule(r23::ShutdownCallbacks* player) {
    auto* table = new (r8::Memory().Allocate(sizeof(SpaceTable), small2::g_defaultTag)) SpaceTable();
    table->category_14 = r8::g_listCategory;
    table->resources_4 = new (r8::Memory().Allocate(sizeof(ReplayResourceList), r8::g_listCategory)) ReplayResourceList();
    table->resources_4->category = r8::g_listCategory;
    player->RegisterDecoder(replay::kCategorySystem, DecodeSystemRecord, StopSystemReplay, nullptr, 10.0f);
    return table;
}

}  // namespace navpower::spaces
