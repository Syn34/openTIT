// hkXmlTagfileReader; see hkXmlTagfileReader.h.
#include "middleware/havok/hkXmlTagfileReader.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "middleware/havok/hkStringBuf.h"

namespace hk {

namespace {

using TM = TypeManager;
constexpr const char* kNullId = "#0000";

bool equals(const SubString& text, const char* other)
{
    const std::size_t length = std::strlen(other);
    return std::size_t(text.length()) == length && std::memcmp(text.start, other, length) == 0;
}

// Real tuples of these sizes are written as one <vecN> element.
bool isVec(const data::Type* type)
{
    if (type->subType != TM::Tuple || type->parent->subType != TM::Real)
        return false;
    const int size = type->getTupleSize();
    return size == 4 || size == 8 || size == 12 || size == 16;
}

} // namespace

// ---------------------------------------------------------------------------
// Value targets

void XmlTagfileReader::Target::set(std::int64_t value) const
{
    array ? array->setInt64(index, value) : object->setInt64(member, value);
}
void XmlTagfileReader::Target::set(float value) const
{
    array ? array->setReal(index, value) : object->setReal(member, value);
}
void XmlTagfileReader::Target::set(const char* value) const
{
    array ? array->setString(index, value) : object->setString(member, value);
}
void XmlTagfileReader::Target::set(data::ObjectImpl* value) const
{
    array ? array->setObject(index, value) : object->setObject(member, value);
}
void XmlTagfileReader::Target::setVec(const float* values, int count) const
{
    array ? array->setVec(index, values) : object->setVec(member, values, count);
}

// ---------------------------------------------------------------------------
// Element bookkeeping

XmlTagfileReader::~XmlTagfileReader()
{
    for (data::ObjectImpl* object : m_heldObjects)
        object->removeReference();
}

// NOTE: the console interns these texts in a pool that lives as long as the reader.
// @func 0x0083DBB8 hkXmlTagfileReader intern text
std::string XmlTagfileReader::toString(const SubString& text) { return std::string(text.start, text.end); }

XmlParser::NodeType XmlTagfileReader::skipWhitespace()
{
    XmlParser::NodeType type = m_parser.lastNodeType();
    while (type == XmlParser::kWhitespace)
        type = m_parser.next();
    return type;
}

bool XmlTagfileReader::readWord(SubString& out)
{
    if (skipWhitespace() != XmlParser::kCharacters)
        return false;
    out = m_parser.getText();
    return true;
}

bool XmlTagfileReader::isElement(const char* name) const { return equals(m_parser.getName(), name); }

// @func 0x0083E4E8 hkXmlTagfileReader enterElement
void XmlTagfileReader::enterElement()
{
    m_openElements.push_back(toString(m_parser.getName()));
    m_parser.next();
}

// @func 0x0083E268 hkXmlTagfileReader leaveElement
bool XmlTagfileReader::leaveElement()
{
    if (skipWhitespace() != XmlParser::kEndElement || m_openElements.empty() ||
        toString(m_parser.getName()) != m_openElements.back())
        return false;
    m_openElements.pop_back();
    m_parser.next();
    return true;
}

bool XmlTagfileReader::getAttribute(const char* name, std::string& out) const
{
    SubString text;
    if (m_parser.getAttribute(name, text) != 0 || text.length() < 2 || text.start[0] != '"' ||
        text.end[-1] != '"')
        return false;
    out.assign(text.start + 1, text.end - 1);
    return !out.empty();
}

// ---------------------------------------------------------------------------
// Values

bool XmlTagfileReader::readVec(int count, const Target& target)
{
    if (skipWhitespace() != XmlParser::kStartElement)
        return false;
    enterElement();
    std::vector<float> values(std::size_t(count), 0.0f);
    for (float& value : values) {
        SubString word;
        if (!readWord(word) || parseXmlFloat(word, value) != 0)
            return false;
        m_parser.next();
    }
    if (!leaveElement())
        return false;
    target.setVec(values.data(), count);
    return true;
}

bool XmlTagfileReader::readStringValue(const Target& target)
{
    if (isElement("null")) {
        m_parser.next();
        target.set(static_cast<const char*>(nullptr));
        return true;
    }
    if (!isElement("string"))
        return false;
    if (m_parser.lastNodeType() == XmlParser::kEmptyElement) {
        m_parser.next();
        target.set("");
        return true;
    }
    if (m_parser.lastNodeType() != XmlParser::kStartElement)
        return false;
    enterElement();
    std::string text; // white space included
    while (m_parser.lastNodeType() == XmlParser::kCharacters || m_parser.lastNodeType() == XmlParser::kWhitespace) {
        text += toString(m_parser.getText());
        m_parser.next();
    }
    const SubString raw{text.data(), text.data() + text.size()};
    if (containsXmlEntity(raw)) {
        StringBuf decoded;
        decodeXmlEntities(raw, decoded);
        text = decoded.cString();
    }
    if (!leaveElement())
        return false;
    target.set(text.c_str());
    return true;
}

bool XmlTagfileReader::readReference(const Target& target)
{
    if (m_parser.lastNodeType() == XmlParser::kEmptyElement && isElement("null")) {
        m_parser.next();
        target.set(static_cast<data::ObjectImpl*>(nullptr));
        return true;
    }
    if (m_parser.lastNodeType() != XmlParser::kStartElement || !isElement("ref"))
        return false;
    enterElement();
    SubString word;
    if (!readWord(word))
        return false;
    const std::string id = toString(word);
    if (id == kNullId)
        target.set(static_cast<data::ObjectImpl*>(nullptr));
    else
        m_objectsById[id].references.push_back(target);
    m_parser.next();
    return leaveElement();
}

bool XmlTagfileReader::readValue(const Type* type, const Target& target)
{
    skipWhitespace();
    switch (type->subType) {
    case TM::Byte:
    case TM::Int:
    case TM::Real: {
        const char* name = type->subType == TM::Byte ? "byte" : type->subType == TM::Int ? "int" : "real";
        if (m_parser.lastNodeType() != XmlParser::kStartElement || !isElement(name))
            return false;
        enterElement();
        SubString word;
        if (!readWord(word))
            return false;
        if (type->subType == TM::Real) {
            float value;
            if (parseXmlFloat(word, value) != 0)
                return false;
            target.set(value);
        } else {
            long long value;
            if (parseInt64(word, value) != 0)
                return false;
            target.set(std::int64_t(value));
        }
        m_parser.next();
        return leaveElement();
    }
    case TM::CString:
        return readStringValue(target);
    case TM::Pointer:
        return readReference(target);
    case TM::Tuple:
        return isVec(type) && readVec(type->getTupleSize(), target);
    case TM::Class: {
        // An embedded object: created on its own, then stored.
        const data::ClassDict* cls = m_world.findClass(type->getTypeName());
        data::ObjectDict* object = cls ? readObject(cls) : nullptr;
        if (!object)
            return false;
        target.set(object);
        return true;
    }
    default:
        return false;
    }
}

// Numbers may stand bare, separated by white space, or each in its own element.
bool XmlTagfileReader::readElements(data::ArrayImpl& array, const Type* elementType, int count)
{
    const auto subType = elementType->subType;
    for (int i = 0; i < count; ++i) {
        Target target;
        target.array = &array;
        target.index = i;
        const XmlParser::NodeType node = skipWhitespace();
        if (subType == TM::Class) {
            data::ObjectImpl* element = array.asObject(i);
            if (!element || node != XmlParser::kStartElement)
                return false;
            // References inside it are filled in at the end of the file.
            element->addReference();
            m_heldObjects.push_back(element);
            enterElement();
            if (!readMembers(*element, *array.getClass()))
                return false;
        } else if (node == XmlParser::kCharacters && subType == TM::Real) {
            float value;
            if (parseXmlFloat(m_parser.getText(), value) != 0)
                return false;
            target.set(value);
            m_parser.next();
        } else if (node == XmlParser::kCharacters && (subType == TM::Int || subType == TM::Byte)) {
            long long value;
            if (parseInt64(m_parser.getText(), value) != 0)
                return false;
            target.set(std::int64_t(value));
            m_parser.next();
        } else if (!readValue(elementType, target)) {
            return false;
        }
    }
    return true;
}

// @func 0x0083E740 hkXmlTagfileReader readValue (recursive)
bool XmlTagfileReader::readMember(data::ObjectImpl& object, const data::MemberDecl* member,
                                  const data::MemberInfo& info)
{
    const Type* type = info.type;
    const bool isTuple = type->subType == TM::Tuple && !isVec(type);
    if (type->subType != TM::Array && !isTuple) {
        Target target;
        target.object = &object;
        target.member = member;
        return readValue(type, target);
    }

    int size = 0;
    if (isTuple) {
        size = type->getTupleSize();
        int written = size;
        if (m_parser.hasAttribute("size") &&
            (m_parser.getIntAttribute("size", written) != 0 || written != size))
            return false;
        if (m_parser.lastNodeType() != XmlParser::kStartElement || !isElement("tuple"))
            return false;
    } else if (m_parser.getIntAttribute("size", size) != 0 || size < 0) {
        return false;
    }
    data::ArrayImpl* array = m_world.newArray(object, member, info);
    if (!array)
        return false;
    array->setSize(size);
    if (!isTuple && m_parser.lastNodeType() == XmlParser::kEmptyElement) {
        // NOTE: the console wants an end tag even for an empty array.
        m_parser.next();
        return size == 0;
    }
    enterElement();
    return readElements(*array, type->parent, size) && leaveElement();
}

bool XmlTagfileReader::readMembers(data::ObjectImpl& object, const data::ClassDict& cls)
{
    while (true) {
        const XmlParser::NodeType node = skipWhitespace();
        if (node != XmlParser::kStartElement && node != XmlParser::kEmptyElement)
            return leaveElement();
        std::string name;
        if (!getAttribute("name", name))
            return false;
        const int index = cls.getMemberIndexByName(name.c_str());
        if (index < 0)
            return false;
        data::MemberInfo info;
        cls.getMemberInfo(index, info);
        if (!readMember(object, cls.getMemberHandle(index), info))
            return false;
    }
}

// ---------------------------------------------------------------------------
// Objects and classes

data::ObjectDict* XmlTagfileReader::readObject(const data::ClassDict* cls)
{
    std::string id;
    getAttribute("id", id);
    data::ObjectDict* object = m_world.newObject(cls, false);
    if (m_parser.lastNodeType() == XmlParser::kEmptyElement) {
        m_parser.next();
    } else {
        enterElement();
        if (!readMembers(*object, *cls))
            return nullptr;
    }
    if (!id.empty()) {
        ObjectId& entry = m_objectsById[id];
        if (entry.object)
            return nullptr; // two objects with one id
        entry.object = object;
    }
    return object;
}

const data::Type* XmlTagfileReader::readMemberType()
{
    std::string type;
    std::string className;
    if (!getAttribute("type", type))
        return nullptr;
    const bool hasClass = getAttribute("class", className);
    TM& types = m_world.typeManager();

    const Type* result = nullptr;
    if (type == "byte")
        result = types.getSubType(TM::Byte);
    else if (type == "int")
        result = types.getSubType(TM::Int);
    else if (type == "real")
        result = types.getSubType(TM::Real);
    else if (type == "string")
        result = types.getSubType(TM::CString);
    else if (type == "void")
        result = types.getSubType(TM::Void);
    else if (type == "ref")
        result = types.getType(TM::LEGACY_OBJECT, hasClass ? className.c_str() : nullptr, 0);
    else if (type == "struct")
        result = types.getType(TM::LEGACY_STRUCT, hasClass ? className.c_str() : nullptr, 0);
    else if (type.compare(0, 3, "vec") == 0 && type.find_first_not_of("0123456789", 3) == std::string::npos)
        result = types.makeTuple(types.getSubType(TM::Real), std::atoi(type.c_str() + 3));
    if (!result)
        return nullptr;

    std::string array;
    if (getAttribute("array", array) && array == "true")
        result = types.makeArray(result);
    int count = 0;
    m_parser.getIntAttribute("count", count);
    return count > 0 ? types.makeTuple(result, count) : result;
}

bool XmlTagfileReader::readClass()
{
    std::string name;
    std::string parent;
    data::ClassCinfo cinfo;
    if (!getAttribute("name", name))
        return false;
    m_parser.getIntAttribute("version", cinfo.version);
    cinfo.name = name.c_str();
    cinfo.parent = getAttribute("parent", parent) ? parent.c_str() : nullptr;
    enterElement();

    std::vector<std::string> memberNames;
    std::vector<const Type*> memberTypes;
    while (skipWhitespace() == XmlParser::kEmptyElement && isElement("member")) {
        std::string memberName;
        const Type* type = getAttribute("name", memberName) ? readMemberType() : nullptr;
        if (!type)
            return false;
        memberNames.push_back(memberName);
        memberTypes.push_back(type);
        m_parser.next();
    }
    for (std::size_t i = 0; i < memberNames.size(); ++i)
        cinfo.members.push_back({memberNames[i].c_str(), memberTypes[i], nullptr});
    return leaveElement() && cinfo.hasUniqueMemberNames(m_world) && m_world.newClass(cinfo) != nullptr;
}

bool XmlTagfileReader::resolveReferences()
{
    for (const auto& [id, entry] : m_objectsById) {
        if (!entry.object)
            return false;
        for (const Target& reference : entry.references)
            reference.set(entry.object);
    }
    return true;
}

data::ObjectDict* XmlTagfileReader::readFile()
{
    m_parser.next();
    if (skipWhitespace() == XmlParser::kProcessingInstruction)
        m_parser.next();
    if (skipWhitespace() != XmlParser::kStartElement) {
        std::fprintf(stderr, "Didn't find the root 'hktagfile' block\n");
        return nullptr;
    }
    if (!isElement("hktagfile")) {
        std::fprintf(stderr, "Expecting 'hktagfile' block\n");
        return nullptr;
    }
    enterElement();

    // NOTE: the console carries on after a class it cannot read and fails at the first
    // object that needs it.
    while (skipWhitespace() == XmlParser::kStartElement && isElement("class"))
        if (!readClass())
            return nullptr;

    data::ObjectDict* contents = nullptr;
    while (true) {
        const XmlParser::NodeType node = skipWhitespace();
        if (node != XmlParser::kStartElement && node != XmlParser::kEmptyElement)
            break;
        std::string type;
        const data::ClassDict* cls = getAttribute("type", type) ? m_world.findClass(type.c_str()) : nullptr;
        contents = cls ? readObject(cls) : nullptr;
        if (!contents)
            return nullptr;
    }
    if (!leaveElement() || skipWhitespace() != XmlParser::kEndOfFile || !resolveReferences())
        return nullptr;
    return contents;
}

// @func 0x008438F8 hkXmlTagfileReader::read
data::ObjectDict* XmlTagfileReader::read(StreamReader* stream, data::WorldDict& world)
{
    return XmlTagfileReader(stream, world).readFile();
}

} // namespace hk
