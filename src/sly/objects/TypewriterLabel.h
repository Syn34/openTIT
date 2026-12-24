// openTIT - The game's own GUI label (GUI type 100, element "BinocucomLabel",
// vtable 0x00B1C9D0, 0x120 bytes): a label whose text is typed out one
// character at a time, followed by an optional "cursor" text (laid out after
// the last typed character and animated with it).
#pragma once

#include "ape/level/ApeGuiTypes.h"

#include <cstddef>
#include <cstdint>

namespace sly {
namespace objects {

struct TypewriterLabelDesc : ape::GuiLabelDesc {
    const char* cursor = nullptr;   // "cursor" (string table id or text)
};

class TypewriterLabel : public ape::ApeGuiLabel {
public:
    // Takes a formatted copy of the cursor text.
    explicit TypewriterLabel(const TypewriterLabelDesc& desc);
    ~TypewriterLabel() override;
    ape::ApeGuiObject* Clone(const char* name, ape::ApeGuiObject* parent, void* owner, bool recursive) const override;
    // GUI type 100.
    // @func 0x00762150 TypewriterLabel::GetType
    int32_t GetType() const override { return 100; }
    // Restarts the typing when the layout is dirty, types the characters
    // whose time has come (one per reveal interval), lays the cursor out
    // after them and animates the cursor glyphs; nothing while paused.
    void Tick(float dt) override;

    // Replaces the text without touching the string table id, keeping room
    // for the cursor glyphs (0x0024FA84).
    void SetTypedText(const char* text);

    float typeTimer = 0.0f;         // +0xEC time left before the next character (negative: due)
    uint32_t typedGlyphs = 0;       // +0xF0 glyphs typed so far
    size_t readPos = 0;             // +0xF4 next character of the text (a pointer on the console)
    float penX = 0.0f;              // +0xF8 where the next glyph goes
    float penY = 0.0f;              // +0xFC
    uint32_t line = 0;              // +0x100 line of the next glyph
    char* cursorText = nullptr;     // +0x104 owned (bucket allocation of cursorCapacity bytes)
    uint32_t cursorGlyphs = 0;      // +0x108 characters of the cursor text
    // +0x10C non-zero: the label does not tick at all. NOTE: its writer is
    // not identified.
    uint32_t paused = 0;
    uint32_t cursorCapacity = 0;    // +0x110

private:
    void SetCursorText(const char* cursor);
};

// GUI factory of the element "BinocucomLabel" (0x0024F758): a label with the
// "cursor" attribute; null without a font.
ape::ApeGuiObject* CreateTypewriterLabel(ape::xml::XmlDocument* doc, ape::xml::XmlElement* element,
                                         const ape::GuiObjectDesc& base, ape::ApeGuiObject* source);

} // namespace objects
} // namespace sly
