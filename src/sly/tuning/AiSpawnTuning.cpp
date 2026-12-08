// openTIT - AI spawn tuning variables (defaults; Scripts/Tuning.xml may override them).
#include "sly/tuning/AiSpawnTuning.h"

#include <limits>

namespace sly {

// @func 0x00456710 StaticInit_AiSpawnTuning
// @func 0x004566D8 StaticDestroy_AiSpawnTuning
// Compiler-generated initialiser/destructor pair for the globals of this file. (It also
// constructs a file-local zero vector pulled in from a shared header.)

// File-local "unset" sentinel (quiet NaN) from a shared header (0x010B16C0).
[[maybe_unused]] static const float s_unsetFloat = std::numeric_limits<float>::quiet_NaN();

ape::TuningFloat g_defaultNoSpawnDist("AI.DefaultNoSpawnDist", 2e+01f);

// @func 0x004570D8 StaticInit_EntityJobCounter
// Compiler-generated initialiser that follows this file: atomically clears
// the entity update jobs' counter (0x010B1780). NOTE: it belongs to the
// entity job module placed after this file (0x004567A8..), whose jobs are
// not ported; the port's counter starts at zero by itself.

} // namespace sly
