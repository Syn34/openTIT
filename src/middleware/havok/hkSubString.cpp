// hkSubString helpers; see hkSubString.h.
#include <cstring>
#include "middleware/havok/hkSubString.h"

#include "middleware/havok/hkString.h"
#include "middleware/havok/hkStringBuf.h"

namespace hk {

// @func 0x0084BAD8 hkSubString parseInt64
int parseInt64(const SubString& text, long long& valueOut)
{
    constexpr int kSuccess = 0;
    constexpr int kFailure = 1;
    const int length = text.length();
    if (length <= 0)
        return kFailure;

    const char* digits = text.start + (*text.start == '-' ? 1 : 0);
    if (digits >= text.end)
        return kFailure;
    for (const char* c = digits; c < text.end; ++c) {
        if (static_cast<unsigned char>(*c - '0') > 9)
            return kFailure;
    }

    // The slice is not terminated: copy it out first. Integer tokens are short.
    char buffer[64];
    const int copied = length < int(sizeof(buffer)) ? length : int(sizeof(buffer)) - 1;
    String::strNcpy(buffer, text.start, copied);
    buffer[copied] = '\0';
    valueOut = String::atoll(buffer, 0);
    return kSuccess;
}

// @func 0x0084BCE0 hkXmlParser containsEntity (inline helper)
bool containsXmlEntity(const SubString& text)
{
    for (const char* c = text.start; c < text.end; ++c) {
        if (*c == '&')
            return true;
    }
    return false;
}

// @func 0x0084BD48 hkXmlParser decodeEntities (inline helper)
int decodeXmlEntities(const SubString& text, StringBuf& out)
{
    constexpr int kSuccess = 0;
    constexpr int kFailure = 1;
    struct Named {
        const char* name;   // without the '&'
        const char* replacement;
    };
    static constexpr Named kNamed[] = {
        {"amp;", "&"}, {"lt;", "<"}, {"gt;", ">"}, {"quot;", "\""}, {"apos;", "'"},
    };

    out.clear();
    const char* cur = text.start;
    while (cur < text.end) {
        if (*cur != '&') {
            const char* run = cur;
            while (cur < text.end && *cur != '&')
                ++cur;
            out.append(run, int(cur - run));
            continue;
        }
        const int left = int(text.end - cur) - 1;   // characters after the '&'
        const char* body = cur + 1;
        bool matched = false;
        for (const Named& entity : kNamed) {
            const int len = int(std::strlen(entity.name));
            if (left >= len && String::strNcmp(body, entity.name, len) == 0) {
                out.append(entity.replacement, 1);
                cur = body + len;
                matched = true;
                break;
            }
        }
        if (matched)
            continue;
        // &#N; with a decimal code of at most 255 (and a short body).
        if (left < 3 || body[0] != '#' || static_cast<unsigned char>(body[1] - '0') > 9)
            return kFailure;
        const char* digit = body + 1;
        while (digit < text.end && static_cast<unsigned char>(*digit - '0') <= 9)
            ++digit;
        if (digit >= text.end || *digit != ';' || digit - cur > 16)
            return kFailure;
        int code = 0;
        for (const char* d = body + 1; d < digit; ++d)
            code = code * 10 + (*d - '0');
        if (code > 255)
            return kFailure;
        const char ch[2] = {static_cast<char>(code), '\0'};
        out.append(ch, -1);
        cur = digit + 1;
    }
    return kSuccess;
}

} // namespace hk
