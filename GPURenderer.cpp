#include "GPURenderer.h"
#include "GLFunctions.h"
#include <stdio.h>
#include <fstream>
#include <sstream>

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
    , edgeDataBuffer_(0)
    , edgeVertexBuffer_(0)
    , nodeDataBuffer_(0)
    , edgeVAO_(0)
    , nodeVAO_(0)
    , isSupported_(false)
    , maxEdges_(0)
    , maxNodes_(0)
{
}

GPURenderer::~GPURenderer() {
    // Cleanup OpenGL resources
    if (bezierComputeProgram_) glDeleteProgram(bezierComputeProgram_);
    if (edgeRenderProgram_) glDeleteProgram(edgeRenderProgram_);
    if (nodeRenderProgram_) glDeleteProgram(nodeRenderProgram_);
    if (edgeDataBuffer_) glDeleteBuffers(1, &edgeDataBuffer_);
    if (edgeVertexBuffer_) glDeleteBuffers(1, &edgeVertexBuffer_);
    if (nodeDataBuffer_) glDeleteBuffers(1, &nodeDataBuffer_);
    if (edgeVAO_) glDeleteVertexArrays(1, &edgeVAO_);
    if (nodeVAO_) glDeleteVertexArrays(1, &nodeVAO_);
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
    std::string edgeVertSrc = LoadShaderFile("shaders/edge_render.vert");
    std::string edgeFragSrc = LoadShaderFile("shaders/edge_render.frag");

    if (bezierComputeSrc.empty() || edgeVertSrc.empty() || edgeFragSrc.empty()) {
        printf("ERROR: Failed to load shader files\n");
        return false;
    }

    // Compile Bezier compute shader
    bezierComputeProgram_ = CreateComputeProgram(bezierComputeSrc.c_str());
    if (!bezierComputeProgram_) {
        printf("ERROR: Failed to compile Bezier compute shader\n");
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

    // Create buffers (initial capacity: 1M edges)
    glGenBuffers(1, &edgeDataBuffer_);
    glGenBuffers(1, &edgeVertexBuffer_);

    maxEdges_ = 1000000;

    // Edge data buffer (input to compute shader)
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, edgeDataBuffer_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, maxEdges_ * sizeof(GPUEdgeData), nullptr, GL_DYNAMIC_DRAW);

    // Edge vertex buffer (output from compute shader, input to vertex shader)
    // Each edge generates 15 segments × 2 triangles per segment × 3 vertices per triangle = 90 vertices
    // Each vertex is 24 bytes (std430): [vec2 pos (8)][uint color (4)][4 byte padding][vec2 padding (8)]
    size_t vertexCount = maxEdges_ * 15 * 2 * 3;  // 90 vertices per edge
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

    isSupported_ = true;
    printf("GPU Renderer: Initialized successfully\n");
    printf("  Max edges: %zu\n", maxEdges_);

    return true;
}

void GPURenderer::RenderEdges(const std::vector<GPUEdgeData>& edges,
                               const ImRect& cullingRect,
                               const ImVec2& worldShift,
                               float scale) {
    if (!isSupported_ || edges.empty()) return;

    // Set up OpenGL state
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

        size_t vertexCount = maxEdges_ * 15 * 2 * 3;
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
    GLint worldShiftLoc = glGetUniformLocation(edgeRenderProgram_, "worldShift");
    GLint scaleLoc = glGetUniformLocation(edgeRenderProgram_, "scale");
    glUniform2f(worldShiftLoc, worldShift.x, worldShift.y);
    glUniform1f(scaleLoc, scale);

    printf("  Uniforms: worldShift=(%.1f,%.1f) scale=%.3f, worldShiftLoc=%d, scaleLoc=%d\n",
           worldShift.x, worldShift.y, scale, worldShiftLoc, scaleLoc);

    // CRITICAL: Rebind buffer as GL_ARRAY_BUFFER before drawing
    // The VAO expects it bound as ARRAY_BUFFER, but compute shader left it as SHADER_STORAGE_BUFFER
    glBindBuffer(GL_ARRAY_BUFFER, edgeVertexBuffer_);
    printf("  Rebound edgeVertexBuffer_ as GL_ARRAY_BUFFER for VAO\n");

    glBindVertexArray(edgeVAO_);

    // Draw ALL edges
    size_t vertexCount = edges.size() * 15 * 2 * 3;
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)vertexCount);

    // Check for OpenGL errors after draw
    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        printf("  OpenGL error after draw: 0x%X\n", err);
    } else {
        printf("  Draw succeeded, no GL errors\n");
    }

    glBindVertexArray(0);
    glFlush();
}

void GPURenderer::RenderNodeRects(const std::vector<GPUNodeData>& nodes,
                                   const ImRect& cullingRect,
                                   const ImVec2& worldShift,
                                   float scale) {
    // TODO: Implement in Phase 3B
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
