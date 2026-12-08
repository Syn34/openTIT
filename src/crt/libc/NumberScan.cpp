// openTIT - C runtime: the front end of the floating point parsers.
//
// strtod and the scanf %e/%f/%g conversions read a number in three steps:
// the prefix (sign, "0x", "inf", "nan") is classified, then the digits are
// collected into an array of integer words plus a power of ten (decimal) or
// of two (hexadecimal), and finally the words are combined into a double in
// extended precision (ExtFloat.cpp).
//
// The word arrays: words[0] receives the exponent, words[1..n] the digits,
// most significant word first. A decimal word holds up to nine digits
// (base 10^9), a hexadecimal word seven digits (28 bits). Only the first
// decimal word can be short: the digits are right aligned.
#include "crt/libc/Libc.h"

#include <cctype>
#include <clocale>
#include <cstring>

namespace crt {

namespace {

constexpr int kDecimalWordDigits = 9;
constexpr int kMaxDecimalDigits = 45;     // never more than five words
constexpr int kHexWordDigits = 7;
// Exponent digits beyond this value are read but no longer accumulated.
constexpr int32_t kExponentLimit = 99999999;

bool IsDigit(char c)
{
    return std::isdigit(static_cast<unsigned char>(c)) != 0;
}

bool IsSpace(char c)
{
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

char DecimalPoint()
{
    return std::localeconv()->decimal_point[0];
}

// Case-insensitive match of 'word' at 's' (word in lower case).
bool MatchesWord(const char* s, const char* word)
{
    for (; *word; ++s, ++word) {
        if (std::tolower(static_cast<unsigned char>(*s)) != *word)
            return false;
    }
    return true;
}

// Value of a hexadecimal digit, or -1.
int HexDigitValue(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// Reads an optionally signed decimal exponent at 's'. Returns false (and
// leaves 's') when no digit follows the sign.
bool ScanExponent(const char*& s, int32_t& exponent)
{
    const char* p = s;
    bool negative = false;
    if (*p == '+' || *p == '-')
        negative = *p++ == '-';
    if (!IsDigit(*p))
        return false;
    int32_t value = 0;
    for (; IsDigit(*p); ++p) {
        if (value <= kExponentLimit)
            value = value * 10 + (*p - '0');
    }
    exponent = negative ? -value : value;
    s = p;
    return true;
}

} // namespace

// @func 0x00721740 ClassifyNumberPrefix
// Skips white space and a sign and tells what kind of number follows:
// kNumber_Decimal (anything that may start one, the digits are not checked),
// kNumber_Hex ("0x" consumed), kNumber_Infinity ("inf" or "infinity"
// consumed), kNumber_NaN ("nan" with an optional "(chars)" consumed) or
// kNumber_Invalid; kNumber_Negative is or'ed in after a '-'. *cursor is
// advanced past what was consumed. A failed "inf"/"nan" match returns
// kNumber_Invalid and also stores the stop position in *end (when given).
int ClassifyNumberPrefix(const char** cursor, const char** end)
{
    const char* s = *cursor;
    while (IsSpace(*s))
        ++s;
    int sign = 0;
    if (*s == '-') {
        sign = kNumber_Negative;
        ++s;
    } else if (*s == '+') {
        ++s;
    }

    int kind = kNumber_Invalid;
    switch (*s) {
    case 'i':
    case 'I':
        if (!MatchesWord(s, "inf"))
            break;
        s += 3;
        if (MatchesWord(s, "inity"))
            s += 5;
        kind = kNumber_Infinity;
        break;
    case 'n':
    case 'N':
        if (!MatchesWord(s, "nan"))
            break;
        s += 3;
        if (*s == '(') {
            // An n-char-sequence: letters, digits and underscores up to ')'.
            const char* p = s + 1;
            while (std::isalnum(static_cast<unsigned char>(*p)) || *p == '_')
                ++p;
            if (*p == ')')
                s = p + 1;
        }
        kind = kNumber_NaN;
        break;
    case '0':
        if (s[1] == 'x' || s[1] == 'X') {
            *cursor = s + 2;
            return sign | kNumber_Hex;
        }
        *cursor = s;
        return sign | kNumber_Decimal;
    default:
        *cursor = s;
        return sign | kNumber_Decimal;
    }

    if (kind == kNumber_Invalid) {
        // NOTE: the original stops in the middle of a partial "inf"/"nan"
        // match; the port stops in front of the word.
        if (end)
            *end = s;
        *cursor = s;
        return kNumber_Invalid;
    }
    if (end)
        *end = s;
    *cursor = s;
    return sign | kind;
}

// @func 0x0072104C ScanDecimalDigits
// Collects the decimal digits at 's' (integer part, decimal point,
// fraction, exponent) into 'words' (see the file comment), keeping at most
// maxWords * 9 significant digits; the first dropped digit rounds the last
// kept one (half up). Leading and trailing zeros only move the exponent.
// *end (when given) is set past the number, or to 'start' when no digit was
// found. Returns the number of digit words (0 for no number).
int ScanDecimalDigits(const char* start, const char* s, char** end, int32_t* words, int maxWords)
{
    int maxDigits = maxWords * kDecimalWordDigits;
    if (maxDigits > kMaxDecimalDigits)
        maxDigits = kMaxDecimalDigits;

    // One digit more than kept, for rounding. A rounded digit may reach 10;
    // packing carries it into the next digit up.
    signed char digits[kMaxDecimalDigits + 1];
    int count = 0;
    int32_t exponent = 0;
    bool seen = false;
    words[0] = 0;
    words[1] = 0;

    for (; *s == '0'; ++s)
        seen = true;
    for (; IsDigit(*s); ++s) {
        seen = true;
        if (count <= maxDigits)
            digits[count++] = static_cast<signed char>(*s - '0');
        else
            ++exponent;
    }
    if (*s == DecimalPoint())
        ++s;
    if (count == 0) {
        for (; *s == '0'; ++s) {
            seen = true;
            --exponent;
        }
    }
    for (; IsDigit(*s); ++s) {
        seen = true;
        if (count <= maxDigits) {
            digits[count++] = static_cast<signed char>(*s - '0');
            --exponent;
        }
    }

    if (count > maxDigits) {
        // Drop the rounding digit.
        if (digits[maxDigits] > 4)
            ++digits[maxDigits - 1];
        count = maxDigits;
        ++exponent;
    }
    // Trailing zeros become exponent; zero itself keeps one digit.
    while (count > 0 && digits[count - 1] == 0) {
        --count;
        ++exponent;
    }
    if (count == 0) {
        digits[0] = 0;
        count = 1;
    }

    int wordCount = 0;
    if (seen) {
        // Pack nine digits per word, the first word taking the remainder.
        const int firstWordDigits = count % kDecimalWordDigits;
        int digitInWord = firstWordDigits == 0 ? 0 : kDecimalWordDigits - firstWordDigits;
        wordCount = firstWordDigits == 0 ? 0 : 1;
        for (int i = 0; i < count; ++i, ++digitInWord) {
            if (digitInWord % kDecimalWordDigits == 0)
                words[++wordCount] = digits[i];
            else
                words[wordCount] = words[wordCount] * 10 + digits[i];
        }

        if (*s == 'e' || *s == 'E') {
            const char* p = s + 1;
            int32_t written = 0;
            if (ScanExponent(p, written)) {
                exponent += written;
                s = p;
            }
        }
    }
    words[0] = exponent;
    if (end)
        *end = const_cast<char*>(seen ? s : start);
    return wordCount;
}

// @func 0x0072207C ScanHexDigits
// The hexadecimal counterpart of ScanDecimalDigits: seven digits per word,
// at most maxWords * 7 kept, words[0] receives a power of two (from the
// digit positions and the 'p' exponent). The first dropped integer digit
// above 7 rounds the last word up. The last word is padded with zero digits
// and trailing zero words are dropped. Returns the number of words.
int ScanHexDigits(const char* start, const char* s, char** end, int32_t* words, int maxWords)
{
    const int maxDigits = maxWords * kHexWordDigits;
    int count = 0;
    int32_t exponent = 0;   // in hex digits until the end
    bool seen = false;
    bool rounded = false;

    auto addDigit = [&](int value) {
        if (count % kHexWordDigits == 0)
            words[count / kHexWordDigits + 1] = 0;
        int32_t& word = words[count / kHexWordDigits + 1];
        word = word * 16 + value;
        ++count;
    };

    for (; *s == '0'; ++s)
        seen = true;
    for (int value; (value = HexDigitValue(*s)) >= 0; ++s) {
        seen = true;
        if (count < maxDigits) {
            addDigit(value);
        } else {
            ++exponent;
            if (!rounded && value > 7) {
                ++words[count / kHexWordDigits];
                rounded = true;
            }
        }
    }
    if (*s == DecimalPoint())
        ++s;
    if (count == 0) {
        for (; *s == '0'; ++s) {
            seen = true;
            --exponent;
        }
    }
    for (int value; (value = HexDigitValue(*s)) >= 0; ++s) {
        seen = true;
        if (count < maxDigits) {
            addDigit(value);
            --exponent;
        }
    }

    // Fill the last word to seven digits.
    if (const int partial = count % kHexWordDigits; partial != 0) {
        const int pad = kHexWordDigits - partial;
        words[count / kHexWordDigits + 1] <<= 4 * pad;
        count += pad;
        exponent -= pad;
    }
    // Zero words at the end only scale.
    while (count >= kHexWordDigits && words[count / kHexWordDigits] == 0) {
        count -= kHexWordDigits;
        exponent += kHexWordDigits;
    }
    exponent *= 4;

    const char* stop = seen ? s : start;
    if (seen && (*s == 'p' || *s == 'P')) {
        const char* p = s + 1;
        int32_t written = 0;
        if (ScanExponent(p, written)) {
            exponent += written;
            stop = p;
        }
    }
    words[0] = exponent;
    if (end)
        *end = const_cast<char*>(stop);
    return count / kHexWordDigits;
}

} // namespace crt
