// openTIT - Out-of-line instantiations of ApeBitFlags (the console had a
// copy for each word size used).
#include "ape/core/ApeBitFlags.h"

namespace ape {

template struct ApeBitFlags<uint32_t>;
template struct ApeBitFlags<uint8_t>;

} // namespace ape
