// hkSubString helpers; see hkSubString.h.
#include "middleware/havok/hkSubString.h"

#include "middleware/havok/hkString.h"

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

} // namespace hk
