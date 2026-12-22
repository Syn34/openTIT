// openTIT - The setup screen's picture: a small software canvas and a line-drawn font.
#include "sly/SetupScreen.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace sly {

namespace {

struct Point {
    float x, y;
};
struct Color {
    float r, g, b;
};
struct Segment {
    Point a, b;
};

constexpr Color kBackgroundTop{ 22, 30, 52 };
constexpr Color kBackgroundBottom{ 10, 13, 24 };
constexpr Color kPanel{ 30, 41, 70 };
constexpr Color kOutline{ 98, 134, 196 };
constexpr Color kAccent{ 240, 190, 72 };
constexpr Color kHeading{ 245, 247, 252 };
constexpr Color kBody{ 176, 188, 212 };
constexpr Color kProblem{ 255, 142, 118 };
constexpr Color kFooter{ 122, 136, 166 };

float DistanceTo(const Segment& s, Point p)
{
    const float dx = s.b.x - s.a.x, dy = s.b.y - s.a.y;
    const float length2 = dx * dx + dy * dy;
    float t = length2 > 0.0f ? ((p.x - s.a.x) * dx + (p.y - s.a.y) * dy) / length2 : 0.0f;
    t = std::clamp(t, 0.0f, 1.0f);
    return std::hypot(p.x - (s.a.x + t * dx), p.y - (s.a.y + t * dy));
}

class Canvas {
public:
    Canvas(int width, int height) : m_width(width), m_height(height), m_pixels(size_t(width) * size_t(height) * 4)
    {
        for (int y = 0; y < height; ++y) {
            const float t = float(y) / float(std::max(1, height - 1));
            const Color c{ kBackgroundTop.r + (kBackgroundBottom.r - kBackgroundTop.r) * t,
                           kBackgroundTop.g + (kBackgroundBottom.g - kBackgroundTop.g) * t,
                           kBackgroundTop.b + (kBackgroundBottom.b - kBackgroundTop.b) * t };
            for (int x = 0; x < width; ++x)
                Blend(x, y, c, 1.0f);
        }
    }

    // Lines with round ends, `radius` to each side.
    void Stroke(const std::vector<Segment>& segments, float radius, Color color)
    {
        if (segments.empty())
            return;
        Point low = segments[0].a, high = segments[0].a;
        for (const Segment& s : segments) {
            for (const Point& p : { s.a, s.b }) {
                low = { std::min(low.x, p.x), std::min(low.y, p.y) };
                high = { std::max(high.x, p.x), std::max(high.y, p.y) };
            }
        }
        Fill(low, high, radius + 1.0f, color, [&](Point p) {
            float nearest = 1e9f;
            for (const Segment& s : segments)
                nearest = std::min(nearest, DistanceTo(s, p));
            return nearest - radius;
        });
    }

    void RoundedBox(Point low, Point high, float corner, Color color)
    {
        const Point centre{ (low.x + high.x) / 2, (low.y + high.y) / 2 };
        const Point half{ (high.x - low.x) / 2 - corner, (high.y - low.y) / 2 - corner };
        Fill(low, high, 1.0f, color, [&](Point p) {
            const float dx = std::max(std::fabs(p.x - centre.x) - half.x, 0.0f);
            const float dy = std::max(std::fabs(p.y - centre.y) - half.y, 0.0f);
            return std::hypot(dx, dy) - corner;
        });
    }

    std::vector<uint8_t> TakePixels() { return std::move(m_pixels); }

private:
    // Colours the pixels around the box whose signed distance to the shape is below zero.
    template <class Distance>
    void Fill(Point low, Point high, float margin, Color color, Distance distance)
    {
        const int x0 = std::max(0, int(low.x - margin)), x1 = std::min(m_width - 1, int(high.x + margin) + 1);
        const int y0 = std::max(0, int(low.y - margin)), y1 = std::min(m_height - 1, int(high.y + margin) + 1);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                Blend(x, y, color, std::clamp(0.5f - distance({ float(x) + 0.5f, float(y) + 0.5f }), 0.0f, 1.0f));
    }

    void Blend(int x, int y, Color c, float alpha)
    {
        if (alpha <= 0.0f)
            return;
        uint8_t* p = &m_pixels[(size_t(y) * size_t(m_width) + size_t(x)) * 4];
        const auto mix = [alpha](uint8_t under, float over) {
            return uint8_t(float(under) + (over - float(under)) * alpha + 0.5f);
        };
        p[0] = mix(p[0], c.r);
        p[1] = mix(p[1], c.g);
        p[2] = mix(p[2], c.b);
        p[3] = 255;
    }

    int m_width, m_height;
    std::vector<uint8_t> m_pixels;
};

// --- font ---------------------------------------------------------------------------
// Each character is drawn with a round pen. M moves, L draws a line and Q a curve (control
// point, end point). The baseline is y = 0, capitals are 14 high, small letters 10.
struct Glyph {
    float width;
    const char* path;
};

constexpr float kCapHeight = 14.0f;
constexpr float kLetterGap = 3.6f;
constexpr float kPenRadius = 0.95f;

const Glyph kGlyphs[95] = {
    { 2.4f, "" },                                                                             // space
    { 0, "M0 14L0 4.5M0 0L0 0.1" },                                                           // !
    { 4, "M0 14L0 10.5M4 14L4 10.5" },                                                        // "
    { 10, "M3 0L4.5 14M7 0L8.5 14M0.5 9.3L10.5 9.3M0 4.7L10 4.7" },                           // #
    { 9, "M8.7 11Q7.5 12.6 4.5 12.6Q0.6 12.6 0.6 9.9Q0.6 7.6 4.5 7Q9 6.3 9 3.8Q9 1.2 4.6 1.2Q1 1.2 0 3.4M4.5 15L4.5 -1" }, // $
    { 13, "M10.5 14L2.5 0M3 14Q0 14 0 10.8Q0 7.6 3 7.6Q6 7.6 6 10.8Q6 14 3 14M10 6.4Q7 6.4 7 3.2Q7 0 10 0Q13 0 13 3.2Q13 6.4 10 6.4" }, // %
    { 11, "M11 0L3 9Q1.4 14 4.8 14Q8.4 14 7.4 10.6Q6.5 8.8 3 7.4Q0 6 0 3.4Q0 0 4 0Q9.5 0 10 7" }, // &
    { 0, "M0 14L0 10.5" },                                                                    // '
    { 3.5f, "M3.5 15.5Q0 12 0 6.2Q0 0.5 3.5 -3" },                                            // (
    { 3.5f, "M0 15.5Q3.5 12 3.5 6.2Q3.5 0.5 0 -3" },                                          // )
    { 7, "M3.5 14L3.5 7M0.4 12.3L6.6 8.7M6.6 12.3L0.4 8.7" },                                 // *
    { 8, "M4 9.5L4 1.5M0 5.5L8 5.5" },                                                        // +
    { 0.6f, "M0.6 0.1L0 -2.6" },                                                              // ,
    { 5, "M0 5.2L5 5.2" },                                                                    // -
    { 0, "M0 0L0 0.1" },                                                                      // .
    { 6, "M0 -2L6 15" },                                                                      // /
    { 9, "M4.5 14Q0 14 0 7Q0 0 4.5 0Q9 0 9 7Q9 14 4.5 14" },                                  // 0
    { 4, "M0 11.5L4 14L4 0" },                                                                // 1
    { 9, "M0.3 10.8Q0.8 14 4.5 14Q8.6 14 8.6 10.4Q8.6 8 5.5 5.2L0 0L9 0" },                   // 2
    { 9, "M0.5 11.5Q1.5 14 4.5 14Q8.4 14 8.4 10.8Q8.4 7.6 4 7.6Q9 7.6 9 3.8Q9 0 4.5 0Q1 0 0 2.8" }, // 3
    { 10, "M7.5 0L7.5 14L0 4L10 4" },                                                         // 4
    { 9, "M8.2 14L1.4 14L0.6 7.4Q2.3 8.8 4.6 8.8Q9 8.8 9 4.5Q9 0 4.4 0Q1 0 0 2.6" },          // 5
    { 9, "M8 12.3Q7 14 4.8 14Q0 14 0 6Q0 0 4.6 0Q9 0 9 4.4Q9 8.7 4.7 8.7Q0.6 8.7 0 5" },      // 6
    { 9, "M0 14L9 14L3.5 0" },                                                                // 7
    { 9, "M4.5 7.6Q0.6 7.6 0.6 10.8Q0.6 14 4.5 14Q8.4 14 8.4 10.8Q8.4 7.6 4.5 7.6Q0 7.6 0 3.8Q0 0 4.5 0Q9 0 9 3.8Q9 7.6 4.5 7.6" }, // 8
    { 9, "M1 1.7Q2 0 4.2 0Q9 0 9 8Q9 14 4.4 14Q0 14 0 9.6Q0 5.3 4.3 5.3Q8.4 5.3 9 9" },       // 9
    { 0, "M0 0L0 0.1M0 8L0 8.1" },                                                            // :
    { 0.6f, "M0.6 0.1L0 -2.6M0.6 8L0.6 8.1" },                                                // ;
    { 8, "M8 10L0 5.5L8 1" },                                                                 // <
    { 8, "M0 7.5L8 7.5M0 3.5L8 3.5" },                                                        // =
    { 8, "M0 10L8 5.5L0 1" },                                                                 // >
    { 8, "M0 11.3Q0.8 14 4 14Q8 14 8 10.8Q8 8.6 5.6 7.4Q4 6.5 4 4.2M4 0L4 0.1" },             // ?
    { 14, "M10 10L10 4.5Q10 2.6 11.8 2.6Q14 2.6 14 6.5Q14 14 7 14Q0 14 0 6Q0 -2 7.5 -2M10 6.5Q10 10 7 10Q4 10 4 6.3Q4 2.8 7 2.8Q10 2.8 10 6.5" }, // @
    { 11, "M0 0L5.5 14L11 0M2 5L9 5" },                                                       // A
    { 9, "M0 0L0 14L5 14Q8.5 14 8.5 10.7Q8.5 7.5 5 7.5L0 7.5M5 7.5Q9 7.5 9 3.8Q9 0 5 0L0 0" }, // B
    { 10, "M10 11.5Q8.5 14 5.5 14Q0 14 0 7Q0 0 5.5 0Q8.5 0 10 2.5" },                         // C
    { 10, "M0 0L0 14L4 14Q10 14 10 7Q10 0 4 0L0 0" },                                         // D
    { 8, "M8 14L0 14L0 0L8 0M0 7.3L7 7.3" },                                                  // E
    { 8, "M8 14L0 14L0 0M0 7.3L7 7.3" },                                                      // F
    { 10.5f, "M10 11.5Q8.5 14 5.5 14Q0 14 0 7Q0 0 5.5 0Q10.5 0 10.5 6L6 6" },                 // G
    { 10, "M0 0L0 14M10 0L10 14M0 7.3L10 7.3" },                                              // H
    { 0, "M0 0L0 14" },                                                                       // I
    { 6, "M6 14L6 4Q6 0 3 0Q0 0 0 3.5" },                                                     // J
    { 9.4f, "M0 0L0 14M9 14L0 5.5M3.2 8.5L9.4 0" },                                           // K
    { 7.5f, "M0 14L0 0L7.5 0" },                                                              // L
    { 12, "M0 0L0 14L6 4L12 14L12 0" },                                                       // M
    { 10, "M0 0L0 14L10 0L10 14" },                                                           // N
    { 12, "M6 14Q0 14 0 7Q0 0 6 0Q12 0 12 7Q12 14 6 14" },                                    // O
    { 9, "M0 0L0 14L5 14Q9 14 9 10.2Q9 6.4 5 6.4L0 6.4" },                                    // P
    { 12, "M6 14Q0 14 0 7Q0 0 6 0Q12 0 12 7Q12 14 6 14M7.5 3.5L12 -1" },                      // Q
    { 9.4f, "M0 0L0 14L5 14Q9 14 9 10.2Q9 6.4 5 6.4L0 6.4M4.5 6.4L9.4 0" },                   // R
    { 9, "M8.7 11.6Q7.5 14 4.5 14Q0.4 14 0.4 10.6Q0.4 7.9 4.5 7.2Q9 6.4 9 3.5Q9 0 4.6 0Q1 0 0 2.8" }, // S
    { 10, "M5 0L5 14M0 14L10 14" },                                                           // T
    { 10, "M0 14L0 5Q0 0 5 0Q10 0 10 5L10 14" },                                              // U
    { 10, "M0 14L5 0L10 14" },                                                                // V
    { 14, "M0 14L3.5 0L7 11L10.5 0L14 14" },                                                  // W
    { 10, "M0 0L10 14M0 14L10 0" },                                                           // X
    { 10, "M0 14L5 7L10 14M5 7L5 0" },                                                        // Y
    { 9, "M0 14L9 14L0 0L9 0" },                                                              // Z
    { 3.5f, "M3.5 15.5L0 15.5L0 -3L3.5 -3" },                                                 // [
    { 6, "M0 15L6 -2" },                                                                      // backslash
    { 3.5f, "M0 15.5L3.5 15.5L3.5 -3L0 -3" },                                                 // ]
    { 7, "M0 10L3.5 14L7 10" },                                                               // ^
    { 9, "M0 -3L9 -3" },                                                                      // _
    { 2.5f, "M0 14.5L2.5 12" },                                                               // `
    { 8, "M8 10L8 0M8 5Q8 10 4 10Q0 10 0 5Q0 0 4 0Q8 0 8 5" },                                // a
    { 8, "M0 14L0 0M0 5Q0 10 4 10Q8 10 8 5Q8 0 4 0Q0 0 0 5" },                                // b
    { 7.5f, "M7.5 8Q6.5 10 4.2 10Q0 10 0 5Q0 0 4.2 0Q6.5 0 7.5 2" },                          // c
    { 8, "M8 14L8 0M8 5Q8 10 4 10Q0 10 0 5Q0 0 4 0Q8 0 8 5" },                                // d
    { 8, "M0 5.2L8 5.2Q8 10 4 10Q0 10 0 5Q0 0 4.3 0Q6.8 0 7.8 2" },                           // e
    { 5, "M5 14Q2 14.3 2 11L2 0M0 10L5 10" },                                                 // f
    { 8, "M8 5Q8 10 4 10Q0 10 0 5Q0 0 4 0Q8 0 8 5M8 10L8 -0.5Q8 -4 4 -4Q1.5 -4 0.5 -2.6" },   // g
    { 7.5f, "M0 14L0 0M0 6Q0.5 10 4 10Q7.5 10 7.5 6L7.5 0" },                                 // h
    { 0, "M0 10L0 0M0 13.7L0 13.8" },                                                         // i
    { 2, "M2 10L2 -1.5Q2 -4 -0.5 -4M2 13.7L2 13.8" },                                         // j
    { 7.2f, "M0 14L0 0M6.8 10L0 4M2.6 6.2L7.2 0" },                                           // k
    { 0, "M0 14L0 0" },                                                                       // l
    { 12, "M0 10L0 0M0 6.5Q0.3 10 3 10Q6 10 6 6.5L6 0M6 6.5Q6.3 10 9 10Q12 10 12 6.5L12 0" }, // m
    { 7.5f, "M0 10L0 0M0 6Q0.5 10 4 10Q7.5 10 7.5 6L7.5 0" },                                 // n
    { 8.4f, "M4.2 10Q0 10 0 5Q0 0 4.2 0Q8.4 0 8.4 5Q8.4 10 4.2 10" },                         // o
    { 8, "M0 10L0 -4M0 5Q0 10 4 10Q8 10 8 5Q8 0 4 0Q0 0 0 5" },                               // p
    { 8, "M8 10L8 -4M8 5Q8 10 4 10Q0 10 0 5Q0 0 4 0Q8 0 8 5" },                               // q
    { 4.6f, "M0 10L0 0M0 6Q0.5 10 4.6 9.9" },                                                 // r
    { 7, "M6.7 8.2Q5.8 10 3.5 10Q0.4 10 0.4 7.6Q0.4 5.7 3.5 5.2Q7 4.6 7 2.6Q7 0 3.6 0Q1 0 0 1.9" }, // s
    { 5, "M2 13.3L2 3Q2 -0.3 5 0.1M0 10L5 10" },                                              // t
    { 7.5f, "M7.5 10L7.5 0M0 10L0 4Q0 0 3.5 0Q7 0 7.5 4" },                                   // u
    { 8, "M0 10L4 0L8 10" },                                                                  // v
    { 12, "M0 10L3 0L6 8.5L9 0L12 10" },                                                      // w
    { 7.5f, "M0 0L7.5 10M0 10L7.5 0" },                                                       // x
    { 8, "M0 10L4 0.2M8 10L3.4 -1.6Q2.5 -4 0 -3.9" },                                         // y
    { 7, "M0 10L7 10L0 0L7 0" },                                                              // z
    { 4, "M4 15.5Q1.6 15.5 1.6 13L1.6 8.5Q1.6 6.2 0 6.2Q1.6 6.2 1.6 4L1.6 -0.5Q1.6 -3 4 -3" }, // {
    { 0, "M0 15.5L0 -3" },                                                                    // |
    { 4, "M0 15.5Q2.4 15.5 2.4 13L2.4 8.5Q2.4 6.2 4 6.2Q2.4 6.2 2.4 4L2.4 -0.5Q2.4 -3 0 -3" }, // }
    { 8, "M0 4.8Q0.5 7 2.3 7Q3.4 7 4 5.8Q4.7 4.5 5.8 4.5Q7.6 4.5 8 6.8" },                    // ~
};
// Shown for characters the font does not have: an empty box.
const Glyph kUnknownGlyph{ 7, "M0 0L0 12L7 12L7 0L0 0" };

// Splits UTF-8 text into glyphs; a character of several bytes gives one box.
std::vector<const Glyph*> GlyphsOf(const std::string& text)
{
    std::vector<const Glyph*> glyphs;
    for (const char character : text) {
        const auto c = static_cast<unsigned char>(character);
        if (c >= 32 && c < 127)
            glyphs.push_back(&kGlyphs[c - 32]);
        else if (c >= 0xC0)
            glyphs.push_back(&kUnknownGlyph);
    }
    return glyphs;
}

float TextWidth(const std::string& text, float scale)
{
    float width = 0.0f;
    for (const Glyph* glyph : GlyphsOf(text))
        width += (glyph->width + kLetterGap) * scale;
    return std::max(0.0f, width - kLetterGap * scale);
}

std::vector<Segment> GlyphSegments(const char* path, Point origin, float scale)
{
    std::vector<Segment> segments;
    Point pen{};
    const auto number = [&path] {
        char* end = nullptr;
        const float value = std::strtof(path, &end);
        path = end;
        return value;
    };
    const auto place = [&](float x, float y) { return Point{ origin.x + x * scale, origin.y - y * scale }; };
    while (*path) {
        const char command = *path++;
        float x = number(), y = number();
        if (command == 'M') {
            pen = place(x, y);
        } else if (command == 'L') {
            const Point end = place(x, y);
            segments.push_back({ pen, end });
            pen = end;
        } else {
            constexpr int kSteps = 8;
            const Point start = pen, control = place(x, y);
            x = number();
            y = number();
            const Point end = place(x, y);
            for (int i = 1; i <= kSteps; ++i) {
                const float t = float(i) / kSteps, s = 1.0f - t;
                const Point next{ s * s * start.x + 2 * s * t * control.x + t * t * end.x,
                                  s * s * start.y + 2 * s * t * control.y + t * t * end.y };
                segments.push_back({ pen, next });
                pen = next;
            }
        }
    }
    return segments;
}

void DrawTextLine(Canvas& canvas, const std::string& text, float centreX, float baseline, float scale, Color color,
                  float weight = 1.0f)
{
    float x = centreX - TextWidth(text, scale) / 2;
    for (const Glyph* glyph : GlyphsOf(text)) {
        canvas.Stroke(GlyphSegments(glyph->path, { x, baseline }, scale), std::max(0.55f, kPenRadius * weight * scale),
                      color);
        x += (glyph->width + kLetterGap) * scale;
    }
}

// Breaks `text` into lines of at most `maxWidth`; words that are longer (paths) are cut.
std::vector<std::string> WrapText(const std::string& text, float scale, float maxWidth)
{
    std::vector<std::string> lines;
    std::string line;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find_first_of(" \n", start);
        if (end == std::string::npos)
            end = text.size();
        std::string word = text.substr(start, end - start);
        while (true) {
            const std::string longer = line.empty() ? word : line + " " + word;
            if (TextWidth(longer, scale) <= maxWidth) {
                line = longer;
                break;
            }
            if (!line.empty()) {
                lines.push_back(line);
                line.clear();
                continue;
            }
            size_t fits = 1;
            while (fits < word.size() && TextWidth(word.substr(0, fits + 1), scale) <= maxWidth)
                ++fits;
            while (fits < word.size() && (static_cast<unsigned char>(word[fits]) & 0xC0) == 0x80)
                ++fits;   // not in the middle of a character
            lines.push_back(word.substr(0, fits));
            word.erase(0, fits);
            if (word.empty())
                break;
        }
        if (end < text.size() && text[end] == '\n') {
            lines.push_back(line);
            line.clear();
        }
        start = end + 1;
    }
    if (!line.empty())
        lines.push_back(line);
    return lines;
}

// Draws wrapped, centred text whose first line's top is at `top`; returns the bottom.
float DrawParagraph(Canvas& canvas, const std::string& text, float centreX, float top, float scale, float maxWidth,
                    Color color, float weight = 1.0f)
{
    for (const std::string& line : WrapText(text, scale, maxWidth)) {
        DrawTextLine(canvas, line, centreX, top + kCapHeight * scale, scale, color, weight);
        top += 25.0f * scale;
    }
    return top;
}

// The outline of the drop area, in dashes.
void DrawDashedBox(Canvas& canvas, Point low, Point high, float unit)
{
    const float dash = 16.0f * unit, gap = 12.0f * unit;
    const auto side = [&](Point from, Point to) {
        const float length = std::hypot(to.x - from.x, to.y - from.y);
        const int count = std::max(1, int(length / (dash + gap)));
        const float step = length / float(count), filled = step * dash / (dash + gap);
        const Point direction{ (to.x - from.x) / length, (to.y - from.y) / length };
        for (int i = 0; i < count; ++i) {
            const float at = float(i) * step + (step - filled) / 2;
            const Point a{ from.x + direction.x * at, from.y + direction.y * at };
            canvas.Stroke({ { a, { a.x + direction.x * filled, a.y + direction.y * filled } } }, 1.6f * unit, kOutline);
        }
    };
    side({ low.x, low.y }, { high.x, low.y });
    side({ high.x, low.y }, { high.x, high.y });
    side({ high.x, high.y }, { low.x, high.y });
    side({ low.x, high.y }, { low.x, low.y });
}

// A folder with an arrow pointing into it; `centre` is the middle of the picture.
void DrawFolderPicture(Canvas& canvas, Point centre, float unit)
{
    const auto at = [&](float x, float y) { return Point{ centre.x + x * unit, centre.y + y * unit }; };
    const std::vector<Segment> folder = {
        { at(-52, -14), at(-52, 38) }, { at(-52, 38), at(52, 38) }, { at(52, 38), at(52, -6) },
        { at(52, -6), at(24, -6) },    { at(-24, -6), at(-30, -6) }, { at(-30, -6), at(-37, -14) },
        { at(-37, -14), at(-52, -14) },
    };
    canvas.Stroke(folder, 2.6f * unit, kOutline);
    canvas.Stroke({ { at(0, -42), at(0, 19) }, { at(-16, 4), at(0, 20) }, { at(16, 4), at(0, 20) } }, 3.6f * unit, kAccent);
}

} // namespace

std::vector<uint8_t> DrawSetupScreen(int width, int height, const SetupScreenText& text)
{
    width = std::max(width, 16);
    height = std::max(height, 16);
    Canvas canvas(width, height);
    // The layout is made for 1280 x 720 and scaled to what fits.
    const float unit = std::min(float(width) / 1280.0f, float(height) / 720.0f);
    const float centreX = float(width) / 2;
    const float top = (float(height) - 720.0f * unit) / 2;
    const auto y = [&](float value) { return top + value * unit; };

    DrawTextLine(canvas, "openTIT", centreX, y(66), 1.5f * unit, kAccent, 1.2f);
    const Point low{ centreX - 480 * unit, y(100) }, high{ centreX + 480 * unit, y(440) };
    canvas.RoundedBox(low, high, 6 * unit, kPanel);
    DrawDashedBox(canvas, low, high, unit);
    DrawFolderPicture(canvas, { centreX, y(190) }, unit);
    const float bodyTop = DrawParagraph(canvas, text.heading, centreX, y(272), 2.1f * unit, 900 * unit, kHeading, 1.15f);
    DrawParagraph(canvas, text.body, centreX, bodyTop + 10 * unit, 1.1f * unit, 820 * unit, kBody);
    DrawParagraph(canvas, text.problem, centreX, y(476), 1.25f * unit, 1040 * unit, kProblem, 1.1f);
    DrawParagraph(canvas, text.footer, centreX, y(650), 0.95f * unit, 1160 * unit, kFooter);
    return canvas.TakePixels();
}

} // namespace sly
