// hkSubString: a [start, end) slice of a larger text, as the text parsers hand out
// tokens.
#pragma once

namespace hk {

struct SubString {
    const char* start = nullptr;
    const char* end = nullptr;

    int length() const { return int(end - start); }
};

// Reads the slice as a decimal integer: an optional '-' and then digits only (at least
// one). Returns 0 (HK_SUCCESS) with the value, 1 (HK_FAILURE) for anything else.
// NOTE: the Havok name of this helper is not recovered.
int parseInt64(const SubString& text, long long& valueOut);

class StringBuf;

// XML character data helpers of the tagfile XML reader.
// Whether the slice holds an '&' (an entity that needs decoding).
bool containsXmlEntity(const SubString& text);
// Writes the slice to `out` with the entities &amp; &lt; &gt; &quot; &apos; and decimal
// &#N; (N <= 255) replaced. Returns 0 (HK_SUCCESS), or 1 (HK_FAILURE) at the first
// entity it cannot decode (out then holds the text before it).
int decodeXmlEntities(const SubString& text, StringBuf& out);

} // namespace hk
