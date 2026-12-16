// hkXmlParser: the small pull parser the tagfile / packfile XML readers use.
//
// Three layers, as on the console:
//  * ParserBuffer (hkParserBuffer) - a growable window onto a stream reader with a
//    read cursor, the start of the current token and line/column bookkeeping.
//  * XmlLexer (hkXmlLexer)          - splits the buffer into XML tokens.
//  * XmlParser (hkXmlParser)        - groups tokens into nodes (start/end element,
//    characters, whitespace, processing instruction) and gives access to the
//    attributes of the last start element.
// Text slices handed out (SubString) point into the buffer and stay valid until the
// next call to XmlParser::next().
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkCachedHashMap.h"
#include "middleware/havok/hkMemorySystem.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkSubString.h"

namespace hk {

class StreamReader;

class ParserBuffer : public ReferencedObject {
public:
    explicit ParserBuffer(StreamReader* reader);
    ~ParserBuffer() override;

    // Reads at least 256 (or `minBytes`, if larger) more bytes from the stream into
    // the buffer. Returns the number of bytes added (0 at the end of the stream).
    int read(int minBytes);
    // Ends the current token at the cursor: the next token starts there. The line
    // counter moves past every newline the token held.
    void advance();
    // Starts a new node: the consumed text before the current token is dropped once
    // it grows past 1 KB, so the buffer does not grow with the file.
    void beginNode();
    // If the text at the cursor is `text`, consumes it and returns true.
    bool match(const char* text);

    // The next character without consuming it ('\0' at the end of the stream).
    char peek();
    // Consumes and returns the next character ('\0' at the end of the stream).
    char get();
    // Puts back the last character read (never before the token start).
    void unget();

    // The current token: [token start, cursor).
    SubString lexeme() const;
    // Text relative to the node start, as offsets (the parser stores spans this way
    // so they survive the buffer growing).
    int nodeOffset(const char* p) const { return int(p - nodeStart()); }
    const char* nodeStart() const { return m_data.data() + m_nodeStart; }
    const char* cursor() const { return m_data.data() + m_cursor; }
    int line() const { return m_line; }
    int column() const { return m_column; }

private:
    bool ensureAvailable(int count);
    int available() const { return int(m_data.size()) - 1 - m_cursor; }

    int m_nodeStart = 0;     // +0x08 start of the node being parsed
    int m_tokenStart = 0;    // +0x0C start of the current token
    int m_cursor = 0;        // +0x10 read position (a pointer on the console)
    std::vector<char> m_data{'\0'};   // +0x14 text read so far, always NUL-terminated
    StreamReader* m_reader = nullptr; // +0x20 (referenced)
    int m_line = 0;          // +0x24
    int m_column = 0;        // +0x28
};

class XmlLexer : public ReferencedObject {
public:
    enum Token {
        kTagOpen = 0,         // '<'
        kProcessingOpen = 1,  // '<?'
        kText = 2,
        kWhitespace = 3,
        kComment = 4,         // <!-- ... -->
        kEndOfFile = 5,
        kTagClose = 6,        // '>'
        kProcessingClose = 7, // '?>'
        kIdentifier = 8,
        kEquals = 9,
        kQuotedString = 10,
        kSlash = 11,
        kError = 12,
    };

    explicit XmlLexer(StreamReader* reader);
    ~XmlLexer() override;
    Token lex();
    SubString lexeme() const { return m_buffer.lexeme(); }
    ParserBuffer& buffer() { return m_buffer; }
    const ParserBuffer& buffer() const { return m_buffer; }

private:
    enum : std::uint32_t { kInTag = 1u << 0, kInProcessing = 1u << 1 };

    ParserBuffer m_buffer;
    std::uint32_t m_state = 0;  // +0x34
};

class XmlParser : public ReferencedObject {
public:
    enum NodeType {
        kProcessingInstruction = 0,
        kStartElement = 1,
        kEmptyElement = 2,   // <name ... />
        kEndElement = 3,
        kCharacters = 4,
        kWhitespace = 5,
        kError = 6,
        kEndOfFile = 7,
    };

    explicit XmlParser(StreamReader* reader);
    ~XmlParser() override;

    // Parses the next node and returns its type.
    NodeType next();
    NodeType lastNodeType() const { return m_lastType; }

    // The element name of the last tag node (empty for text nodes).
    SubString getName() const;
    // The raw text of the last characters / whitespace node.
    SubString getText() const { return m_lexer.lexeme(); }
    // The value of attribute `name` of the last tag, quotes included.
    Result getAttribute(const char* name, SubString& valueOut) const;
    bool hasAttribute(const char* name) const;
    // Attribute `name` read as a quoted decimal integer ("12"); 0 on failure.
    Result getIntAttribute(const char* name, int& valueOut) const;

    int line() const { return m_lexer.buffer().line(); }

private:
    struct Span { int start, end; };  // offsets from the node start

    void pushLexeme();
    SubString spanText(int index) const;
    // Copies the attribute names out as C strings and indexes them by name.
    void indexAttributes();

    CachedStringMap m_attributeIndex;   // +0x08 name -> index of its value span
    std::vector<int> m_nameOffsets;     // +0x18
    std::vector<char> m_names;          // +0x24
    XmlLexer m_lexer;                   // +0x30
    std::vector<Span> m_spans;          // +0x68 name, then (attr name, value) pairs
    NodeType m_lastType = kError;       // +0x74
};

// Float text of the XML writers: decimal, "x" followed by the 8 hex digits of the
// bit pattern, or the MSVC spellings of infinity / NaN ("1.#INF00", "-1.#QNAN0", ...).
Result parseXmlFloat(const SubString& text, float& valueOut);

} // namespace hk
