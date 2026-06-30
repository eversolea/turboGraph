#pragma once

#include <SDL.h>
#if defined(IMGUI_IMPL_OPENGL_ES2)
#include <SDL_opengles2.h>
#else
#include <SDL_opengl.h>
#endif
#include <imgui.h>
#include <imgui_internal.h>  // For ImRect
#include <vector>
#include <string>
#include "BMFont.h"  // BMFont parser for SDF fonts

// OpenGL 4.3+ constants (not in OpenGL 3.0 headers)
#ifndef GL_COMPUTE_SHADER
#define GL_COMPUTE_SHADER 0x91B9
#endif
#ifndef GL_SHADER_STORAGE_BUFFER
#define GL_SHADER_STORAGE_BUFFER 0x90D2
#endif
#ifndef GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT
#define GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT 0x00000001
#endif
#ifndef GL_SHADER_STORAGE_BUFFER_BIT
#define GL_SHADER_STORAGE_BUFFER_BIT 0x00002000
#endif

// Forward declarations
namespace GraphData { class DataModel; }
class LayoutEngine;
struct Tile;

// GPU-side edge data (uploaded to compute shader)
struct GPUEdgeData {
    ImVec2 p1, p2, p3, p4;  // Bezier control points
    uint32_t color;          // ABGR packed color
    float thickness;
    float padding[2];        // Align to 16 bytes
};

// NEW: Lightweight connection data for GPU edge building (positions embedded, no lookup needed)
struct GPUConnectionData {
    ImVec2 p1;               // Start position (output connector on source node)
    ImVec2 p4;               // End position (input connector on dest node)
    uint32_t color;          // ABGR packed color
    float thickness;
    float padding[2];        // Align to 32 bytes
};

// GPU-side node data (uploaded for instanced rendering)
struct GPUNodeData {
    ImVec2 pos;
    ImVec2 size;
    uint32_t color;
    uint32_t titleBarColor;
    float titleBarHeight;
    float borderWidth;
    float rounding;
    float padding;           // Align to multiple of vec4 (16 bytes)
};

// Per-character instance data for SDF text rendering
struct GPUCharData {
    ImVec2 pos;              // Character position in world space
    ImVec2 size;             // Character size in pixels
    ImVec2 uv0;              // Top-left UV coordinate in atlas
    ImVec2 uv1;              // Bottom-right UV coordinate in atlas
    uint32_t color;          // Text color (ABGR)
    float padding[3];        // Align to 48 bytes
};

// Per-circle instance data for edge endpoint rendering
struct GPUCircleData {
    ImVec2 center;           // Circle center in world space
    float radius;            // Circle radius in pixels
    uint32_t color;          // Circle color (ABGR)
    float padding[2];        // Align to 16 bytes
};

class GPURenderer {
public:
    GPURenderer();
    ~GPURenderer();

    // Initialize GPU resources (call after OpenGL context is created)
    bool Initialize();

    // Load SDF atlas from pre-generated BMFont files
    bool LoadSDFAtlas(const char* pngPath, const char* fntPath);

    // DEPRECATED: Generate SDF atlas from ImGui's bitmap font (use LoadSDFAtlas instead)
    void GenerateSDFAtlas();

    // Check if SDF atlas is ready for text rendering
    bool IsSDFReady() const { return fontAtlasSDF_ != 0; }

    // Get glyph for character code (returns nullptr if not found)
    const BMGlyph* GetGlyph(int charCode) const;

    // Render edges to currently bound FBO (OLD: CPU pre-builds edge data)
    void RenderEdges(const std::vector<GPUEdgeData>& edges,
                     const ImRect& cullingRect,
                     const ImVec2& worldShift,
                     float scale);

    // NEW: Render edges with GPU building (GPU does control points, bbox, culling, edge data)
    void RenderEdgesGPUBuild(const std::vector<GPUConnectionData>& connections,
                             const ImRect& cullingRect,
                             const ImVec2& worldShift,
                             float scale);

    // Render node rectangles to currently bound FBO
    void RenderNodeRects(const std::vector<GPUNodeData>& nodes,
                         const ImRect& cullingRect,
                         const ImVec2& worldShift,
                         float scale);

    // Render text characters using SDF atlas to currently bound FBO
    void RenderText(const std::vector<GPUCharData>& chars,
                    const ImRect& cullingRect,
                    const ImVec2& worldShift,
                    float scale);

    // Render circles (for edge endpoints) to currently bound FBO
    void RenderCircles(const std::vector<GPUCircleData>& circles,
                       const ImRect& cullingRect,
                       const ImVec2& worldShift,
                       float scale);

    // Render subgraph boundary rectangles (outline only) to currently bound FBO
    // Reuses node infrastructure - takes ImRect bounds and styling parameters
    void RenderSubgraphBounds(const std::vector<ImRect>& bounds,
                              const ImRect& cullingRect,
                              const ImVec2& worldShift,
                              float scale,
                              ImU32 outlineColor,
                              float borderWidth = 3.0f);

    // Check if GPU rendering is supported
    bool IsSupported() const { return isSupported_; }

private:
    // Shader compilation helpers
    GLuint CompileShader(GLenum type, const char* source);
    GLuint LinkProgram(GLuint vertShader, GLuint fragShader);
    GLuint CreateComputeProgram(const char* source);
    std::string LoadShaderFile(const char* filepath);

    // OpenGL resources
    GLuint bezierComputeProgram_;   // Compute shader for Bezier vertex generation
    GLuint sdfGenerateProgram_;     // Compute shader for SDF generation
    GLuint edgeRenderProgram_;      // Vertex + Fragment shader for edge rendering
    GLuint nodeRenderProgram_;      // Vertex + Fragment shader for node rendering
    GLuint textRenderProgram_;      // Vertex + Fragment shader for SDF text rendering
    GLuint circleRenderProgram_;    // Vertex + Fragment shader for circle rendering

    //SSBO - Shader Storage Buffer Object - GPU buffer that shaders can read/write from
    GLuint edgeDataBuffer_;         // SSBO: input edge data (OLD approach)
    GLuint edgeVertexBuffer_;       // SSBO: output Bezier vertices
    GLuint nodeDataBuffer_;         // SSBO: node instance data

    // NEW: GPU-build buffers
    GLuint connectionBuffer_;       // SSBO: connection positions (lightweight)
    GLuint gpuBuildComputeProgram_; // NEW: Compute shader that builds edges from connections
    GLuint textDataBuffer_;         // SSBO: character instance data
    GLuint circleDataBuffer_;       // SSBO: circle instance data

    //VAO - Vector Array Objects - recipe for vertex shader to interpret buffer
    GLuint edgeVAO_;                // VAO for edge rendering
    GLuint nodeVAO_;                // VAO for node rendering
    GLuint textVAO_;                // VAO for text rendering
    GLuint circleVAO_;              // VAO for circle rendering

    // Font textures and metrics
    GLuint fontAtlasSDF_;           // SDF texture (loaded from PNG)
    BMFont bmFont_;                 // Font metrics (loaded from .fnt file)

    bool isSupported_;              // True if OpenGL 4.3+ is available

    // State
    size_t maxEdges_;               // Current buffer capacity
    size_t maxNodes_;               // Current buffer capacity
    size_t maxChars_;               // Current buffer capacity for text
    size_t maxCircles_;             // Current buffer capacity for circles

    // NEW: GPU-build capacities
    size_t maxConnections_;
};
