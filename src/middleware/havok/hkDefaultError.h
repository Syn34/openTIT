// hkDefaultError: Havok's error/warning/assert reporter. Messages go to a report
// function as formatted lines; ids can be disabled one by one, and errors raised
// inside a section carry the section's id when they have none of their own.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkMap.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

class DefaultError : public ReferencedObject {
public:
    using ReportFunction = void (*)(const char* text, void* context);
    enum class Message : int { Report = 0, Warning = 1, Assert = 2, Error = 3 };

    DefaultError(ReportFunction report, void* context);
    ~DefaultError() override;

    void setEnabled(int id, bool enabled);
    bool isEnabled(int id) const;
    void enableAll();

    // Reports the message if its id is enabled; returns whether the caller should stop
    // (asserts and errors).
    virtual int message(Message type, int id, const char* description, const char* file, int line);
    void sectionBegin(int id, const char* description);
    void sectionEnd();

    // Formats "file(line): [id] what: description" (or just the description without a
    // file) and passes it to the report function, followed by the call stack if asked.
    void showMessage(const char* what, int id, const char* description, const char* file, int line,
                     bool withCallstack);

private:
    HashMap<std::uint32_t> m_disabledIds;
    std::vector<int> m_sectionIds;
    ReportFunction m_report;
    void* m_context;
};

// The game's own reporter (vtable 0x00B21B00): keeps the id bookkeeping of the default one
// but never reports a message nor asks the caller to stop.
class SilentError : public DefaultError {
public:
    using DefaultError::DefaultError;
    int message(Message type, int id, const char* description, const char* file, int line) override;
};

} // namespace hk
