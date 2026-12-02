// openTIT - The level editor's piece catalogue: the <Pieces> part of a
// level definition lists, per group, the pieces the editor can place (each
// made of up to four entity definitions).
#pragma once

#include <cstdint>
#include <vector>

namespace ape::xml { class XmlElement; }

namespace sly {

struct LevelEditorPiece {
    static constexpr int kMaxEntities = 4;
    char name[32] = {};                       // +0x00
    uint32_t entityCount = 0;                 // +0x20
    struct Entity {
        uint32_t defHash = 0;                 // entity definition name
        uint32_t field_04 = 0;                // NOTE: always zero when parsed
    } entities[kMaxEntities];                 // +0x24
};

// The four groups (0x010BD588, 0x14 bytes each).
enum LevelEditorGroup : int {
    kPieceGroup_D5F39F15 = 0,   // NOTE: group name unknown (hash 0xD5F39F15)
    kPieceGroup_7E9ACC12 = 1,   // NOTE: group name unknown (hash 0x7E9ACC12)
    kPieceGroup_Attach = 2,
    kPieceGroup_Special = 3,
    kPieceGroupCount = 4,
};

std::vector<LevelEditorPiece>& LevelEditorPieces(int group);

// Level definition handler: reads the pieces of the level the game is
// loading (only when the current definition is that level).
bool ParseLevelEditorPieces(ape::xml::XmlElement* element);
// Level unload: the catalogue is emptied.
void ReleaseLevelEditorPieces();

} // namespace sly
