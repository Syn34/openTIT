#include "NavStatics.h"

namespace navpower {

namespace {
DebugParam* gDebugParamHead = nullptr;
HTimer* gTimerHead = nullptr;
int gTimerCount = 0;
constexpr int kMaxTypeNames = 256;
const char* gTypeNames[kMaxTypeNames] = {};
uint8_t gTypeNameCount = 0;
}  // namespace

// @func 0x00677CFC DebugParam::DebugParam
DebugParam::DebugParam(const char* name) : name_(name) {
    next_ = gDebugParamHead;
    prev_ = nullptr;
    if (next_) next_->prev_ = this;
    gDebugParamHead = this;
}

// @func 0x00677E38 DebugParam::~DebugParam
DebugParam::~DebugParam() {
    if (gDebugParamHead == this) gDebugParamHead = next_;
    if (next_) next_->prev_ = prev_;
    if (prev_) prev_->next_ = next_;
}

DebugParam* DebugParam::Head() { return gDebugParamHead; }

HTimer::HTimer(const char* name) : name_(name), index_(gTimerCount++) {
    next_ = gTimerHead;
    if (next_) next_->prev_ = this;
    gTimerHead = this;
}

HTimer::~HTimer() {
    if (gTimerHead == this) gTimerHead = next_;
    if (next_) next_->prev_ = prev_;
    if (prev_) prev_->next_ = next_;
}

HTimer* HTimer::Head() { return gTimerHead; }

// @func 0x0066F200 RegisterTypeName
// Ids start at 1; id 0 means "no type".
uint8_t RegisterTypeName(const char* name) {
    ++gTypeNameCount;
    gTypeNames[gTypeNameCount] = name;
    return gTypeNameCount;
}

const char* TypeNameOf(uint8_t id) { return gTypeNames[id]; }

}  // namespace navpower
