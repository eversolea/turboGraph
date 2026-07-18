#pragma once

#define IMGUI_DEFINE_MATH_OPERATORS
#define debug 0  // Enable debug features
#include <imgui.h>
#include <imgui_internal.h>
#include <map>
#include <vector>
#include "GLFunctions.h"  // Includes SDL_opengl.h

// Tile structure representing a fixed-size region of the node graph
struct Tile {
    GLuint fbo;
    GLuint texture;
    ImRect worldBounds;  // Bounds in node space coordinates
    bool isDirty;
    bool isAllocated;
    bool isVisible_;     // Currently visible in viewport (protected from eviction)
    float lastAccessTime;  // For LRU eviction

    Tile() : fbo(0), texture(0), isDirty(true), isAllocated(false), isVisible_(false), lastAccessTime(0.0f) {}
};

// TileCache manages a sparse grid of rendered tiles for the node graph
class TileCache {
public:
    static const int TILE_SIZE = 8192;  // Fixed tile dimensions (8192x8192 = ~128MB/tile at RGB565, 2 bytes/px)
    static int MAX_CACHED_TILES;  // Dynamic limit based on RAM (set at startup)  

    TileCache();
    ~TileCache();

    // Verify OpenGL function pointers are loaded
    void Initialize();

    // Get or create tile at grid coordinates (tileX, tileY)
    Tile* GetTile(int tileX, int tileY);

    // Mark all tiles dirty that intersect the given world rect
    void MarkDirty(const ImRect& worldRect);

    // Mark all tiles dirty
    void MarkAllDirty();

    // Get list of tiles visible in the current camera viewport
    std::vector<Tile*> GetVisibleTiles(ImVec2 cameraOffset, float cameraZoom,
                                        ImVec2 viewportSize, ImVec2 worldSize);

    // Evict least recently used tiles if over memory limit
    void EvictLRU();

    // Get total number of allocated tiles
    int GetAllocatedTileCount() const;

    // Set memory limits for runtime checks
    void SetMemoryLimits(float maxOurProcessGB, float totalSystemRAM_GB);

    // Allocate GL resources for a tile (public so rendering loop can call it)
    void AllocateTile(Tile* tile);

private:

    // Free GL resources for a tile
    void FreeTile(Tile* tile);

    // Sparse tile storage: only allocate tiles that contain nodes
    std::map<std::pair<int,int>, Tile> tiles_;

    // Memory limits for runtime safety checks
    int safeTileLimit_;           // Estimated max tiles (fallback for non-Windows)
    float maxOurProcessGB_;       // Our process memory budget (Check 1)
    float totalSystemRAM_GB_;     // System total RAM (for Check 2)
};
