// hkDefaultError; see hkDefaultError.h.
#include "middleware/havok/hkDefaultError.h"

#include <cstdio>

#include "middleware/havok/hkStream.h"

namespace hk {

namespace {
constexpr int kMessageBufferSize = 0x800;
constexpr int kNoId = -1;
} // namespace

// @func 0x007DE250 hkDefaultError::hkDefaultError
// @func 0x007DE2B4 hkDefaultError::hkDefaultError (identical copy)
DefaultError::DefaultError(ReportFunction report, void* context) : m_report(report), m_context(context) {}

// @func 0x007DE318 hkDefaultError::~hkDefaultError
DefaultError::~DefaultError()
{
    m_disabledIds.clearAndDeallocate(ContainerHeapAllocator::s_alloc);
}

// @func 0x007DDE38 hkDefaultError::setEnabled
void DefaultError::setEnabled(int id, bool enabled)
{
    if (enabled)
        m_disabledIds.remove(std::uint32_t(id));
    else
        m_disabledIds.insert(ContainerHeapAllocator::s_alloc, std::uint32_t(id), 1);
}

// @func 0x007DE060 hkDefaultError::isEnabled
bool DefaultError::isEnabled(int id) const
{
    return m_disabledIds.getWithDefault(std::uint32_t(id), 0) == 0;
}

// @func 0x007DDE0C hkDefaultError::enableAll
void DefaultError::enableAll()
{
    m_disabledIds.clear();
}

// @func 0x007DE0BC hkDefaultError::message
int DefaultError::message(Message type, int id, const char* description, const char* file, int line)
{
    if (id == kNoId && !m_sectionIds.empty())
        id = m_sectionIds.back();
    if (!isEnabled(id))
        return 0;
    const char* what = "";
    bool withCallstack = false;
    switch (type) {
    case Message::Report: what = "Report"; break;
    case Message::Warning: what = "Warning"; break;
    case Message::Assert: what = "Assert"; withCallstack = true; break;
    case Message::Error: what = "Error"; withCallstack = true; break;
    }
    showMessage(what, id, description, file, line, withCallstack);
    return (type == Message::Assert || type == Message::Error) ? 1 : 0;
}

// @func 0x007DDD54 hkDefaultError::sectionBegin
void DefaultError::sectionBegin(int id, const char*)
{
    m_sectionIds.push_back(id);
}

// @func 0x007DDD40 hkDefaultError::sectionEnd
void DefaultError::sectionEnd()
{
    m_sectionIds.pop_back();
}

// NOTE: the console keeps a lazily created global hkStackTracer for the call stack.
// @func 0x007DDE9C hkDefaultError::showMessage
void DefaultError::showMessage(const char* what, int id, const char* description, const char* file, int line,
                               bool withCallstack)
{
    char buffer[kMessageBufferSize];
    if (id == 0 && !file)
        std::snprintf(buffer, sizeof buffer, "%s", description);
    else if (id == kNoId)
        std::snprintf(buffer, sizeof buffer, "%s(%d): %s: %s", file, line, what, description);
    else
        std::snprintf(buffer, sizeof buffer, "%s(%d): [0x%08X] %s: %s", file, line, unsigned(id), what,
                      description);
    m_report(buffer, m_context);

    if (!withCallstack)
        return;
    static StackTracer* s_tracer = new StackTracer();
    std::uintptr_t trace[128];
    const int numTrace = s_tracer->getStackTrace(trace, 128);
    if (numTrace > 2) {
        m_report("Stack trace is:\n", m_context);
        // The first two entries are this function and its caller inside hkError.
        s_tracer->dumpStackTrace(trace + 2, numTrace - 2, m_report, m_context);
    }
}

// The console looks the id up and ignores the answer.
// @func 0x00788814 game error reporter::message
int SilentError::message(Message, int id, const char*, const char*, int)
{
    (void)isEnabled(id);
    return 0;
}

} // namespace hk
