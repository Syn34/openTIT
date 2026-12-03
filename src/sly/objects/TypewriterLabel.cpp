// openTIT - The typewriter GUI label (see TypewriterLabel.h).
#include "sly/objects/TypewriterLabel.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/memory/ApeBucketAlloc.h"
#include "ape/xml/ApeXml.h"

#include <algorithm>

namespace sly {
namespace objects {

namespace {

constexpr size_t kFormatBufferSize = 0x1000;
constexpr uint32_t kMaxLines = 256;
constexpr uint32_t kAttr_Cursor = ape::AnimHash("cursor");

bool IsLineBreak(uint32_t c) { return c == '\n' || c == '\r'; }

// Vertical start of the text block for the label's vertical alignment.
float TextTop(float lineStep, uint32_t flags, uint32_t lines)
{
    return lineStep * -0.5f * float((flags >> 18) & 3) * float(lines);
}

} // namespace

void TypewriterLabel::SetCursorText(const char* cursor)
{
    if (!cursor)
        return;
    char buffer[kFormatBufferSize];
    buffer[0] = '\0';
    FormatState state;
    state.out = buffer;
    state.capacity = sizeof buffer;
    FormatText(cursor, state);
    if (!state.bytes)
        return;
    cursorCapacity = (state.bytes + 0x20u) & ~0x1Fu;
    cursorText = static_cast<char*>(ape::BucketAlloc(cursorCapacity));
    ape::StrCopy(cursorText, buffer);
    cursorGlyphs = state.chars;
}

TypewriterLabel::TypewriterLabel(const TypewriterLabelDesc& desc) : ApeGuiLabel(desc)
{
    SetCursorText(desc.cursor);
}

// @func 0x0024F2C8 TypewriterLabel::~TypewriterLabel
// @func 0x0024F328 TypewriterLabel::~TypewriterLabel (deleting)
TypewriterLabel::~TypewriterLabel()
{
    if (cursorText) {
        ape::BucketFree(cursorText, cursorCapacity);
        cursorText = nullptr;
    }
}

// @func 0x0024F3A0 TypewriterLabel::Clone
ape::ApeGuiObject* TypewriterLabel::Clone(const char* newName, ape::ApeGuiObject* newParent, void* newOwner,
                                          bool recursive) const
{
    TypewriterLabelDesc desc;
    FillCloneDesc(desc, newName, newParent, newOwner);
    desc.font = font;
    desc.text = text.c_str();
    desc.leading = leading;
    desc.tracking = tracking;
    desc.wrapWidth = wrapWidth;
    desc.field_94 = field_94;
    desc.fixedWidth = fixedWidth;
    desc.animMode = animMode;
    desc.animRate = 1.0f / animPeriod;
    desc.layoutNow = false;
    desc.cursor = cursorText;
    auto* copy = new TypewriterLabel(desc);
    if (recursive)
        CloneChildren(copy, newOwner);
    return copy;
}

// @func 0x0024FA84 TypewriterLabel::SetTypedText
void TypewriterLabel::SetTypedText(const char* newText)
{
    char buffer[kFormatBufferSize];
    buffer[0] = '\0';
    FormatState state;
    state.out = buffer;
    state.capacity = sizeof buffer;
    FormatText(newText, state);

    ReserveText(state.bytes);
    ReserveGlyphs(state.chars ? state.chars + cursorGlyphs : 0);
    if (state.bytes)
        text.assign(buffer, state.bytes);
    Invalidate();
}

// @func 0x0024FBA8 TypewriterLabel::Tick
void TypewriterLabel::Tick(float dt)
{
    if (paused)
        return;
    TickGlyphs(dt);
    if (!HasFlag(kFlag_Visible)) {
        ApeGuiObject::Tick(dt);
        return;
    }

    float timer = typeTimer;
    if (layoutDirty) {
        // Start over from the first character.
        const ape::Vec3 worldScale = GetWorldScale();
        const float space = GetSpaceWidth(worldScale);
        float offsets[kMaxLines];
        const uint32_t lines = ComputeLineOffsets(space, offsets, kMaxLines, worldScale);
        const float lineHeight = font ? font->GetLineHeight() : 0.0f;
        typedGlyphs = 0;
        line = 0;
        penX = offsets[0];
        penY = TextTop(lineHeight * worldScale.y * leading, flags, lines);
        std::fill(glyphs.begin(), glyphs.end(), ape::GuiLabelGlyph{});
        typeTimer = 0.0f;
        timer = 0.0f;
        readPos = 0;
        layoutDirty = false;
        revealTime = revealInterval * float(glyphCount);
    }

    if (readPos < text.size()) {
        typeTimer = timer - dt;
        if (typeTimer <= 0.0f) {
            const ape::Vec3 worldScale = GetWorldScale();
            const float lineStep = (font ? font->GetLineHeight() : 0.0f) * worldScale.y;
            const float space = GetSpaceWidth(worldScale);
            float offsets[kMaxLines];
            ComputeLineOffsets(space, offsets, kMaxLines, worldScale);
            const float spaceAdvance = space * (tracking + 1.0f);

            // Type every character that is due.
            float x = penX;
            float y = penY;
            uint32_t at = line;
            const char* cursor = text.c_str() + readPos;
            while (typeTimer < 0.0f && *cursor) {
                const uint32_t c = ape::DecodeGuiChar(cursor, nullptr, true);
                if (IsLineBreak(c)) {
                    if (at < kMaxLines - 1)
                        ++at;
                    y += lineStep * leading;
                    x = offsets[at];
                    continue;
                }
                if (c != ' ' && typedGlyphs < glyphs.size() &&
                    BuildGlyph(space, glyphs[typedGlyphs], c, x, y, worldScale, at)) {
                    ++typedGlyphs;
                    typeTimer += revealInterval;
                    continue;
                }
                x += spaceAdvance;
            }
            readPos = size_t(cursor - text.c_str());
            penX = x;
            penY = y;
            line = at;

            // The cursor follows the typed text.
            if (cursorText) {
                uint32_t slot = typedGlyphs;
                const char* p = cursorText;
                while (*p) {
                    const uint32_t c = ape::DecodeGuiChar(p, nullptr, true);
                    if (IsLineBreak(c)) {
                        ++at;
                        y += lineStep * leading;
                        x = offsets[std::min(at, kMaxLines - 1)];
                        continue;
                    }
                    if (c != ' ' && slot < glyphs.size() && BuildGlyph(space, glyphs[slot], c, x, y, worldScale, at)) {
                        ++slot;
                        continue;
                    }
                    x += spaceAdvance;
                }
            }
        }
    }

    // Animate the cursor glyphs.
    for (uint32_t i = 0; i < cursorGlyphs && typedGlyphs + i < glyphs.size(); ++i)
        glyphs[typedGlyphs + i].Tick(dt, animPeriod, animMode);

    ApeGuiObject::Tick(dt);
}

// @func 0x0024F758 CreateTypewriterLabel
ape::ApeGuiObject* CreateTypewriterLabel(ape::xml::XmlDocument* doc, ape::xml::XmlElement* element,
                                         const ape::GuiObjectDesc& base, ape::ApeGuiObject* source)
{
    TypewriterLabelDesc desc;
    static_cast<ape::GuiObjectDesc&>(desc) = base;
    ape::ReadGuiLabelDesc(doc, element, source, desc);
    element->GetStringOrNumber(kAttr_Cursor, &desc.cursor, nullptr);
    if (!desc.font)
        return nullptr;
    return new TypewriterLabel(desc);
}

} // namespace objects
} // namespace sly
