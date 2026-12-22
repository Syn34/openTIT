// openTIT - Animation file streams and chunk handlers (0x003463B0-0x0034B884).
#include "sly/anim/AnimStream.h"
#include "sly/anim/HavokPackfile.h"
#include "sly/physics/PhysicsResources.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/tuning/PhysicsDebugTuning.h"

#include <string>

#include "sly/anim/AnimController.h"
#include "sly/anim/AnimHavok.h"
#include "sly/anim/AnimLayer.h"
#include "sly/anim/AnimQuantized.h"

#include "ape/core/ApeString.h"
#include "ape/file/ApeFile.h"
#include "ape/memory/ApeMem.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/sys/ApeIff.h"

#include <cstring>
#include <vector>

namespace sly {
namespace anim {

// @func 0x003555BC IffStreamReader::Read
int IffStreamReader::Read(void* buffer, int size)
{
    if (!IsOk() || size < 1 || !file)
        return 0;
    const int remaining = int(file->GetChunkRemaining());
    if (remaining < 0) {
        ok = false;
        return 0;
    }
    const int count = size < remaining ? size : remaining;
    // NOTE: the console returns what the IFF reader reports as read.
    file->Read(buffer, uint32_t(count));
    return count;
}

// @func 0x003431C0 FileStreamReader::~FileStreamReader
// @func 0x00347A4C FileStreamReader::~FileStreamReader (deleting)
FileStreamReader::~FileStreamReader()
{
    if (file && owns)
        file->Close();
    file = nullptr;
}

// @func 0x00347B04 FileStreamReader::IsOk
bool FileStreamReader::IsOk() const
{
    return file && ok;
}

// @func 0x00347B2C FileStreamReader::Read
int FileStreamReader::Read(void* buffer, int size)
{
    if (!IsOk() || size <= 0 || !file)
        return 0;
    const int count = int(file->Read(buffer, uint64_t(size), nullptr));
    if (count >= 0)
        return count;
    ok = false;
    return 0;
}

// @func 0x00347BFC FileStreamReader::Skip
int FileStreamReader::Skip(int size)
{
    if (!IsOk() || size <= 0 || !file)
        return 0;
    const int64_t before = int64_t(file->GetPosition());
    return int(file->Seek(size, ape::file::kSeek_Cur) - before);
}

// @func 0x00347CB8 FileStreamReader::SetMark
int FileStreamReader::SetMark(int)
{
    if (!IsOk() || !file)
        return 1;
    mark = int64_t(file->GetPosition());
    return 0;
}

// @func 0x00347D38 FileStreamReader::RewindToMark
int FileStreamReader::RewindToMark()
{
    if (!IsOk() || !file)
        return 1;
    return file->Seek(mark, ape::file::kSeek_Set) != mark ? 1 : 0;
}

// @func 0x00347DE8 FileStreamReader::Seek
int FileStreamReader::Seek(int offset, int whence)
{
    if (!IsOk() || !file)
        return 1;
    file->Seek(offset, whence);
    return 0;
}

// @func 0x00347EA0 FileStreamReader::Tell
int FileStreamReader::Tell() const
{
    if (!IsOk() || !file)
        return -1;
    return int(file->GetPosition());
}

// @func 0x0034640C AnimStreamReader::AnimStreamReader
AnimStreamReader::AnimStreamReader(ape::iff::IffReader* reader, int bufferSize)
{
    auto* chunk = new IffStreamReader(reader);
    inner = HkNewBufferedReader(chunk, bufferSize);
    // The buffered reader holds its own reference.
    HkRemoveReference(chunk);
}

// @func 0x003463B0 AnimStreamReader::~AnimStreamReader
// @func 0x00347608 AnimStreamReader::~AnimStreamReader (deleting)
AnimStreamReader::~AnimStreamReader()
{
    if (inner) {
        HkRemoveReference(inner);
        inner = nullptr;
    }
}

// @func 0x003476A8 AnimStreamReader::IsOk
bool AnimStreamReader::IsOk() const
{
    return inner ? inner->IsOk() : false;
}

// @func 0x00347718 AnimStreamReader::Read
int AnimStreamReader::Read(void* buffer, int size)
{
    return inner ? inner->Read(buffer, size) : 0;
}

// @func 0x00347780 AnimStreamReader::Skip
int AnimStreamReader::Skip(int size)
{
    return inner ? inner->Skip(size) : 0;
}

// @func 0x003477E8 AnimStreamReader::MarkSupported
bool AnimStreamReader::MarkSupported() const
{
    return inner ? inner->MarkSupported() : false;
}

// @func 0x00347858 AnimStreamReader::SetMark
int AnimStreamReader::SetMark(int limit)
{
    return inner ? inner->SetMark(limit) : 1;
}

// @func 0x003478C0 AnimStreamReader::RewindToMark
int AnimStreamReader::RewindToMark()
{
    return inner ? inner->RewindToMark() : 1;
}

// @func 0x00347914 AnimStreamReader::SeekTellSupported
bool AnimStreamReader::SeekTellSupported() const
{
    return inner ? inner->SeekTellSupported() : false;
}

// @func 0x00347984 AnimStreamReader::Seek
int AnimStreamReader::Seek(int offset, int whence)
{
    return inner ? inner->Seek(offset, whence) : 1;
}

// @func 0x003479EC AnimStreamReader::Tell
int AnimStreamReader::Tell() const
{
    return inner ? inner->Tell() : -1;
}

AnimResourceName& AnimResourceNames(int kind)
{
    static AnimResourceName names[kAnimRes_Count];
    return names[kind];
}

ape::ApeTArray<void*>& AnimSkeletonResources()
{
    static ape::ApeTArray<void*> resources;
    return resources;
}

ape::ApeTArray<void*>& AnimSkeletonMapResources()
{
    static ape::ApeTArray<void*> resources;
    return resources;
}

namespace {

bool ParseGroup(ape::iff::IffReader* reader, int kind)
{
    AnimResourceNames(kind).name = nullptr;
    AnimResourceNames(kind).nameHash = 0;
    reader->ParseChunks(nullptr);
    return true;
}

bool ReadName(ape::iff::IffReader* reader, int kind)
{
    AnimResourceName& state = AnimResourceNames(kind);
    uint8_t version = 0;   // NOTE: read and ignored
    reader->ReadU8(&version);
    for (int i = 0; i < 0x40; ++i)
        reader->ReadU8(reinterpret_cast<uint8_t*>(&state.first[1 + i]));
    for (int i = 0; i < 0x40; ++i)
        reader->ReadU8(reinterpret_cast<uint8_t*>(&state.second[i]));
    state.name = state.second;
    state.nameHash = ape::HashNameNoCase(&state.first[1]);
    return true;
}

using RegisterFn = bool (*)(const char* name, uint32_t nameHash, void* resource, uint32_t size);

bool LoadData(ape::iff::IffReader* reader, int kind, RegisterFn registerFn)
{
    AnimResourceName& state = AnimResourceNames(kind);
    const char* name = state.name;
    const uint32_t nameHash = state.nameHash;
    const uint32_t size = reader->GetChunkSize();
    void* resource = nullptr;
    {
        AnimStreamReader stream(reader, 0x1000);
        resource = HkLoadResource(&stream, name);
    }
    if (resource) {
        registerFn(name, nameHash, resource, size);
        HkRemoveReference(resource);
    }
    state.name = nullptr;
    return true;
}

bool RegisterAnimationsNoFlag(const char* name, uint32_t nameHash, void* resource, uint32_t size)
{
    return RegisterAnimAnimations(name, nameHash, resource, size, false);
}

} // namespace

// @func 0x0034B844 AnimSkeletonGroupChunk
bool AnimSkeletonGroupChunk(ape::iff::IffReader* reader)
{
    return ParseGroup(reader, kAnimRes_Skeletons);
}

// @func 0x0034BB18 AnimSkeletonMapGroupChunk
bool AnimSkeletonMapGroupChunk(ape::iff::IffReader* reader)
{
    return ParseGroup(reader, kAnimRes_SkeletonMaps);
}

// @func 0x0034B2C8 LoadAnimationFile
bool LoadAnimationFile(ape::file::File* file)
{
    AnimResourceName& state = AnimResourceNames(kAnimRes_Animations);
    const char* name = state.name;
    const uint32_t nameHash = state.nameHash;
    FileStreamReader stream(file, false);
    if (file)
        file->Seek(0, ape::file::kSeek_Set);
    const uint32_t size = uint32_t(file->GetSize());
    if (void* resource = HkLoadResource(&stream, name)) {
        RegisterAnimAnimations(name, nameHash, resource, size, false);
        HkRemoveReference(resource);
    }
    state.name = nullptr;
    return true;
}

namespace {
// A block in memory as a stream (PC; hkSerializeUtil::load from a buffer on
// the console, 0x00804570).
class MemoryStreamReader : public HkStreamReader {
public:
    MemoryStreamReader(const void* data, int size)
        : bytes(static_cast<const uint8_t*>(data)), length(data ? std::max(size, 0) : 0) {}
    bool IsOk() const override { return bytes != nullptr && position < length; }
    int Read(void* buffer, int size) override
    {
        const int n = std::max(0, std::min(size, length - position));
        std::memcpy(buffer, bytes + position, size_t(n));
        position += n;
        return n;
    }
    int Skip(int size) override
    {
        const int n = std::max(0, std::min(size, length - position));
        position += n;
        return n;
    }
    bool SeekTellSupported() const override { return true; }
    int Seek(int offset, int whence) override
    {
        const int base = whence == 0 ? 0 : whence == 1 ? position : length;
        if (base + offset < 0 || base + offset > length)
            return 1;
        position = base + offset;
        return 0;
    }
    int Tell() const override { return position; }

private:
    const uint8_t* bytes;
    int length;
    int position = 0;
};
} // namespace

// @func 0x00349EAC LoadAnimationFromPath
bool LoadAnimationFromPath(const char* path, uint32_t nameHash)
{
    ape::file::File* file = ape::file::OpenFile(path, "rb");
    if (!file)
        return false;
    bool registered = false;
    {
        FileStreamReader stream(file, false);
        file->Seek(0, ape::file::kSeek_Set);
        const uint32_t size = uint32_t(file->GetSize());
        if (void* resource = HkLoadResource(&stream, path)) {
            registered = RegisterAnimAnimations(path, nameHash, resource, size, false);
            HkRemoveReference(resource);
        }
    }
    file->Close();
    return registered;
}

// @func 0x0034A108 LoadAnimationFromMemory
bool LoadAnimationFromMemory(uint32_t nameHash, const char* name, const void* data, int size, bool flag)
{
    MemoryStreamReader stream(data, size);
    void* resource = HkLoadResource(&stream, name);
    if (!resource)
        return false;
    const bool registered = RegisterAnimAnimations(name, nameHash, resource, uint32_t(size), flag);
    HkRemoveReference(resource);
    return registered;
}

// @func 0x0034A8DC LoadSkeletonFromPath
bool LoadSkeletonFromPath(const char* path, uint32_t nameHash)
{
    ape::file::File* file = ape::file::OpenFile(path, "rb");
    if (!file)
        return false;
    const uint32_t size = uint32_t(file->GetSize());
    void* resource = nullptr;
    {
        FileStreamReader stream(file, false);
        resource = HkLoadResource(&stream, path);
    }
    file->Close();
    if (!resource)
        return false;
    const bool registered = RegisterAnimSkeletons(path, nameHash, resource, size);
    HkRemoveReference(resource);
    return registered;
}

// @func 0x0034B4F4 AnimAnimationGroupChunk
bool AnimAnimationGroupChunk(ape::iff::IffReader* reader)
{
    AnimResourceName& state = AnimResourceNames(kAnimRes_Animations);
    state.name = nullptr;
    state.nameHash = 0;
    reader->ParseChunks(nullptr);
    if (state.name) {
        if (ape::file::File* file = ape::file::OpenFile(state.name, "rb")) {
            LoadAnimationFile(file);
            file->Close();
        }
    }
    return true;
}

// @func 0x0034B884 AnimSkeletonNameChunk
bool AnimSkeletonNameChunk(ape::iff::IffReader* reader)
{
    return ReadName(reader, kAnimRes_Skeletons);
}

// @func 0x0034B594 AnimAnimationNameChunk
bool AnimAnimationNameChunk(ape::iff::IffReader* reader)
{
    return ReadName(reader, kAnimRes_Animations);
}

// @func 0x0034BB58 AnimSkeletonMapNameChunk
bool AnimSkeletonMapNameChunk(ape::iff::IffReader* reader)
{
    return ReadName(reader, kAnimRes_SkeletonMaps);
}

// @func 0x0034B9A8 AnimSkeletonDataChunk
bool AnimSkeletonDataChunk(ape::iff::IffReader* reader)
{
    return LoadData(reader, kAnimRes_Skeletons, &RegisterAnimSkeletons);
}

// @func 0x0034B6C4 AnimAnimationDataChunk
bool AnimAnimationDataChunk(ape::iff::IffReader* reader)
{
    return LoadData(reader, kAnimRes_Animations, &RegisterAnimationsNoFlag);
}

// @func 0x0034BC7C AnimSkeletonMapDataChunk
bool AnimSkeletonMapDataChunk(ape::iff::IffReader* reader)
{
    return LoadData(reader, kAnimRes_SkeletonMaps, &RegisterAnimSkeletonMaps);
}

// @func 0x0034A5E4 RegisterAnimSkeletons
bool RegisterAnimSkeletons(const char*, uint32_t nameHash, void* resource, uint32_t)
{
    HkaAnimationContainer* container = nullptr;
    if (void* root = HkResourceRootContainer(resource)) {
        container = HkRootFindAnimationContainer(root);
    } else {
        container = HkResourceAnimationContainer(resource);
        if (!container)
            return false;
    }
    if (!container)
        return true;
    HkaSkeleton* skeleton = container->numSkeletons ? container->skeletons[0] : nullptr;
    if (!skeleton)
        return false;
    HkAddReference(resource);
    AnimSkeletonResources().PushBack(resource);
    // NOTE: the console drops a reference of the file's first animation.
    if (container->numAnimations > 0)
        HkRemoveReference(container->animations[0]);
    if (nameHash == 0 || *AnimSkeletons().Find(nameHash)) {
        // NOTE: the console warns "Duplicate Havok skeletons in table".
        return true;
    }
    AnimSkeletons().Add(nameHash, skeleton);
    return true;
}

// @func 0x0034AF14 LoadSkeletonMapFile
bool LoadSkeletonMapFile(const char* path, uint32_t nameHash)
{
    ape::file::File* file = ape::file::OpenFile(path, "rb");
    if (!file)
        return false;
    const uint32_t size = uint32_t(file->GetSize());
    // NOTE: the reader does not own the file and nothing closes it (console behaviour).
    FileStreamReader stream(file, false);
    void* resource = HkLoadResource(&stream, path);
    if (!resource)
        return false;
    const bool result = RegisterAnimSkeletonMaps(path, nameHash, resource, size);
    HkRemoveReference(resource);
    return result;
}

// @func 0x0034B0F8 BuildHavokBoneMap
uint16_t* BuildHavokBoneMap(uint32_t skeletonName, const ape::world::ApeSkeletonDef* def)
{
    auto* skeleton = static_cast<HkaSkeleton*>(*AnimSkeletons().Find(skeletonName));
    if (!skeleton)
        return nullptr;   // NOTE: the console warns "Couldn't find Havok skeleton"
    const uint16_t count = def->numBones;
    auto* map = static_cast<uint16_t*>(ape::MemAlloc(count * 2u + 2u, ape::kMemClass_Default, 0x10));
    map[0] = count;
    for (uint32_t i = 0; i < count; ++i)
        map[1 + i] = 0xFFFF;
    for (int32_t i = 0; i < skeleton->boneCount; ++i) {
        const char* name = reinterpret_cast<const char*>(
            reinterpret_cast<uintptr_t>(skeleton->bones[i].name) & ~uintptr_t(1));
        const char* colon = ape::StrRChr(name, ':');
        if (colon && ape::StrLen(colon) > 1)
            name = colon + 1;
        const int bone = def->FindBone(ape::HashNameNoCase(name));
        if (bone != -1)
            map[1 + bone] = uint16_t(i);
    }
    return map;
}

namespace {

// The exporter of the quantized (type 4) clips leaves part of the static
// values out of the clip's data block and stores them as the times of
// annotation tracks; registration moves them into place and deletes the
// tracks. Returns the track's annotations (empty when absent) and removes
// the track (the last track takes its slot).
std::vector<HkaAnnotation> TakeAnnotationTrack(HkaAnimation* animation, const char* name)
{
    std::vector<HkaAnnotation> taken;
    for (size_t i = 0; i < animation->tracks.size(); ++i) {
        const char* trackName = animation->tracks[i].name;
        if (!trackName || ape::StrCmp(trackName, name) != 0)
            continue;
        taken = std::move(animation->tracks[i].annotations);
        animation->tracks[i] = std::move(animation->tracks.back());
        animation->tracks.pop_back();
        break;
    }
    return taken;
}

uint16_t DataU16(const std::vector<uint8_t>& data, size_t offset)
{
    // The block keeps the console's big-endian byte order.
    return offset + 2 <= data.size() ? uint16_t(data[offset] << 8 | data[offset + 1]) : 0;
}
void PutDataU16(std::vector<uint8_t>& data, size_t offset, uint16_t value)
{
    if (offset + 2 > data.size())
        return;
    data[offset] = uint8_t(value >> 8);
    data[offset + 1] = uint8_t(value);
}
void PutDataFloat(std::vector<uint8_t>& data, size_t offset, float value)
{
    uint32_t bits;
    std::memcpy(&bits, &value, 4);
    PutDataU16(data, offset, uint16_t(bits >> 16));
    PutDataU16(data, offset + 2, uint16_t(bits));
}

// Static value region of the block (from header offset +0x22 to +0x24):
// translations (count +0x0C, floats), rotations (u16, the rest of the
// region), scales (count +0x10, floats), floats (count +0x12, floats).
void RestoreQuantizedStatics(HkaAnimation* animation)
{
    std::vector<uint8_t>& data = animation->data;
    const size_t begin = DataU16(data, 0x22);
    const size_t end = DataU16(data, 0x24);
    const size_t translations = DataU16(data, 0x0C);
    const size_t scales = DataU16(data, 0x10);
    const size_t floats = DataU16(data, 0x12);
    const long rotationBytes = long(end) - long(begin) - long(4 * (translations + scales + floats));
    const size_t rotations = rotationBytes > 0 ? size_t(rotationBytes / 2) : 0;

    const std::vector<HkaAnnotation> t = TakeAnnotationTrack(animation, "crapTranslation");
    for (size_t i = 0; i < translations && i < t.size(); ++i)
        PutDataFloat(data, begin + 4 * i, t[i].time);
    const size_t rotationsAt = begin + 4 * translations;
    const std::vector<HkaAnnotation> r = TakeAnnotationTrack(animation, "crapRotation");
    for (size_t i = 0; i < rotations && i < r.size(); ++i)
        PutDataU16(data, rotationsAt + 2 * i, uint16_t(int64_t(r[i].time)));
    const size_t scalesAt = rotationsAt + 2 * rotations;
    const std::vector<HkaAnnotation> sc = TakeAnnotationTrack(animation, "crapScale");
    for (size_t i = 0; i < scales && i < sc.size(); ++i)
        PutDataFloat(data, scalesAt + 4 * i, sc[i].time);
    const size_t floatsAt = scalesAt + 4 * scales;
    const std::vector<HkaAnnotation> f = TakeAnnotationTrack(animation, "crapFloat");
    for (size_t i = 0; i < floats && i < f.size(); ++i)
        PutDataFloat(data, floatsAt + 4 * i, f[i].time);
    animation->RebuildAnnotationList();
}

} // namespace

// @func 0x00348F04 RegisterAnimAnimations
bool RegisterAnimAnimations(const char*, uint32_t nameHash, void* resource, uint32_t, bool)
{
    if (*AnimClips().Find(nameHash)) {
        // NOTE: the console formats "Animation has already been loaded or has
        // a duplicate entry. file (%s) ID: (%s)" and drops it.
        return false;
    }
    void* root = HkResourceRootContainer(resource);
    if (!root)
        return false;   // also when the contents are a bare animation container
    HkaAnimationContainer* container = HkRootFindAnimationContainer(root);
    if (!container || container->numAnimations <= 0 || container->numBindings <= 0)
        return false;
    AnimClips().Add(nameHash, container->bindings[0]);

    for (int32_t i = 0; i < container->numAnimations; ++i) {
        auto* animation = static_cast<HkaAnimation*>(container->animations[i]);
        if (animation->type == HkaAnimation::kType_Special) {
            RestoreQuantizedStatics(animation);
            // The block's bones are the skeleton's when the file carries it.
            const HkaSkeleton* reference = container->numSkeletons > 0 ? container->skeletons[0] : nullptr;
            if (reference && animation->data.size() >= 4 &&
                reference->boneCount != (animation->data[2] << 8 | animation->data[3]))
                reference = nullptr;
            PrepareQuantizedAnimation(*animation, reference);
        }
    }

    // The file's skeleton is registered under its own name; camera rigs all
    // share the name "Camera..." and go under the clip's name instead.
    uint32_t skeletonName = 0;
    HkaSkeleton* skeleton = nullptr;
    if (container->numSkeletons > 0 && container->skeletons[0]->name) {
        HkaSkeleton* first = container->skeletons[0];
        const uint32_t key = ape::StrNCmp(first->name, "Camera", 6) == 0 ? nameHash
                                                                         : ape::HashNameNoCase(first->name);
        if (key && !*AnimSkeletons().Find(key)) {
            AnimSkeletons().Add(key, first);
            skeletonName = key;
            skeleton = first;
        }
    }
    HkAddReference(resource);
    LoadedAnimation record;
    record.name = nameHash;
    record.resource = resource;
    record.skeletonName = skeletonName;
    record.skeleton = skeleton;
    LoadedAnimations().PushBack(record);
    return true;
}
// @func 0x0034AB90 RegisterAnimSkeletonMaps
bool RegisterAnimSkeletonMaps(const char*, uint32_t nameHash, void* resource, uint32_t)
{
    void* root = HkResourceRootContainer(resource);
    if (!root)
        return false;
    HkaSkeletonMapper* mapper = HkRootFindSkeletonMapper(root);
    if (!mapper)
        return false;   // PC: logged by the loader; the console goes on with a null mapper
    HkAddReference(resource);
    AnimSkeletonMapResources().PushBack(resource);
    if (*SkeletonMappers().Find(nameHash)) {
        // NOTE: the console formats "Duplicate Havok skeleton map in table: %s"
        // with the hex name and drops it.
        return true;
    }
    SkeletonMappers().Add(nameHash, mapper);
    // The root bones of the rig ("Root", "AttachRoot...") map without scale.
    for (int32_t i = 0; i < mapper->simpleMappingCount; ++i) {
        HkaSimpleMapping& mapping = mapper->simpleMappings[i];
        const char* name = reinterpret_cast<const char*>(
            reinterpret_cast<uintptr_t>(mapper->skeletonA->bones[mapping.boneA].name) & ~uintptr_t(1));
        const char* colon = ape::StrRChr(name, ':');
        if (colon && ape::StrLen(colon) > 1)
            name = colon + 1;
        if (ape::StrNCmp(name, "Root", 4) == 0 || ape::StrNCmp(name, "AttachRoot", 10) == 0)
            mapping.aFromBTransform.scale = {1.0f, 1.0f, 1.0f, 0.0f};
    }
    return true;
}

namespace {

// Name of the physics resource being read ('HVKH'; the console keeps it in
// a lazily cleared 0x41-byte buffer, the name from its second byte) and the
// two places that point at it (0x00F64CA4 / 0x00F64CA8).
char g_physicsResourceName[0x41];
const char* g_pendingPhysicsName = nullptr;
const char* g_pendingPhysicsName2 = nullptr;

// The physics data loaded last by a group (0x00F64CAC).
physics::PhysicsData* g_lastPhysicsData = nullptr;

// A body flagged 0xC2928F03 loses its 0x8CFD3EFD property when loaded edges
// are validated (Entity.Character.EdgeGrab.Validate Loaded).
constexpr uint32_t kEdgeFlagProperty = 0xC2928F03u;
constexpr uint32_t kEdgeDataProperty = 0x8CFD3EFDu;

// A physics group: the name chunk sets the pending name and a data chunk
// loads the packfile stored inline (clearing the name). A name left pending
// means the data is a stand-alone file of that name.
// @func 0x00346C68 PhysicsGroupChunk
int PhysicsGroupChunk(ape::iff::IffReader* reader, void*)
{
    physics::ResourceManager* manager = physics::LevelResourceManager();
    const size_t countBefore = manager ? manager->Data().size() : 0;
    g_pendingPhysicsName = nullptr;
    g_pendingPhysicsName2 = nullptr;
    reader->ParseChunks(nullptr);
    if (g_pendingPhysicsName) {
        if (manager && manager->LoadFile(g_pendingPhysicsName, false))
            g_lastPhysicsData = manager->LastData();
        g_pendingPhysicsName = nullptr;
    }
    manager = physics::LevelResourceManager();
    if (g_entityCharacterEdgeGrabValidateLoaded && manager && manager->Data().size() != countBefore) {
        for (const physics::PhysicsSystem& system : manager->LastData()->systems)
            for (physics::Body* body : system.bodies)
                if (body->HasProperty(kEdgeFlagProperty))
                    body->RemoveProperty(kEdgeDataProperty);
    }
    g_lastPhysicsData = nullptr;
    g_pendingPhysicsName2 = nullptr;
    return 1;
}

// The packfile stored in the chunk, added to the level's manager under the
// pending name.
// @func 0x00346F84 PhysicsDataChunk
int PhysicsDataChunk(ape::iff::IffReader* reader, void*)
{
    if (physics::ResourceManager* manager = physics::LevelResourceManager()) {
        const char* name = g_pendingPhysicsName;
        const uint32_t size = uint32_t(reader->GetChunkSize());
        void* resource = nullptr;
        {
            AnimStreamReader stream(reader, 0x1000);
            resource = HkLoadResource(&stream, name);
        }
        if (resource) {
            if (manager->AddResource(name, resource, size, false))
                g_lastPhysicsData = manager->LastData();
            else
                HkDeleteResource(resource);
        }
    }
    g_pendingPhysicsName = nullptr;
    return 1;
}
// Edge-grab data of the bodies of the physics data loaded last: per body
// its name and faces (face key, three valid-edge flags, three neighbouring
// face keys). A body without edge data takes it (property 0xC2928F03) and
// the manager keeps it; with "Validate Loaded" on, each found body is also
// marked for validation (0x8CFD3EFD = 1). The chunk is skipped while edges
// are processed in game without validating loaded ones.
// @func 0x0034714C PhysicsDebugChunk
int PhysicsDebugChunk(ape::iff::IffReader* reader, void*)
{
    const bool validate = g_entityCharacterEdgeGrabValidateLoaded.Get();
    if (g_entityCharacterEdgeGrabProcessInGame.Get() && !validate)
        return 1;

    uint32_t version = 0;   // NOTE: read and ignored
    uint32_t bodyCount = 0;
    reader->ReadU32(&version);
    reader->ReadU32(&bodyCount);
    for (uint32_t b = 0; b < bodyCount; ++b) {
        uint32_t nameLength = 0, totalEdges = 0, faceCount = 0;
        reader->ReadU32(&nameLength);
        std::string name(nameLength, '\0');
        if (nameLength)
            reader->Read(&name[0], nameLength);
        reader->ReadU32(&totalEdges);
        reader->ReadU32(&faceCount);

        auto edges = std::make_unique<physics::EdgeData>();
        edges->totalEdges = uint16_t(totalEdges);
        edges->faces.resize(faceCount);
        for (physics::EdgeFace& face : edges->faces) {
            uint32_t faceKey = 0;
            reader->ReadU32(&faceKey);
            face.key = uint16_t((faceKey << 3) & 0xFFF8u);
            for (int edge = 0; edge < 3; ++edge) {
                uint8_t valid = 0;
                reader->ReadU8(&valid);
                if (valid)
                    face.key = uint16_t(face.key | (1u << edge));
            }
            for (uint16_t& adjacent : face.adjacent) {
                uint32_t adjacentKey = 0;
                reader->ReadU32(&adjacentKey);
                adjacent = uint16_t(adjacentKey);
            }
        }

        physics::Body* body = nullptr;
        if (g_lastPhysicsData)
            for (const physics::PhysicsSystem& system : g_lastPhysicsData->systems)
                for (physics::Body* candidate : system.bodies)
                    if (!body && name == candidate->Name())
                        body = candidate;
        if (!body)
            continue;
        if (validate)
            body->SetProperty(physics::kProp_EdgeValidate, 1);
        physics::ResourceManager* manager = physics::LevelResourceManager();
        if (!body->HasProperty(physics::kProp_EdgeData) && manager) {
            edges->body = body;
            body->SetProperty(physics::kProp_EdgeData, uint64_t(reinterpret_cast<uintptr_t>(edges.get())));
            manager->AddEdgeData(std::move(edges));
        }
    }
    return 1;
}

} // namespace

// @func 0x00346EA8 PhysicsNameChunk
int PhysicsNameChunk(ape::iff::IffReader* reader, void*)
{
    uint8_t version = 0;   // NOTE: read and ignored
    reader->ReadU8(&version);
    for (int i = 0; i < 0x40; ++i)
        reader->ReadU8(reinterpret_cast<uint8_t*>(&g_physicsResourceName[1 + i]));
    g_pendingPhysicsName = &g_physicsResourceName[1];
    g_pendingPhysicsName2 = &g_physicsResourceName[1];
    return 1;
}

// @func 0x00346BB0 RegisterPhysicsChunkHandlers
void RegisterPhysicsChunkHandlers()
{
    using ape::iff::MakeId;
    ape::iff::RegisterChunkHandler(MakeId('H', 'V', 'K', 'F'), PhysicsGroupChunk, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('H', 'V', 'K', 'H'), PhysicsNameChunk, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('H', 'V', 'K', 'D'), PhysicsDataChunk, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('G', 'B', 'E', 'D'), PhysicsDebugChunk, 0, nullptr, 0);
}

// @func 0x003489F4 RegisterAnimChunkHandlers
void RegisterAnimChunkHandlers()
{
    using ape::iff::MakeId;
    using ape::iff::IffReader;
    // The port's handlers return bool; the reader wants an int.
    ape::iff::RegisterChunkHandler(MakeId('H', 'K', 'S', 'F'),
        [](IffReader* r, void*) -> int { return AnimSkeletonGroupChunk(r) ? 1 : 0; }, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('H', 'K', 'S', 'H'),
        [](IffReader* r, void*) -> int { return AnimSkeletonNameChunk(r) ? 1 : 0; }, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('H', 'K', 'S', 'D'),
        [](IffReader* r, void*) -> int { return AnimSkeletonDataChunk(r) ? 1 : 0; }, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('H', 'K', 'M', 'F'),
        [](IffReader* r, void*) -> int { return AnimSkeletonMapGroupChunk(r) ? 1 : 0; }, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('H', 'K', 'M', 'H'),
        [](IffReader* r, void*) -> int { return AnimSkeletonMapNameChunk(r) ? 1 : 0; }, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('H', 'K', 'M', 'D'),
        [](IffReader* r, void*) -> int { return AnimSkeletonMapDataChunk(r) ? 1 : 0; }, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('H', 'K', 'A', 'F'),
        [](IffReader* r, void*) -> int { return AnimAnimationGroupChunk(r) ? 1 : 0; }, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('H', 'K', 'A', 'H'),
        [](IffReader* r, void*) -> int { return AnimAnimationNameChunk(r) ? 1 : 0; }, 0, nullptr, 0);
    ape::iff::RegisterChunkHandler(MakeId('H', 'K', 'A', 'D'),
        [](IffReader* r, void*) -> int { return AnimAnimationDataChunk(r) ? 1 : 0; }, 0, nullptr, 0);
}

} // namespace anim
} // namespace sly
