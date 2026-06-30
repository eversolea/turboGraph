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
    , sdfGenerateProgram_(0)
    , edgeRenderProgram_(0)
    , nodeRenderProgram_(0)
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
    if (sdfGenerateProgram_) glDeleteProgram(sdfGenerateProgram_);
    if (gpuBuildComputeProgram_) glDeleteProgram(gpuBuildComputeProgram_);
    if (edgeRenderProgram_) glDeleteProgram(edgeRenderProgram_);
    if (nodeRenderProgram_) glDeleteProgram(nodeRenderProgram_);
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
        printf("ERROR: GPU Renderer requires OpenGL 4.3+ (found %d.%d)\n", major, minor);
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
    std::string sdfComputeSrc = LoadShaderFile("shaders/sdf_generate.glsl");
    std::string edgeVertSrc = LoadShaderFile("shaders/edge_render.vert");
    std::string edgeFragSrc = LoadShaderFile("shaders/edge_render.frag");
    std::string nodeVertSrc = LoadShaderFile("shaders/node_render.vert");
    std::string nodeFragSrc = LoadShaderFile("shaders/node_render.frag");
    std::string textVertSrc = LoadShaderFile("shaders/text_render.vert");
    std::string textFragSrc = LoadShaderFile("shaders/text_render.frag");
    std::string circleVertSrc = LoadShaderFile("shaders/circle_render.vert");
    std::string circleFragSrc = LoadShaderFile("shaders/circle_render.frag");

    if (bezierComputeSrc.empty() || edgeBuildComputeSrc.empty() || sdfComputeSrc.empty() ||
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

    // Compile SDF generation compute shader
    sdfGenerateProgram_ = CreateComputeProgram(sdfComputeSrc.c_str());
    if (!sdfGenerateProgram_) {
        printf("ERROR: Failed to compile SDF generation compute shader\n");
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

    maxEdges_ = 5000;
    maxConnections_ = 5000;

    // Edge data buffer (input to compute shader - used by OLD RenderEdges() and NEW RenderEdgesGPUBuild())
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeDataBuffer_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, maxEdges_ * sizeof(GPUEdgeData), nullptr, GL_DYNAMIC_DRAW);

    // NEW: Connection buffer (lightweight positions for GPU building)
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, connectionBuffer_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, maxConnections_ * sizeof(GPUConnectionData), nullptr, GL_DYNAMIC_DRAW);

    // Edge vertex buffer (output from compute shader, input to vertex shader)
    // Each edge generates 16 segments × 2 triangles per segment × 3 vertices per triangle = 96 vertices
    // Each vertex is 24 bytes (std430): [vec2 pos (8)][uint color (4)][4 byte padding][vec2 padding (8)]
    size_t vertexCount = maxEdges_ * 16 * 2 * 3;  // 96 vertices per edge
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeVertexBuffer_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, vertexCount * 24, nullptr, GL_DYNAMIC_DRAW);  // 24 bytes per vertex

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

void GPURenderer::RenderEdges(const std::vector<GPUEdgeData>& edges,
                               const ImRect& cullingRect,
                               const ImVec2& worldShift,
                               float scale) {
    if (!isSupported_ || edges.empty()) return;

    // Set up OpenGL state for alpha blending
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Resize buffers if needed
    if (edges.size() > maxEdges_) {
        printf("GPU Renderer: Resizing edge buffers (%zu → %zu)\n", maxEdges_, edges.size());
        maxEdges_ = edges.size() * 2;

        glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeDataBuffer_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, maxEdges_ * sizeof(GPUEdgeData), nullptr, GL_DYNAMIC_DRAW);

        size_t vertexCount = maxEdges_ * 16 * 2 * 3;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeVertexBuffer_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, vertexCount * 24, nullptr, GL_DYNAMIC_DRAW);
    }

    // Upload edge data
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeDataBuffer_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, edges.size() * sizeof(GPUEdgeData), edges.data());

    // Run compute shader to generate Bezier vertices
    glUseProgram(bezierComputeProgram_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, edgeDataBuffer_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, edgeVertexBuffer_);

    GLint numEdgesLoc = glGetUniformLocation(bezierComputeProgram_, "numEdges");
    glUniform1ui(numEdgesLoc, (GLuint)edges.size());

    GLuint numWorkGroups = ((GLuint)edges.size() + 255) / 256;
    glDispatchCompute(numWorkGroups, 1, 1);
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    // Render edges with shader
    glUseProgram(edgeRenderProgram_);
    glUniform2f(glGetUniformLocation(edgeRenderProgram_, "worldShift"), worldShift.x, worldShift.y);
    glUniform1f(glGetUniformLocation(edgeRenderProgram_, "scale"), scale);

    // Rebind buffer as GL_ARRAY_BUFFER for VAO (compute shader left it as SHADER_STORAGE_BUFFER)
    glBindBuffer(GL_ARRAY_BUFFER, edgeVertexBuffer_);
    glBindVertexArray(edgeVAO_);

    // Draw all edges (96 vertices per edge: 16 segments × 2 triangles × 3 verts)
    size_t vertexCount = edges.size() * 16 * 2 * 3;
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)vertexCount);

    glBindVertexArray(0);
    glFlush();
}

void GPURenderer::RenderEdgesGPUBuild(const std::vector<GPUConnectionData>& connections,
                                       const ImRect& cullingRect,
                                       const ImVec2& worldShift,
                                       float scale) {
    if (!isSupported_ || connections.empty()) return;

    // Set up OpenGL state for alpha blending
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Resize connection buffer if needed
    if (connections.size() > maxConnections_) {
        printf("GPU Renderer: Resizing connection buffer (%zu → %zu)\n", maxConnections_, connections.size());
        maxConnections_ = connections.size() * 2;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, connectionBuffer_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, maxConnections_ * sizeof(GPUConnectionData), nullptr, GL_DYNAMIC_DRAW);
    }

    // Resize edge data buffer if needed (output of edge_build_compute.glsl)
    if (connections.size() > maxEdges_) {
        printf("GPU Renderer: Resizing edge buffers (%zu → %zu)\n", maxEdges_, connections.size());
        maxEdges_ = connections.size() * 2;

        glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeDataBuffer_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, maxEdges_ * sizeof(GPUEdgeData), nullptr, GL_DYNAMIC_DRAW);

        size_t vertexCount = maxEdges_ * 16 * 2 * 3;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeVertexBuffer_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, vertexCount * 24, nullptr, GL_DYNAMIC_DRAW);
    }

    // Upload connection data (positions + color/thickness)
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, connectionBuffer_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, connections.size() * sizeof(GPUConnectionData), connections.data());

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
    glUniform1i(useCullingLoc, 1);  // Enable culling

    GLuint numWorkGroups = ((GLuint)connections.size() + 255) / 256;
    glDispatchCompute(numWorkGroups, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BUFFER_BIT);

    // Step 2: Run bezier_compute.glsl to generate vertices from EdgeData
    glUseProgram(bezierComputeProgram_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, edgeDataBuffer_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, edgeVertexBuffer_);

    GLint numEdgesLoc = glGetUniformLocation(bezierComputeProgram_, "numEdges");
    glUniform1ui(numEdgesLoc, (GLuint)connections.size());

    glDispatchCompute(numWorkGroups, 1, 1);
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    // Step 3: Render edges with shader
    glUseProgram(edgeRenderProgram_);
    glUniform2f(glGetUniformLocation(edgeRenderProgram_, "worldShift"), worldShift.x, worldShift.y);
    glUniform1f(glGetUniformLocation(edgeRenderProgram_, "scale"), scale);

    // Rebind buffer as GL_ARRAY_BUFFER for VAO
    glBindBuffer(GL_ARRAY_BUFFER, edgeVertexBuffer_);
    glBindVertexArray(edgeVAO_);

    // Draw all edges (96 vertices per edge)
    size_t vertexCount = connections.size() * 16 * 2 * 3;
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)vertexCount);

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

// DEPRECATED: Use LoadSDFAtlas instead
// This function generates SDF atlas from ImGui's bitmap font at runtime.
// Replaced by LoadSDFAtlas which loads pre-generated SDF atlas from Hiero.
/*
void GPURenderer::GenerateSDFAtlas() {
    if (!isSupported_) {
        printf("ERROR: GPU rendering not supported, cannot generate SDF atlas\n");
        return;
    }

    if (fontAtlasSDF_) {
        printf("WARNING: SDF atlas already generated (ID=%u)\n", fontAtlasSDF_);
        return;
    }

    // Get ImGui's font atlas texture
    ImGuiIO& io = ImGui::GetIO();
    ImFontAtlas* atlas = io.Fonts;

    // PRE-LOAD ALL GLYPHS: Modern ImGui backends use on-demand rasterization
    // We need to explicitly request all glyphs to trigger rasterization BEFORE reading the texture
    if (atlas->Fonts.Size > 0) {
        ImFont* font = atlas->Fonts[0];
        // Use ImGui's current font size for baked glyphs
        float fontSize = ImGui::GetFontSize();
        ImFontBaked* fontBaked = font->GetFontBaked(fontSize);

        printf("Pre-loading ASCII glyphs (32-126) for SDF generation...\n");
        int loadedCount = 0;
        for (int c = 32; c <= 126; c++) {
            if (fontBaked->FindGlyphNoFallback((ImWchar)c)) {
                loadedCount++;
            }
        }
        printf("  Loaded %d glyphs\n", loadedCount);
    }

    // Get texture ID and dimensions from TexData
    if (!atlas->TexData || !atlas->TexData->TexID) {
        printf("ERROR: ImGui font atlas not uploaded to GPU yet\n");
        return;
    }

    GLuint fontBitmapTexture = (GLuint)(size_t)atlas->TexData->TexID;
    int atlasWidth = atlas->TexData->Width;
    int atlasHeight = atlas->TexData->Height;

    // DEBUG: Check font atlas state
    printf("  DEBUG: Font atlas has %d fonts\n", atlas->Fonts.Size);

    // Check the actual texture format
    glBindTexture(GL_TEXTURE_2D, fontBitmapTexture);
    GLint internalFormat = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &internalFormat);
    const char* formatName = "UNKNOWN";
    if (internalFormat == GL_RGBA8 || internalFormat == GL_RGBA) formatName = "RGBA8";
    else if (internalFormat == GL_R8 || internalFormat == GL_RED) formatName = "R8";
    else if (internalFormat == GL_ALPHA || internalFormat == 0x1906) formatName = "ALPHA8";

    printf("Font atlas loaded: %dx%d (texture ID=%u, format=0x%X [%s]), generating SDF...\n",
           atlasWidth, atlasHeight, fontBitmapTexture, internalFormat, formatName);

    // Create SDF output texture (same size as input bitmap)
    glGenTextures(1, &fontAtlasSDF_);
    glBindTexture(GL_TEXTURE_2D, fontAtlasSDF_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, atlasWidth, atlasHeight, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // Run compute shader to generate SDF from bitmap
    glUseProgram(sdfGenerateProgram_);
    glUniform1i(glGetUniformLocation(sdfGenerateProgram_, "searchRadius"), 8);

    // Bind input (ImGui's bitmap atlas) and output (our SDF texture) as images
    glBindImageTexture(0, fontBitmapTexture, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
    glBindImageTexture(1, fontAtlasSDF_, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R8);

    // DEBUG: Verify input texture has actual data
    {
        std::vector<unsigned char> testPixels(atlasWidth * atlasHeight * 4);
        glBindTexture(GL_TEXTURE_2D, fontBitmapTexture);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, testPixels.data());

        // Check if glyphs 'h' and 'q' have data in the input bitmap
        int hX = (int)(350.0f), hY = (int)(7.0f);  // h glyph location
        int qX = (int)(395.0f), qY = (int)(7.0f);  // q glyph location

        int hIdx = (hY * atlasWidth + hX) * 4;
        int qIdx = (qY * atlasWidth + qX) * 4;

        printf("  DEBUG: Input bitmap check:\n");
        printf("    Pixel at h (%d,%d): RGBA=(%u,%u,%u,%u)\n",
               hX, hY, testPixels[hIdx], testPixels[hIdx+1], testPixels[hIdx+2], testPixels[hIdx+3]);
        printf("    Pixel at q (%d,%d): RGBA=(%u,%u,%u,%u)\n",
               qX, qY, testPixels[qIdx], testPixels[qIdx+1], testPixels[qIdx+2], testPixels[qIdx+3]);

        // Save input bitmap to file for inspection
        FILE* f2 = fopen("input_atlas_debug.pgm", "wb");
        if (f2) {
            fprintf(f2, "P5\n%d %d\n255\n", atlasWidth, atlasHeight);
            // Extract alpha channel only
            for (int i = 0; i < atlasWidth * atlasHeight; i++) {
                fputc(testPixels[i * 4 + 3], f2);  // Write alpha channel
            }
            fclose(f2);
            printf("    Saved input bitmap to input_atlas_debug.pgm for comparison\n");
        }
    }

    // Dispatch compute shader (16x16 work groups)
    int numGroupsX = (atlasWidth + 15) / 16;
    int numGroupsY = (atlasHeight + 15) / 16;
    glDispatchCompute(numGroupsX, numGroupsY, 1);

    // Wait for compute shader to finish
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);

    printf("SDF atlas generated: %dx%d (texture ID=%u)\n", atlasWidth, atlasHeight, fontAtlasSDF_);

    // DEBUG: Save SDF atlas to file for inspection (as PGM format)
    {
        std::vector<unsigned char> pixels(atlasWidth * atlasHeight);
        glBindTexture(GL_TEXTURE_2D, fontAtlasSDF_);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());

        FILE* f = fopen("sdf_atlas_debug.pgm", "wb");
        if (f) {
            // PGM header (Portable Graymap, binary format)
            fprintf(f, "P5\n%d %d\n255\n", atlasWidth, atlasHeight);
            fwrite(pixels.data(), 1, pixels.size(), f);
            fclose(f);
            printf("  DEBUG: Saved SDF atlas to sdf_atlas_debug.pgm (%dx%d, open with any image viewer)\n",
                   atlasWidth, atlasHeight);
        }
    }
}
*/

void GPURenderer::RenderText(const std::vector<GPUCharData>& chars,
                              const ImRect& cullingRect,
                              const ImVec2& worldShift,
                              float scale) {
    if (!isSupported_ || chars.empty()) return;

    if (!fontAtlasSDF_) {
        printf("WARNING: SDF atlas not ready, cannot render text\n");
        return;
    }

    // Set up OpenGL state
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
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
