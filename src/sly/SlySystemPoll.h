// openTIT - The application's system event poll (SlyMain.cpp).
#pragma once

namespace sly {

// Pumps the system callbacks and folds the resulting event flags into
// g_appState. Returns false when the application must stop (0x0045C6AC).
bool PollSystemState();

} // namespace sly
