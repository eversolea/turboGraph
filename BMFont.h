#pragma once

#include <imgui.h>
#include <string>
#include <unordered_map>

// BMFont glyph structure (parsed from .fnt file)
struct BMGlyph {
    int id;                  // Character code
    float x, y;              // Position in atlas texture (pixels)
    float width, height;     // Size in atlas texture (pixels)
    float xoffset, yoffset;  // Rendering offset from cursor position
    float xadvance;          // Horizontal advance to next character

    // UV coordinates (0.0-1.0, calculated from pixel coordinates)
    ImVec2 uv0, uv1;
};

// BMFont atlas info (parsed from .fnt file)
struct BMFontInfo {
    std::string face;        // Font name
    int size;                // Font size in pixels
    int lineHeight;          // Line height
    int base;                // Baseline position
    int scaleW, scaleH;      // Atlas texture dimensions

    std::unordered_map<int, BMGlyph> glyphs;  // Character code -> glyph
};

// BMFont parser class
class BMFont {
public:
    BMFont();
    ~BMFont();

    // Load BMFont from .fnt file (returns true on success)
    bool LoadFromFile(const char* fntPath);

    // Get glyph for character code (returns nullptr if not found)
    const BMGlyph* GetGlyph(int charCode) const;

    // Get font info
    const BMFontInfo& GetInfo() const { return info_; }

    // Check if font is loaded
    bool IsLoaded() const { return !info_.glyphs.empty(); }

private:
    BMFontInfo info_;

    // Helper: Parse a line from the .fnt file
    bool ParseLine(const std::string& line);

    // Helper: Extract key=value pairs from a line
    std::unordered_map<std::string, std::string> ParseKeyValues(const std::string& line);
};
