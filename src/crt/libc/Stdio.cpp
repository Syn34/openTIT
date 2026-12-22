// openTIT - C runtime <stdio.h> routines.
//
// The console library is Dinkumware's stdio on top of a cellFs file
// descriptor layer: FILE objects with their own buffers and read/write
// "prepare" steps, a list of open streams, and a printf/scanf engine that
// talks to its destination through small output/input callbacks. On the PC
// the host stdio provides streams, buffering and formatting; this file keeps
// the original entry points, the open-stream bookkeeping needed for
// CloseAllFiles(), and clean versions of the callback helpers.
#include "crt/libc/Libc.h"
#include "crt/libc/SpuPrintf.h"
#include "platform/UserFiles.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cwchar>
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

namespace crt {

namespace {

// One dynamically opened stream. The original allocates its own FILE
// structure per stream and links it into a list; here the host owns the FILE
// and the record keeps what the write-prepare step needs to know.
struct StreamRecord {
    FILE* host = nullptr;
    bool writable = false;   // opened with 'w', 'a' or '+'
    bool readable = false;   // opened with 'r' or '+'
    bool lastWasRead = false;
};

// Streams opened through FOpen, so that CloseAllFiles() can find them.
std::vector<StreamRecord*>& GetOpenStreams()
{
    static std::vector<StreamRecord*> streams;
    return streams;
}

StreamRecord* FindStreamRecord(FILE* stream)
{
    for (StreamRecord* record : GetOpenStreams())
        if (record->host == stream)
            return record;
    return nullptr;
}

void NoteStreamRead(FILE* stream)
{
    LockSysLock(kSysLock_Streams);
    if (StreamRecord* record = FindStreamRecord(stream))
        record->lastWasRead = true;
    UnlockSysLock(kSysLock_Streams);
}

} // namespace

// @func 0x0071F978 AllocStream
// _Fofind: allocates a fresh stream record and links it into the open-stream
// list. Returns null with errno = ENOMEM when out of memory.
static StreamRecord* AllocStream()
{
    StreamRecord* record = new (std::nothrow) StreamRecord();
    if (!record) {
        errno = ENOMEM;
        return nullptr;
    }
    LockSysLock(kSysLock_Streams);
    GetOpenStreams().push_back(record);
    UnlockSysLock(kSysLock_Streams);
    return record;
}

// @func 0x0071FA10 FreeStream
// _Fofree: unlinks a stream record from the open-stream list and releases it.
static void FreeStream(StreamRecord* record)
{
    LockSysLock(kSysLock_Streams);
    std::vector<StreamRecord*>& streams = GetOpenStreams();
    streams.erase(std::remove(streams.begin(), streams.end(), record), streams.end());
    UnlockSysLock(kSysLock_Streams);
    delete record;
}

// @func 0x0071FAF8 OpenStream
// _Foprep: opens the file for a freshly allocated record, parsing the mode
// for its read/write permissions. On failure the record is freed and null
// is returned.
static FILE* OpenStream(StreamRecord* record, const char* path, const char* mode)
{
    const bool readOnly = mode[0] == 'r' && !std::strchr(mode, '+');
    const std::string hostPath = readOnly ? plat::ToHostPath(path) : plat::ToWritablePath(path);
    FILE* stream = plat::OpenHostFile(hostPath, mode);
    if (!stream) {
        FreeStream(record);
        return nullptr;
    }
    const bool update = std::strchr(mode, '+') != nullptr;
    record->host = stream;
    record->readable = mode[0] == 'r' || update;
    record->writable = mode[0] == 'w' || mode[0] == 'a' || update;
    return stream;
}

// @func 0x00720544 PrepareStreamWrite
// _Fwprep: readies a stream for output. A stream not opened for writing gets
// its error flag set and -1 is returned. A stream that was last read from is
// repositioned first (C requires a seek between input and output).
// Standard streams and streams not opened here are always writable.
static int PrepareStreamWrite(FILE* stream)
{
    if (!stream)
        return -1;
    LockSysLock(kSysLock_Streams);
    StreamRecord* record = FindStreamRecord(stream);
    bool ok = true;
    bool switchFromRead = false;
    if (record) {
        ok = record->writable;
        switchFromRead = ok && record->lastWasRead;
        record->lastWasRead = false;
    }
    UnlockSysLock(kSysLock_Streams);
    if (!ok)
        return -1;
    if (switchFromRead && std::fseek(stream, 0, SEEK_CUR) != 0)
        return -1;
    return 0;
}

// @func 0x0071BB1C FOpen
// fopen(): opens a stream. Game paths are translated to host paths by the
// platform layer. Modes are the usual "r", "w", "a" with optional '+'/'b'.
FILE* FOpen(const char* path, const char* mode)
{
    if (!path || !mode)
        return nullptr;
    StreamRecord* record = AllocStream();
    if (!record)
        return nullptr;
    return OpenStream(record, path, mode);
}

// @func 0x0071B5B8 FClose
// fclose(): flushes and closes a stream. Returns 0, or EOF on failure.
int FClose(FILE* stream)
{
    if (!stream)
        return EOF;
    LockSysLock(kSysLock_Streams);
    StreamRecord* record = FindStreamRecord(stream);
    UnlockSysLock(kSysLock_Streams);
    const int result = std::fclose(stream) == 0 ? 0 : EOF;
    if (record)
        FreeStream(record);
    return result;
}

// @func 0x0071B774 FFlush
// fflush(): writes out buffered output. A null stream flushes every stream.
int FFlush(FILE* stream)
{
    return std::fflush(stream) == 0 ? 0 : EOF;
}

// @func 0x0071B704 CloseAllFiles
// Shutdown helper: closes every open stream, then the standard streams.
// NOTE: the host's standard streams are only flushed here, not closed, since
// the host runtime (and our own logging) may still use them afterwards.
int CloseAllFiles()
{
    LockSysLock(kSysLock_Streams);
    std::vector<StreamRecord*> streams;
    streams.swap(GetOpenStreams());
    UnlockSysLock(kSysLock_Streams);

    int result = 0;
    for (StreamRecord* record : streams) {
        if (record->host && std::fclose(record->host) != 0)
            result = EOF;
        delete record;
    }
    if (std::fflush(stdout) != 0 || std::fflush(stderr) != 0)
        result = EOF;
    return result;
}

// @func 0x0071BB90 FRead
// fread(): returns the number of complete elements read.
size_t FRead(void* dst, size_t size, size_t count, FILE* stream)
{
    NoteStreamRead(stream);
    return std::fread(dst, size, count, stream);
}

// @func 0x0071BF58 FWrite
// fwrite(): returns the number of complete elements written. Line-buffered
// streams flush on newline, unbuffered streams after every call.
size_t FWrite(const void* src, size_t size, size_t count, FILE* stream)
{
    if (PrepareStreamWrite(stream) != 0)
        return 0;
    return std::fwrite(src, size, count, stream);
}

// @func 0x0071BE88 FSeek
// fseek().
int FSeek(FILE* stream, long offset, int whence)
{
    return std::fseek(stream, offset, whence);
}

// @func 0x0071BEFC FTell
// ftell().
long FTell(FILE* stream)
{
    return std::ftell(stream);
}

// @func 0x0071B998 FGetC
// fgetc(): next byte as an unsigned char, or EOF.
int FGetC(FILE* stream)
{
    NoteStreamRead(stream);
    return std::fgetc(stream);
}

// @func 0x0071F28C UngetC
// ungetc(): pushes one character back onto an input stream; EOF is refused.
int UngetC(int c, FILE* stream)
{
    return std::ungetc(c, stream);
}

// @func 0x0072A9A4 FPutC
// fputc(): returns the character written, or EOF.
int FPutC(int c, FILE* stream)
{
    if (PrepareStreamWrite(stream) != 0)
        return EOF;
    return std::fputc(c, stream);
}

// @func 0x0072AA98 FPutS
// fputs(): returns 0 on success, EOF on failure.
int FPutS(const char* s, FILE* stream)
{
    if (PrepareStreamWrite(stream) != 0)
        return EOF;
    return std::fputs(s, stream) >= 0 ? 0 : EOF;
}

// @func 0x0071DE8C PutS
// puts(): writes the string and a newline to stdout. Returns 0 or EOF.
int PutS(const char* s)
{
    LockFile(stdout);
    const bool ok = std::fputs(s, stdout) >= 0 && std::fputc('\n', stdout) != EOF;
    UnlockFile(stdout);
    return ok ? 0 : EOF;
}

// @func 0x0071F770 BytesBetween
// Number of bytes from `begin` up to `end`, or 0 if `end` is not past
// `begin`. The stream position code uses it to count buffered bytes.
ptrdiff_t BytesBetween(const void* begin, const void* end)
{
    const char* b = static_cast<const char*>(begin);
    const char* e = static_cast<const char*>(end);
    return e > b ? e - b : 0;
}

// @func 0x0071F788 FileGetPos
// _Fgpos(): the current position of a stream. With `pos` the position is
// stored there and 0 is returned (fgetpos); without it the offset itself is
// returned (ftell). Returns -1 on failure.
long FileGetPos(FILE* stream, std::fpos_t* pos)
{
    if (pos)
        return std::fgetpos(stream, pos) == 0 ? 0 : -1;
    return std::ftell(stream);
}

// @func 0x00720114 FileSetPos
// _Fspos(): repositions a stream, either to a saved position plus `offset`
// (fsetpos) or by `offset` relative to `whence` (fseek). Buffered input and
// pushed-back characters are discarded. Returns 0, or -1 on failure.
int FileSetPos(FILE* stream, const std::fpos_t* pos, long offset, int whence)
{
    if (pos) {
        if (std::fsetpos(stream, pos) != 0)
            return -1;
        if (offset != 0 && std::fseek(stream, offset, SEEK_CUR) != 0)
            return -1;
        return 0;
    }
    return std::fseek(stream, offset, whence) == 0 ? 0 : -1;
}

// @func 0x0071FDA0 FileReadPrepare
// _Frprep(): makes input available for reading. Returns 1 if there is data,
// 0 at end of file and -1 on a read error.
int FileReadPrepare(FILE* stream)
{
    const int c = std::getc(stream);
    if (c == EOF)
        return std::ferror(stream) ? -1 : 0;
    std::ungetc(c, stream);
    return 1;
}

// ---------------------------------------------------------------------------
// printf family
// ---------------------------------------------------------------------------

// @func 0x007240F4 Printf
// printf().
int Printf(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const int result = std::vprintf(fmt, args);
    va_end(args);
    return result;
}

// @func 0x00723FEC FPrintf
// fprintf().
// NOTE: the original takes stdout's lock around the call, not the lock of
// `stream`; host streams lock themselves.
int FPrintf(FILE* stream, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const int result = std::vfprintf(stream, fmt, args);
    va_end(args);
    return result;
}

// @func 0x00724304 SPrintf
// sprintf().
int SPrintf(char* dst, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const int result = std::vsprintf(dst, fmt, args);
    va_end(args);
    return result;
}

// @func 0x007241F4 SNPrintf
// snprintf(): writes at most size-1 characters plus a terminator and returns
// the length the full output would have had.
int SNPrintf(char* dst, size_t size, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const int result = std::vsnprintf(dst, size, fmt, args);
    va_end(args);
    return result;
}

// @func 0x007244A0 VPrintf
// vprintf().
int VPrintf(const char* fmt, va_list args)
{
    return std::vprintf(fmt, args);
}

// @func 0x007243BC VFPrintf
// vfprintf().
int VFPrintf(FILE* stream, const char* fmt, va_list args)
{
    return std::vfprintf(stream, fmt, args);
}

// @func 0x00724588 VSPrintf
// vsprintf().
int VSPrintf(char* dst, const char* fmt, va_list args)
{
    return std::vsprintf(dst, fmt, args);
}

// @func 0x0071F36C VSNPrintf
// vsnprintf().
int VSNPrintf(char* dst, size_t size, const char* fmt, va_list args)
{
    return std::vsnprintf(dst, size, fmt, args);
}

// @func 0x0071F3DC WriteToBoundedBuffer
// @func 0x00724280 WriteToBoundedBuffer
// @func 0x0072F570 WriteToBoundedBuffer (copy used by the SPU printf server)
// Output sink of snprintf/vsnprintf: copies as much of `text` as still fits
// and advances the buffer. Never fails, so formatting carries on counting.
void* WriteToBoundedBuffer(void* state, const char* text, size_t length)
{
    BoundedBuffer* buffer = static_cast<BoundedBuffer*>(state);
    const size_t count = std::min(length, buffer->room);
    if (count != 0) {
        std::memcpy(buffer->next, text, count);
        buffer->next += count;
        buffer->room -= count;
    }
    return buffer;
}

// @func 0x00724380 WriteToBuffer
// @func 0x007245E4 WriteToBuffer
// Output sink of sprintf/vsprintf: appends `text` and returns the new end.
void* WriteToBuffer(void* state, const char* text, size_t length)
{
    char* dst = static_cast<char*>(state);
    std::memcpy(dst, text, length);
    return dst + length;
}

// @func 0x00724084 WriteToStream
// @func 0x00724184 WriteToStream
// @func 0x00724430 WriteToStream
// @func 0x00724518 WriteToStream
// Output sink of the stream printf variants: writes `text` to the FILE and
// returns it, or null if not everything could be written.
void* WriteToStream(void* state, const char* text, size_t length)
{
    FILE* stream = static_cast<FILE*>(state);
    return std::fwrite(text, 1, length, stream) == length ? stream : nullptr;
}

// @func 0x007231A8 CopyVaList
void CopyVaList(va_list& dst, va_list src)
{
    va_copy(dst, src);
}

// ---------------------------------------------------------------------------
// printf engine
//
// The console's _Printf parses each conversion into a small record and hands
// it to _Putfld, which fetches the argument and produces the field text
// (_Ldtob for floating point). Here each field is rendered by the host
// snprintf from a rebuilt single-conversion format.
// ---------------------------------------------------------------------------
namespace {

struct PrintSpec {
    char flags[8] = {};    // any of "-+ #0"
    int width = -1;
    int precision = -1;
    char length = 0;       // 'H' hh, 'h', 'l', 'q' ll, 'j', 'z', 't', 'L'
    char conversion = 0;
};

// Parses the part of a conversion after '%'; '*' width and precision take
// their values from `nextInt` (the next int argument). Advances `fmt`.
template <typename NextInt>
bool ParsePrintSpecWith(const char*& fmt, NextInt&& nextInt, PrintSpec& spec)
{
    size_t flagCount = 0;
    while (*fmt && std::strchr("-+ #0", *fmt)) {
        if (flagCount < sizeof(spec.flags) - 1 && !std::strchr(spec.flags, *fmt))
            spec.flags[flagCount++] = *fmt;
        ++fmt;
    }
    if (*fmt == '*') {
        spec.width = nextInt();
        if (spec.width < 0) {
            if (flagCount < sizeof(spec.flags) - 1 && !std::strchr(spec.flags, '-'))
                spec.flags[flagCount++] = '-';
            spec.width = -spec.width;
        }
        ++fmt;
    } else if (std::isdigit((unsigned char)*fmt)) {
        spec.width = 0;
        while (std::isdigit((unsigned char)*fmt))
            spec.width = spec.width * 10 + (*fmt++ - '0');
    }
    if (*fmt == '.') {
        ++fmt;
        spec.precision = 0;
        if (*fmt == '*') {
            spec.precision = nextInt();
            ++fmt;
        } else {
            while (std::isdigit((unsigned char)*fmt))
                spec.precision = spec.precision * 10 + (*fmt++ - '0');
        }
    }
    if (*fmt && std::strchr("hjltzL", *fmt)) {
        spec.length = *fmt++;
        if (spec.length == 'h' && *fmt == 'h') {
            spec.length = 'H';
            ++fmt;
        } else if (spec.length == 'l' && *fmt == 'l') {
            spec.length = 'q';
            ++fmt;
        }
    }
    spec.conversion = *fmt;
    if (!spec.conversion)
        return false;
    ++fmt;
    return true;
}

bool ParsePrintSpec(const char*& fmt, va_list* args, PrintSpec& spec)
{
    return ParsePrintSpecWith(fmt, [args] { return va_arg(*args, int); }, spec);
}

// Rebuilds "%<flags><width>.<precision><length><conversion>" for the host.
std::string SpecFormat(const PrintSpec& spec, const char* length)
{
    std::string out = "%";
    out += spec.flags;
    if (spec.width >= 0)
        out += std::to_string(spec.width);
    if (spec.precision >= 0)
        out += "." + std::to_string(spec.precision);
    out += length;
    out += spec.conversion;
    return out;
}

template <typename T>
void AppendFormatted(std::string& out, const std::string& format, T value)
{
    char small[128];
    const int n = std::snprintf(small, sizeof small, format.c_str(), value);
    if (n < 0)
        return;
    if ((size_t)n < sizeof small) {
        out.append(small, (size_t)n);
        return;
    }
    std::vector<char> large((size_t)n + 1);
    std::snprintf(large.data(), large.size(), format.c_str(), value);
    out.append(large.data(), (size_t)n);
}

void EmitPaddedField(const PrintSpec& spec, const std::string& prefix, size_t zeros, const std::string& body,
                     bool numeric, std::string& out);

// Exact decimal expansion of a finite, positive double: fills `digits` with
// its significant decimal digits (no leading zeros) and returns the decimal
// exponent of the first digit (value = 0.d1d2d3... * 10^(exp+1)).
int ExactDecimalDigits(double value, std::string& digits)
{
    int binaryExp = 0;
    const double fraction = std::frexp(value, &binaryExp);
    uint64_t mantissa = (uint64_t)std::ldexp(fraction, 53);
    binaryExp -= 53;
    // Little-endian base 1e9 big integer holding mantissa * 2^e or
    // mantissa * 5^-e (then the decimal point sits -e places from the right).
    std::vector<uint32_t> big;
    big.push_back(uint32_t(mantissa % 1000000000u));
    big.push_back(uint32_t(mantissa / 1000000000u % 1000000000u));
    big.push_back(uint32_t(mantissa / 1000000000000000000ull));
    auto multiply = [&big](uint32_t factor) {
        uint64_t carry = 0;
        for (uint32_t& limb : big) {
            const uint64_t product = (uint64_t)limb * factor + carry;
            limb = uint32_t(product % 1000000000u);
            carry = product / 1000000000u;
        }
        while (carry) {
            big.push_back(uint32_t(carry % 1000000000u));
            carry /= 1000000000u;
        }
    };
    int pointShift = 0;
    for (int e = binaryExp; e > 0; e -= 16)
        multiply(1u << std::min(e, 16));
    for (int e = -binaryExp; e > 0; e -= 13) {
        uint32_t factor = 1;
        for (int i = 0; i < std::min(e, 13); ++i)
            factor *= 5;
        multiply(factor);
    }
    if (binaryExp < 0)
        pointShift = -binaryExp;
    while (big.size() > 1 && big.back() == 0)
        big.pop_back();
    std::string text = std::to_string(big.back());
    for (size_t i = big.size() - 1; i-- > 0;) {
        const std::string limb = std::to_string(big[i]);
        text.append(9 - limb.size(), '0');
        text += limb;
    }
    const size_t trailing = text.find_last_not_of('0');
    digits = text.substr(0, trailing + 1);
    return int(text.size()) - 1 - pointShift;
}

// Rounds the digit string to `keep` digits, but never to more than 17: later places
// show as zeros. The first dropped digit alone decides (5 rounds up). A carry out of
// the first digit bumps the exponent.
void RoundDigits(std::string& digits, int& exponent, int keep)
{
    if (keep < 0) {
        digits.clear();
        return;
    }
    constexpr int kMaxSignificantDigits = 17;
    keep = std::min(keep, kMaxSignificantDigits);
    if ((size_t)keep >= digits.size())
        return;
    const char next = digits[(size_t)keep];
    const bool up = next >= '5';
    digits.resize((size_t)keep);
    if (!up)
        return;
    int i = keep - 1;
    while (i >= 0 && digits[(size_t)i] == '9')
        digits[(size_t)i--] = '0';
    if (i >= 0) {
        ++digits[(size_t)i];
    } else {
        digits.insert(digits.begin(), '1');
        digits.pop_back();
        ++exponent;
        if (digits.empty())
            digits = "1";
    }
}

// @func 0x0072F8F8 GenerateFloatBody
// _Genld: lays out an already rounded decimal digit string as the body of a
// %e, %f or %g field. `digits` are significant digits, `exponent` the decimal
// exponent of the first one; missing digits are zeros. %g picks %e or %f
// from the exponent and drops trailing zeros unless '#' is given; '#' also
// keeps the decimal point when no fraction digits follow.
std::string GenerateFloatBody(char conversion, const std::string& digits, int exponent, int precision, bool alternate)
{
    auto digitAt = [&digits](int i) { return i >= 0 && (size_t)i < digits.size() ? digits[(size_t)i] : '0'; };
    const bool upper = conversion == 'E' || conversion == 'G' || conversion == 'F';
    char style = char(std::tolower((unsigned char)conversion));
    bool trimZeros = false;
    if (style == 'g') {
        const int significant = precision == 0 ? 1 : precision;
        trimZeros = !alternate;
        if (exponent < -4 || exponent >= significant) {
            style = 'e';
            precision = significant - 1;
        } else {
            style = 'f';
            precision = significant - 1 - exponent;
        }
    }
    std::string body;
    std::string fraction;
    if (style == 'f') {
        if (exponent < 0) {
            body = "0";
        } else {
            for (int i = 0; i <= exponent; ++i)
                body += digitAt(i);
        }
        for (int i = 0; i < precision; ++i)
            fraction += digitAt(exponent + 1 + i);
    } else {
        body = digitAt(0);
        for (int i = 0; i < precision; ++i)
            fraction += digitAt(1 + i);
    }
    if (trimZeros) {
        const size_t last = fraction.find_last_not_of('0');
        fraction.resize(last == std::string::npos ? 0 : last + 1);
    }
    if (!fraction.empty() || alternate)
        body += '.';
    body += fraction;
    if (style == 'e') {
        body += upper ? 'E' : 'e';
        body += exponent < 0 ? '-' : '+';
        const int magnitude = exponent < 0 ? -exponent : exponent;
        if (magnitude < 10)
            body += '0';
        body += std::to_string(magnitude);
    }
    return body;
}

// Hexadecimal %a body: "1.hhhp+d" with the mantissa rounded to the
// precision (all significant nibbles when none is given).
std::string HexFloatBody(double value, int precision, bool upper, bool alternate)
{
    const char* hex = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    std::string body = upper ? "0X" : "0x";
    if (value == 0.0) {
        body += '0';
        if (precision > 0 || alternate)
            body += '.';
        body.append(precision > 0 ? (size_t)precision : 0, '0');
        body += upper ? "P+0" : "p+0";
        return body;
    }
    int exponent = 0;
    double fraction = std::frexp(value, &exponent);   // [0.5, 1)
    uint64_t bits = (uint64_t)std::ldexp(fraction, 53); // 53 significant bits, top bit set
    exponent -= 1;
    uint64_t lead = 1;
    uint64_t nibbles = (bits & ((1ull << 52) - 1)) ;    // 13 nibbles after the point
    int count = 13;
    if (precision >= 0 && precision < 13) {
        const int drop = (13 - precision) * 4;
        const uint64_t half = 1ull << (drop - 1);
        const uint64_t rest = nibbles & ((1ull << drop) - 1);
        nibbles >>= drop;
        if (rest > half || (rest == half && (nibbles & 1)))
            ++nibbles;
        if (nibbles >> (precision * 4)) {
            nibbles &= (1ull << (precision * 4)) - 1;
            ++lead;
        }
        count = precision;
    } else if (precision < 0) {
        while (count > 0 && (nibbles & 0xF) == 0) {
            nibbles >>= 4;
            --count;
        }
    }
    body += hex[lead];
    std::string fractionText;
    for (int i = count - 1; i >= 0; --i)
        fractionText += hex[(nibbles >> (i * 4)) & 0xF];
    if (precision > 13)
        fractionText.append((size_t)precision - 13, '0');
    if (!fractionText.empty() || alternate)
        body += '.';
    body += fractionText;
    body += upper ? 'P' : 'p';
    body += exponent < 0 ? '-' : '+';
    body += std::to_string(exponent < 0 ? -exponent : exponent);
    return body;
}

// @func 0x0072DB70 FormatFloat
// _Ldtob: renders a floating-point conversion (%e %f %g %a and their capital
// forms, "inf"/"nan" included) into `out`: the sign prefix, then the digits
// from the exact decimal expansion rounded to the precision and laid out by
// GenerateFloatBody, padded to the field width.
void FormatFloat(const PrintSpec& spec, long double longValue, std::string& out)
{
    const double value = (double)longValue;
    const char conversion = spec.conversion;
    const bool upper = std::isupper((unsigned char)conversion) != 0;
    const bool alternate = std::strchr(spec.flags, '#') != nullptr;
    std::string prefix;
    if (std::signbit(value))
        prefix = "-";
    else if (std::strchr(spec.flags, '+'))
        prefix = "+";
    else if (std::strchr(spec.flags, ' '))
        prefix = " ";
    const double magnitude = std::fabs(value);
    if (std::isnan(value) || std::isinf(value)) {
        const char* text = std::isnan(value) ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf");
        EmitPaddedField(spec, prefix, 0, text, false, out);
        return;
    }
    const char style = char(std::tolower((unsigned char)conversion));
    if (style == 'a') {
        EmitPaddedField(spec, prefix, 0, HexFloatBody(magnitude, spec.precision, upper, alternate), true, out);
        return;
    }
    const int precision = spec.precision >= 0 ? spec.precision : 6;
    std::string digits;
    int exponent = 0;
    if (magnitude != 0.0)
        exponent = ExactDecimalDigits(magnitude, digits);
    // Number of significant digits the layout will show.
    int keep;
    if (style == 'f')
        keep = exponent + 1 + precision;
    else if (style == 'e')
        keep = 1 + precision;
    else
        keep = precision == 0 ? 1 : precision;
    if (!digits.empty()) {
        RoundDigits(digits, exponent, keep);
        if (digits.empty())
            exponent = 0; // rounded below the last shown place
    } else {
        exponent = 0;
    }
    // A carry may have moved the exponent; %f keeps its precision anyway.
    EmitPaddedField(spec, prefix, 0, GenerateFloatBody(conversion, digits, exponent, precision, alternate), true, out);
}

// @func 0x0072E54C FormatInteger
// _Litob: renders an integer conversion (%d %i %o %u %x %X) of `value`,
// first narrowed to the conversion's length modifier.
void FormatInteger(const PrintSpec& spec, long long value, std::string& out)
{
    const bool isSigned = spec.conversion == 'd' || spec.conversion == 'i';
    if (spec.length == 'H')
        value = isSigned ? (long long)(signed char)value : (long long)(unsigned char)value;
    else if (spec.length == 'h')
        value = isSigned ? (long long)(short)value : (long long)(unsigned short)value;
    else if (!spec.length)
        value = isSigned ? (long long)(int)value : (long long)(unsigned int)value;
    else if (spec.length == 'l' && !isSigned)
        value = (long long)(unsigned long)value;
    if (isSigned)
        AppendFormatted(out, SpecFormat(spec, "ll"), value);
    else
        AppendFormatted(out, SpecFormat(spec, "ll"), (unsigned long long)value);
}

// @func 0x0072ED30 EmitPaddedField
// _Putfld's output step: a field is its prefix (sign, "0x"), leading zeros
// and body text. Up to the field width, spaces go in front, or after it
// with the '-' flag; the '0' flag (numeric fields) pads with zeros between
// prefix and body instead.
void EmitPaddedField(const PrintSpec& spec, const std::string& prefix, size_t zeros, const std::string& body,
                     bool numeric, std::string& out)
{
    const size_t length = prefix.size() + zeros + body.size();
    const size_t width = spec.width > 0 ? size_t(spec.width) : 0;
    const size_t pad = width > length ? width - length : 0;
    const bool left = std::strchr(spec.flags, '-') != nullptr;
    const bool zeroPad = numeric && !left && std::strchr(spec.flags, '0') != nullptr;
    if (!left && !zeroPad)
        out.append(pad, ' ');
    out += prefix;
    out.append(zeros + (zeroPad ? pad : 0), '0');
    out += body;
    if (left)
        out.append(pad, ' ');
}

// @func 0x0072EB0C FormatWideString
// The %ls / %lc field: the wide text (one character for %lc) is converted
// to multibyte characters, stopping before a character that would exceed
// the precision in bytes, then padded like a %s field. An unconvertible
// character makes the field fail (-1 from printf, errno EILSEQ).
bool FormatWideString(const PrintSpec& spec, const wchar_t* text, size_t length, std::string& out)
{
    std::string converted;
    std::mbstate_t state{};
    const size_t limit = spec.precision >= 0 ? size_t(spec.precision) : SIZE_MAX;
    for (size_t i = 0; i < length && text[i] != L'\0'; ++i) {
        char bytes[MB_LEN_MAX];
        const int count = WcToMb(bytes, text[i], &state);
        if (count < 0)
            return false;
        if (converted.size() + size_t(count) > limit)
            break;
        converted.append(bytes, size_t(count));
    }
    EmitPaddedField(spec, std::string(), 0, converted, false, out);
    return true;
}

// @func 0x00724CE4 FormatField
// _Putfld: fetches the argument of one conversion and renders its field text
// into `out`. `written` is the count so far (for %n). Returns false for an
// unknown conversion.
bool FormatField(const PrintSpec& spec, va_list* args, int written, std::string& out)
{
    switch (spec.conversion) {
    case '%':
        out += '%';
        return true;
    case 'c':
        if (spec.length == 'l') {
            const wchar_t wc = wchar_t(va_arg(*args, wint_t));
            PrintSpec whole = spec;
            whole.precision = -1;
            return FormatWideString(whole, &wc, 1, out);
        }
        AppendFormatted(out, SpecFormat(spec, ""), va_arg(*args, int));
        return true;
    case 's': {
        if (spec.length == 'l') {
            const wchar_t* wide = va_arg(*args, const wchar_t*);
            if (wide)
                return FormatWideString(spec, wide, SIZE_MAX, out);
            AppendFormatted(out, SpecFormat(spec, ""), "(null)");
            return true;
        }
        const char* text = va_arg(*args, const char*);
        if (!text)
            text = "(null)";
        const size_t length = spec.precision >= 0 ? strnlen(text, size_t(spec.precision)) : std::strlen(text);
        EmitPaddedField(spec, std::string(), 0, std::string(text, length), false, out);
        return true;
    }
    case 'p':
        AppendFormatted(out, SpecFormat(spec, ""), va_arg(*args, void*));
        return true;
    case 'n':
        switch (spec.length) {
        case 'H': *va_arg(*args, signed char*) = (signed char)written; break;
        case 'h': *va_arg(*args, short*) = (short)written; break;
        case 'l': *va_arg(*args, long*) = written; break;
        case 'q': *va_arg(*args, long long*) = written; break;
        default: *va_arg(*args, int*) = written; break;
        }
        return true;
    case 'd': case 'i': case 'o': case 'u': case 'x': case 'X': {
        // Every integer is widened to 64 bits and narrowed back by the length.
        long long value;
        switch (spec.length) {
        case 'q': value = va_arg(*args, long long); break;
        case 'l': value = va_arg(*args, long); break;
        case 'j': value = (long long)va_arg(*args, intmax_t); break;
        case 'z': value = (long long)va_arg(*args, size_t); break;
        case 't': value = (long long)va_arg(*args, ptrdiff_t); break;
        default: value = va_arg(*args, int); break;
        }
        FormatInteger(spec, value, out);
        return true;
    }
    case 'a': case 'A': case 'e': case 'E': case 'f': case 'F': case 'g': case 'G':
        FormatFloat(spec, spec.length == 'L' ? va_arg(*args, long double) : va_arg(*args, double), out);
        return true;
    default:
        return false;
    }
}

} // namespace

// @func 0x00724620 FormatToSink
// _Printf(): formats `fmt` with `args` and passes the text to `sink`, literal
// runs as they are and each conversion through FormatField. Returns the number
// of characters produced, or -1 if formatting failed or the sink reported an
// error.
int FormatToSink(PrintSink sink, void* state, const char* fmt, va_list args)
{
    va_list ap;
    va_copy(ap, args);
    int total = 0;
    bool ok = true;
    std::string field;
    while (ok && *fmt) {
        const char* literal = fmt;
        while (*fmt && *fmt != '%')
            ++fmt;
        if (fmt != literal) {
            ok = sink(state, literal, size_t(fmt - literal)) != nullptr;
            total += int(fmt - literal);
            continue;
        }
        ++fmt;
        PrintSpec spec;
        if (!ParsePrintSpec(fmt, &ap, spec)) {
            ok = false;
            break;
        }
        field.clear();
        if (!FormatField(spec, &ap, total, field)) {
            ok = false;
            break;
        }
        if (!field.empty()) {
            ok = sink(state, field.data(), field.size()) != nullptr;
            total += int(field.size());
        }
    }
    va_end(ap);
    return ok ? total : -1;
}

// ---------------------------------------------------------------------------
// SPU printf engine
//
// The same _Printf / _Putfld steps, but the format and the arguments are
// read out of a client's memory image (see SpuPrintf.h) instead of coming
// from a va_list: the console reads them from the SPU's local store with
// sys_spu_thread_read_ls one item at a time.
// ---------------------------------------------------------------------------
namespace {

constexpr uint32_t kSpuArgSlot = 16;

// @func 0x0072FFFC ReadStoreByte
bool ReadStoreByte(const SpuPrintfStore& store, uint32_t address, uint8_t& out)
{
    if (!store.data || address >= store.size)
        return false;
    out = store.data[address];
    return true;
}

// @func 0x00730038 ReadStoreWord
// @func 0x00730C64 ReadStoreWord
// @func 0x00730CA0 ReadStoreWord
bool ReadStoreWord(const SpuPrintfStore& store, uint32_t address, uint32_t& out)
{
    if (!store.data || address > store.size || store.size - address < sizeof out)
        return false;
    std::memcpy(&out, store.data + address, sizeof out);
    return true;
}

bool ReadStoreDoubleWord(const SpuPrintfStore& store, uint32_t address, uint64_t& out)
{
    if (!store.data || address > store.size || store.size - address < sizeof out)
        return false;
    std::memcpy(&out, store.data + address, sizeof out);
    return true;
}

// @func 0x00730634 ReadStoreBytes
// Copies `count` bytes; false (with the bytes before it copied) when the
// range leaves the store.
bool ReadStoreBytes(const SpuPrintfStore& store, uint32_t address, char* out, uint32_t count)
{
    for (uint32_t i = 0; i < count; ++i) {
        uint8_t byte = 0;
        if (!ReadStoreByte(store, address + i, byte))
            return false;
        out[i] = char(byte);
    }
    return true;
}

// @func 0x00730CDC WriteStoreWord
bool WriteStoreWord(const SpuPrintfStore& store, uint32_t address, uint32_t value)
{
    if (!store.data || address > store.size || store.size - address < sizeof value)
        return false;
    std::memcpy(store.data + address, &value, sizeof value);
    return true;
}

// @func 0x00730D00 WriteStoreDoubleWord
bool WriteStoreDoubleWord(const SpuPrintfStore& store, uint32_t address, uint64_t value)
{
    if (!store.data || address > store.size || store.size - address < sizeof value)
        return false;
    std::memcpy(store.data + address, &value, sizeof value);
    return true;
}

// The arguments of one request, taken slot by slot.
struct StoreArgs {
    const SpuPrintfStore& store;
    uint32_t next;   // address of the next argument slot

    uint32_t Word()
    {
        uint32_t value = 0;
        ReadStoreWord(store, next, value);
        next += kSpuArgSlot;
        return value;
    }
    uint64_t DoubleWord()
    {
        uint64_t value = 0;
        ReadStoreDoubleWord(store, next, value);
        next += kSpuArgSlot;
        return value;
    }
};

// A NUL-terminated string at `address` (at most `limit` bytes of it).
std::string ReadStoreString(const SpuPrintfStore& store, uint32_t address, size_t limit)
{
    // Read in quadword-sized pieces, clipped to the store, up to the NUL.
    std::string text;
    char piece[16];
    while (text.size() < limit && address < store.size) {
        const uint32_t count = uint32_t(std::min<size_t>({ sizeof piece, limit - text.size(), store.size - address }));
        if (!ReadStoreBytes(store, address, piece, count))
            break;
        const size_t used = strnlen(piece, count);
        text.append(piece, used);
        if (used < count)
            break;
        address += count;
    }
    return text;
}

// @func 0x007306F0 EmitStoreString
// The %s field: the text is read from the store (up to the precision), a
// null address prints "(null)", and the field is padded to its width.
void EmitStoreString(const PrintSpec& spec, const SpuPrintfStore& store, uint32_t address, std::string& out)
{
    const size_t limit = spec.precision >= 0 ? size_t(spec.precision) : SIZE_MAX;
    std::string text;
    if (address == 0)
        text.assign("(null)", std::min<size_t>(6, limit));
    else
        text = ReadStoreString(store, address, limit);
    EmitPaddedField(spec, std::string(), 0, text, false, out);
}

// @func 0x00730D24 FormatStoreField
// _Putfld for a request: fetches the argument of one conversion from its
// slot and renders the field. %n writes the count back into the store.
bool FormatStoreField(const PrintSpec& spec, StoreArgs& args, int written, std::string& out)
{
    const bool wide = spec.length == 'q' || spec.length == 'j' || spec.length == 'z' || spec.length == 't';
    switch (spec.conversion) {
    case '%':
        out += '%';
        return true;
    case 'c':
        AppendFormatted(out, SpecFormat(spec, ""), int(args.Word()));
        return true;
    case 's':
        EmitStoreString(spec, args.store, args.Word(), out);
        return true;
    case 'p': {
        PrintSpec hex = spec;
        hex.conversion = 'x';
        std::strcat(hex.flags, std::strchr(hex.flags, '#') ? "" : "#");
        FormatInteger(hex, (long long)args.Word(), out);
        return true;
    }
    case 'n': {
        const uint32_t target = args.Word();
        if (spec.length == 'q')
            WriteStoreDoubleWord(args.store, target, uint64_t(int64_t(written)));
        else
            WriteStoreWord(args.store, target, uint32_t(written));
        return true;
    }
    case 'd': case 'i': case 'o': case 'u': case 'x': case 'X': {
        const long long value = wide ? (long long)args.DoubleWord() : (long long)(int32_t)args.Word();
        FormatInteger(spec, value, out);
        return true;
    }
    case 'a': case 'A': case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': {
        const uint64_t bits = args.DoubleWord();
        double value;
        std::memcpy(&value, &bits, sizeof value);
        FormatFloat(spec, value, out);
        return true;
    }
    default:
        return false;
    }
}

// @func 0x00730074 FormatFromStore
// _Printf for a request: the format string is read from the store at the
// address in the block's first slot, the arguments from the slots after it.
int FormatFromStore(PrintSink sink, void* state, const SpuPrintfStore& store, uint32_t argsOffset)
{
    uint32_t formatAddress = 0;
    if (!ReadStoreWord(store, argsOffset, formatAddress))
        return -1;
    const std::string format = ReadStoreString(store, formatAddress, SIZE_MAX);
    StoreArgs args{ store, argsOffset + kSpuArgSlot };
    const char* fmt = format.c_str();
    int total = 0;
    std::string field;
    while (*fmt) {
        const char* literal = fmt;
        while (*fmt && *fmt != '%')
            ++fmt;
        if (fmt != literal) {
            if (!sink(state, literal, size_t(fmt - literal)))
                return -1;
            total += int(fmt - literal);
            continue;
        }
        ++fmt;
        PrintSpec spec;
        if (!ParsePrintSpecWith(fmt, [&args] { return int(args.Word()); }, spec))
            return -1;
        field.clear();
        if (!FormatStoreField(spec, args, total, field))
            return -1;
        if (!field.empty()) {
            if (!sink(state, field.data(), field.size()))
                return -1;
            total += int(field.size());
        }
    }
    return total;
}

} // namespace

// @func 0x0072F500 FormatSpuPrintf
// vsnprintf for a request: at most `size` - 1 characters and a terminator.
int FormatSpuPrintf(char* dst, size_t size, const SpuPrintfStore& store, uint32_t argsOffset)
{
    BoundedBuffer buffer{ dst, size ? size - 1 : 0 };
    const int length = FormatFromStore(WriteToBoundedBuffer, &buffer, store, argsOffset);
    if (size)
        *buffer.next = '\0';
    return length;
}

// ---------------------------------------------------------------------------
// scanf family
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// scanf engine
//
// The console's _Scanf: one loop over the format that reads through an input
// callback (ScanFromStream / ScanFromString), with one field parser per kind
// of conversion. Numbers are gathered into a text buffer and converted with
// the C library's strtoX functions, which is how the original works too.
// ---------------------------------------------------------------------------
namespace {

using ScanSource = int (*)(void* state, int c, bool get);

// The input side of a scan: reads and pushes back characters and counts how
// many have been consumed (for %n).
class ScanInput {
public:
    ScanInput(ScanSource source, void* state) : m_source(source), m_state(state) {}

    int Get()
    {
        const int c = m_source(m_state, 0, true);
        if (c == EOF)
            m_sawEof = true;
        else
            ++m_consumed;
        return c;
    }
    void Unget(int c)
    {
        if (c == EOF)
            return;
        m_source(m_state, c, false);
        --m_consumed;
    }
    // Skips white space; returns false at end of input.
    bool SkipSpace()
    {
        int c;
        while ((c = Get()) != EOF && std::isspace(c)) {
        }
        Unget(c);
        return c != EOF;
    }
    size_t Consumed() const { return m_consumed; }
    bool SawEof() const { return m_sawEof; }

private:
    ScanSource m_source;
    void* m_state;
    size_t m_consumed = 0;
    bool m_sawEof = false;
};

// One parsed conversion specification.
struct ScanSpec {
    bool suppress = false;   // '*'
    size_t width = 0;        // 0 = no limit given
    char length = 0;         // 'H' hh, 'h', 'l', 'q' ll, 'j', 'z', 't', 'L'
    char conversion = 0;
};

constexpr size_t kMaxNumberText = 512;

// Stores an integer result through the next argument, sized by the length modifier.
void StoreInteger(const ScanSpec& spec, va_list* args, unsigned long long value)
{
    switch (spec.length) {
    case 'H': *va_arg(*args, signed char*) = (signed char)value; break;
    case 'h': *va_arg(*args, short*) = (short)value; break;
    case 'l': *va_arg(*args, long*) = (long)value; break;
    case 'q': *va_arg(*args, long long*) = (long long)value; break;
    case 'j': *va_arg(*args, intmax_t*) = (intmax_t)value; break;
    case 'z': *va_arg(*args, size_t*) = (size_t)value; break;
    case 't': *va_arg(*args, ptrdiff_t*) = (ptrdiff_t)value; break;
    default: *va_arg(*args, int*) = (int)value; break;
    }
}

int DigitValue(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z')
        return c - 'A' + 10;
    return 99;
}

// @func 0x0072CD10 ScanInteger
// _Getint: reads one integer field (%d %i %o %u %x %X %p) and stores it.
// Returns false if no digits could be read.
bool ScanInteger(ScanInput& in, const ScanSpec& spec, va_list* args)
{
    int base = 10;
    switch (spec.conversion) {
    case 'i': base = 0; break;
    case 'o': base = 8; break;
    case 'x': case 'X': case 'p': base = 16; break;
    default: break;
    }
    size_t limit = spec.width ? std::min(spec.width, kMaxNumberText - 1) : kMaxNumberText - 1;
    char text[kMaxNumberText];
    size_t n = 0;
    int c = in.Get();
    if ((c == '+' || c == '-') && n < limit) {
        text[n++] = (char)c;
        c = in.Get();
    }
    if (c == '0' && n < limit && (base == 0 || base == 16)) {
        text[n++] = '0';
        c = in.Get();
        if ((c == 'x' || c == 'X') && n < limit) {
            text[n++] = (char)c;
            c = in.Get();
            base = 16;
        } else if (base == 0) {
            base = 8;
        }
    }
    if (base == 0)
        base = 10;
    bool digits = n > 0 && text[n - 1] == '0';
    while (n < limit && DigitValue(c) < base) {
        text[n++] = (char)c;
        digits = true;
        c = in.Get();
    }
    in.Unget(c);
    if (!digits)
        return false;
    text[n] = '\0';
    if (spec.suppress)
        return true;
    if (spec.conversion == 'p') {
        *va_arg(*args, void**) = (void*)(uintptr_t)std::strtoull(text, nullptr, 16);
        return true;
    }
    const bool isSigned = spec.conversion == 'd' || spec.conversion == 'i';
    const unsigned long long value = isSigned ? (unsigned long long)std::strtoll(text, nullptr, base)
                                              : std::strtoull(text, nullptr, base);
    StoreInteger(spec, args, value);
    return true;
}

// @func 0x0072F4F8 FieldTextToFloat
// _Getfloat's conversion step: the gathered field text (already checked to
// be a number) to its value (the console's _Stold with no end pointer).
long double FieldTextToFloat(const char* text)
{
    return std::strtold(text, nullptr);
}

// @func 0x0072BCF8 ScanFloat
// _Getfloat: reads one floating-point field (%a %e %f %g, decimal or hex,
// "inf"/"nan" included) and stores it as float, double or long double.
bool ScanFloat(ScanInput& in, const ScanSpec& spec, va_list* args)
{
    size_t limit = spec.width ? std::min(spec.width, kMaxNumberText - 1) : kMaxNumberText - 1;
    char text[kMaxNumberText];
    size_t n = 0;
    auto take = [&](int& c) {
        text[n++] = (char)c;
        c = in.Get();
    };
    int c = in.Get();
    if ((c == '+' || c == '-') && n < limit)
        take(c);

    bool digits = false;
    if (std::tolower(c) == 'i' || std::tolower(c) == 'n') {
        // "inf", "infinity" or "nan": letters only.
        while (n < limit && std::isalpha(c))
            take(c);
        digits = true;
    } else {
        bool hex = false;
        if (c == '0' && n < limit) {
            take(c);
            digits = true;
            if ((c == 'x' || c == 'X') && n < limit) {
                take(c);
                hex = true;
            }
        }
        auto isDigit = [&](int ch) { return hex ? std::isxdigit(ch) != 0 : std::isdigit(ch) != 0; };
        while (n < limit && isDigit(c)) {
            take(c);
            digits = true;
        }
        if (c == '.' && n < limit) {
            take(c);
            while (n < limit && isDigit(c)) {
                take(c);
                digits = true;
            }
        }
        const int expChar = hex ? 'p' : 'e';
        if (digits && std::tolower(c) == expChar && n < limit) {
            take(c);
            if ((c == '+' || c == '-') && n < limit)
                take(c);
            while (n < limit && std::isdigit(c))
                take(c);
        }
    }
    in.Unget(c);
    if (!digits)
        return false;
    text[n] = '\0';
    if (spec.suppress)
        return true;
    const long double value = FieldTextToFloat(text);
    if (spec.length == 'L')
        *va_arg(*args, long double*) = value;
    else if (spec.length == 'l')
        *va_arg(*args, double*) = double(value);
    else
        *va_arg(*args, float*) = float(value);
    return true;
}

// @func 0x0072D504 ScanString
// _Getstr: reads a %c, %s or %[...] field. `set`/`setLength` describe the
// scan set of %[ (without the brackets), `invert` its '^' form. Returns false
// if nothing matched.
bool ScanString(ScanInput& in, const ScanSpec& spec, va_list* args, const char* set, size_t setLength,
                bool invert)
{
    char* out = spec.suppress ? nullptr : va_arg(*args, char*);
    const size_t width = spec.width ? spec.width : (spec.conversion == 'c' ? 1 : SIZE_MAX);
    size_t count = 0;
    int c = 0;
    while (count < width) {
        c = in.Get();
        if (c == EOF)
            break;
        bool accept;
        if (spec.conversion == 'c')
            accept = true;
        else if (spec.conversion == 's')
            accept = !std::isspace(c);
        else
            accept = ScanSetContains(set, (unsigned char)c, setLength) != invert;
        if (!accept) {
            in.Unget(c);
            break;
        }
        if (out)
            out[count] = (char)c;
        ++count;
    }
    if (count == 0 || (spec.conversion == 'c' && count < width))
        return false;
    if (out && spec.conversion != 'c')
        out[count] = '\0';
    return true;
}

// @func 0x0072B8E8 ScanField
// _Getfld: parses one conversion of the format (after the '%'), reads its
// field and stores the result. Returns 1 when a value was assigned, 0 for
// fields that assign nothing (%n, suppressed ones), -1 on a matching failure.
// `fmt` is advanced past the specification.
int ScanField(ScanInput& in, const char*& fmt, va_list* args)
{
    ScanSpec spec;
    if (*fmt == '*') {
        spec.suppress = true;
        ++fmt;
    }
    while (std::isdigit((unsigned char)*fmt))
        spec.width = spec.width * 10 + size_t(*fmt++ - '0');
    if (std::strchr("hjltzL", *fmt) && *fmt) {
        spec.length = *fmt++;
        if (spec.length == 'h' && *fmt == 'h') {
            spec.length = 'H';
            ++fmt;
        } else if (spec.length == 'l' && *fmt == 'l') {
            spec.length = 'q';
            ++fmt;
        }
    }
    spec.conversion = *fmt;
    if (!spec.conversion)
        return -1;
    ++fmt;

    // Every conversion but %c, %n and %[ skips leading white space.
    if (!std::strchr("cn[", spec.conversion) && !in.SkipSpace())
        return -1;

    switch (spec.conversion) {
    case 'n':
        if (!spec.suppress)
            StoreInteger(spec, args, in.Consumed());
        return 0;
    case '%': {
        const int c = in.Get();
        if (c == '%')
            return 0;
        in.Unget(c);
        return -1;
    }
    case 'c':
    case 's':
        if (!ScanString(in, spec, args, nullptr, 0, false))
            return -1;
        return spec.suppress ? 0 : 1;
    case '[': {
        bool invert = false;
        if (*fmt == '^') {
            invert = true;
            ++fmt;
        }
        const char* set = fmt;
        if (*fmt == ']')
            ++fmt;   // a leading ']' is a member
        while (*fmt && *fmt != ']')
            ++fmt;
        const size_t setLength = size_t(fmt - set);
        if (*fmt == ']')
            ++fmt;
        if (!ScanString(in, spec, args, set, setLength, invert))
            return -1;
        return spec.suppress ? 0 : 1;
    }
    case 'd': case 'i': case 'o': case 'u': case 'x': case 'X': case 'p':
        if (!ScanInteger(in, spec, args))
            return -1;
        return spec.suppress ? 0 : 1;
    case 'a': case 'A': case 'e': case 'E': case 'f': case 'F': case 'g': case 'G':
        if (!ScanFloat(in, spec, args))
            return -1;
        return spec.suppress ? 0 : 1;
    default:
        return -1;
    }
}

} // namespace

// @func 0x007206E4 ScanFormatted
// _Scanf: reads input from `source` as described by `fmt`, storing through
// `args`. Returns the number of fields assigned, or EOF if the input ended
// before the first conversion.
int ScanFormatted(ScanSource source, void* state, const char* fmt, va_list args)
{
    ScanInput in(source, state);
    va_list ap;
    va_copy(ap, args);
    int assigned = 0;
    bool converted = false;
    while (*fmt) {
        const unsigned char f = (unsigned char)*fmt;
        if (std::isspace(f)) {
            in.SkipSpace();
            ++fmt;
            continue;
        }
        if (f != '%') {
            const int c = in.Get();
            if (c != f) {
                in.Unget(c);
                break;
            }
            ++fmt;
            continue;
        }
        ++fmt;
        const int result = ScanField(in, fmt, &ap);
        if (result < 0)
            break;
        converted = true;
        assigned += result;
    }
    va_end(ap);
    if (!converted && assigned == 0 && in.SawEof())
        return EOF;
    return assigned;
}

// @func 0x0071BD94 FScanf
// fscanf().
// NOTE: like fprintf, the original holds stdin's lock rather than `stream`'s.
int FScanf(FILE* stream, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const int result = ScanFormatted(ScanFromStream, stream, fmt, args);
    va_end(args);
    return result;
}

// @func 0x0071EC78 SScanf
// sscanf().
int SScanf(const char* src, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const char* cursor = src;
    const int result = ScanFormatted(ScanFromString, &cursor, fmt, args);
    va_end(args);
    return result;
}

// @func 0x0071BE2C ScanFromStream
// Input source of fscanf: `state` is the FILE.
int ScanFromStream(void* state, int c, bool get)
{
    FILE* stream = static_cast<FILE*>(state);
    return get ? std::fgetc(stream) : std::ungetc(c, stream);
}

// @func 0x0071EC38 ScanFromString
// Input source of sscanf: `state` points at the read cursor into the source
// string. The terminator reads as EOF; pushing back just steps the cursor back.
int ScanFromString(void* state, int c, bool get)
{
    const char** cursor = static_cast<const char**>(state);
    if (!get) {
        --*cursor;
        return c;
    }
    const unsigned char next = (unsigned char)**cursor;
    if (next == '\0')
        return EOF;
    ++*cursor;
    return next;
}

// @func 0x0072D458 ScanSetContains
// Membership test for a scanf "%[...]" scan set of `length` characters.
// "a-z" style ranges are honoured wherever a '-' has characters on both
// sides; a '-' at either end is an ordinary member.
bool ScanSetContains(const char* set, unsigned char c, size_t length)
{
    const unsigned char* p = reinterpret_cast<const unsigned char*>(set);
    while (length >= 3) {
        if (p[1] == '-') {
            if (p[0] <= c && c <= p[2])
                return true;
            p += 3;
            length -= 3;
        } else {
            if (p[0] == c)
                return true;
            ++p;
            --length;
        }
    }
    for (; length != 0; ++p, --length) {
        if (*p == c)
            return true;
    }
    return false;
}

} // namespace crt
