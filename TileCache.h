#pragma once

#define IMGUI_DEFINE_MATH_OPERATORS
#include <SDL_opengl.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <map>
#include <vector>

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
    static const int TILE_SIZE = 8192;  // Fixed tile dimensions (8192x8192 = 256MB per tile)
    static const int MAX_CACHED_TILES = 66;  // Fewer tiles needed due to larger size  

    TileCache();
    ~TileCache();

    // Initialize OpenGL function pointers
    void Initialize(void* (*getProcAddress)(const char*));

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

private:
    // Allocate GL resources for a tile
    void AllocateTile(Tile* tile);

    // Free GL resources for a tile
    void FreeTile(Tile* tile);

    // Sparse tile storage: only allocate tiles that contain nodes
    std::map<std::pair<int,int>, Tile> tiles_;

    // OpenGL function pointers (loaded from SDL)
    typedef void (*PFNGLGENFRAMEBUFFERSPROC)(GLsizei, GLuint*);
    typedef void (*PFNGLBINDFRAMEBUFFERPROC)(GLenum, GLuint);
    typedef void (*PFNGLFRAMEBUFFERTEXTURE2DPROC)(GLenum, GLenum, GLenum, GLuint, GLint);
    typedef GLenum (*PFNGLCHECKFRAMEBUFFERSTATUSPROC)(GLenum);
    typedef void (*PFNGLDELETEFRAMEBUFFERSPROC)(GLsizei, const GLuint*);

    PFNGLGENFRAMEBUFFERSPROC glGenFramebuffers_;
    PFNGLBINDFRAMEBUFFERPROC glBindFramebuffer_;
    PFNGLFRAMEBUFFERTEXTURE2DPROC glFramebufferTexture2D_;
    PFNGLCHECKFRAMEBUFFERSTATUSPROC glCheckFramebufferStatus_;
    PFNGLDELETEFRAMEBUFFERSPROC glDeleteFramebuffers_;
};
