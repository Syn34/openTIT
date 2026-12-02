// openTIT - The level editor's piece catalogue.
#include "sly/game/LevelEditorPieces.h"

#include "ape/core/ApeString.h"
#include "ape/level/ApeLevelDef.h"
#include "ape/xml/ApeXml.h"
#include "sly/game/SlyGame.h"

#include <cstring>

namespace sly {

namespace {

constexpr uint32_t kElem_Pieces = 0x8CA8C745u;   // "Pieces"
constexpr uint32_t kElem_Group = 0x040EFE5Fu;    // "Group"
constexpr uint32_t kElem_Piece = 0x048992CEu;    // "Piece"
constexpr uint32_t kElem_Entity = 0x7A30D7E3u;   // "Entity"

// Group names by index (0x00AE9758).
constexpr uint32_t kGroupNames[kPieceGroupCount] = {0xD5F39F15u, 0x7E9ACC12u, 0x73B1E245u /* "Attach" */,
                                                    0xB314CC99u /* "Special" */};

std::vector<LevelEditorPiece> g_pieces[kPieceGroupCount];   // 0x010BD588

int FindGroup(uint32_t nameHash)
{
    for (int i = 0; i < kPieceGroupCount; ++i)
        if (kGroupNames[i] == nameHash)
            return i;
    return -1;
}

void ParsePiece(std::vector<LevelEditorPiece>& group, ape::xml::XmlElement* element)
{
    // NOTE: the console warns (with the document path) about pieces and
    // entities without a name or definition and about a fifth entity.
    const char* name = element->GetString("name");
    if (!name)
        return;
    LevelEditorPiece piece;
    std::strncpy(piece.name, name, sizeof piece.name - 1);
    for (ape::xml::XmlElement* entity = element->FirstChildElement(kElem_Entity); entity;
         entity = entity->NextSiblingElement(kElem_Entity)) {
        if (piece.entityCount >= LevelEditorPiece::kMaxEntities)
            continue;
        if (const char* def = entity->GetString("def"))
            piece.entities[piece.entityCount++].defHash = ape::HashNameNoCase(def);
    }
    group.push_back(piece);
}

} // namespace

std::vector<LevelEditorPiece>& LevelEditorPieces(int group)
{
    return g_pieces[group];
}

// @func 0x004905F4 ParseLevelEditorPieces
bool ParseLevelEditorPieces(ape::xml::XmlElement* element)
{
    const ape::ApeLevelDef* current = ape::GetCurrentLevelDef();
    if (!current || !g_game || ape::HashNameNoCase(current->name) != g_game->pendingLevelHash)
        return true;
    for (ape::xml::XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid() || child->GetNameHash() != kElem_Pieces)
            continue;
        for (ape::xml::XmlElement* groupElement = child->FirstChildElement(kElem_Group); groupElement;
             groupElement = groupElement->NextSiblingElement(kElem_Group)) {
            const char* name = groupElement->GetString("name");
            const int group = name ? FindGroup(ape::HashNameNoCase(name)) : -1;
            if (group < 0)
                continue;
            for (ape::xml::XmlElement* piece = groupElement->FirstChildElement(kElem_Piece); piece;
                 piece = piece->NextSiblingElement(kElem_Piece))
                ParsePiece(g_pieces[group], piece);
        }
    }
    return true;
}

void ReleaseLevelEditorPieces()
{
    for (std::vector<LevelEditorPiece>& group : g_pieces)
        group.clear();
}

} // namespace sly
