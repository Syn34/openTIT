// hkXmlTagfileReader: reads an XML tagfile into a data world.
//
//   <hktagfile version="1">
//     <class name="Bone" version="0" parent="Base">
//       <member name="weights" type="real" array="true"/>      byte int real string
//       <member name="parent" type="ref" class="Bone"/>        ref struct vecN void
//     </class>
//     <object id="#0001" type="Bone">
//       <array name="weights" size="2">0.5 x3f000000</array>
//       <ref name="parent">#0002</ref>
//     </object>
//   </hktagfile>
//
// Objects may refer to others that come later. The last object is the file's contents.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "middleware/havok/hkDataDict.h"
#include "middleware/havok/hkXmlParser.h"

namespace hk {

class XmlTagfileReader {
public:
    // Adds the classes and objects of the file to `world`. Returns the contents object
    // (owned by the world), or null when the file is not a well-formed tagfile.
    static data::ObjectDict* read(StreamReader* stream, data::WorldDict& world);

private:
    // Where a value goes: a member of an object or an element of an array.
    struct Target {
        data::ObjectImpl* object = nullptr;
        const data::MemberDecl* member = nullptr;
        data::ArrayImpl* array = nullptr;
        int index = 0;

        void set(std::int64_t value) const;
        void set(float value) const;
        void set(const char* value) const;
        void set(data::ObjectImpl* value) const;
        void setVec(const float* values, int count) const;
    };
    // An object id: the object once it was read, and who refers to it.
    struct ObjectId {
        data::ObjectImpl* object = nullptr;
        std::vector<Target> references;
    };
    using Type = data::Type;

    XmlTagfileReader(StreamReader* stream, data::WorldDict& world) : m_parser(stream), m_world(world) {}
    ~XmlTagfileReader();
    XmlTagfileReader(const XmlTagfileReader&) = delete;
    XmlTagfileReader& operator=(const XmlTagfileReader&) = delete;

    data::ObjectDict* readFile();
    bool readClass();
    const Type* readMemberType();
    data::ObjectDict* readObject(const data::ClassDict* cls);
    // The members of an object up to and including its end tag.
    bool readMembers(data::ObjectImpl& object, const data::ClassDict& cls);
    bool readMember(data::ObjectImpl& object, const data::MemberDecl* member, const data::MemberInfo& info);
    bool readElements(data::ArrayImpl& array, const Type* elementType, int count);
    // One value in its own element: <int>3</int>, <ref>#0001</ref>, <vec4>...</vec4>
    bool readValue(const Type* type, const Target& target);
    bool readVec(int count, const Target& target);
    bool readStringValue(const Target& target);
    bool readReference(const Target& target);
    bool resolveReferences();

    // The type of the next node that is not white space.
    XmlParser::NodeType skipWhitespace();
    // The next word of text.
    bool readWord(SubString& out);
    bool isElement(const char* name) const;
    // Goes into the element the parser is at / past its end tag, which must match.
    void enterElement();
    bool leaveElement();
    // An attribute without its quotes; false when absent or empty.
    bool getAttribute(const char* name, std::string& out) const;
    static std::string toString(const SubString& text);

    XmlParser m_parser;
    data::WorldDict& m_world;                       // +0x78
    std::vector<std::string> m_openElements;        // +0xA8
    std::map<std::string, ObjectId> m_objectsById;  // +0xB4
    std::vector<data::ObjectImpl*> m_heldObjects;   // +0xC4 (struct elements with pending references)
};

} // namespace hk
