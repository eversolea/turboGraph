#include "BMFont.h"
#include <fstream>
#include <sstream>
#include <cstring>
#include <stdio.h>

BMFont::BMFont() {
}

BMFont::~BMFont() {
}

bool BMFont::LoadFromFile(const char* fntPath) {
    std::ifstream file(fntPath);
    if (!file.is_open()) {
        printf("ERROR: Failed to open BMFont file: %s\n", fntPath);
        return false;
    }

    std::string line;
    int lineNum = 0;
    while (std::getline(file, line)) {
        lineNum++;
        if (!ParseLine(line)) {
            printf("WARNING: Failed to parse line %d in %s: %s\n", lineNum, fntPath, line.c_str());
        }
    }

    printf("BMFont loaded: %s (%d glyphs, %dx%d atlas)\n",
           info_.face.c_str(), (int)info_.glyphs.size(), info_.scaleW, info_.scaleH);

    return !info_.glyphs.empty();
}

const BMGlyph* BMFont::GetGlyph(int charCode) const {
    auto it = info_.glyphs.find(charCode);
    if (it != info_.glyphs.end()) {
        return &it->second;
    }
    return nullptr;
}

bool BMFont::ParseLine(const std::string& line) {
    if (line.empty() || line[0] == '#') {
        return true;  // Skip empty lines and comments
    }

    // Extract the tag (first word)
    size_t spacePos = line.find(' ');
    if (spacePos == std::string::npos) {
        return true;  // No key-value pairs, skip
    }

    std::string tag = line.substr(0, spacePos);
    std::string rest = line.substr(spacePos + 1);

    // Parse key=value pairs
    auto kvPairs = ParseKeyValues(rest);

    // Handle different tags
    if (tag == "info") {
        if (kvPairs.count("face"))
            info_.face = kvPairs["face"];
        if (kvPairs.count("size"))
            info_.size = std::stoi(kvPairs["size"]);
    }
    else if (tag == "common") {
        if (kvPairs.count("lineHeight"))
            info_.lineHeight = std::stoi(kvPairs["lineHeight"]);
        if (kvPairs.count("base"))
            info_.base = std::stoi(kvPairs["base"]);
        if (kvPairs.count("scaleW"))
            info_.scaleW = std::stoi(kvPairs["scaleW"]);
        if (kvPairs.count("scaleH"))
            info_.scaleH = std::stoi(kvPairs["scaleH"]);
    }
    else if (tag == "char") {
        // Parse glyph data
        BMGlyph glyph = {};

        if (kvPairs.count("id"))
            glyph.id = std::stoi(kvPairs["id"]);
        if (kvPairs.count("x"))
            glyph.x = std::stof(kvPairs["x"]);
        if (kvPairs.count("y"))
            glyph.y = std::stof(kvPairs["y"]);
        if (kvPairs.count("width"))
            glyph.width = std::stof(kvPairs["width"]);
        if (kvPairs.count("height"))
            glyph.height = std::stof(kvPairs["height"]);
        if (kvPairs.count("xoffset"))
            glyph.xoffset = std::stof(kvPairs["xoffset"]);
        if (kvPairs.count("yoffset"))
            glyph.yoffset = std::stof(kvPairs["yoffset"]);
        if (kvPairs.count("xadvance"))
            glyph.xadvance = std::stof(kvPairs["xadvance"]);

        // Calculate UV coordinates (0.0-1.0)
        if (info_.scaleW > 0 && info_.scaleH > 0) {
            glyph.uv0 = ImVec2(glyph.x / info_.scaleW, glyph.y / info_.scaleH);
            glyph.uv1 = ImVec2((glyph.x + glyph.width) / info_.scaleW,
                               (glyph.y + glyph.height) / info_.scaleH);
        }

        info_.glyphs[glyph.id] = glyph;
    }
    // Ignore other tags (page, chars count, kernings, etc.)

    return true;
}

std::unordered_map<std::string, std::string> BMFont::ParseKeyValues(const std::string& line) {
    std::unordered_map<std::string, std::string> result;

    size_t pos = 0;
    while (pos < line.length()) {
        // Skip whitespace
        while (pos < line.length() && isspace(line[pos])) pos++;
        if (pos >= line.length()) break;

        // Find key
        size_t keyStart = pos;
        while (pos < line.length() && line[pos] != '=') pos++;
        if (pos >= line.length()) break;

        std::string key = line.substr(keyStart, pos - keyStart);
        pos++;  // Skip '='

        // Find value
        std::string value;
        if (pos < line.length() && line[pos] == '"') {
            // Quoted string
            pos++;  // Skip opening quote
            size_t valueStart = pos;
            while (pos < line.length() && line[pos] != '"') pos++;
            value = line.substr(valueStart, pos - valueStart);
            if (pos < line.length()) pos++;  // Skip closing quote
        } else {
            // Unquoted value (until space or end)
            size_t valueStart = pos;
            while (pos < line.length() && !isspace(line[pos])) pos++;
            value = line.substr(valueStart, pos - valueStart);
        }

        result[key] = value;
    }

    return result;
}
