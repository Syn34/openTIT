// hkSerializeUtil; see hkSerializeUtil.h.
#include "middleware/havok/hkSerializeUtil.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "middleware/havok/hkBinaryTagfileReader.h"
#include "middleware/havok/hkDataObjectToNative.h"
#include "middleware/havok/hkMoreVirtuals.h"
#include "middleware/havok/hkVersionPatchManager.h"
#include "middleware/havok/hkXmlTagfileReader.h"

namespace hk::SerializeUtil {

namespace {

constexpr std::uint32_t kTagfileMagic0 = 0xCAB00D1E, kTagfileMagic1 = 0xD011FACE;
constexpr int kXmlProbeSize = 0x80;   // the root element is looked for in this many bytes
constexpr char kClassNamesSection[] = "__classnames__";

void report(SerializeErrorDetails* errorOut, SerializeErrorDetails::Id id, const char* message)
{
    if (!errorOut)
        return;
    errorOut->id = id;
    errorOut->defaultMessage = message;
}

std::uint32_t byteSwapped(std::uint32_t v)
{
    return v << 24 | (v & 0xFF00) << 8 | (v >> 8 & 0xFF00) | v >> 24;
}

// The value of `name="..."` in an XML start tag; false when there is none.
bool findAttribute(const std::string& tag, const char* name, std::string& valueOut)
{
    std::size_t at = tag.find(name);
    if (at == std::string::npos)
        return false;
    at = tag.find_first_not_of(' ', at + std::strlen(name));
    if (at == std::string::npos || tag[at] != '=')
        return false;
    at = tag.find_first_not_of(' ', at + 1);
    if (at == std::string::npos || tag[at] != '"')
        return false;
    const std::size_t end = tag.find('"', ++at);
    if (end == std::string::npos)
        return false;
    valueOut = tag.substr(at, end - at);
    return true;
}

// The oldest XML packfiles do not say which SDK wrote them, only their format version.
void readXmlPackfileVersion(const std::string& text, FormatDetails& details)
{
    std::string value;
    if (!findAttribute(text, "classversion", value)) {
        details.contentsVersion = "Havok-3.0.0";
        return;
    }
    constexpr int kOldestVersion = 1, kNewestVersion = 9;
    details.version = std::atoi(value.c_str());
    if (details.version == kOldestVersion)
        details.contentsVersion = "Havok-3.0.0";
    else if (details.version < kOldestVersion || details.version > kNewestVersion)
        details.contentsVersion = "error";
    else
        details.contentsVersion = findAttribute(text, "contentsversion", value) ? value : "Havok-3.1.0";
}

// Whether every class a packfile was written with is still the same here: its class name
// section lists {signature, 9, name} records, closed by a 0xFF name.
bool hasCurrentClasses(const std::uint8_t* bytes, std::size_t size, const DefaultClassNameRegistry& registry)
{
    PackfileHeader header;
    if (size < sizeof header)
        return false;
    std::memcpy(&header, bytes, sizeof header);
    for (int i = 0; i < header.numSections; ++i) {
        const std::size_t at = sizeof header + std::size_t(i) * sizeof(PackfileSectionHeader);
        PackfileSectionHeader section;
        if (at + sizeof section > size)
            return false;
        std::memcpy(&section, bytes + at, sizeof section);
        if (std::strncmp(section.sectionTag, kClassNamesSection, sizeof section.sectionTag) != 0)
            continue;

        constexpr int kRecordHeader = 5;   // signature and separator
        constexpr std::uint8_t kSeparator = 9, kEnd = 0xFF;
        const int dataSize = section.localFixupsOffset;
        if (section.absoluteDataStart < 0 || dataSize < 0 ||
            std::size_t(section.absoluteDataStart) + std::size_t(dataSize) > size)
            return false;
        const std::uint8_t* data = bytes + section.absoluteDataStart;
        for (int offset = 0; dataSize - offset > kRecordHeader + 1;) {
            const std::uint8_t* record = data + offset;
            if (record[kRecordHeader] == kEnd)
                return true;
            std::uint32_t signature;
            std::memcpy(&signature, record, sizeof signature);
            const char* name = reinterpret_cast<const char*>(record + kRecordHeader);
            const auto* end = static_cast<const char*>(
                std::memchr(name, 0, std::size_t(dataSize - offset - kRecordHeader)));
            if (record[4] != kSeparator || !end)
                return false;
            const Class* klass = registry.getClassByName(name);
            if (!klass || klass->getSignature() != signature)
                return false;
            offset += kRecordHeader + int(end - name) + 1;
        }
        return true;
    }
    return false;
}

Resource* loadPackfile(const std::uint8_t* bytes, int size, const FormatDetails& details,
                       const DefaultClassNameRegistry& classes, const TypeInfoRegistry* types,
                       SerializeErrorDetails* errorOut, unsigned flags)
{
    if (details.type == FormatType::PackfileBinary) {
        if (std::memcmp(&details.layoutRules, &HostLayoutRules, sizeof(LayoutRules)) != 0) {
            report(errorOut, SerializeErrorDetails::WrongPlatform, "Wrong platform for packfile");
            return nullptr;
        }
        if (details.contentsVersion.empty() || details.contentsVersion == more::getCurrentVersion()) {
            if (hasCurrentClasses(bytes, std::size_t(size), classes))
                return NativeResource::load(bytes, std::size_t(size), types);
            if (flags & LoadOptions::FailIfVersioning) {
                report(errorOut, SerializeErrorDetails::VersioningFailed, "Class signatures not up to date.");
                return nullptr;
            }
        }
    }
    // Everything else needs the deprecated converters, which are not part of the game.
    MemoryStreamReader reader(bytes, size, MemoryStreamReader::MemoryType::DontTake);
    return static_cast<Resource*>(SerializeDeprecated::getInstance().loadOldPackfile(&reader, &details, errorOut));
}

// A tagfile is read into a data world, brought up to date there and then converted.
Resource* loadTagfile(const std::uint8_t* bytes, int size, FormatType type, const DefaultClassNameRegistry& classes,
                      SerializeErrorDetails* errorOut, unsigned flags)
{
    MemoryStreamReader reader(bytes, size, MemoryStreamReader::MemoryType::DontTake);
    data::WorldDict world;
    data::ObjectDict* contents = type == FormatType::TagfileBinary ? BinaryTagfileReader::read(&reader, world)
                                                                   : XmlTagfileReader::read(&reader, world);

    VersionPatchManager& patches = versionPatchManager();
    if (!patches.recomputePatchDependencies() || !patches.applyPatches(world, &classes)) {
        report(errorOut, SerializeErrorDetails::VersioningFailed,
               "Patching to latest version failed. Have you registered the necessary patches? e.g. "
               "hkFeature_serializeRegisterKeycodePatches() See the hkError output for more details");
        if (!(flags & LoadOptions::IgnoreFailedVersioning))
            return nullptr;
    }
    return DataObjectToNative(classes).toObject(contents, true);
}

} // namespace

VersionPatchManager& versionPatchManager()
{
    static const std::unique_ptr<VersionPatchManager> instance(VersionPatchManager::create());
    return *instance;
}

FormatDetails detectFormat(const void* bytes, int size)
{
    FormatDetails details;
    const auto* start = static_cast<const std::uint8_t*>(bytes);
    std::uint32_t magic[2] = {};
    if (size >= int(sizeof magic))
        std::memcpy(magic, start, sizeof magic);
    if ((magic[0] == kTagfileMagic0 && magic[1] == kTagfileMagic1) ||
        (byteSwapped(magic[0]) == kTagfileMagic0 && byteSwapped(magic[1]) == kTagfileMagic1)) {
        details.type = FormatType::TagfileBinary;
        return details;
    }
    if (size >= int(sizeof(PackfileHeader)) && magic[0] == PackfileHeader::kMagic0 &&
        magic[1] == PackfileHeader::kMagic1) {
        PackfileHeader header;
        std::memcpy(&header, start, sizeof header);
        details.type = FormatType::PackfileBinary;
        details.version = header.fileVersion;
        header.contentsVersion[sizeof header.contentsVersion - 1] = '\0';
        details.contentsVersion = header.contentsVersion;
        std::memcpy(&details.layoutRules, header.layoutRules, sizeof details.layoutRules);
        return details;
    }

    const std::string text(reinterpret_cast<const char*>(start), std::size_t(std::clamp(size, 0, kXmlProbeSize)));
    const auto contains = [&text](const char* what) { return text.find(what) != std::string::npos; };
    if (contains("<hkpackfile ") || contains("<hkpackfile>")) {
        details.type = FormatType::PackfileXml;
        readXmlPackfileVersion(text.substr(text.find("<hkpackfile")), details);
    } else if (contains("<hktagfile ") || contains("<hktagfile>")) {
        details.type = FormatType::TagfileXml;
    }
    return details;
}

// @func 0x00804570 hkSerializeUtil::load (from memory)
Resource* load(const void* bytes, int size, SerializeErrorDetails* errorOut, const LoadOptions& options)
{
    if (errorOut)
        errorOut->id = SerializeErrorDetails::None;
    if (!bytes) {
        report(errorOut, SerializeErrorDetails::ReadFailed, "Stream pointer is null");
        return nullptr;
    }
    const DefaultClassNameRegistry* classes =
        options.classNameRegistry ? options.classNameRegistry : DefaultBuiltinTypeRegistry::s_classNameRegistry;
    const TypeInfoRegistry* types =
        options.typeInfoRegistry ? options.typeInfoRegistry : DefaultBuiltinTypeRegistry::s_typeInfoRegistry;

    const auto* start = static_cast<const std::uint8_t*>(bytes);
    const FormatDetails details = detectFormat(bytes, size);
    switch (details.type) {
    case FormatType::PackfileBinary:
    case FormatType::PackfileXml:
        return loadPackfile(start, size, details, *classes, types, errorOut, options.flags);
    case FormatType::TagfileBinary:
    case FormatType::TagfileXml:
        return loadTagfile(start, size, details.type, *classes, errorOut, options.flags);
    default:
        report(errorOut, SerializeErrorDetails::UnsupportedFormat, "Unable to detect format from stream");
        return nullptr;
    }
}

// NOTE: the console peeks at the stream's first bytes through a mark and lets each reader
// continue from there; reading everything first works for streams without marks as well.
// @func 0x00802E08 hkSerializeUtil::load (from a stream)
Resource* load(StreamReader* stream, SerializeErrorDetails* errorOut, const LoadOptions& options)
{
    if (!stream) {
        report(errorOut, SerializeErrorDetails::ReadFailed, "Stream pointer is null");
        return nullptr;
    }
    if (!stream->isOk()) {
        report(errorOut, SerializeErrorDetails::ReadFailed, "Stream is not ok");
        return nullptr;
    }
    constexpr std::size_t kReadSize = 0x4000;
    std::vector<std::uint8_t> bytes;
    for (int got = 1; got > 0;) {
        const std::size_t size = bytes.size();
        bytes.resize(size + kReadSize);
        got = stream->read(bytes.data() + size, int(kReadSize));
        bytes.resize(size + std::size_t(std::max(got, 0)));
    }
    return load(bytes.data(), int(bytes.size()), errorOut, options);
}

} // namespace hk::SerializeUtil
