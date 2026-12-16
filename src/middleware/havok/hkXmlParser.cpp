// hkParserBuffer / hkXmlLexer / hkXmlParser; see hkXmlParser.h.
#include "middleware/havok/hkXmlParser.h"

#include <cstring>
#include <limits>

#include "middleware/havok/hkStream.h"
#include "middleware/havok/hkString.h"

namespace hk {

namespace {

bool isXmlSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool isIdentStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool isIdentChar(char c) { return isIdentStart(c) || (c >= '0' && c <= '9'); }

bool equals(const SubString& text, const char* literal)
{
    const int length = int(std::strlen(literal));
    return text.length() == length && std::memcmp(text.start, literal, length) == 0;
}

int hexDigit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// Parses an optionally negative run of decimal digits (at least one).
Result parseDecimalInt(const char* start, const char* end, long long& valueOut)
{
    const char* digits = start + (start < end && *start == '-' ? 1 : 0);
    if (digits >= end)
        return kFailure;
    for (const char* c = digits; c < end; ++c) {
        if (static_cast<unsigned char>(*c - '0') > 9)
            return kFailure;
    }
    char buffer[64];
    int length = int(end - start);
    if (length >= int(sizeof(buffer)))
        length = int(sizeof(buffer)) - 1;
    String::strNcpy(buffer, start, length);
    buffer[length] = '\0';
    valueOut = String::atoll(buffer, 0);
    return kSuccess;
}

} // namespace

// ---------------------------------------------------------------------------
// ParserBuffer

// @func 0x0084B03C hkParserBuffer::hkParserBuffer
ParserBuffer::ParserBuffer(StreamReader* reader)
    : m_reader(reader)
{
    m_reader->addReference();
    m_data.reserve(1);
}

// NOTE: the console destructors 0x0084B2A4 / 0x0084B350 are tagged on the generic
// member-destructor images in hkMemberDtors.cpp.
ParserBuffer::~ParserBuffer()
{
    m_reader->removeReference();
}

// @func 0x0084B140 hkParserBuffer::read
int ParserBuffer::read(int minBytes)
{
    const int want = minBytes > 0xFF ? minBytes : 0x100;
    const std::size_t textLength = m_data.size() - 1;
    m_data.resize(textLength + want + 1);
    const int got = m_reader->read(m_data.data() + textLength, want);
    const int added = got > 0 ? got : 0;
    m_data.resize(textLength + added + 1);
    m_data.back() = '\0';
    return added;
}

// @func 0x0084AF08 hkParserBuffer::advance (line counting)
void ParserBuffer::advance()
{
    for (int i = m_tokenStart; i < m_cursor; ++i) {
        const char c = m_data[i];
        if (c == '\r' || c == '\n') {
            ++m_line;
            m_column = 0;
        }
    }
    m_tokenStart = m_cursor;
}

// @func 0x0084AF8C hkParserBuffer::beginNode (drops consumed text)
void ParserBuffer::beginNode()
{
    m_nodeStart = m_tokenStart;
    if (m_tokenStart <= 0x400)
        return;
    m_data.erase(m_data.begin(), m_data.begin() + m_tokenStart);
    m_cursor -= m_tokenStart;
    m_tokenStart = 0;
    m_nodeStart = 0;
}

bool ParserBuffer::ensureAvailable(int count)
{
    while (available() < count) {
        if (read(count - available()) == 0)
            return false;
    }
    return true;
}

// @func 0x0084B444 hkParserBuffer::match
bool ParserBuffer::match(const char* text)
{
    const int length = int(std::strlen(text));
    ensureAvailable(length);
    if (available() < length || std::strncmp(cursor(), text, length) != 0)
        return false;
    m_cursor += length;
    return true;
}

char ParserBuffer::peek()
{
    if (available() <= 0 && !ensureAvailable(1))
        return '\0';
    return m_data[m_cursor];
}

char ParserBuffer::get()
{
    const char c = peek();
    if (c != '\0')
        ++m_cursor;
    return c;
}

void ParserBuffer::unget()
{
    if (m_cursor > m_tokenStart)
        --m_cursor;
}

// @func 0x0084B710 hkXmlLexer::getLexeme
SubString ParserBuffer::lexeme() const
{
    return SubString{m_data.data() + m_tokenStart, m_data.data() + m_cursor};
}

// ---------------------------------------------------------------------------
// XmlLexer

// @func 0x00854190 hkXmlLexer::hkXmlLexer
XmlLexer::XmlLexer(StreamReader* reader)
    : m_buffer(reader)
{
}

// @func 0x00854208 hkXmlLexer::lex
XmlLexer::Token XmlLexer::lex()
{
    for (;;) {
        m_buffer.advance();

        if (!(m_state & kInTag)) {
            // Between tags: markup, whitespace or a run of text.
            const char c = m_buffer.get();
            if (c == '\0')
                return kEndOfFile;
            if (c == '<') {
                if (m_buffer.peek() == '?') {
                    m_buffer.get();
                    m_state |= kInTag | kInProcessing;
                    return kProcessingOpen;
                }
                if (!m_buffer.match("!--")) {
                    m_state |= kInTag;
                    return kTagOpen;
                }
                // Comment: everything up to "-->".
                int matched = 0;
                for (;;) {
                    const char k = m_buffer.get();
                    if (k == '\0')
                        return kError;
                    if (k == "-->"[matched]) {
                        if (++matched == 3)
                            return kComment;
                    } else {
                        matched = (k == '-') ? 1 : 0;
                    }
                }
            }
            if (isXmlSpace(c)) {
                while (isXmlSpace(m_buffer.peek()))
                    m_buffer.get();
                return kWhitespace;
            }
            // Text runs up to the next markup or whitespace.
            for (;;) {
                const char k = m_buffer.peek();
                if (k == '\0' || k == '<' || isXmlSpace(k))
                    return kText;
                m_buffer.get();
            }
        }

        // Inside a tag.
        const char c = m_buffer.get();
        if (c == '\0')
            return kEndOfFile;
        if (isXmlSpace(c)) {
            while (isXmlSpace(m_buffer.peek()))
                m_buffer.get();
            continue;  // whitespace between attributes is not a token
        }
        if (isIdentStart(c)) {
            while (isIdentChar(m_buffer.peek()))
                m_buffer.get();
            return kIdentifier;
        }
        switch (c) {
        case '"': {
            bool escaped = false;
            for (;;) {
                const char k = m_buffer.get();
                if (k == '\0')
                    return kError;
                if (escaped)
                    escaped = false;
                else if (k == '\\')
                    escaped = true;
                else if (k == '"')
                    return kQuotedString;
            }
        }
        case '=':
            return kEquals;
        case '/':
            return kSlash;
        case '>':
            if (m_state & kInProcessing)
                return kError;
            m_state &= ~kInTag;
            return kTagClose;
        case '?':
            if ((m_state & kInProcessing) && m_buffer.peek() == '>') {
                m_buffer.get();
                m_state &= ~(kInTag | kInProcessing);
                return kProcessingClose;
            }
            continue;  // a stray '?' is skipped
        default:
            return kError;
        }
    }
}

// ---------------------------------------------------------------------------
// XmlParser

// @func 0x0084C0D0 hkXmlParser::hkXmlParser
XmlParser::XmlParser(StreamReader* reader)
    : m_lexer(reader)
{
}

// The spans, the lexer (and its buffer), the name storage and the attribute index
// are released by their own destructors.
// @func 0x0083E0D4 hkXmlStreamParser::~hkXmlStreamParser
// @func 0x0083DF00 hkXmlStreamParser::~hkXmlStreamParser (deleting)
XmlParser::~XmlParser() = default;

// Releases the parser buffer (and with it the stream reader).
// @func 0x0083DE8C hkXmlLexAnalyzer::~hkXmlLexAnalyzer
// @func 0x0083DDF8 hkXmlLexAnalyzer::~hkXmlLexAnalyzer (deleting)
XmlLexer::~XmlLexer() = default;

void XmlParser::pushLexeme()
{
    const SubString text = m_lexer.lexeme();
    const ParserBuffer& buffer = m_lexer.buffer();
    m_spans.push_back(Span{buffer.nodeOffset(text.start), buffer.nodeOffset(text.end)});
}

SubString XmlParser::spanText(int index) const
{
    const char* base = m_lexer.buffer().nodeStart();
    const Span& span = m_spans[index];
    return SubString{base + span.start, base + span.end};
}

void XmlParser::indexAttributes()
{
    m_attributeIndex.clear();
    m_nameOffsets.clear();

    // Size the name storage first: the map keys point into it.
    std::size_t total = 0;
    for (std::size_t i = 1; i + 1 < m_spans.size(); i += 2)
        total += std::size_t(m_spans[i].end - m_spans[i].start) + 1;
    m_names.assign(total, '\0');

    std::size_t offset = 0;
    for (std::size_t i = 1; i + 1 < m_spans.size(); i += 2) {
        const SubString name = spanText(int(i));
        char* dest = m_names.data() + offset;
        String::strNcpy(dest, name.start, name.length());
        dest[name.length()] = '\0';
        m_nameOffsets.push_back(int(offset));
        m_attributeIndex.insert(dest, CachedStringMap::Value(i + 1));
        offset += std::size_t(name.length()) + 1;
    }
}

// @func 0x0084C3F0 hkXmlParser::next
XmlParser::NodeType XmlParser::next()
{
    m_attributeIndex.clear();
    m_nameOffsets.clear();
    m_lexer.buffer().beginNode();
    m_spans.clear();

    NodeType result = kError;
    XmlLexer::Token token;
    do {
        token = m_lexer.lex();
    } while (token == XmlLexer::kComment);

    // Reads "name = value" pairs until a token that is not an attribute name.
    auto readAttributes = [&]() -> XmlLexer::Token {
        for (;;) {
            XmlLexer::Token t = m_lexer.lex();
            if (t != XmlLexer::kIdentifier)
                return t;
            pushLexeme();
            if (m_lexer.lex() != XmlLexer::kEquals || m_lexer.lex() != XmlLexer::kQuotedString)
                return XmlLexer::kError;
            pushLexeme();
        }
    };

    switch (token) {
    case XmlLexer::kProcessingOpen:
        if (m_lexer.lex() == XmlLexer::kIdentifier) {
            pushLexeme();
            if (readAttributes() == XmlLexer::kProcessingClose) {
                indexAttributes();
                result = kProcessingInstruction;
            }
        }
        break;
    case XmlLexer::kTagOpen: {
        const XmlLexer::Token t = m_lexer.lex();
        if (t == XmlLexer::kSlash) {
            if (m_lexer.lex() == XmlLexer::kIdentifier) {
                pushLexeme();
                if (m_lexer.lex() == XmlLexer::kTagClose)
                    result = kEndElement;
            }
        } else if (t == XmlLexer::kIdentifier) {
            pushLexeme();
            const XmlLexer::Token end = readAttributes();
            if (end == XmlLexer::kTagClose) {
                indexAttributes();
                result = kStartElement;
            } else if (end == XmlLexer::kSlash) {
                indexAttributes();
                if (m_lexer.lex() == XmlLexer::kTagClose)
                    result = kEmptyElement;
            }
        }
        break;
    }
    case XmlLexer::kText:
        result = kCharacters;
        break;
    case XmlLexer::kWhitespace:
        result = kWhitespace;
        break;
    case XmlLexer::kEndOfFile:
        result = kEndOfFile;
        break;
    default:
        break;
    }
    m_lastType = result;
    return result;
}

// @func 0x0084B6B8 hkXmlParser::getName
SubString XmlParser::getName() const
{
    if (m_spans.empty())
        return SubString{};
    return spanText(0);
}

// @func 0x0084BC3C hkXmlParser::getAttribute
Result XmlParser::getAttribute(const char* name, SubString& valueOut) const
{
    const auto index = static_cast<std::intptr_t>(
        m_attributeIndex.getWithDefault(name, CachedStringMap::Value(-1)));
    if (index < 0)
        return kFailure;
    valueOut = spanText(int(index));
    return kSuccess;
}

// @func 0x0084C198 hkXmlParser::hasAttribute
bool XmlParser::hasAttribute(const char* name) const
{
    const auto index = static_cast<std::intptr_t>(
        m_attributeIndex.getWithDefault(name, CachedStringMap::Value(-1)));
    return index >= 0;
}

// @func 0x0084C1F0 hkXmlParser::getIntAttribute
Result XmlParser::getIntAttribute(const char* name, int& valueOut) const
{
    SubString value;
    if (getAttribute(name, value) != kSuccess)
        return kFailure;
    if (value.length() < 2 || value.start[0] != '"' || value.end[-1] != '"')
        return kFailure;
    long long parsed = 0;
    if (parseDecimalInt(value.start + 1, value.end - 1, parsed) != kSuccess) {
        valueOut = 0;
        return kFailure;
    }
    valueOut = int(parsed);
    return kSuccess;
}

// ---------------------------------------------------------------------------
// Float text

// @func 0x0084AD08 hkXmlParser parseDecimalFloat (inline helper)
static Result parseDecimalFloat(const SubString& text, float& valueOut)
{
    const int length = text.length();
    if (length > 0x40)
        return kFailure;
    if (std::memchr(text.start, '#', std::size_t(length > 0 ? length : 0)) == nullptr) {
        char buffer[0x48];
        String::strNcpy(buffer, text.start, length);
        buffer[length] = '\0';
        valueOut = String::atof(buffer);
        return kSuccess;
    }
    // MSVC printf spellings of the special values (written by PC tools).
    struct Special { const char* text; float value; };
    static const Special kSpecials[] = {
        {"-1.#INF00", -std::numeric_limits<float>::infinity()},
        {"1.#INF00", std::numeric_limits<float>::infinity()},
        {"-1.#QNAN0", std::numeric_limits<float>::quiet_NaN()},
        {"1.#QNAN0", std::numeric_limits<float>::quiet_NaN()},
        {"-1.#IND00", std::numeric_limits<float>::quiet_NaN()},
    };
    for (const Special& special : kSpecials) {
        if (equals(text, special.text)) {
            valueOut = special.value;
            return kSuccess;
        }
    }
    return kFailure;
}

// @func 0x0084B738 hkXmlParser parseFloat (inline helper)
Result parseXmlFloat(const SubString& text, float& valueOut)
{
    const int length = text.length();
    if (length <= 0 || length > 0x20)
        return kFailure;
    if (text.start[0] != 'x')
        return parseDecimalFloat(text, valueOut);
    if (length != 9)
        return kFailure;
    std::uint32_t bits = 0;
    for (int i = 1; i < 9; ++i) {
        const int digit = hexDigit(text.start[i]);
        if (digit < 0)
            return kFailure;
        bits = (bits << 4) | std::uint32_t(digit);
    }
    std::memcpy(&valueOut, &bits, sizeof(valueOut));
    return kSuccess;
}

} // namespace hk
