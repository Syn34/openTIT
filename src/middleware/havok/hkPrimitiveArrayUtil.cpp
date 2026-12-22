// See hkPrimitiveArrayUtil.h.
#include "middleware/havok/hkPrimitiveArrayUtil.h"

#include <algorithm>
#include <cstring>

#include "middleware/havok/hkClass.h"
#include "middleware/havok/hkStaticInit.h"

namespace hk::PrimitiveArrayUtil {
namespace {

// A half: the upper 16 bits of a float.
struct HalfValue {
    std::uint16_t bits;
};
struct BoolValue {
    std::uint8_t value;
};

template <typename T>
T fromReal(float value) { return static_cast<T>(value); }
template <>
BoolValue fromReal(float value) { return {std::uint8_t(value != 0.0f)}; }
template <>
HalfValue fromReal(float value)
{
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return {std::uint16_t(bits >> 16)};
}

template <typename T>
T fromInteger(std::int64_t value) { return static_cast<T>(value); }
template <>
BoolValue fromInteger(std::int64_t value) { return {std::uint8_t(value != 0)}; }
template <>
HalfValue fromInteger(std::int64_t value) { return fromReal<HalfValue>(float(value)); }

template <typename To, typename From>
To convertValue(From value) { return fromInteger<To>(std::int64_t(value)); }
template <typename To>
To convertValue(float value) { return fromReal<To>(value); }
template <typename To>
To convertValue(BoolValue value) { return fromInteger<To>(value.value); }
template <typename To>
To convertValue(HalfValue value)
{
    const std::uint32_t bits = std::uint32_t(value.bits) << 16;
    float real;
    std::memcpy(&real, &bits, sizeof real);
    return fromReal<To>(real);
}

template <typename From, typename To>
void convertElements(const data::Storage& source, const data::Storage& dest)
{
    const char* from = static_cast<const char*>(source.data);
    char* to = static_cast<char*>(dest.data);
    const int perElement = std::min(source.tupleCount, dest.tupleCount);
    for (int i = 0; i < source.size; ++i, from += source.stride, to += dest.stride)
        for (int k = 0; k < perElement; ++k) {
            From value;
            std::memcpy(&value, from + k * int(sizeof(From)), sizeof value);
            const To converted = convertValue<To>(value);
            std::memcpy(to + k * int(sizeof(To)), &converted, sizeof converted);
        }
}

// Calls fn with a value of the C++ type behind a reflected type; false for the others.
template <typename Fn>
bool withType(int type, Fn fn)
{
    switch (type) {
    case ClassMember::TYPE_BOOL: fn(BoolValue{}); return true;
    case ClassMember::TYPE_CHAR:
    case ClassMember::TYPE_INT8: fn(std::int8_t{}); return true;
    case ClassMember::TYPE_UINT8: fn(std::uint8_t{}); return true;
    case ClassMember::TYPE_INT16: fn(std::int16_t{}); return true;
    case ClassMember::TYPE_UINT16: fn(std::uint16_t{}); return true;
    case ClassMember::TYPE_INT32: fn(std::int32_t{}); return true;
    case ClassMember::TYPE_UINT32: fn(std::uint32_t{}); return true;
    case ClassMember::TYPE_INT64: fn(std::int64_t{}); return true;
    case ClassMember::TYPE_UINT64: fn(std::uint64_t{}); return true;
    case ClassMember::TYPE_REAL: fn(float{}); return true;
    case ClassMember::TYPE_HALF: fn(HalfValue{}); return true;
    default: return false;
    }
}

} // namespace

// NOTE: the console first packs a source with gaps and unpacks into a destination with
// gaps, so that its inner loops run over dense arrays; the result is the same.
// @func 0x007D7150 hkPrimitiveArrayUtil::convert
void convert(const data::Storage& source, const data::Storage& dest)
{
    if (source.size <= 0)
        return;
    const int from = int(source.type), to = int(dest.type);
    if (from == to) {
        const int bytes = ClassMember::getClassMemberTypeProperties(from).size *
                          std::min(source.tupleCount, dest.tupleCount);
        for (int i = 0; i < source.size; ++i)
            std::memcpy(static_cast<char*>(dest.data) + i * dest.stride,
                        static_cast<const char*>(source.data) + i * source.stride, std::size_t(bytes));
        return;
    }
    withType(from, [&](auto fromValue) {
        withType(to, [&](auto toValue) {
            convertElements<decltype(fromValue), decltype(toValue)>(source, dest);
        });
    });
}

} // namespace hk::PrimitiveArrayUtil
