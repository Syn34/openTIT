// hkBinaryTagfileReader: reads a binary tagfile (versions 1 to 3) into a data world.
//
// The file is two magic words and then tagged items; numbers are little-endian. Most
// integers are packed: the first byte holds the sign (bit 0), six bits and a "more"
// flag (bit 7), further bytes seven bits each. A string is its packed length and its
// characters the first time; later uses are minus its index among the strings so far.
//   1 file info    packed version
//   2 class        name, version, parent class index, members (name, legacy type)
//   3 object       class index, one bit per member that is stored, the values
//   4 object       the same, and it can be referred to by its index
//   5 / 6          a reference to a remembered object / null (version 1)
//   7 end
// From version 2 on every object is a top level item and pointers are object indices
// (1 is the contents); version 1 nests the objects inside each other.
#pragma once
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "middleware/havok/hkDataDict.h"
#include "middleware/havok/hkOstream.h"

namespace hk {

class BinaryTagfileReader {
public:
    static constexpr std::uint32_t kMagic0 = 0xCAB00D1E;
    static constexpr std::uint32_t kMagic1 = 0xD011FACE;

    // Adds the classes and objects of the file to `world`. Returns the contents object
    // (owned by the world), or null when the file has none or is not a valid tagfile.
    static data::ObjectDict* read(StreamReader* stream, data::WorldDict& world);

private:
    enum Tag {
        kTagEndOfStream = -1, kTagFileInfo = 1, kTagClass = 2, kTagObject = 3, kTagRememberedObject = 4,
        kTagBackReference = 5, kTagNull = 6, kTagEndOfFile = 7
    };
    using Type = data::Type;
    // A pointer to an object that has not been read yet.
    struct Reference {
        data::ObjectImpl* object;
        const data::MemberDecl* member;
        data::ArrayImpl* array;
        int index;
    };

    static constexpr int kNumVersion1Strings = 0x6D8;
    static const char* const kVersion1Strings[kNumVersion1Strings];

    BinaryTagfileReader(StreamReader* stream, data::WorldDict& world) : m_archive(stream, false), m_world(world) {}

    data::ObjectDict* readFile();
    bool readFileInfo();
    bool readClass();
    // The object after `tag` (version 1: any object, reference or null). `ok` is cleared
    // on errors, since null is a valid object.
    data::ObjectDict* readObject(int tag, bool& ok);
    // The stored members of an object whose class is known.
    bool readMembers(data::ObjectImpl& object, const data::ClassDict& cls);
    bool readMember(data::ObjectImpl& object, const data::ClassDict& cls, int memberIndex);
    // `count` elements into an array that already has that size.
    bool readArray(data::ArrayImpl& array, const Type* elementType, int count);
    bool readStructArray(data::ArrayImpl& array, int count);
    // A pointer value, stored once its object is known.
    bool readReference(const Reference& to);
    static void store(const Reference& to, data::ObjectImpl* object);
    void rememberObject(data::ObjectDict* object);

    // Failure of any read clears m_ok; the values are then 0.
    int readInt() { return int(readInt64()); }
    std::int64_t readInt64();
    int readCount();
    float readReal();
    void readRaw(void* to, int numBytes);
    std::string_view readString(bool& isNull);
    std::vector<bool> readBitField(int numBits);
    const data::ClassDict* readClassIndex();

    IArchive m_archive;                              // +0x04
    data::WorldDict& m_world;                        // +0x14
    bool m_ok = true;
    int m_version = 0;                               // +0x00
    std::vector<const data::ClassDict*> m_classes{nullptr};   // +0x1C (0: no class)
    // The first two are the empty string and null.
    std::vector<std::string> m_strings{"", ""};      // +0x28
    std::vector<data::ObjectDict*> m_objects;        // +0x38 (remembered ones)
    std::multimap<int, Reference> m_pending;         // +0x44 (object index -> who waits for it; arrays are held)

public:
    ~BinaryTagfileReader();
    BinaryTagfileReader(const BinaryTagfileReader&) = delete;
    BinaryTagfileReader& operator=(const BinaryTagfileReader&) = delete;
};

} // namespace hk
