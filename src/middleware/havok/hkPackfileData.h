// hkResource and its two packfile kinds: hkPackfileData (objects converted from a
// packfile, tracked one by one) and hkNativeResource (a packfile of the machine's own
// layout, copied and patched as a whole).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "middleware/havok/hkClass.h"
#include "middleware/havok/hkRegistries.h"

namespace hk {

// hkResource: loaded data and the objects in it.
class Resource {
public:
    struct Import {
        const char* name;
        void** location;   // the pointer to fill in with the object of that name
    };
    struct Export {
        const char* name;
        void* data;
    };

    virtual ~Resource() = default;
    virtual const char* getName() const = 0;
    // Runs the cleanup function of every object; the memory stays until destruction.
    virtual void callDestructors() {}
    virtual void getImportsExports(std::vector<Import>& importsOut, std::vector<Export>& exportsOut) const = 0;
    // The root object, or null when it is not a `typeName` (a null name accepts any).
    virtual void* getContentsPointer(const char* typeName, const TypeInfoRegistry* typeRegistry) = 0;
    virtual const char* getContentsTypeName() const = 0;
};

// Runs the function of a class's hk.PostFinish attribute on a loaded object.
void callPostFinish(const Class& klass, void* object);

class PackfileData : public Resource {
public:
    // Without a registry the built-in one describes the objects.
    explicit PackfileData(DefaultClassNameRegistry* classRegistry = nullptr);
    ~PackfileData() override;
    PackfileData(const PackfileData&) = delete;
    PackfileData& operator=(const PackfileData&) = delete;

    // What the converting loader records while it builds the objects. Class names must
    // outlive the resource.
    void setName(std::string name) { m_name = std::move(name); }
    void setContents(void* topLevelObject) { m_topLevelObject = topLevelObject; }
    void trackObject(void* object, const char* className);
    void* allocateChunk(std::size_t bytes);   // zeroed
    void addImport(const char* name, void** location) { m_imports.push_back({name, location}); }
    void addExport(const char* name, void* data) { m_exports.push_back({name, data}); }
    void addPostFinishObject(void* object, const Class& klass) { m_postFinishObjects.push_back({object, &klass}); }
    // Whether the resource cleans its objects up (cleared when someone else owns them).
    void setDestructContents(bool enabled) { m_destructContents = enabled; }

    const char* getName() const override { return m_name.c_str(); }
    void callDestructors() override;
    void getImportsExports(std::vector<Import>& importsOut, std::vector<Export>& exportsOut) const override;
    void* getContentsPointer(const char* typeName, const TypeInfoRegistry* typeRegistry) override;
    const char* getContentsTypeName() const override;

private:
    struct PostFinishObject {
        void* object;
        const Class* klass;
    };

    void* m_topLevelObject = nullptr;                    // +0x08
    std::string m_name;                                  // +0x0C
    PointerMap64 m_trackedObjects;                       // +0x10 (object -> class name)
    CachedStringMap m_trackedTypeInfo;                   // +0x1C (class name -> TypeInfo of finished objects)
    DefaultClassNameRegistry* m_classRegistry = nullptr; // +0x2C (referenced)
    bool m_destructContents = true;                      // +0x30
    std::vector<std::vector<std::max_align_t>> m_chunks; // +0x34 / +0x40 (memory of the objects)
    std::vector<Export> m_exports;                       // +0x4C
    std::vector<Import> m_imports;                       // +0x58
    std::vector<PostFinishObject> m_postFinishObjects;   // +0x64
};

// The packfile header and section table as stored.
struct PackfileHeader {
    static constexpr std::uint32_t kMagic0 = 0x57E0E057, kMagic1 = 0x10C0C010;
    std::uint32_t magic[2];
    std::int32_t userTag;
    std::int32_t fileVersion;
    std::uint8_t layoutRules[4];
    std::int32_t numSections;
    std::int32_t contentsSectionIndex;
    std::int32_t contentsSectionOffset;
    std::int32_t contentsClassNameSectionIndex;
    std::int32_t contentsClassNameSectionOffset;
    char contentsVersion[16];
    std::int32_t flags;
    std::int32_t pad;
};
static_assert(sizeof(PackfileHeader) == 0x40);

// Offsets are from the section's data start; each table ends where the next begins.
struct PackfileSectionHeader {
    char sectionTag[19];
    char nullByte;
    std::int32_t absoluteDataStart;
    std::int32_t localFixupsOffset;     // also the size of the data
    std::int32_t globalFixupsOffset;
    std::int32_t virtualFixupsOffset;
    std::int32_t exportsOffset;
    std::int32_t importsOffset;
    std::int32_t endOffset;

    // Reads the export / import table of the section, whose data (with the tables behind
    // it) is at `sectionData`.
    void getExports(std::uint8_t* sectionData, std::vector<Resource::Export>& out) const;
    void getImports(std::uint8_t* sectionData, std::vector<Resource::Import>& out) const;
};
static_assert(sizeof(PackfileSectionHeader) == 0x30);

class NativeResource : public Resource {
public:
    // Copies a packfile written with the machine's own layout and patches its pointers.
    // Every object is finished through `typeRegistry` (null: the built-in one). Returns
    // null when `bytes` do not hold such a packfile.
    static NativeResource* load(const void* bytes, std::size_t size, const TypeInfoRegistry* typeRegistry);
    ~NativeResource() override;

    // @func 0x008498F8 (anonymous namespace)::hkNativeResource::getName
    const char* getName() const override { return "hkNativeResource"; }
    void callDestructors() override;
    void getImportsExports(std::vector<Import>& importsOut, std::vector<Export>& exportsOut) const override;
    void* getContentsPointer(const char* typeName, const TypeInfoRegistry* typeRegistry) override;
    const char* getContentsTypeName() const override { return m_contentsTypeName; }

private:
    struct FinishedObject {
        const TypeInfo* typeInfo;
        void* object;
    };
    struct LoadedObject {
        void* object;
        const char* className;
    };
    struct Section {
        PackfileSectionHeader header;   // offsets relative to `data`
        std::uint8_t* data;
    };

    NativeResource() = default;
    bool copySections(const std::uint8_t* bytes, std::size_t size);
    void finishObjects(const TypeInfoRegistry& typeRegistry);

    std::vector<std::max_align_t> m_memory;      // +0x08 (one block: header, sections)
    std::vector<Section> m_sections;
    std::vector<LoadedObject> m_objects;
    std::vector<FinishedObject> m_finished;
    void* m_contents = nullptr;                  // +0x14
    const char* m_contentsTypeName = nullptr;    // +0x18
};

} // namespace hk
