// openTIT - PC loader for the game's Havok binary packfiles.
//
// The animation chunks ('HKSD', 'HKAD', 'HKMD') and the stand-alone
// animation files hold Havok 2011.3 binary packfiles written for the PS3:
// big-endian, 4-byte pointers, the objects stored in their in-memory layout
// with pointer fix-up tables. On the console hkSerializeUtil::load
// (0x00802E08) patches the pointers in place. The PC objects are native
// (wider pointers, std::vector storage), so this loader instead reads the
// console layout field by field, follows the fix-up tables, and builds the
// port's HkaAnimationContainer / HkaSkeleton / HkaAnimation /
// HkaAnimationBinding / HkaSkeletonMapper objects. Strings point into the
// kept file image.
//
// Packfile layout (hkPackfileHeader, 0x40 bytes): magic 0x57E0E057
// 0x10C0C010, user tag, file version, layout rules (pointer size, little
// endian, ...), section count, contents section/offset, contents class name
// section/offset, version string, flags, predicate size. Then one header per
// section (0x30 bytes, 0x40 from file version 11): name, absolute data start
// and the offsets of the local fix-ups (src, dst pairs), global fix-ups
// (src, section, dst triples), virtual fix-ups (object, class name section,
// class name offset triples), exports, imports and the end, all relative to
// the data start. -1 entries pad the tables.
//
// NOTE: tagfiles are not supported. Spline compressed clips are expanded into
// key frames here; quantized clips keep their data block for the registration
// (AnimStream) to decode.
#include "sly/anim/AnimHavok.h"
#include "sly/anim/AnimQuantized.h"
#include "sly/anim/AnimStream.h"
#include "sly/anim/HavokPackfile.h"
#include "middleware/havok/hkAnimationSampling.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace sly {
namespace anim {

void HkaAnimation::RebuildAnnotationList()
{
    annotations.clear();
    for (size_t t = 0; t < tracks.size(); ++t) {
        for (HkaAnnotation a : tracks[t].annotations) {
            a.field_00 = uint32_t(t);
            annotations.push_back(a);
        }
    }
    std::stable_sort(annotations.begin(), annotations.end(),
                     [](const HkaAnnotation& a, const HkaAnnotation& b) { return a.time < b.time; });
    annotationTrackCount = int32_t(tracks.size());
}

namespace {

constexpr uint32_t kMagic0 = 0x57E0E057;
constexpr uint32_t kMagic1 = 0x10C0C010;

// Where a pointer in the file leads: a section and an offset in it.
struct Location {
    int section = -1;
    uint32_t offset = 0;
    bool Valid() const { return section >= 0; }
    bool operator<(const Location& o) const { return section != o.section ? section < o.section : offset < o.offset; }
};

struct Section {
    std::string name;
    uint32_t start = 0;        // absolute start of the data in the file
    uint32_t dataSize = 0;     // bytes before the fix-up tables
    std::map<uint32_t, Location> pointers;     // local + global fix-ups by source offset
    std::map<uint32_t, std::string> classes;   // virtual fix-ups: class of the object at an offset
};

} // namespace

// A loaded packfile: the file image, its sections and the native objects
// built from it (owned here, referenced by pointer from each other).
class HkPackfileResource {
public:
    std::vector<uint8_t> image;
    std::vector<Section> sections;
    bool littleEndian = false;
    Location contents;
    std::string contentsClass;

    // Objects reachable from the contents, in file order.
    struct Variant {
        std::string className;
        Location where;
    };
    std::vector<Variant> variants;

    std::vector<std::unique_ptr<HkaAnimationContainer>> containers;
    std::vector<std::unique_ptr<HkaSkeleton>> skeletons;
    std::vector<std::unique_ptr<HkaAnimation>> animations;
    std::vector<std::unique_ptr<HkaAnimationBinding>> bindings;
    std::vector<std::unique_ptr<HkaSkeletonMapper>> mappers;
    // Arrays the native objects point into.
    std::vector<std::unique_ptr<std::vector<HkaBone>>> boneArrays;
    std::vector<std::unique_ptr<std::vector<int16_t>>> parentArrays;
    std::vector<std::unique_ptr<std::vector<HkQsTransform>>> poseArrays;
    std::vector<std::unique_ptr<std::vector<float>>> floatArrays;
    std::vector<std::unique_ptr<std::vector<const char*>>> slotArrays;
    std::vector<std::unique_ptr<std::vector<HkaSkeleton*>>> skeletonLists;
    std::vector<std::unique_ptr<std::vector<void*>>> animationLists;
    std::vector<std::unique_ptr<std::vector<HkaAnimationBinding*>>> bindingLists;
    std::vector<std::unique_ptr<std::vector<HkaSimpleMapping>>> mappingArrays;
    std::vector<std::unique_ptr<std::vector<HkaChainMapping>>> chainArrays;
    std::map<Location, void*> built;

    // -- raw access -----------------------------------------------------
    bool InSection(const Location& at, uint32_t size) const
    {
        return at.Valid() && size_t(at.section) < sections.size() &&
               uint64_t(at.offset) + size <= sections[size_t(at.section)].dataSize;
    }
    const uint8_t* Bytes(const Location& at) const { return &image[sections[size_t(at.section)].start + at.offset]; }
    uint32_t U32(const Location& at) const
    {
        if (!InSection(at, 4))
            return 0;
        const uint8_t* p = Bytes(at);
        return littleEndian ? uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24
                            : uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | uint32_t(p[3]);
    }
    uint16_t U16(const Location& at) const
    {
        if (!InSection(at, 2))
            return 0;
        const uint8_t* p = Bytes(at);
        return littleEndian ? uint16_t(p[0] | p[1] << 8) : uint16_t(p[0] << 8 | p[1]);
    }
    int32_t I32(const Location& at) const { return int32_t(U32(at)); }
    float F32(const Location& at) const
    {
        const uint32_t bits = U32(at);
        float f;
        std::memcpy(&f, &bits, 4);
        return f;
    }
    static Location At(const Location& base, uint32_t offset) { return {base.section, base.offset + offset}; }
    Location Pointer(const Location& at) const
    {
        if (!at.Valid())
            return {};
        const Section& s = sections[size_t(at.section)];
        auto it = s.pointers.find(at.offset);
        return it == s.pointers.end() ? Location{} : it->second;
    }
    const char* String(const Location& at) const
    {
        const Location target = Pointer(at);
        if (!InSection(target, 1))
            return nullptr;
        return reinterpret_cast<const char*>(Bytes(target));
    }
    std::string ClassOf(const Location& object) const
    {
        if (!object.Valid())
            return {};
        const Section& s = sections[size_t(object.section)];
        auto it = s.classes.find(object.offset);
        return it == s.classes.end() ? std::string() : it->second;
    }
    // hkArray: data pointer, size, capacity and flags.
    Location ArrayData(const Location& at) const { return Pointer(at); }
    int32_t ArraySize(const Location& at) const { return std::max<int32_t>(0, I32(At(at, 4))); }

    HkQsTransform QsTransform(const Location& at) const
    {
        HkQsTransform t;
        float v[12];
        for (int i = 0; i < 12; ++i)
            v[i] = F32(At(at, uint32_t(i) * 4));
        t.translation = {v[0], v[1], v[2], 0.0f};
        t.rotation = {v[4], v[5], v[6], v[7]};
        t.scale = {v[8], v[9], v[10], 0.0f};
        return t;
    }

    bool Parse();
    void CollectContents();
    HkaSkeleton* BuildSkeleton(const Location& at);
    HkaAnimation* BuildAnimation(const Location& at);
    std::vector<uint32_t> U32Array(const Location& field) const;
    void DecodeSplineAnimation(const Location& at, HkaAnimation& animation) const;
    void DecodePredictiveAnimation(const Location& at, HkaAnimation& animation);
    HkaAnimationBinding* BuildBinding(const Location& at);
    HkaAnimationContainer* BuildContainer(const Location& at);
    HkaSkeletonMapper* BuildMapper(const Location& at);
    void* FindByClass(const char* className);
};

bool HkPackfileResource::Parse()
{
    if (image.size() < 0x40)
        return false;
    auto raw32 = [&](size_t offset, bool little) -> uint32_t {
        if (offset + 4 > image.size())
            return 0;
        const uint8_t* p = &image[offset];
        return little ? uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24
                      : uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | uint32_t(p[3]);
    };
    littleEndian = image[0x11] != 0;
    if (raw32(0, littleEndian) != kMagic0 || raw32(4, littleEndian) != kMagic1)
        return false;
    // NOTE: only 4-byte pointer layouts (the console's) are read.
    if (image[0x10] != 4)
        return false;
    const uint32_t version = raw32(0x0C, littleEndian);
    const uint32_t sectionCount = raw32(0x14, littleEndian);
    contents.section = int(raw32(0x18, littleEndian));
    contents.offset = raw32(0x1C, littleEndian);
    size_t cursor = 0x40;
    const int16_t maxPredicate = int16_t(littleEndian ? image[0x3C] | image[0x3D] << 8 : image[0x3C] << 8 | image[0x3D]);
    const uint16_t predicateBytes = uint16_t(littleEndian ? image[0x3E] | image[0x3F] << 8 : image[0x3E] << 8 | image[0x3F]);
    if (maxPredicate != -1)
        cursor += predicateBytes;
    const size_t headerSize = version >= 11 ? 0x40 : 0x30;
    if (sectionCount > 64 || cursor + headerSize * sectionCount > image.size())
        return false;

    struct RawSection {
        uint32_t start, local, global, virt, exports, imports, end;
    };
    std::vector<RawSection> raw(sectionCount);
    sections.resize(sectionCount);
    for (uint32_t i = 0; i < sectionCount; ++i, cursor += headerSize) {
        const char* name = reinterpret_cast<const char*>(&image[cursor]);
        sections[i].name.assign(name, strnlen(name, 20));
        RawSection& r = raw[i];
        r.start = raw32(cursor + 0x14, littleEndian);
        r.local = raw32(cursor + 0x18, littleEndian);
        r.global = raw32(cursor + 0x1C, littleEndian);
        r.virt = raw32(cursor + 0x20, littleEndian);
        r.exports = raw32(cursor + 0x24, littleEndian);
        r.imports = raw32(cursor + 0x28, littleEndian);
        r.end = raw32(cursor + 0x2C, littleEndian);
        if (uint64_t(r.start) + r.end > image.size() || r.local > r.global || r.global > r.virt ||
            r.virt > r.exports)
            return false;
        sections[i].start = r.start;
        sections[i].dataSize = r.local;
    }
    // Fix-up tables.
    for (uint32_t i = 0; i < sectionCount; ++i) {
        const RawSection& r = raw[i];
        Section& s = sections[i];
        for (uint32_t at = r.local; at + 8 <= r.global; at += 8) {
            const uint32_t src = raw32(r.start + at, littleEndian);
            if (src == 0xFFFFFFFFu)
                continue;
            s.pointers[src] = Location{int(i), raw32(r.start + at + 4, littleEndian)};
        }
        for (uint32_t at = r.global; at + 12 <= r.virt; at += 12) {
            const uint32_t src = raw32(r.start + at, littleEndian);
            if (src == 0xFFFFFFFFu)
                continue;
            const uint32_t dstSection = raw32(r.start + at + 4, littleEndian);
            if (dstSection >= sectionCount)
                continue;
            s.pointers[src] = Location{int(dstSection), raw32(r.start + at + 8, littleEndian)};
        }
    }
    // Class names last: they live in another section's data.
    for (uint32_t i = 0; i < sectionCount; ++i) {
        const RawSection& r = raw[i];
        for (uint32_t at = r.virt; at + 12 <= r.exports; at += 12) {
            const uint32_t src = raw32(r.start + at, littleEndian);
            if (src == 0xFFFFFFFFu)
                continue;
            const Location name{int(raw32(r.start + at + 4, littleEndian)), raw32(r.start + at + 8, littleEndian)};
            if (!InSection(name, 1))
                continue;
            const char* text = reinterpret_cast<const char*>(Bytes(name));
            sections[i].classes[src] = std::string(text, strnlen(text, sections[size_t(name.section)].dataSize - name.offset));
        }
    }
    if (!InSection(contents, 4))
        return false;
    contentsClass = ClassOf(contents);
    if (contentsClass.empty()) {
        const Location name{int(raw32(0x20, littleEndian)), raw32(0x24, littleEndian)};
        if (InSection(name, 1))
            contentsClass = reinterpret_cast<const char*>(Bytes(name));
    }
    CollectContents();
    return true;
}

// hkRootLevelContainer: hkArray of named variants {name, class name, object}.
void HkPackfileResource::CollectContents()
{
    if (contentsClass == "hkRootLevelContainer") {
        const Location data = ArrayData(contents);
        const int32_t count = ArraySize(contents);
        for (int32_t i = 0; i < count && data.Valid(); ++i) {
            const Location entry = At(data, uint32_t(i) * 12);
            Variant v;
            v.where = Pointer(At(entry, 8));
            if (!v.where.Valid())
                continue;
            v.className = ClassOf(v.where);
            if (v.className.empty()) {
                if (const char* name = String(At(entry, 4)))
                    v.className = name;
            }
            variants.push_back(v);
        }
    } else {
        variants.push_back({contentsClass, contents});
    }
}

// hkaSkeleton: m_name +0x08, m_parentIndices +0x0C, m_bones +0x18 (8-byte
// entries: name, lock translation), m_referencePose +0x24,
// m_referenceFloats +0x30, m_floatSlots +0x3C.
HkaSkeleton* HkPackfileResource::BuildSkeleton(const Location& at)
{
    if (!InSection(at, 0x44))
        return nullptr;
    if (void* known = built[at])
        return static_cast<HkaSkeleton*>(known);
    auto skeleton = std::make_unique<HkaSkeleton>();
    skeleton->name = String(At(at, 0x08));

    auto parents = std::make_unique<std::vector<int16_t>>();
    const Location parentData = ArrayData(At(at, 0x0C));
    for (int32_t i = 0, n = ArraySize(At(at, 0x0C)); i < n && parentData.Valid(); ++i)
        parents->push_back(int16_t(U16(At(parentData, uint32_t(i) * 2))));

    auto bones = std::make_unique<std::vector<HkaBone>>();
    const Location boneData = ArrayData(At(at, 0x18));
    for (int32_t i = 0, n = ArraySize(At(at, 0x18)); i < n && boneData.Valid(); ++i) {
        const Location bone = At(boneData, uint32_t(i) * 8);
        HkaBone b;
        b.name = String(bone);
        b.lockTranslation = InSection(At(bone, 4), 1) ? *Bytes(At(bone, 4)) : 0;
        bones->push_back(b);
    }

    auto pose = std::make_unique<std::vector<HkQsTransform>>();
    const Location poseData = ArrayData(At(at, 0x24));
    for (int32_t i = 0, n = ArraySize(At(at, 0x24)); i < n && poseData.Valid(); ++i)
        pose->push_back(QsTransform(At(poseData, uint32_t(i) * 0x30)));
    pose->resize(bones->size());
    parents->resize(bones->size(), int16_t(-1));

    // Float tracks: reference values (+0x30, floats) and slot names (+0x3C,
    // string pointers).
    auto floats = std::make_unique<std::vector<float>>();
    const Location floatData = ArrayData(At(at, 0x30));
    for (int32_t i = 0, n = ArraySize(At(at, 0x30)); i < n && floatData.Valid(); ++i)
        floats->push_back(F32(At(floatData, uint32_t(i) * 4)));
    auto slots = std::make_unique<std::vector<const char*>>();
    const Location slotData = ArrayData(At(at, 0x3C));
    for (int32_t i = 0, n = ArraySize(At(at, 0x3C)); i < n && slotData.Valid(); ++i) {
        const char* slot = String(At(slotData, uint32_t(i) * 4));
        slots->push_back(slot ? slot : "");
    }
    floats->resize(slots->size(), 0.0f);
    skeleton->referenceFloats = floats->data();
    skeleton->referenceFloatCount = skeleton->referenceFloatCapacity = int32_t(floats->size());
    skeleton->floatSlots = slots->data();
    skeleton->floatSlotCount = int32_t(slots->size());
    floatArrays.push_back(std::move(floats));
    slotArrays.push_back(std::move(slots));

    skeleton->parentIndices = parents->data();
    skeleton->parentCount = skeleton->parentCapacity = int32_t(parents->size());
    skeleton->bones = bones->data();
    skeleton->boneCount = skeleton->boneCapacity = int32_t(bones->size());
    skeleton->referencePose = pose->data();
    skeleton->referenceCount = int32_t(pose->size());
    parentArrays.push_back(std::move(parents));
    boneArrays.push_back(std::move(bones));
    poseArrays.push_back(std::move(pose));
    HkaSkeleton* result = skeleton.get();
    built[at] = result;
    skeletons.push_back(std::move(skeleton));
    return result;
}

// hkaAnimation: m_type +0x08, m_duration +0x0C, m_numberOfTransformTracks
// +0x10, m_annotationTracks +0x1C (16-byte tracks: name, hkArray of 8-byte
// annotations {time, text}); the derived classes' data from +0x28.
HkaAnimation* HkPackfileResource::BuildAnimation(const Location& at)
{
    if (!InSection(at, 0x28))
        return nullptr;
    if (void* known = built[at])
        return static_cast<HkaAnimation*>(known);
    auto animation = std::make_unique<HkaAnimation>();
    animation->type = I32(At(at, 0x08));
    animation->duration = F32(At(at, 0x0C));
    animation->transformTrackCount = I32(At(at, 0x10));
    animation->floatTrackCount = I32(At(at, 0x14));

    const Location trackData = ArrayData(At(at, 0x1C));
    for (int32_t i = 0, n = ArraySize(At(at, 0x1C)); i < n && trackData.Valid(); ++i) {
        const Location track = At(trackData, uint32_t(i) * 16);
        HkaAnimation::Track t;
        t.name = String(track);
        const Location annotationData = ArrayData(At(track, 4));
        for (int32_t j = 0, m = ArraySize(At(track, 4)); j < m && annotationData.Valid(); ++j) {
            const Location a = At(annotationData, uint32_t(j) * 8);
            HkaAnnotation annotation;
            annotation.time = F32(a);
            annotation.text = String(At(a, 4));
            t.annotations.push_back(annotation);
        }
        animation->tracks.push_back(std::move(t));
    }
    animation->RebuildAnnotationList();

    // m_extractedMotion +0x18: hkaDefaultAnimatedReferenceFrame, m_up +0x10,
    // m_duration +0x30, m_referenceFrameSamples +0x34.
    const Location motion = Pointer(At(at, 0x18));
    if (InSection(motion, 0x40) && ClassOf(motion) == "hkaDefaultAnimatedReferenceFrame") {
        const auto vec4 = [this](const Location& l) {
            return ape::Vec4{F32(l), F32(At(l, 4)), F32(At(l, 8)), F32(At(l, 12))};
        };
        const Location sampleData = ArrayData(At(motion, 0x34));
        const int32_t sampleCount = ArraySize(At(motion, 0x34));
        if (sampleCount > 1 && InSection(sampleData, uint32_t(sampleCount) * 16)) {
            auto frame = std::make_shared<HkaAnimation::ReferenceFrame>();
            frame->up = vec4(At(motion, 0x10));
            frame->duration = F32(At(motion, 0x30));
            for (int32_t i = 0; i < sampleCount; ++i)
                frame->samples.push_back(vec4(At(sampleData, uint32_t(i) * 16)));
            animation->referenceFrame = std::move(frame);
            animation->extractedMotion = animation->referenceFrame.get();
        }
    }

    const std::string className = ClassOf(at);
    if (className == "hkaInterleavedUncompressedAnimation") {
        // m_transforms +0x28: frame-major, transformTrackCount per frame.
        const Location data = ArrayData(At(at, 0x28));
        const int32_t count = ArraySize(At(at, 0x28));
        for (int32_t i = 0; i < count && data.Valid(); ++i)
            animation->frames.push_back(QsTransform(At(data, uint32_t(i) * 0x30)));
        if (animation->transformTrackCount > 0)
            animation->frameCount = count / animation->transformTrackCount;
        // m_floats +0x34: frame-major, floatTrackCount per frame.
        const Location floatData = ArrayData(At(at, 0x34));
        const int32_t floatCount = ArraySize(At(at, 0x34));
        for (int32_t i = 0; i < floatCount && floatData.Valid(); ++i)
            animation->floatFrames.push_back(F32(At(floatData, uint32_t(i) * 4)));
        if (animation->frameCount == 0 && animation->floatTrackCount > 0)
            animation->frameCount = floatCount / animation->floatTrackCount;
    } else if (className == "hkaSplineCompressedAnimation") {
        DecodeSplineAnimation(at, *animation);
    } else if (className == "hkaPredictiveCompressedAnimation") {
        DecodePredictiveAnimation(at, *animation);
    } else if (className == "hkaQuantizedAnimation") {
        // m_data +0x28 (bytes), kept for the registration's fix-up.
        const Location data = ArrayData(At(at, 0x28));
        const int32_t count = ArraySize(At(at, 0x28));
        if (InSection(data, uint32_t(count))) {
            animation->data.assign(Bytes(data), Bytes(data) + count);
            if (littleEndian)
                SwapQuantizedEndian(animation->data);
        }
    }
    HkaAnimation* result = animation.get();
    built[at] = result;
    animations.push_back(std::move(animation));
    return result;
}

std::vector<uint32_t> HkPackfileResource::U32Array(const Location& field) const
{
    std::vector<uint32_t> values;
    const Location data = ArrayData(field);
    const int32_t count = ArraySize(field);
    if (!InSection(data, uint32_t(count) * 4))
        return values;
    values.reserve(size_t(count));
    for (int32_t i = 0; i < count; ++i)
        values.push_back(U32(At(data, uint32_t(i) * 4)));
    return values;
}

// PC: a spline compressed clip is expanded into one key frame per original frame
// with the middleware's spline sampler (hk::anim::SplineCompressedAnimation), so
// it plays through the port's key-frame sampler. Fields: m_numFrames +0x28,
// m_numBlocks +0x2C, m_maxFramesPerBlock +0x30, m_maskAndQuantizationSize +0x34,
// m_blockDuration +0x38, m_blockInverseDuration +0x3C, m_frameDuration +0x40,
// m_blockOffsets +0x44, m_floatBlockOffsets +0x50, m_transformOffsets +0x5C,
// m_floatOffsets +0x68, m_data +0x74 (block bytes in the file's byte order).
void HkPackfileResource::DecodeSplineAnimation(const Location& at, HkaAnimation& animation) const
{
    if (!InSection(at, 0x84))
        return;
    const std::vector<uint32_t> blockOffsets = U32Array(At(at, 0x44));
    const std::vector<uint32_t> floatBlockOffsets = U32Array(At(at, 0x50));
    const std::vector<uint32_t> transformOffsets = U32Array(At(at, 0x5C));
    const std::vector<uint32_t> floatOffsets = U32Array(At(at, 0x68));
    const Location dataAt = ArrayData(At(at, 0x74));
    const int32_t dataSize = ArraySize(At(at, 0x74));
    if (blockOffsets.empty() || !InSection(dataAt, uint32_t(dataSize)))
        return;

    hk::anim::SplineCompressedAnimation spline;
    spline.m_duration = animation.duration;
    spline.m_numTransformTracks = animation.transformTrackCount;
    spline.m_numFloatTracks = animation.floatTrackCount;
    spline.m_numFrames = I32(At(at, 0x28));
    spline.m_numBlocks = I32(At(at, 0x2C));
    spline.m_maxFramesPerBlock = I32(At(at, 0x30));
    spline.m_maskAndQuantizationSize = I32(At(at, 0x34));
    spline.m_blockDuration = F32(At(at, 0x38));
    spline.m_blockInverseDuration = F32(At(at, 0x3C));
    spline.m_frameDuration = F32(At(at, 0x40));
    spline.m_blockOffsets = blockOffsets.data();
    spline.m_numBlockOffsets = int(blockOffsets.size());
    spline.m_floatBlockOffsets = floatBlockOffsets.empty() ? nullptr : floatBlockOffsets.data();
    spline.m_transformOffsets = transformOffsets.empty() ? nullptr : transformOffsets.data();
    spline.m_floatOffsets = floatOffsets.empty() ? nullptr : floatOffsets.data();
    spline.m_data = Bytes(dataAt);
    spline.m_dataSize = uint32_t(dataSize);
    spline.m_bigEndian = !littleEndian;
    if (spline.m_numFrames <= 0 || spline.m_numBlocks <= 0 || spline.m_numBlocks > int(blockOffsets.size()))
        return;

    const int32_t frames = spline.m_numFrames;
    const int32_t transforms = std::max(animation.transformTrackCount, 0);
    const int32_t floats = std::max(animation.floatTrackCount, 0);
    animation.frames.resize(size_t(frames) * size_t(transforms));
    animation.floatFrames.resize(size_t(frames) * size_t(floats));
    std::vector<hk::QsTransform> pose(static_cast<size_t>(transforms));
    for (int32_t f = 0; f < frames; ++f) {
        const float time = frames > 1 ? animation.duration * float(f) / float(frames - 1) : 0.0f;
        spline.samplePartialTracks(time, transforms, pose.data(), floats,
                                   floats ? &animation.floatFrames[size_t(f) * size_t(floats)] : nullptr);
        for (int32_t t = 0; t < transforms; ++t) {
            const hk::QsTransform& in = pose[size_t(t)];
            HkQsTransform& out = animation.frames[size_t(f) * size_t(transforms) + size_t(t)];
            out.translation = {in.translation.x, in.translation.y, in.translation.z, 0.0f};
            out.rotation = {in.rotation.vec.x, in.rotation.vec.y, in.rotation.vec.z, in.rotation.vec.w};
            out.scale = {in.scale.x, in.scale.y, in.scale.z, 0.0f};
        }
    }
    animation.frameCount = frames;
}

// PC: as with the spline clips, every frame becomes a key frame. Fields: m_compressedData
// +0x28, m_intData +0x34 (16-bit), m_intArrayOffsets +0x40, m_floatData +0x64,
// m_floatArrayOffsets +0x70, m_numBones +0x7C, m_numFloatSlots +0x80, m_numFrames +0x84,
// m_firstFloatBlockScaleAndOffsetIndex +0x88, m_skeleton +0x8C.
void HkPackfileResource::DecodePredictiveAnimation(const Location& at, HkaAnimation& animation)
{
    if (!InSection(at, 0x90))
        return;
    const Location dataAt = ArrayData(At(at, 0x28));
    const int32_t dataSize = ArraySize(At(at, 0x28));
    const Location intAt = ArrayData(At(at, 0x34));
    const int32_t intCount = ArraySize(At(at, 0x34));
    const std::vector<uint32_t> floatBits = U32Array(At(at, 0x64));
    std::vector<float> floats(floatBits.size());
    if (!floats.empty())
        std::memcpy(floats.data(), floatBits.data(), floats.size() * sizeof(float));
    if (dataSize < 0 || intCount <= 0 || !InSection(intAt, uint32_t(intCount) * 2) ||
        (dataSize > 0 && !InSection(dataAt, uint32_t(dataSize))))
        return;
    std::vector<uint16_t> ints(static_cast<size_t>(intCount));
    for (int32_t i = 0; i < intCount; ++i)
        ints[size_t(i)] = U16(At(intAt, uint32_t(i) * 2));

    hk::anim::PredictiveCompressedAnimation clip;
    clip.m_duration = animation.duration;
    clip.m_compressedData = dataSize > 0 ? Bytes(dataAt) : nullptr;
    clip.m_compressedDataSize = uint32_t(dataSize);
    clip.m_intData = ints.data();
    clip.m_intDataSize = intCount;
    clip.m_floatData = floats.data();
    clip.m_floatDataSize = int(floats.size());
    int* const intTables[] = {&clip.m_frameOffsetsBegin, &clip.m_frameOffsetsEnd,   &clip.m_animatedBitsBegin,
                              &clip.m_scaleMasksBegin,   &clip.m_dynamicBoneBegin,  &clip.m_dynamicFloatBegin,
                              &clip.m_staticBoneBegin,   &clip.m_staticFloatBegin,  &clip.m_renormalizeBegin};
    for (uint32_t i = 0; i < 9; ++i)
        *intTables[i] = I32(At(at, 0x40 + 4 * i));
    int* const floatTables[] = {&clip.m_staticValuesBegin, &clip.m_scalesBegin, &clip.m_offsetsBegin};
    for (uint32_t i = 0; i < 3; ++i)
        *floatTables[i] = I32(At(at, 0x70 + 4 * i));
    clip.m_numBones = I32(At(at, 0x7C));
    clip.m_numFloatSlots = I32(At(at, 0x80));
    clip.m_numFrames = I32(At(at, 0x84));
    clip.m_firstFloatScale = I32(At(at, 0x88));
    if (!clip.isConsistent())
        return;

    const HkaSkeleton* skeleton = BuildSkeleton(Pointer(At(at, 0x8C)));
    std::vector<hk::QsTransform> reference;
    hk::anim::PredictiveCompressedAnimation::ReferencePose pose;
    if (skeleton) {
        for (int32_t i = 0; i < skeleton->referenceCount; ++i) {
            const HkQsTransform& in = skeleton->referencePose[i];
            hk::QsTransform t;
            t.translation = {in.translation.x, in.translation.y, in.translation.z, 0.0f};
            t.rotation.vec = {in.rotation.x, in.rotation.y, in.rotation.z, in.rotation.w};
            t.scale = {in.scale.x, in.scale.y, in.scale.z, 0.0f};
            reference.push_back(t);
        }
        pose = {reference.data(), skeleton->referenceFloats, int(reference.size()), skeleton->referenceFloatCount};
    }

    // The clip itself says how many bones and slots it has.
    const int32_t transforms = clip.countAnimated(0, clip.m_numBones);
    const int32_t slots = clip.countAnimated(clip.firstFloatSlotBit(), clip.m_numFloatSlots);
    const int32_t frames = clip.m_numFrames;
    animation.transformTrackCount = transforms;
    animation.floatTrackCount = slots;
    animation.frames.resize(size_t(frames) * size_t(transforms));
    animation.floatFrames.resize(size_t(frames) * size_t(slots));
    std::vector<hk::QsTransform> sampled(static_cast<size_t>(transforms));
    for (int32_t f = 0; f < frames; ++f) {
        const float time = frames > 1 ? animation.duration * float(f) / float(frames - 1) : 0.0f;
        clip.sampleTracks(time, pose, sampled.data(),
                          slots ? &animation.floatFrames[size_t(f) * size_t(slots)] : nullptr);
        for (int32_t t = 0; t < transforms; ++t) {
            const hk::QsTransform& in = sampled[size_t(t)];
            HkQsTransform& out = animation.frames[size_t(f) * size_t(transforms) + size_t(t)];
            out.translation = {in.translation.x, in.translation.y, in.translation.z, 0.0f};
            out.rotation = {in.rotation.vec.x, in.rotation.vec.y, in.rotation.vec.z, in.rotation.vec.w};
            out.scale = {in.scale.x, in.scale.y, in.scale.z, 0.0f};
        }
    }
    animation.frameCount = frames;
}

// hkaAnimationBinding: m_originalSkeletonName +0x08, m_animation +0x0C,
// m_transformTrackToBoneIndices +0x10, m_blendHint +0x28.
HkaAnimationBinding* HkPackfileResource::BuildBinding(const Location& at)
{
    if (!InSection(at, 0x29))
        return nullptr;
    if (void* known = built[at])
        return static_cast<HkaAnimationBinding*>(known);
    auto binding = std::make_unique<HkaAnimationBinding>();
    binding->skeletonName = String(At(at, 0x08));
    binding->animation = BuildAnimation(Pointer(At(at, 0x0C)));
    const Location map = ArrayData(At(at, 0x10));
    for (int32_t i = 0, n = ArraySize(At(at, 0x10)); i < n && map.Valid(); ++i)
        binding->trackToBone.push_back(int16_t(U16(At(map, uint32_t(i) * 2))));
    // m_floatTrackToFloatSlotIndices +0x1C.
    const Location floatMap = ArrayData(At(at, 0x1C));
    for (int32_t i = 0, n = ArraySize(At(at, 0x1C)); i < n && floatMap.Valid(); ++i)
        binding->floatTrackToSlot.push_back(int16_t(U16(At(floatMap, uint32_t(i) * 2))));
    binding->blendHint = int8_t(*Bytes(At(at, 0x28)));
    HkaAnimationBinding* result = binding.get();
    built[at] = result;
    bindings.push_back(std::move(binding));
    return result;
}

// hkaAnimationContainer: m_skeletons +0x08, m_animations +0x14, m_bindings +0x20.
HkaAnimationContainer* HkPackfileResource::BuildContainer(const Location& at)
{
    if (!InSection(at, 0x2C))
        return nullptr;
    if (void* known = built[at])
        return static_cast<HkaAnimationContainer*>(known);
    auto container = std::make_unique<HkaAnimationContainer>();
    auto skeletonList = std::make_unique<std::vector<HkaSkeleton*>>();
    auto animationList = std::make_unique<std::vector<void*>>();
    auto bindingList = std::make_unique<std::vector<HkaAnimationBinding*>>();
    auto pointersOf = [&](uint32_t field, auto build, auto& out) {
        const Location data = ArrayData(At(at, field));
        for (int32_t i = 0, n = ArraySize(At(at, field)); i < n && data.Valid(); ++i)
            if (auto* object = (this->*build)(Pointer(At(data, uint32_t(i) * 4))))
                out.push_back(object);
    };
    pointersOf(0x08, &HkPackfileResource::BuildSkeleton, *skeletonList);
    pointersOf(0x14, &HkPackfileResource::BuildAnimation, *animationList);
    pointersOf(0x20, &HkPackfileResource::BuildBinding, *bindingList);
    container->skeletons = skeletonList->data();
    container->numSkeletons = int32_t(skeletonList->size());
    container->animations = animationList->data();
    container->numAnimations = int32_t(animationList->size());
    container->bindings = bindingList->data();
    container->numBindings = int32_t(bindingList->size());
    skeletonLists.push_back(std::move(skeletonList));
    animationLists.push_back(std::move(animationList));
    bindingLists.push_back(std::move(bindingList));
    HkaAnimationContainer* result = container.get();
    built[at] = result;
    containers.push_back(std::move(container));
    return result;
}

// hkaSkeletonMapper: m_mapping at +0x10 (hkaSkeletonMapperData): skeleton A
// +0x10, skeleton B +0x14, simple mappings +0x18 (0x40-byte entries: bone
// A, bone B, aFromBTransform at +0x10).
HkaSkeletonMapper* HkPackfileResource::BuildMapper(const Location& at)
{
    if (!InSection(at, 0x24))
        return nullptr;
    if (void* known = built[at])
        return static_cast<HkaSkeletonMapper*>(known);
    auto mapper = std::make_unique<HkaSkeletonMapper>();
    mapper->skeletonA = BuildSkeleton(Pointer(At(at, 0x10)));
    mapper->skeletonB = BuildSkeleton(Pointer(At(at, 0x14)));
    auto mappings = std::make_unique<std::vector<HkaSimpleMapping>>();
    const Location data = ArrayData(At(at, 0x18));
    for (int32_t i = 0, n = ArraySize(At(at, 0x18)); i < n && data.Valid(); ++i) {
        const Location entry = At(data, uint32_t(i) * 0x40);
        HkaSimpleMapping m;
        m.boneA = int16_t(U16(entry));
        m.boneB = int16_t(U16(At(entry, 2)));
        m.aFromBTransform = QsTransform(At(entry, 0x10));
        mappings->push_back(m);
    }
    mapper->simpleMappings = mappings->data();
    mapper->simpleMappingCount = int32_t(mappings->size());
    mappingArrays.push_back(std::move(mappings));
    if (InSection(at, 0x30)) {
        auto chains = std::make_unique<std::vector<HkaChainMapping>>();
        const Location chainData = ArrayData(At(at, 0x24));
        for (int32_t i = 0, n = ArraySize(At(at, 0x24)); i < n && chainData.Valid(); ++i) {
            const Location entry = At(chainData, uint32_t(i) * 0x70);
            HkaChainMapping c;
            c.startBoneA = int16_t(U16(entry));
            c.endBoneA = int16_t(U16(At(entry, 2)));
            c.startBoneB = int16_t(U16(At(entry, 4)));
            c.endBoneB = int16_t(U16(At(entry, 6)));
            c.startAFromBTransform = QsTransform(At(entry, 0x10));
            // The end's transform holds the turn between the chain directions in its
            // translation and the length scale in its scale.
            const HkQsTransform end = QsTransform(At(entry, 0x40));
            c.referenceTurn = {end.translation.x, end.translation.y, end.translation.z, F32(At(entry, 0x4C))};
            c.endAFromBRotation = end.rotation;
            c.inverseLengthA = end.scale;
            chains->push_back(c);
        }
        mapper->chainMappings = chains->data();
        mapper->chainMappingCount = int32_t(chains->size());
        chainArrays.push_back(std::move(chains));
    }
    HkaSkeletonMapper* result = mapper.get();
    built[at] = result;
    mappers.push_back(std::move(mapper));
    return result;
}

// hkRootLevelContainer::findObjectByType: the first variant of the class.
// @func 0x00802B08 hkRootLevelContainer::findObjectByType
void* HkPackfileResource::FindByClass(const char* className)
{
    for (const Variant& v : variants) {
        if (v.className != className)
            continue;
        if (v.className == "hkaAnimationContainer")
            return BuildContainer(v.where);
        if (v.className == "hkaSkeletonMapper")
            return BuildMapper(v.where);
    }
    return nullptr;
}

// hkSerializeUtil::load (0x00802E08) for binary packfiles.
void* HkLoadResource(HkStreamReader* stream)
{
    if (!stream || !stream->IsOk())
        return nullptr;
    auto resource = std::make_unique<HkPackfileResource>();
    uint8_t buffer[0x1000];
    for (;;) {
        const int got = stream->Read(buffer, int(sizeof buffer));
        if (got <= 0)
            break;
        resource->image.insert(resource->image.end(), buffer, buffer + got);
    }
    if (!resource->Parse())
        return nullptr;   // NOTE: the console reports the load error details
    return resource.release();
}

// The resource's contents as a root level container: the resource itself
// stands for it on PC.
void* HkResourceRootContainer(void* resource)
{
    auto* file = static_cast<HkPackfileResource*>(resource);
    return file && file->contentsClass == "hkRootLevelContainer" ? file : nullptr;
}

HkaAnimationContainer* HkResourceAnimationContainer(void* resource)
{
    auto* file = static_cast<HkPackfileResource*>(resource);
    if (!file || file->contentsClass != "hkaAnimationContainer")
        return nullptr;
    return file->BuildContainer(file->contents);
}

HkaAnimationContainer* HkRootFindAnimationContainer(void* root)
{
    auto* file = static_cast<HkPackfileResource*>(root);
    return file ? static_cast<HkaAnimationContainer*>(file->FindByClass("hkaAnimationContainer")) : nullptr;
}

HkaSkeletonMapper* HkRootFindSkeletonMapper(void* root)
{
    auto* file = static_cast<HkPackfileResource*>(root);
    return file ? static_cast<HkaSkeletonMapper*>(file->FindByClass("hkaSkeletonMapper")) : nullptr;
}

// -- raw object view (HavokPackfile.h) -------------------------------------

namespace {
Location ViewLocation(const HkObjectView& view, uint32_t field)
{
    return Location{view.section, view.offset + field};
}
} // namespace

const char* HkObjectView::ClassName() const
{
    if (!Valid())
        return "";
    const Section& s = file->sections[size_t(section)];
    auto it = s.classes.find(offset);
    return it == s.classes.end() ? "" : it->second.c_str();
}

uint32_t HkObjectView::U32(uint32_t field) const { return Valid() ? file->U32(ViewLocation(*this, field)) : 0; }
uint16_t HkObjectView::U16(uint32_t field) const { return Valid() ? file->U16(ViewLocation(*this, field)) : 0; }
uint8_t HkObjectView::U8(uint32_t field) const
{
    const Location at = ViewLocation(*this, field);
    return Valid() && file->InSection(at, 1) ? *file->Bytes(at) : 0;
}
float HkObjectView::F32(uint32_t field) const { return Valid() ? file->F32(ViewLocation(*this, field)) : 0.0f; }

HkObjectView HkObjectView::Pointer(uint32_t field) const
{
    if (!Valid())
        return {};
    const Location target = file->Pointer(ViewLocation(*this, field));
    if (!target.Valid())
        return {};
    return {file, target.section, target.offset};
}

const char* HkObjectView::String(uint32_t field) const
{
    if (!Valid())
        return nullptr;
    // hkStringPtr keeps an ownership flag in bit 0 of the pointer; the
    // fix-up target is the text itself.
    return file->String(ViewLocation(*this, field));
}

int32_t HkObjectView::ArraySize(uint32_t field) const
{
    return Valid() ? file->ArraySize(ViewLocation(*this, field)) : 0;
}

HkObjectView HkResourceFindObject(void* resource, const char* className)
{
    auto* file = static_cast<HkPackfileResource*>(resource);
    if (!file || !className)
        return {};
    for (const HkPackfileResource::Variant& v : file->variants) {
        if (v.className == className)
            return {file, v.where.section, v.where.offset};
    }
    return {};
}

void HkDeleteResource(void* resource)
{
    delete static_cast<HkPackfileResource*>(resource);
}

} // namespace anim
} // namespace sly
