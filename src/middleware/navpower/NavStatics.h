// NavPower file-scope statics: the constant block every translation unit gets from the
// math header, the debug-parameter registry, the hierarchical timer registry and the
// runtime type-name table. Each original .cpp ran a compiler-generated static
// initializer (and a matching destructor stub) that built these; in the port they are
// ordinary C++ objects with constructors/destructors (see NavStatics.cpp).
#pragma once

#include <cfloat>
#include <cstdint>

namespace navpower {

struct Vec3f {
    float x, y, z;
};

// The math header defines its constants as `static const`, so every TU that includes it
// owns a private copy which the TU's static initializer fills in: a zero vector, an
// inverted (empty) bounds range, the unit axes, identity rotation rows and a few
// "half" vectors used for box centres.
struct HeaderConstants {
    Vec3f zero{0.0f, 0.0f, 0.0f};
    float emptyMin = FLT_MAX;   // start value for running minimum
    float emptyMax = -FLT_MAX;  // start value for running maximum
    Vec3f axisX{1.0f, 0.0f, 0.0f};
    Vec3f axisY{0.0f, 1.0f, 0.0f};
    Vec3f axisZ{0.0f, 0.0f, 1.0f};
    Vec3f one{1.0f, 1.0f, 1.0f};
    Vec3f half{0.5f, 0.5f, 0.5f};
    Vec3f halfX{0.5f, 0.0f, 0.0f};
    Vec3f halfY{0.0f, 0.5f, 0.0f};
    Vec3f halfZ{0.0f, 0.0f, 0.5f};
};

// Intrusive registry of named debug parameters, walked by the debug menu / text
// serialiser. Construction pushes the node at the head of the global list, destruction
// unlinks it.
class DebugParam {
public:
    explicit DebugParam(const char* name);
    virtual ~DebugParam();
    DebugParam(const DebugParam&) = delete;
    DebugParam& operator=(const DebugParam&) = delete;

    const char* Name() const { return name_; }
    DebugParam* Next() const { return next_; }
    static DebugParam* Head();

private:
    DebugParam* next_ = nullptr;
    DebugParam* prev_ = nullptr;
    const char* name_;
};

// Boolean switch bound to a variable; remembers the variable's value at registration
// as the default.
class BoolDebugParam : public DebugParam {
public:
    BoolDebugParam(const char* name, bool* value)
        : DebugParam(name), value_(value), defaultValue_(*value) {}
    ~BoolDebugParam() override;
    bool* Value() const { return value_; }
    bool Default() const { return defaultValue_; }

private:
    bool* value_;
    bool defaultValue_;
};

// Named profiling timer ("htimer"); registration order gives each one its index.
class HTimer {
public:
    explicit HTimer(const char* name);
    ~HTimer();
    HTimer(const HTimer&) = delete;
    HTimer& operator=(const HTimer&) = delete;

    const char* Name() const { return name_; }
    int Index() const { return index_; }
    static HTimer* Head();

private:
    HTimer* next_ = nullptr;
    HTimer* prev_ = nullptr;
    const char* name_;
    int index_;
};

// Runtime type / allocation-category ids: each registered name (class names such as
// "bfxMover", categories such as "paths" or "NBody pairs") gets the next 8-bit id.
uint8_t RegisterTypeName(const char* name);
const char* TypeNameOf(uint8_t id);

// Empty intrusive list head {first, last, count} used by several file-scope pools.
struct ListHead {
    void* first = nullptr;
    void* last = nullptr;
    uint32_t count = 0;
};

// Debug switches read outside their own translation unit (defined in NavStaticTUs.cpp).
namespace planner {
extern bool gDrawIslands, gDrawRefCount, gDrawObstacleLists, gDrawAreaPointers;
extern bool gPrintIslandGraph, gPrintIslandStats, gDrawSearchCache;
}
namespace replay { extern bool gWarnOnDivergence; }
namespace client_motion { extern bool gDrawNextCorners, gDrawFollowerData; }
namespace mover_manager { extern bool gDrawMoverIds; }

}  // namespace navpower
