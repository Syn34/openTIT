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

} // namespace hk
