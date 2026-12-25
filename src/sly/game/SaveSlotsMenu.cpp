// openTIT - The save slot page, see SaveSlotsMenu.h.
#include "sly/game/SaveSlotsMenu.h"

#include "sly/game/PcTexts.h"

#include "ape/level/ApeGui.h"
#include "ape/xml/ApeStringTable.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudHooks.h"
#include "sly/save/SaveGame.h"
#include "sly/tuning/GameTuning.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

namespace sly {

namespace {

constexpr int kRowCount = kSaveSlotCount + 1;   // row = slot; row 0 is the autosave

// The rows are closer together and smaller than those of the extras page,
// which has nine in the same frame.
constexpr float kRowHeight = 45.0f;
constexpr float kAutoSaveGap = 12.0f;
constexpr float kRowScale = 0.85f;
constexpr float kTitleX = -360.0f;   // the titles start further left than the names of the extras

constexpr uint32_t kEvent_Accept = 5;
constexpr uint32_t kEvent_Back = 6;
constexpr uint32_t kEvent_ScreenOpen = 0x0C;
constexpr uint32_t kEvent_Refresh = 0x10;

constexpr uint32_t kPad_Square = 0x20;

// Pages and states the page hands over to (SlyGameMenuGate.cpp and
// SlyGameFrontEnd.cpp).
constexpr int kMenu_Pause = 4;
constexpr int kMenu_Load = 0x11;
constexpr uint8_t kFront_Main = 0x08;
constexpr uint8_t kFront_Load = 0x0B;

// Texts of the game's string table whose names are not known.
constexpr uint32_t kText_Autosave = 0xA8996FBCu;     // "Autosave -"
constexpr uint32_t kText_Delete = 0xBE128DBBu;       // "Delete file"
constexpr uint32_t kText_Damaged = 0xB4D57338u;      // "The save file cannot be used because the data is corrupted."

const char* const kYesNo = "$BUTTON_X $STR_YES   $BUTTON_CIRCLE $STR_NO";

enum class Question { None, Overwrite, Load, Delete };
// A chosen operation first waits until a running autosave is through.
enum class Work { None, SaveSoon, Saving, LoadSoon, Deleting };

struct PageState {
    bool saving = false;       // the page saves (else it loads)
    int focused = 0;
    Question question = Question::None;
    Work work = Work::None;
    SaveSlotInfo slots[kRowCount];
};
PageState g_page;

const char* RowName(int row) { return ape::TempFormat("Slot%02d", row); }

float RowY(int row) { return row == 0 ? 0.0f : kAutoSaveGap + kRowHeight * float(row); }

// One column of the page: a frame like `from` with a copy of its first label
// per row.
void BuildColumn(const char* name, ape::ApeGuiObject* page, ape::ApeGuiObject* from)
{
    ape::ApeGuiObject* first = from ? ape::FindGuiObject("Extra01", from) : nullptr;
    if (!first)
        return;
    ape::ApeGuiObject* column = from->Clone(name, page, page->owner, false);
    for (int row = 0; row < kRowCount; ++row) {
        ape::ApeGuiObject* label = first->Clone(RowName(row), column, page->owner, true);
        ape::Vec3 position = label->GetPosition();
        position.y = RowY(row);
        if (std::strcmp(name, "Data") == 0)
            position.x = kTitleX;
        label->SetPosition(position);
        label->SetScale({kRowScale, kRowScale, 1.0f, 0.0f});
        label->SetText("", false);
    }
}

// The page's frame next to the extras page's, whose parts it copies.
ape::ApeGuiObject* BuildGui(ape::ApeGuiObject* extras)
{
    ape::ApeGuiObject* page = extras->Clone("SaveSlots", extras->parent, extras->owner, false);
    for (const char* part : {"Header", "Desc"}) {
        if (ape::ApeGuiObject* object = ape::FindGuiObject(part, extras))
            object->Clone(part, page, page->owner, true);
    }
    BuildColumn("Number", page, ape::FindGuiObject("Cost", extras));
    BuildColumn("Data", page, ape::FindGuiObject("Data", extras));
    BuildColumn("Percent", page, ape::FindGuiObject("Menu", extras));
    return page;
}

// The part of the save page that stands where `part` of the extras page does.
const char* PartFor(const ape::ApeGuiObject* part)
{
    switch (part->nameHash) {
    case ape::NameHash("Header"): return "Header";
    case ape::NameHash("Desc"): return "Desc";
    case ape::NameHash("Cost"): return "Number";
    case ape::NameHash("Data"): return "Data";
    case ape::NameHash("Menu"): return "Percent";
    default: return nullptr;   // the masks have no use here
    }
}

void SetText(ape::ApeGuiObject* page, const char* part, const char* text)
{
    if (ape::ApeGuiObject* label = ape::FindGuiObject(part, page))
        label->SetText(text, false);
}

const char* GameText(uint32_t name, const char* fallback)
{
    const ape::StringTable* strings = ape::GetGuiStringTable();
    return strings ? strings->Find(name, fallback, true) : fallback;
}

std::string SavedAt(std::time_t time)
{
    char text[64] = "";
    if (const std::tm* local = std::localtime(&time)) {
        const int hour = local->tm_hour % 12 ? local->tm_hour % 12 : 12;
        char date[32];
        std::strftime(date, sizeof(date), "%b %d, %Y", local);
        std::snprintf(text, sizeof(text), "%s  %d:%02d %s", date, hour, local->tm_min,
                      local->tm_hour < 12 ? "AM" : "PM");
    }
    return text;
}

// The lines below the slots: what the chosen slot holds, or the question
// the player has to answer.
// NOTE: the console's system browser asked these, so the game's string table
// has no text for some of them.
std::string Description()
{
    const SaveSlotInfo& slot = g_page.slots[g_page.focused];
    switch (g_page.question) {
    case Question::Overwrite: return std::string(GetPcText(PcText::AskOverwrite)) + "\\n" + kYesNo;
    case Question::Load: return std::string(GetPcText(PcText::AskLoad)) + "\\n" + kYesNo;
    case Question::Delete: return std::string(GameText(kText_Delete, "Delete file")) + "?\\n" + kYesNo;
    case Question::None: break;
    }
    if (g_page.work != Work::None)
        return "";
    if (!slot.used)
        return "";
    std::string text = slot.damaged ? GameText(kText_Damaged, "") : slot.job.empty() ? slot.episode : slot.job;
    text += "\\n" + SavedAt(slot.savedAt);
    return text + "     $BUTTON_SQUARE " + GameText(kText_Delete, "Delete file");
}

void RefreshDescription(ape::ApeGuiObject* page)
{
    SetText(page, "Desc.Msg", Description().c_str());
}

void RefreshRow(ape::ApeGuiObject* page, int row)
{
    const SaveSlotInfo& slot = g_page.slots[row];
    std::string title = !slot.used ? GetPcText(PcText::EmptySlot) : slot.damaged ? "-" : slot.episode;
    if (row == kAutoSaveSlot)
        title = std::string(GameText(kText_Autosave, "Autosave -")) + " " + title;
    const std::string name = RowName(row);
    SetText(page, ("Data." + name).c_str(), title.c_str());
    SetText(page, ("Number." + name).c_str(), row == kAutoSaveSlot ? "" : std::to_string(row).c_str());
    SetText(page, ("Percent." + name).c_str(),
            slot.used && !slot.damaged ? (std::to_string(slot.completion) + "%").c_str() : "");
}

void RefreshPage(ape::ApeGuiObject* page)
{
    SetText(page, "Header.Msg", g_page.saving ? "$STR_SAVE_GAME" : "$STR_LOAD_GAME");
    for (int row = 0; row < kRowCount; ++row)
        RefreshRow(page, row);
    RefreshDescription(page);
}

// The row the focus starts on: loading offers the newest save, saving the
// slot used last, else the first empty one.
int StartRow()
{
    if (!g_page.saving) {
        int newest = kAutoSaveSlot;
        for (int row = 0; row < kRowCount; ++row) {
            if (g_page.slots[row].used && g_page.slots[row].savedAt > g_page.slots[newest].savedAt)
                newest = row;
        }
        return newest;
    }
    if (LastSaveSlot() >= 1 && LastSaveSlot() < kRowCount)
        return LastSaveSlot();
    for (int row = 1; row < kRowCount; ++row) {
        if (!g_page.slots[row].used)
            return row;
    }
    return 1;
}

ape::ApeGuiObject* PageGui() { return ape::FindGuiObject(kSaveSlotsGui, nullptr); }

void FadeOut(SlyGame& game)
{
    game.screenFade.Start(g_gameSaveTransitionTime.Get(), g_gameSaveColorStart.Get(), g_gameSaveColorEnd.Get(), false,
                          false);
}

} // namespace

void AddSaveSlotsPage(hud::HudObjectDef::MenuDef& menu)
{
    using Page = hud::HudObjectDef::MenuPageDef;
    using Field = hud::HudObjectDef::MenuFieldDef;
    const Page* extras = nullptr;
    for (uint32_t i = 0; i < menu.pageCount; ++i) {
        if (menu.pages[i].name == ape::NameHash("extras"))
            extras = &menu.pages[i];
    }
    ape::ApeGuiObject* extrasGui = ape::FindGuiObject("Common.3DElements.Extras", nullptr);
    if (!extras || !extrasGui)
        return;
    ape::ApeGuiObject* gui = PageGui();
    if (!gui)
        gui = BuildGui(extrasGui);

    Page page = *extras;
    page.name = kSaveSlotsPage;
    page.fields = static_cast<Field*>(std::calloc(extras->fieldCount, sizeof(Field)));
    page.fieldCount = 0;
    for (uint32_t i = 0; i < extras->fieldCount; ++i) {
        const Field& from = extras->fields[i];
        const char* part = from.object3d ? PartFor(from.object3d) : nullptr;
        if (!part && from.object)
            part = PartFor(from.object);
        ape::ApeGuiObject* object = part ? ape::FindGuiObject(part, gui) : nullptr;
        if (!object)
            continue;
        Field& to = page.fields[page.fieldCount++];
        to.objectName = from.objectName;
        // The extras page's parts hang either on their own frame or on the page's.
        to.object = from.object == extrasGui ? gui : object;
        to.object3d = from.object3d ? object : nullptr;
        to.label = nullptr;
    }

    auto* pages = static_cast<Page*>(std::calloc(menu.pageCount + 1, sizeof(Page)));
    std::memcpy(pages, menu.pages, menu.pageCount * sizeof(Page));
    pages[menu.pageCount++] = page;
    std::free(menu.pages);
    menu.pages = pages;
}

void SlyGame::OpenSaveSlots(bool saving)
{
    g_page.saving = saving;
    g_page.question = Question::None;
    g_page.work = Work::None;
    if (GetState(0) == 0)
        ChangeState(1, kFront_SaveSlots);
    else
        OpenMenu(kMenu_SaveSlots, 0);
}

bool SlyGame::SaveSlotsOpen() const
{
    return FrontEndSubStateIs(kFront_SaveSlots) || (GetState(0) != 0 && menu == kMenu_SaveSlots);
}

void SlyGame::OnSaveSlotFocus(const ape::GuiEvent& event)
{
    int row = 0;
    if (std::sscanf(event.object->name, "Slot%d", &row) != 1 || row < 0 || row >= kRowCount)
        return;
    g_page.focused = row;
    RefreshDescription(PageGui());
}

// The page's events. True refuses or uses up the event, except for the
// question whether an object may take the focus (false refuses that).
bool SlyGame::OnSaveSlotsEvent(const ape::GuiEvent& event)
{
    ape::ApeGuiObject* page = PageGui();
    const bool frontEnd = GetState(0) == 0;
    const bool busy = g_page.work != Work::None;
    const SaveSlotInfo& slot = g_page.slots[g_page.focused];

    switch (event.type) {
    case kEvent_ScreenOpen:
        for (int row = 0; row < kRowCount; ++row)
            g_page.slots[row] = ReadSaveSlot(row);
        g_page.focused = StartRow();
        RefreshPage(page);
        // The common handling takes the focus from here (index 0 holds the button to go back to).
        savedFocus[1] = ape::FindGuiObject(("Data." + std::string(RowName(g_page.focused))).c_str(), page);
        savedFocusPending[1] = 1;
        return false;

    case kEvent_Refresh:
        RefreshPage(page);
        return false;

    case kEvent_Accept:
        if (busy)
            return true;
        if (g_page.question == Question::None) {
            const bool possible = g_page.saving ? g_page.focused != kAutoSaveSlot : slot.used && !slot.damaged;
            if (!possible) {
                hud::PlayHudSound(sliderStopSound);
                return true;
            }
            hud::PlayHudSound(menuPageSound);
            if (g_page.saving && slot.used)
                g_page.question = Question::Overwrite;
            else if (!g_page.saving && !frontEnd)
                g_page.question = Question::Load;
            else
                g_page.work = g_page.saving ? Work::SaveSoon : Work::LoadSoon;
        } else {
            hud::PlayHudSound(menuPageSound);
            g_page.work = g_page.question == Question::Overwrite ? Work::SaveSoon
                        : g_page.question == Question::Load      ? Work::LoadSoon
                                                                 : Work::Deleting;
            g_page.question = Question::None;
        }
        RefreshDescription(page);
        return true;

    case kEvent_Back:
        if (busy)
            return true;
        hud::PlayHudSound(field_128600);
        if (g_page.question != Question::None) {
            g_page.question = Question::None;
            RefreshDescription(page);
            return true;
        }
        savedFocusPending[0] = 1;
        if (frontEnd)
            ChangeState(1, kFront_Main);
        else
            OpenMenu(kMenu_Pause, 0);
        return true;

    default:
        return false;
    }
}

// The focus stays on the slot a question is about or that is being written.
bool SlyGame::CanFocusSaveSlot() const
{
    return g_page.question == Question::None && g_page.work == Work::None;
}

void SlyGame::UpdateSaveSlots()
{
    ape::ApeGuiObject* page = PageGui();
    // An autosave that runs finishes first: there is one save at a time.
    const bool idle = SaveSystemState() == kSave_Idle && SubState() != 3;

    switch (g_page.work) {
    case Work::None: {
        const AppPlayer& pad = GetAppRuntime().players[ActivePlayer().padIndex % kLocalPlayerCount];
        if ((pad.inputFlags & pad.inputMask & kPad_Square) && g_page.question == Question::None &&
            g_page.slots[g_page.focused].used) {
            hud::PlayHudSound(menuPageSound);
            g_page.question = Question::Delete;
            RefreshDescription(page);
        }
        break;
    }

    case Work::SaveSoon:
        if (!idle)
            break;
        field_23 = 1;   // the pause menu stays open until the save is done
        RecordResumePoint();
        ChooseSaveSlot(g_page.focused);
        hud::ShowBusyElement();
        SaveGameToList(&progress, kSaveGameSize);
        g_page.work = Work::Saving;
        break;

    case Work::Saving:
    case Work::Deleting: {
        if (g_page.work == Work::Deleting && idle)
            ChooseSaveSlot(g_page.focused);
        else if (g_page.work == Work::Deleting && SubState() == 3)
            break;
        const int32_t result =
            g_page.work == Work::Saving ? SaveGameToList(&progress, kSaveGameSize) : DeleteGame();
        if (result != kSave_Success && result != kSave_Failed)
            break;
        if (g_page.work == Work::Saving) {
            hud::HideBusyElement();
            field_23 = 0;
            if (result == kSave_Success)
                stateFlags |= 0x80;
        }
        g_page.work = Work::None;
        g_page.slots[g_page.focused] = ReadSaveSlot(g_page.focused);
        RefreshPage(page);
        if (result == kSave_Failed) {
            hud::PlayHudSound(sliderStopSound);
            SetText(page, "Desc.Msg", GetPcText(PcText::SaveFailed));
        }
        break;
    }

    case Work::LoadSoon:
        if (!idle)
            break;
        g_page.work = Work::None;
        ChooseSaveSlot(g_page.focused);
        LoadGameFromList(&progress);
        FadeOut(*this);
        if (GetState(0) == 0) {
            ChangeState(1, kFront_Load);
        } else {
            field_23 = 1;
            OpenMenu(kMenu_Load, 0);
        }
        break;
    }
}

} // namespace sly
