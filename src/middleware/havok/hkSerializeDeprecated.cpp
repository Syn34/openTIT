// hkSerializeDeprecated (feature excluded); see hkSerializeDeprecated.h.
#include "middleware/havok/hkSerializeDeprecated.h"

namespace hk {

namespace {
const char kXmlNotLinked[] =
    "XML packfile support is not linked. Perhaps you have HK_EXCLUDE_FEATURE_SerializeDeprecatedPre700 in "
    "hkProductFeatures";
const char kVersioningNotLinked[] =
    "Packfile versioning support is not linked. Versioning packfiles at runtime was deprecated in Havok-7.0.0.\n"
    "To do so requires linking some deprecated code from Source/Common/Compat/Deprecated\n"
    "If you are using hkProductFeatures.cxx, ensure you do not define HK_EXCLUDE_FEATURE_SerializeDeprecatedPre700.\n"
    "Note that by default this pulls in a lot of code and data (mainly previous versions of hkClasses).\n"
    "Some extra effort is required to strip the unused code and data but it will still cost several hundred Kb.\n"
    "Alternatively, you can use Tools/PackfileConvert/AsseetCc2 to convert your packfiles the the latest version before loading.\n"
    "";

void report(SerializeErrorDetails* errorOut, const char* message)
{
    if (!errorOut)
        return;
    errorOut->id = SerializeErrorDetails::NotImplemented;
    errorOut->defaultMessage = message;
}
} // namespace

// @func 0x0084AB60 hkSerializeDeprecated::getInstance
SerializeDeprecated& SerializeDeprecated::getInstance()
{
    static SerializeDeprecated s_instance;
    return s_instance;
}

// @func 0x0084ABB4 hkSerializeDeprecated::saveXmlPackfile
int SerializeDeprecated::saveXmlPackfile(const void*, const void*, void*, const void*, void*,
                                         SerializeErrorDetails* errorOut)
{
    report(errorOut, kXmlNotLinked);
    return 1;
}

// @func 0x0084AC40 hkSerializeDeprecated::loadOldPackfile
void* SerializeDeprecated::loadOldPackfile(void*, const void*, SerializeErrorDetails* errorOut)
{
    report(errorOut, kVersioningNotLinked);
    return nullptr;
}

// @func 0x0084ABFC hkSerializeDeprecated::loadOldPackfileOnHeap
void* SerializeDeprecated::loadOldPackfileOnHeap(void*, const void*, SerializeErrorDetails* errorOut)
{
    report(errorOut, kVersioningNotLinked);
    return nullptr;
}

} // namespace hk
