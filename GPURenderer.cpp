#include "GPURenderer.h"
#include "GLFunctions.h"
#include <stdio.h>
#include <fstream>
#include <sstream>

// stb_image for loading PNG textures
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG  // Only need PNG support
#include "stb_image.h"

#ifdef _WIN32
#include <direct.h>
#define _getcwd _getcwd
#else
#include <unistd.h>
#endif

GPURenderer::GPURenderer()
    : bezierComputeProgram_(0)
    , edgeRenderProgram_(0)
    , nodeRenderProgram_(0)
    , particleNodeProgram_(0)
    , particleNodeVAO_(0)
    , textRenderProgram_(0)
    , circleRenderProgram_(0)
    , edgeDataBuffer_(0)
    , edgeVertexBuffer_(0)
    , nodeDataBuffer_(0)
    , connectionBuffer_(0)
    , gpuBuildComputeProgram_(0)
    , textDataBuffer_(0)
    , circleDataBuffer_(0)
    , edgeVAO_(0)
    , nodeVAO_(0)
    , textVAO_(0)
    , circleVAO_(0)
    , fontAtlasSDF_(0)
    , isSupported_(false)
    , maxEdges_(0)
    , maxNodes_(0)
    , maxChars_(0)
    , maxCircles_(0)
    , maxConnections_(0)
{
}

GPURenderer::~GPURenderer() {
    // Cleanup OpenGL resources
    if (bezierComputeProgram_) glDeleteProgram(bezierComputeProgram_);
    if (gpuBuildComputeProgram_) glDeleteProgram(gpuBuildComputeProgram_);
    if (edgeRenderProgram_) glDeleteProgram(edgeRenderProgram_);
    if (nodeRenderProgram_) glDeleteProgram(nodeRenderProgram_);
    if (particleNodeProgram_) glDeleteProgram(particleNodeProgram_);
    if (particleNodeVAO_) glDeleteVertexArrays(1, &particleNodeVAO_);
    if (textRenderProgram_) glDeleteProgram(textRenderProgram_);
    if (circleRenderProgram_) glDeleteProgram(circleRenderProgram_);
    if (edgeDataBuffer_) glDeleteBuffers(1, &edgeDataBuffer_);
    if (edgeVertexBuffer_) glDeleteBuffers(1, &edgeVertexBuffer_);
    if (connectionBuffer_) glDeleteBuffers(1, &connectionBuffer_);
    if (nodeDataBuffer_) glDeleteBuffers(1, &nodeDataBuffer_);
    if (textDataBuffer_) glDeleteBuffers(1, &textDataBuffer_);
    if (circleDataBuffer_) glDeleteBuffers(1, &circleDataBuffer_);
    if (edgeVAO_) glDeleteVertexArrays(1, &edgeVAO_);
    if (nodeVAO_) glDeleteVertexArrays(1, &nodeVAO_);
    if (textVAO_) glDeleteVertexArrays(1, &textVAO_);
    if (circleVAO_) glDeleteVertexArrays(1, &circleVAO_);
    if (fontAtlasSDF_) glDeleteTextures(1, &fontAtlasSDF_);
}

bool GPURenderer::Initialize() {
    // Check OpenGL version (need 4.3+ for compute shaders)
    GLint major, minor;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);

    if (major < 4 || (major == 4 && minor < 3)) {
        printf("ERROR: GPU Renderer requires OpenGL 4.3+ (got a %d.%d context)\n", major, minor);
        printf("       Check the renderer string logged at startup - on a hybrid-graphics laptop this\n");
        printf("       usually means the app ran on the integrated GPU.\n");
        return false;
    }

    printf("GPU Renderer: OpenGL %d.%d detected\n", major, minor);

    // Verify compute shader functions are loaded
    if (!glDispatchCompute || !glBindBufferBase || !glMemoryBarrier) {
        printf("ERROR: GPU Renderer requires OpenGL 4.3+ compute shader functions\n");
        printf("       Make sure InitializeGLFunctions() was called first!\n");
        return false;
    }

    // Load and compile shaders
    std::string bezierComputeSrc = LoadShaderFile("shaders/bezier_compute.glsl");
    std::string edgeBuildComputeSrc = LoadShaderFile("shaders/edge_build_compute.glsl");
    std::string edgeVertSrc = LoadShaderFile("shaders/edge_render.vert");
    std::string edgeFragSrc = LoadShaderFile("shaders/edge_render.frag");
    std::string nodeVertSrc = LoadShaderFile("shaders/node_render.vert");
    std::string nodeFragSrc = LoadShaderFile("shaders/node_render.frag");
    std::string textVertSrc = LoadShaderFile("shaders/text_render.vert");
    std::string textFragSrc = LoadShaderFile("shaders/text_render.frag");
    std::string circleVertSrc = LoadShaderFile("shaders/circle_render.vert");
    std::string circleFragSrc = LoadShaderFile("shaders/circle_render.frag");

    if (bezierComputeSrc.empty() || edgeBuildComputeSrc.empty() ||
        edgeVertSrc.empty() || edgeFragSrc.empty() ||
        nodeVertSrc.empty() || nodeFragSrc.empty() ||
        textVertSrc.empty() || textFragSrc.empty() ||
        circleVertSrc.empty() || circleFragSrc.empty()) {
        printf("ERROR: Failed to load shader files\n");
        return false;
    }

    // Compile Bezier compute shader
    bezierComputeProgram_ = CreateComputeProgram(bezierComputeSrc.c_str());
    if (!bezierComputeProgram_) {
        printf("ERROR: Failed to compile Bezier compute shader\n");
        return false;
    }

    // Compile edge build compute shader (GPU edge building)
    gpuBuildComputeProgram_ = CreateComputeProgram(edgeBuildComputeSrc.c_str());
    if (!gpuBuildComputeProgram_) {
        printf("ERROR: Failed to compile edge build compute shader\n");
        return false;
    }

    // Compile edge rendering shaders
    GLuint edgeVert = CompileShader(GL_VERTEX_SHADER, edgeVertSrc.c_str());
    GLuint edgeFrag = CompileShader(GL_FRAGMENT_SHADER, edgeFragSrc.c_str());
    if (!edgeVert || !edgeFrag) {
        printf("ERROR: Failed to compile edge rendering shaders\n");
        return false;
    }

    edgeRenderProgram_ = LinkProgram(edgeVert, edgeFrag);
    glDeleteShader(edgeVert);
    glDeleteShader(edgeFrag);

    if (!edgeRenderProgram_) {
        printf("ERROR: Failed to link edge rendering program\n");
        return false;
    }

    // Compile node rendering shaders
    GLuint nodeVert = CompileShader(GL_VERTEX_SHADER, nodeVertSrc.c_str());
    GLuint nodeFrag = CompileShader(GL_FRAGMENT_SHADER, nodeFragSrc.c_str());
    if (!nodeVert || !nodeFrag) {
        printf("ERROR: Failed to compile node rendering shaders\n");
        return false;
    }

    nodeRenderProgram_ = LinkProgram(nodeVert, nodeFrag);
    glDeleteShader(nodeVert);
    glDeleteShader(nodeFrag);

    if (!nodeRenderProgram_) {
        printf("ERROR: Failed to link node rendering program\n");
        return false;
    }

    // Compile particle-node overlay shaders (reads positions from physics SSBO).
    // Uses its own frag (node_particle.frag) so a fading collapse child fades its border too,
    // without altering the shared node_render.frag (baked nodes + subgraph boundary rect).
    {
        std::string partVertSrc = LoadShaderFile("shaders/node_particle.vert");
        if (partVertSrc.empty()) {
            printf("ERROR: Failed to load node_particle.vert\n");
            return false;
        }
        std::string partFragSrc = LoadShaderFile("shaders/node_particle.frag");
        if (partFragSrc.empty()) {
            printf("ERROR: Failed to load node_particle.frag\n");
            return false;
        }
        GLuint partVert = CompileShader(GL_VERTEX_SHADER, partVertSrc.c_str());
        GLuint partFrag = CompileShader(GL_FRAGMENT_SHADER, partFragSrc.c_str());
        if (!partVert || !partFrag) {
            printf("ERROR: Failed to compile particle-node shaders\n");
            return false;
        }
        particleNodeProgram_ = LinkProgram(partVert, partFrag);
        glDeleteShader(partVert);
        glDeleteShader(partFrag);
        if (!particleNodeProgram_) {
            printf("ERROR: Failed to link particle-node program\n");
            return false;
        }
        glGenVertexArrays(1, &particleNodeVAO_);  // Empty VAO; draws are attribute-less
    }

    // Compile text rendering shaders
    GLuint textVert = CompileShader(GL_VERTEX_SHADER, textVertSrc.c_str());
    GLuint textFrag = CompileShader(GL_FRAGMENT_SHADER, textFragSrc.c_str());
    if (!textVert || !textFrag) {
        printf("ERROR: Failed to compile text rendering shaders\n");
        return false;
    }

    textRenderProgram_ = LinkProgram(textVert, textFrag);
    glDeleteShader(textVert);
    glDeleteShader(textFrag);

    if (!textRenderProgram_) {
        printf("ERROR: Failed to link text rendering program\n");
        return false;
    }

    // Compile circle rendering shaders
    GLuint circleVert = CompileShader(GL_VERTEX_SHADER, circleVertSrc.c_str());
    GLuint circleFrag = CompileShader(GL_FRAGMENT_SHADER, circleFragSrc.c_str());
    if (!circleVert || !circleFrag) {
        printf("ERROR: Failed to compile circle rendering shaders\n");
        return false;
    }

    circleRenderProgram_ = LinkProgram(circleVert, circleFrag);
    glDeleteShader(circleVert);
    glDeleteShader(circleFrag);

    if (!circleRenderProgram_) {
        printf("ERROR: Failed to link circle rendering program\n");
        return false;
    }

    // Create buffers (initial capacity: 10K edges, 10K nodes)
    glGenBuffers(1, &edgeDataBuffer_);
    glGenBuffers(1, &edgeVertexBuffer_);
    glGenBuffers(1, &connectionBuffer_);
    glGenBuffers(1, &vertexOffsetBuffer_);  // Per-edge vertex offsets for sparse packing

    maxEdges_ = 5000;
    maxConnections_ = 5000;

    // Connection buffer (lightweight input: just endpoint positions + styling)
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, connectionBuffer_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, maxConnections_ * sizeof(GPUConnectionData), nullptr, GL_DYNAMIC_DRAW);

    // Vertex offset buffer (per-edge vertex start offset for sparse packing).
    // +1 for the trailing sentinel entry (totalVertices) used to bound the last edge's span.
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, vertexOffsetBuffer_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, (maxConnections_ + 1) * sizeof(uint32_t), nullptr, GL_DYNAMIC_DRAW);

    // Edge data buffer (intermediate: edge_build_compute.glsl output → bezier_compute.glsl input)
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeDataBuffer_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, maxEdges_ * sizeof(GPUEdgeData), nullptr, GL_DYNAMIC_DRAW);

    // Edge vertex buffer (output from compute shader, input to vertex shader)
    // Each edge can have up to 8 control points = 7 spline segments
    // Each segment generates 16 interpolation points = 112 total points per edge
    // Each point pair = 1 quad = 2 triangles = 6 vertices.
    // Max interpolated points per edge: (MAX_EDGE_POINTS-1) segments * 16 + 1; each yields 6 verts.
    // Each vertex is 24 bytes (std430): [vec2 pos (8)][uint color (4)][4 byte padding][vec2 padding (8)]
    // Initial vertex capacity: a modest multiple of the initial edge count. This is grown from the
    // ACTUAL tessellated total in RenderEdgesGPUBuild - NOT worst-case-per-edge, which would demand
    // (edges * (MAX_EDGE_POINTS-1)*16*6) vertices and blow past 100 GB for a ~1M-edge graph.
    maxVertices_ = maxEdges_ * 128;  // ~2 short segments' worth per edge to start
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeVertexBuffer_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, maxVertices_ * 24, nullptr, GL_DYNAMIC_DRAW);  // 24 bytes per vertex

    // Create VAO for edge rendering
    // Vertex format from compute shader with std430 layout:
    // [vec2 pos (8)][uint color (4)][implicit 4-byte padding][vec2 padding (8)] = 24 bytes total
    glGenVertexArrays(1, &edgeVAO_);
    glBindVertexArray(edgeVAO_);
    glBindBuffer(GL_ARRAY_BUFFER, edgeVertexBuffer_);
    glEnableVertexAttribArray(0);  // position
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 24, (void*)0);  // stride=24, offset=0
    glEnableVertexAttribArray(1);  // color
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 24, (void*)8);  // stride=24, offset=8
    glBindVertexArray(0);

    // Create node instance data buffer (per-instance attributes)
    maxNodes_ = 10000;
    glGenBuffers(1, &nodeDataBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, nodeDataBuffer_);
    glBufferData(GL_ARRAY_BUFFER, maxNodes_ * sizeof(GPUNodeData), nullptr, GL_DYNAMIC_DRAW);

    // Create VAO for node rendering with instanced attributes
    // We'll draw 6 vertices (2 triangles) per node using instancing
    glGenVertexArrays(1, &nodeVAO_);
    glBindVertexArray(nodeVAO_);

    // Static vertex data for a unit quad (0,0) to (1,1)
    // This will be scaled by per-instance size
    float quadVertices[] = {
        // Triangle 1
        0.0f, 0.0f,  // Top-left
        1.0f, 0.0f,  // Top-right
        1.0f, 1.0f,  // Bottom-right
        // Triangle 2
        0.0f, 0.0f,  // Top-left
        1.0f, 1.0f,  // Bottom-right
        0.0f, 1.0f   // Bottom-left
    };

    GLuint quadVBO;
    glGenBuffers(1, &quadVBO);
    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);

    // Attribute 0: vertex position (per-vertex, not instanced)
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glVertexAttribDivisor(0, 0);  // Not instanced

    // Bind instance data buffer for per-instance attributes
    glBindBuffer(GL_ARRAY_BUFFER, nodeDataBuffer_);

    // Attribute 1: node position (per-instance)
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(GPUNodeData), (void*)offsetof(GPUNodeData, pos));
    glVertexAttribDivisor(1, 1);  // Advance once per instance

    // Attribute 2: node size (per-instance)
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(GPUNodeData), (void*)offsetof(GPUNodeData, size));
    glVertexAttribDivisor(2, 1);

    // Attribute 3: node color (per-instance)
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GPUNodeData), (void*)offsetof(GPUNodeData, color));
    glVertexAttribDivisor(3, 1);

    // Attribute 4: title bar color (per-instance)
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GPUNodeData), (void*)offsetof(GPUNodeData, titleBarColor));
    glVertexAttribDivisor(4, 1);

    // Attribute 5: title bar height (per-instance)
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, sizeof(GPUNodeData), (void*)offsetof(GPUNodeData, titleBarHeight));
    glVertexAttribDivisor(5, 1);

    // Attribute 6: border width (per-instance)
    glEnableVertexAttribArray(6);
    glVertexAttribPointer(6, 1, GL_FLOAT, GL_FALSE, sizeof(GPUNodeData), (void*)offsetof(GPUNodeData, borderWidth));
    glVertexAttribDivisor(6, 1);

    // Attribute 7: corner rounding (per-instance)
    glEnableVertexAttribArray(7);
    glVertexAttribPointer(7, 1, GL_FLOAT, GL_FALSE, sizeof(GPUNodeData), (void*)offsetof(GPUNodeData, rounding));
    glVertexAttribDivisor(7, 1);

    glBindVertexArray(0);

    // Create text character instance data buffer
    maxChars_ = 50000;  // Support up to 50k characters
    glGenBuffers(1, &textDataBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, textDataBuffer_);
    glBufferData(GL_ARRAY_BUFFER, maxChars_ * sizeof(GPUCharData), nullptr, GL_DYNAMIC_DRAW);

    // Create VAO for text rendering with instanced attributes
    // We'll draw 6 vertices (2 triangles) per character using instancing
    glGenVertexArrays(1, &textVAO_);
    glBindVertexArray(textVAO_);

    // Reuse the same quad VBO from node rendering (already created above)
    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);

    // Attribute 0: vertex position (per-vertex, not instanced)
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glVertexAttribDivisor(0, 0);  // Not instanced

    // Bind instance data buffer for per-character attributes
    glBindBuffer(GL_ARRAY_BUFFER, textDataBuffer_);

    // Attribute 1: character position (per-instance)
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(GPUCharData), (void*)offsetof(GPUCharData, pos));
    glVertexAttribDivisor(1, 1);

    // Attribute 2: character size (per-instance)
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(GPUCharData), (void*)offsetof(GPUCharData, size));
    glVertexAttribDivisor(2, 1);

    // Attribute 3: UV top-left (per-instance)
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(GPUCharData), (void*)offsetof(GPUCharData, uv0));
    glVertexAttribDivisor(3, 1);

    // Attribute 4: UV bottom-right (per-instance)
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, sizeof(GPUCharData), (void*)offsetof(GPUCharData, uv1));
    glVertexAttribDivisor(4, 1);

    // Attribute 5: text color (per-instance)
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GPUCharData), (void*)offsetof(GPUCharData, color));
    glVertexAttribDivisor(5, 1);

    glBindVertexArray(0);

    // Create circle instance data buffer
    maxCircles_ = 20000;  // Support up to 20k circles (2 per edge: start + end endpoints)
    glGenBuffers(1, &circleDataBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, circleDataBuffer_);
    glBufferData(GL_ARRAY_BUFFER, maxCircles_ * sizeof(GPUCircleData), nullptr, GL_DYNAMIC_DRAW);

    // Create VAO for circle rendering with instanced attributes
    // We'll draw 6 vertices (2 triangles) per circle using instancing
    glGenVertexArrays(1, &circleVAO_);
    glBindVertexArray(circleVAO_);

    // Reuse the same quad VBO from node/text rendering (already created above)
    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);

    // Attribute 0: vertex position (per-vertex, not instanced)
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glVertexAttribDivisor(0, 0);  // Not instanced

    // Bind instance data buffer for per-circle attributes
    glBindBuffer(GL_ARRAY_BUFFER, circleDataBuffer_);

    // Attribute 1: circle center (per-instance)
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(GPUCircleData), (void*)offsetof(GPUCircleData, center));
    glVertexAttribDivisor(1, 1);

    // Attribute 2: circle radius (per-instance)
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(GPUCircleData), (void*)offsetof(GPUCircleData, radius));
    glVertexAttribDivisor(2, 1);

    // Attribute 3: circle color (per-instance)
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GPUCircleData), (void*)offsetof(GPUCircleData, color));
    glVertexAttribDivisor(3, 1);

    glBindVertexArray(0);

    isSupported_ = true;
    printf("GPU Renderer: Initialized successfully\n");
    printf("  Max edges: %zu, Max nodes: %zu, Max chars: %zu, Max circles: %zu\n",
           maxEdges_, maxNodes_, maxChars_, maxCircles_);
    printf("  Max connections: %zu\n", maxConnections_);

    return true;
}

void GPURenderer::RenderEdgesGPUBuild(const std::vector<GPUConnectionData>& connections,
                                       const ImRect& cullingRect,
                                       const ImVec2& worldShift,
                                       float scale,
                                       int edgeRenderMode,
                                       const ImVec2& windowPos,
                                       const ImVec2& viewportSize) {
    if (!isSupported_ || connections.empty()) return;

    // Set up OpenGL state for alpha blending
    glDisable(GL_DEPTH_TEST);
    // Does not touch GL_SCISSOR_TEST - respects caller's scissor (overlay clip). Tile bake disables it.
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Resize connection buffer if needed
    if (connections.size() > maxConnections_) {
        printf("GPU Renderer: Resizing connection buffer (%zu → %zu)\n", maxConnections_, connections.size());
        maxConnections_ = connections.size() * 2;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, connectionBuffer_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, maxConnections_ * sizeof(GPUConnectionData), nullptr, GL_DYNAMIC_DRAW);

        // Keep the vertex-offset buffer in lockstep (+1 for the sentinel entry). Previously this
        // buffer was never resized, so a grown maxConnections_ could overrun it.
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, vertexOffsetBuffer_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, (maxConnections_ + 1) * sizeof(uint32_t), nullptr, GL_DYNAMIC_DRAW);
    }

    // Resize edge data buffer if needed (intermediate: edge_build_compute.glsl output → bezier_compute.glsl input).
    // This is sized per-EDGE (one GPUEdgeData record each), so it scales linearly and is safe to grow here.
    // The VERTEX buffer is deliberately NOT sized here from maxEdges_*worst-case-per-edge - that product
    // hits 100+ GB for a ~1M-edge graph, the failed alloc leaves a stale small buffer, and glDrawArrays
    // then reads past it (null-address crash). The vertex buffer is grown below from the ACTUAL total.
    if (connections.size() > maxEdges_) {
        printf("GPU Renderer: Resizing edge buffers (%zu → %zu)\n", maxEdges_, connections.size());
        maxEdges_ = connections.size() * 2;

        glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeDataBuffer_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, maxEdges_ * sizeof(GPUEdgeData), nullptr, GL_DYNAMIC_DRAW);
    }

    // Calculate per-edge vertex counts and offsets (where each edge's verticies starts in buffer) - "Sparse Vertex Packing"
    // NOTE: size is connections.size()+1; the trailing sentinel entry holds totalVertices so the
    // compute shader can bound EVERY edge's span as [offset[i], offset[i+1]) - including the last
    // edge. bezier_compute.glsl relies on this to zero the spans of culled edges (numPoints==0).
    std::vector<uint32_t> vertexOffsets(connections.size() + 1);
    uint32_t currentOffset = 0;
    for (size_t i = 0; i < connections.size(); i++) {
        vertexOffsets[i] = currentOffset;

        // Calculate vertices needed for this edge
        uint32_t numPoints = connections[i].numPoints;
        if (numPoints < 2) numPoints = 2;  // Safety fallback
        uint32_t numSegments = numPoints - 1;
        uint32_t numInterpolatedPoints = numSegments * 16 + 1;  // 16 points per segment + final point
        uint32_t verticesForThisEdge = (numInterpolatedPoints - 1) * 6;  // 6 vertices per line segment

        currentOffset += verticesForThisEdge;
    }
    uint32_t totalVertices = currentOffset;
    vertexOffsets[connections.size()] = totalVertices;  // This last element of vertexOffsets is a sentinel read in by the shader for span-bounding

    // Grow the vertex buffer from the ACTUAL tessellated total (culled + short edges cost almost
    // nothing). Sizing from maxEdges_*worst-case-per-edge instead would demand ~142 GB for a 1M-edge
    // graph; that alloc fails, the buffer stays stale-small, and the glDrawArrays below reads out of
    // bounds -> access violation. Overshoot the grow so we don't reallocate every frame.
    if (totalVertices > maxVertices_) {
        printf("GPU Renderer: Resizing edge vertex buffer (%zu → %u verts)\n", maxVertices_, totalVertices);
        maxVertices_ = (size_t)totalVertices * 2;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeVertexBuffer_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, maxVertices_ * 24, nullptr, GL_DYNAMIC_DRAW);  // 24 bytes/vertex
    }

    // Upload connection data (positions + color/thickness)
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, connectionBuffer_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, connections.size() * sizeof(GPUConnectionData), connections.data());

    // Upload vertex offsets
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, vertexOffsetBuffer_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, vertexOffsets.size() * sizeof(uint32_t), vertexOffsets.data());

    // Step 1: Run edge_build_compute.glsl to build EdgeData from connections
    // GPU does: control point calc (p2=p1+(-50,0), p3=p4+(50,0)), bbox calc, culling
    glUseProgram(gpuBuildComputeProgram_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, connectionBuffer_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, edgeDataBuffer_);  // Output

    GLint numConnectionsLoc = glGetUniformLocation(gpuBuildComputeProgram_, "numConnections");
    GLint cullingRectLoc = glGetUniformLocation(gpuBuildComputeProgram_, "cullingRect");
    GLint useCullingLoc = glGetUniformLocation(gpuBuildComputeProgram_, "useCulling");

    glUniform1ui(numConnectionsLoc, (GLuint)connections.size());
    glUniform4f(cullingRectLoc, cullingRect.Min.x, cullingRect.Min.y, cullingRect.Max.x, cullingRect.Max.y);
    // Cull only when a real culling rect was given. The screen overlay passes an empty rect (it
    // draws just the few on-screen animated edges); culling against a zero rect would drop them all.
    bool doCull = (cullingRect.GetWidth() > 0.0f && cullingRect.GetHeight() > 0.0f);
    glUniform1i(useCullingLoc, doCull ? 1 : 0);

    GLuint numWorkGroups = ((GLuint)connections.size() + 255) / 256;
    glDispatchCompute(numWorkGroups, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BUFFER_BIT);

    // Step 2: Run bezier_compute.glsl to generate vertices from EdgeData
    glUseProgram(bezierComputeProgram_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, edgeDataBuffer_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, edgeVertexBuffer_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, vertexOffsetBuffer_);  // Bind offset buffer

    GLint numEdgesLoc = glGetUniformLocation(bezierComputeProgram_, "numEdges");
    glUniform1ui(numEdgesLoc, (GLuint)connections.size());

    // Pass edge rendering mode to shader
    GLint modeLoc = glGetUniformLocation(bezierComputeProgram_, "edgeRenderMode");
    glUniform1i(modeLoc, edgeRenderMode);

    glDispatchCompute(numWorkGroups, 1, 1);
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    // Step 3: Render edges with shader
    glUseProgram(edgeRenderProgram_);
    glUniform2f(glGetUniformLocation(edgeRenderProgram_, "worldShift"), worldShift.x, worldShift.y);
    glUniform1f(glGetUniformLocation(edgeRenderProgram_, "scale"), scale);
    glUniform2f(glGetUniformLocation(edgeRenderProgram_, "windowPos"), windowPos.x, windowPos.y);
    glUniform2f(glGetUniformLocation(edgeRenderProgram_, "viewportSize"), viewportSize.x, viewportSize.y);

    // Rebind buffer as GL_ARRAY_BUFFER for VAO
    glBindBuffer(GL_ARRAY_BUFFER, edgeVertexBuffer_);
    glBindVertexArray(edgeVAO_);

    // Draw only the actual vertices needed (sparse packing, no waste!)
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)totalVertices);

    glBindVertexArray(0);
    glFlush();
}

void GPURenderer::RenderNodeRects(const std::vector<GPUNodeData>& nodes,
                                   const ImRect& cullingRect,
                                   const ImVec2& worldShift,
                                   float scale) {
    if (!isSupported_ || nodes.empty()) return;

    // Set up OpenGL state
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Resize buffer if needed
    if (nodes.size() > maxNodes_) {
        maxNodes_ = nodes.size() * 2;
        glBindBuffer(GL_ARRAY_BUFFER, nodeDataBuffer_);
        glBufferData(GL_ARRAY_BUFFER, maxNodes_ * sizeof(GPUNodeData), nullptr, GL_DYNAMIC_DRAW);
    }

    // Upload node data
    glBindBuffer(GL_ARRAY_BUFFER, nodeDataBuffer_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, nodes.size() * sizeof(GPUNodeData), nodes.data());

    // Render nodes with instanced drawing
    glUseProgram(nodeRenderProgram_);
    glUniform2f(glGetUniformLocation(nodeRenderProgram_, "worldShift"), worldShift.x, worldShift.y);
    glUniform1f(glGetUniformLocation(nodeRenderProgram_, "scale"), scale);

    glBindVertexArray(nodeVAO_);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)nodes.size());  // 6 vertices per quad, N instances
    glBindVertexArray(0);
}

void GPURenderer::RenderParticleNodes(GLuint particleBuffer, GLuint activeBuffer, int activeCount,
                                      ImVec2 cameraOffset, float cameraZoom,
                                      ImVec2 windowPos, ImVec2 viewportSize) {
    if (!isSupported_ || particleBuffer == 0 || activeBuffer == 0 || activeCount <= 0) return;

    glDisable(GL_DEPTH_TEST);
    // NOTE: does not touch GL_SCISSOR_TEST - respects the caller's scissor (overlay clips to the
    // Node Editor region). The tile-bake path explicitly disables scissor before its bakes.
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(particleNodeProgram_);
    glUniform2f(glGetUniformLocation(particleNodeProgram_, "cameraOffset"), cameraOffset.x, cameraOffset.y);
    glUniform1f(glGetUniformLocation(particleNodeProgram_, "cameraZoom"), cameraZoom);
    glUniform2f(glGetUniformLocation(particleNodeProgram_, "windowPos"), windowPos.x, windowPos.y);
    glUniform2f(glGetUniformLocation(particleNodeProgram_, "viewportSize"), viewportSize.x, viewportSize.y);

    // Particle SSBO @0; active-index list @1. The shader indexes particles via activeIdx[instance].
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, particleBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, activeBuffer);

    glBindVertexArray(particleNodeVAO_);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)activeCount);  // 6 verts/quad, one per active node
    glBindVertexArray(0);
}

GLuint GPURenderer::CompileShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint success;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        char log[512];
        glGetShaderInfoLog(shader, 512, nullptr, log);
        printf("ERROR: Shader compilation failed:\n%s\n", log);
        glDeleteShader(shader);
        return 0;
    }

    return shader;
}

GLuint GPURenderer::LinkProgram(GLuint vertShader, GLuint fragShader) {
    GLuint program = glCreateProgram();
    glAttachShader(program, vertShader);
    glAttachShader(program, fragShader);
    glLinkProgram(program);

    GLint success;
    glGetProgramiv(program, GL_LINK_STATUS, &success);
    if (!success) {
        char log[512];
        glGetProgramInfoLog(program, 512, nullptr, log);
        printf("ERROR: Program linking failed:\n%s\n", log);
        glDeleteProgram(program);
        return 0;
    }

    return program;
}

// Compiles and links compute shader
GLuint GPURenderer::CreateComputeProgram(const char* source) {
    GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint success;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        char log[512];
        glGetShaderInfoLog(shader, 512, nullptr, log);
        printf("ERROR: Compute shader compilation failed:\n%s\n", log);
        glDeleteShader(shader);
        return 0;
    }

    GLuint program = glCreateProgram();
    glAttachShader(program, shader);
    glLinkProgram(program);

    glGetProgramiv(program, GL_LINK_STATUS, &success);
    if (!success) {
        char log[512];
        glGetProgramInfoLog(program, 512, nullptr, log);
        printf("ERROR: Compute program linking failed:\n%s\n", log);
        glDeleteProgram(program);
        glDeleteShader(shader);
        return 0;
    }

    glDeleteShader(shader);
    return program;
}

bool GPURenderer::LoadSDFAtlas(const char* pngPath, const char* fntPath) {
    if (!isSupported_) {
        printf("ERROR: GPU rendering not supported, cannot load SDF atlas\n");
        return false;
    }

    if (fontAtlasSDF_) {
        printf("WARNING: SDF atlas already loaded (ID=%u)\n", fontAtlasSDF_);
        return false;
    }

    // Step 1: Load BMFont metrics from .fnt file
    if (!bmFont_.LoadFromFile(fntPath)) {
        printf("ERROR: Failed to load BMFont metrics from %s\n", fntPath);
        return false;
    }

    // Step 2: Load PNG texture with stb_image
    int width, height, channels;
    unsigned char* pixels = stbi_load(pngPath, &width, &height, &channels, 4);  // Load as RGBA
    if (!pixels) {
        printf("ERROR: Failed to load SDF atlas texture from %s: %s\n", pngPath, stbi_failure_reason());
        return false;
    }

    printf("Loaded SDF atlas: %dx%d (%d channels) from %s\n", width, height, channels, pngPath);

    // Extract alpha channel (where Hiero stores the SDF data)
    // Hiero exports: RGB=(white), Alpha=(SDF gradient 0-255)
    std::vector<unsigned char> alphaChannel(width * height);
    for (int i = 0; i < width * height; i++) {
        alphaChannel[i] = pixels[i * 4 + 3];  // Extract alpha from RGBA
    }

    printf("  SDF data extracted from alpha channel\n");

    // Verify dimensions match .fnt file
    const BMFontInfo& fontInfo = bmFont_.GetInfo();
    if (width != fontInfo.scaleW || height != fontInfo.scaleH) {
        printf("WARNING: Texture dimensions (%dx%d) don't match .fnt dimensions (%dx%d)\n",
               width, height, fontInfo.scaleW, fontInfo.scaleH);
    }

    // Step 3: Upload alpha channel (SDF data) to GPU as single-channel texture
    glGenTextures(1, &fontAtlasSDF_);
    glBindTexture(GL_TEXTURE_2D, fontAtlasSDF_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, alphaChannel.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // DEBUG: Sample alpha channel values from glyph area
    printf("  DEBUG: Sampling alpha channel (SDF data) from glyph area:\n");
    for (int row = 0; row < 3; row++) {
        int y = row * 30 + 20;  // Sample rows 20, 50, 80
        printf("    Row y=%d: ", y);
        for (int col = 0; col < 5; col++) {
            int x = col * 100 + 50;  // Sample columns
            int idx = y * width + x;
            printf("x=%d:alpha=%u  ", x, alphaChannel[idx]);
        }
        printf("\n");
    }

    // Free CPU-side image data
    stbi_image_free(pixels);

    printf("SDF atlas uploaded to GPU (texture ID=%u)\n", fontAtlasSDF_);
    return true;
}

const BMGlyph* GPURenderer::GetGlyph(int charCode) const {
    return bmFont_.GetGlyph(charCode);
}

void GPURenderer::BuildTextChars(const char* text, ImVec2 startPos, uint32_t color,
                                 std::vector<GPUCharData>& out) const {
    const float FONT_SCALE = 18.0f / 32.0f;  // 32 = original SDF glyph size in the atlas
    float cursorX = startPos.x;
    float cursorY = startPos.y;
    for (const char* s = text; *s; s++) {
        unsigned int c = (unsigned int)(unsigned char)*s;
        if (c < 32 || c >= 128) continue;  // ASCII printable only
        const BMGlyph* glyph = bmFont_.GetGlyph(c);
        if (!glyph) continue;

        float x0 = cursorX + (glyph->xoffset * FONT_SCALE);
        float y0 = cursorY + (glyph->yoffset * FONT_SCALE);
        float x1 = x0 + (glyph->width * FONT_SCALE);
        float y1 = y0 + (glyph->height * FONT_SCALE);
        if (glyph->width > 0 && glyph->height > 0) {
            GPUCharData cd;
            cd.pos = ImVec2(x0, y0);
            cd.size = ImVec2(x1 - x0, y1 - y0);
            cd.uv0 = glyph->uv0;
            cd.uv1 = glyph->uv1;
            cd.color = color;
            cd.padding[0] = cd.padding[1] = cd.padding[2] = 0.0f;
            out.push_back(cd);
        }
        cursorX += (glyph->xadvance * FONT_SCALE);
    }
}

void GPURenderer::RenderText(const std::vector<GPUCharData>& chars,
                              const ImRect& cullingRect,
                              const ImVec2& worldShift,
                              float scale,
                              const ImVec2& windowPos,
                              const ImVec2& viewportSize) {
    if (!isSupported_ || chars.empty()) return;

    if (!fontAtlasSDF_) {
        printf("WARNING: SDF atlas not ready, cannot render text\n");
        return;
    }

    // Set up OpenGL state
    glDisable(GL_DEPTH_TEST);
    // Does not touch GL_SCISSOR_TEST - respects caller's scissor (overlay clip). Tile bake disables it.
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Resize buffer if needed
    if (chars.size() > maxChars_) {
        maxChars_ = chars.size() * 2;
        glBindBuffer(GL_ARRAY_BUFFER, textDataBuffer_);
        glBufferData(GL_ARRAY_BUFFER, maxChars_ * sizeof(GPUCharData), nullptr, GL_DYNAMIC_DRAW);
    }

    // Upload character data
    glBindBuffer(GL_ARRAY_BUFFER, textDataBuffer_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, chars.size() * sizeof(GPUCharData), chars.data());

    // Render text with instanced drawing
    glUseProgram(textRenderProgram_);
    glUniform2f(glGetUniformLocation(textRenderProgram_, "worldShift"), worldShift.x, worldShift.y);
    glUniform1f(glGetUniformLocation(textRenderProgram_, "scale"), scale);
    glUniform2f(glGetUniformLocation(textRenderProgram_, "windowPos"), windowPos.x, windowPos.y);
    glUniform2f(glGetUniformLocation(textRenderProgram_, "viewportSize"), viewportSize.x, viewportSize.y);

    // Bind SDF atlas texture (GL_TEXTURE0 is default, no need to activate)
    glBindTexture(GL_TEXTURE_2D, fontAtlasSDF_);
    glUniform1i(glGetUniformLocation(textRenderProgram_, "sdfAtlas"), 0);

    glBindVertexArray(textVAO_);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)chars.size());  // 6 vertices per quad, N instances
    glBindVertexArray(0);
}

void GPURenderer::RenderCircles(const std::vector<GPUCircleData>& circles,
                                 const ImRect& cullingRect,
                                 const ImVec2& worldShift,
                                 float scale) {
    if (!isSupported_ || circles.empty()) return;

    // DEBUG: Print render call info (once)
    static bool printedRender = false;
    if (!printedRender) {
        printf("DEBUG: RenderCircles called with %zu circles\n", circles.size());
        printf("  worldShift=(%.1f,%.1f) scale=%.2f\n", worldShift.x, worldShift.y, scale);
        printf("  circleRenderProgram_=%u circleVAO_=%u circleDataBuffer_=%u\n",
               circleRenderProgram_, circleVAO_, circleDataBuffer_);
        printedRender = true;
    }

    // Set up OpenGL state
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Resize buffer if needed
    if (circles.size() > maxCircles_) {
        maxCircles_ = circles.size() * 2;
        glBindBuffer(GL_ARRAY_BUFFER, circleDataBuffer_);
        glBufferData(GL_ARRAY_BUFFER, maxCircles_ * sizeof(GPUCircleData), nullptr, GL_DYNAMIC_DRAW);
    }

    // Upload circle data
    glBindBuffer(GL_ARRAY_BUFFER, circleDataBuffer_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, circles.size() * sizeof(GPUCircleData), circles.data());

    // Render circles with instanced drawing
    glUseProgram(circleRenderProgram_);
    glUniform2f(glGetUniformLocation(circleRenderProgram_, "worldShift"), worldShift.x, worldShift.y);
    glUniform1f(glGetUniformLocation(circleRenderProgram_, "scale"), scale);

    glBindVertexArray(circleVAO_);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)circles.size());  // 6 vertices per quad, N instances
    glBindVertexArray(0);

    // Check for OpenGL errors
    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        printf("ERROR: OpenGL error in RenderCircles: 0x%X\n", err);
    }
}

void GPURenderer::RenderSubgraphBounds(const std::vector<ImRect>& bounds,
                                        const ImRect& cullingRect,
                                        const ImVec2& worldShift,
                                        float scale,
                                        ImU32 outlineColor,
                                        float borderWidth) {
    if (!isSupported_ || bounds.empty()) return;

    // Convert ImRect bounds to GPUNodeData (reuse node rendering infrastructure)
    std::vector<GPUNodeData> nodes;
    nodes.reserve(bounds.size());

    for (const auto& rect : bounds) {
        GPUNodeData node;
        node.pos = rect.Min;
        node.size = rect.GetSize();
        node.color = ImGui::ColorConvertFloat4ToU32(ImVec4(0.2f, 0.3f, 0.8f, 0.1f));  // Filled rect (low alpha)
        node.titleBarColor = outlineColor;  // Border color
        node.titleBarHeight = 0.0f;  // No title bar
        node.borderWidth = borderWidth;
        node.rounding = 0.0f;  // No rounding for subgraph bounds
        node.padding = 0.0f;
        nodes.push_back(node);
    }

    // Render using node shader (which already handles borders and rounding)
    RenderNodeRects(nodes, cullingRect, worldShift, scale);
}

std::string GPURenderer::LoadShaderFile(const char* filepath) {
    // Print current working directory for debugging
    char cwd[1024];
    #ifdef _WIN32
    _getcwd(cwd, sizeof(cwd));
    #else
    getcwd(cwd, sizeof(cwd));
    #endif
    printf("Current working directory: %s\n", cwd);
    printf("Attempting to load shader: %s\n", filepath);

    std::ifstream file(filepath);
    if (!file.is_open()) {
        printf("ERROR: Failed to open shader file: %s\n", filepath);
        return "";
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    printf("Successfully loaded shader: %s\n", filepath);
    return buffer.str();
}
