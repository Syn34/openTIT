// openTIT - The entity module's level-change and shutdown entry points
// (defined in sly/entity/EntityUpdateJobs.cpp, which has no header for them).
#pragma once

namespace sly {
namespace entity {

// Destroys every entity; with `unload` the level's definitions go too (0x000CE110).
void ResetEntityModule(bool unload);
// ResetEntityModule(true) for the game's destructor (0x000CE5B0).
void ShutDownEntityModule();

} // namespace entity
} // namespace sly
