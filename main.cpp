
#define IMGUI_DEFINE_MATH_OPERATORS

#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_opengl3.h>
#include "nodes.h"
#include "nodes.cpp"


#include <iostream>
#include <SDL.h>
#if defined(IMGUI_IMPL_OPENGL_ES2)
#include <SDL_opengles2.h>
#else
#include <SDL_opengl.h>
#endif

#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif

#include <stdio.h>
#include <vector>


void CreateNodesGrid(ImGui::ImGuiNodes& imguiNodes, int n, int rowLength = 10)
{
    // Clear existing nodes if needed
    // imguiNodes.nodes_.clear();

    for (int i = 0; i < n; ++i)
    {
        int row = i / rowLength;
        int col = i % rowLength;

        // Position nodes spaced by 200 units horizontally and 100 units vertically, adjusted by scale
        ImVec2 position = ImVec2(col * 200.f, row * 100.f) / imguiNodes.scale_;

        // Create node from description (assuming nodes_desc_[0] is the template)
        ImGui::ImGuiNodesNode* node = imguiNodes.CreateNodeFromDesc(&imguiNodes.nodes_desc_[0], position);

        // Link current node input 0 to previous node output 0 if not the first node
        if (i > 0)
        {

            ImGui::ImGuiNodesNode* prevNode = imguiNodes.nodes_.back();

            ImGui::ImGuiNodesConnectionPair conn; // = ImGuiNodesConnectionPair();
            conn.input = node->inputs_[0];
            conn.output = prevNode->outputs_[0];
            conn.input->connections_++;
            conn.output->connections_++;
            conn.state = ImGui::ImGuiNodesConnectionStateFlag_Default;
            imguiNodes.nodes_connections_.push_back(conn);
            imguiNodes.connection_lookup_[{conn.input, conn.output}] = &imguiNodes.nodes_connections_.back(); //connections Hashtable insert
            ImGui::ImGuiNodesConnectionPair conn2; // = ImGuiNodesConnectionPair();
            conn2.input = node->inputs_[1];
            conn2.output = prevNode->outputs_[1];
            conn2.input->connections_++;
            conn2.output->connections_++;
            conn2.state = ImGui::ImGuiNodesConnectionStateFlag_Default;
            imguiNodes.nodes_connections_.push_back(conn2);
            imguiNodes.connection_lookup_[{conn2.input, conn2.output}] = &imguiNodes.nodes_connections_.back();
            ImGui::ImGuiNodesConnectionPair conn3; // = ImGuiNodesConnectionPair();
            conn3.input = node->inputs_[2];
            conn3.output = prevNode->outputs_[2];
            conn3.input->connections_++;
            conn3.output->connections_++;
            conn3.state = ImGui::ImGuiNodesConnectionStateFlag_Default;
            imguiNodes.nodes_connections_.push_back(conn3);
            imguiNodes.connection_lookup_[{conn3.input, conn3.output}] = &imguiNodes.nodes_connections_.back();
            ImGui::ImGuiNodesConnectionPair conn4; // = ImGuiNodesConnectionPair();
            conn4.input = node->inputs_[3];
            conn4.output = prevNode->outputs_[3];
            conn4.input->connections_++;
            conn4.output->connections_++;
            conn4.state = ImGui::ImGuiNodesConnectionStateFlag_Default;
            imguiNodes.nodes_connections_.push_back(conn4);
            imguiNodes.connection_lookup_[{conn4.input, conn4.output}] = &imguiNodes.nodes_connections_.back();
            ImGui::ImGuiNodesConnectionPair conn5; // = ImGuiNodesConnectionPair();
            conn5.input = node->inputs_[4];
            conn5.output = prevNode->outputs_[4];
            conn5.input->connections_++;
            conn5.output->connections_++;
            conn5.state = ImGui::ImGuiNodesConnectionStateFlag_Default;
            imguiNodes.nodes_connections_.push_back(conn5);
            imguiNodes.connection_lookup_[{conn5.input, conn5.output}] = &imguiNodes.nodes_connections_.back();
        }

        imguiNodes.nodes_.push_back(node);
    }
}


//int main(int, char**)
int main(int, char**)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) != 0)
    {
        printf("Error: %s\n", SDL_GetError());
        return -1;
    }

    // Decide GL+GLSL versions
#if defined(IMGUI_IMPL_OPENGL_ES2)
    // GL ES 2.0 + GLSL 100
    const char* glsl_version = "#version 100";
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#elif defined(__APPLE__)
    // GL 3.2 Core + GLSL 150
    const char* glsl_version = "#version 150";
    SDL_GL_SetAttribute(
        SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG); // Always required on Mac
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
#else
    // GL 3.0 + GLSL 130
    const char* glsl_version = "#version 130";
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif

    // Create window with graphics context
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_WindowFlags window_flags =
        (SDL_WindowFlags)(SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Window* window = SDL_CreateWindow(
        "Dear ImGui SDL2+OpenGL3 example",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        1280,
        720,
        window_flags);
    SDL_GLContext gl_context = SDL_GL_CreateContext(window);
    SDL_GL_MakeCurrent(window, gl_context);
    SDL_GL_SetSwapInterval(1); // Enable vsync

    // Setup Dear ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    (void)io;

    // Setup Dear ImGui style
    ImGui::StyleColorsDark();
    // ImGui::StyleColorsClassic();

    // Setup Platform/Renderer backends
    ImGui_ImplSDL2_InitForOpenGL(window, gl_context);
    ImGui_ImplOpenGL3_Init(glsl_version);

    // After ImGui_ImplOpenGL3_Init(glsl_version);
    typedef void (*PFNGLGENFRAMEBUFFERSPROC)(GLsizei, GLuint*);
    typedef void (*PFNGLBINDFRAMEBUFFERPROC)(GLenum, GLuint);
    typedef void (*PFNGLFRAMEBUFFERTEXTURE2DPROC)(GLenum, GLenum, GLenum, GLuint, GLint);

    auto glGenFramebuffers = (PFNGLGENFRAMEBUFFERSPROC)SDL_GL_GetProcAddress("glGenFramebuffers");
    auto glBindFramebuffer = (PFNGLBINDFRAMEBUFFERPROC)SDL_GL_GetProcAddress("glBindFramebuffer");
    auto glFramebufferTexture2D = (PFNGLFRAMEBUFFERTEXTURE2DPROC)SDL_GL_GetProcAddress("glFramebufferTexture2D");

    //Setup Render Target optimization
    int width = 4096;
    int height = 2160;
    GLuint fbo, texture;
    glGenFramebuffers(1, &fbo);
    glGenTextures(1, &texture);

    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL); //
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);


    ImVec4 clear_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);

    static ImGui::ImGuiNodes imguiNodes;
    //std::vector<ImGui::ImGuiNodesNode> nodesLinear;  // Not pointers!
    bool nodeSetup = false;
    bool nodesDirty = true;
    // Main loop
    bool done = false;
    std::vector<float> extent;

    while (!done)
    {

        // Get actual window size
        int window_width, window_height;
        SDL_GetWindowSize(window, &window_width, &window_height);

        // Resize FBO texture if needed
        if (width != window_width || height != window_height) {
            width = window_width;
            height = window_height;
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        }

        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT) done = true;
        }

        if (nodesDirty) {
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glViewport(0, 0, width, height);
            ImVec4 bg = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
            glClearColor(bg.x, bg.y, bg.z, bg.w);
            glClear(GL_COLOR_BUFFER_BIT);

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();

            // Set display size to FBO size
            ImGui::GetIO().DisplaySize = ImVec2((float)width, (float)height);

            if (!nodeSetup) {
                CreateNodesGrid(imguiNodes, 20000, 150);
                nodeSetup = true;
            }

            // Create fullscreen window for nodes
            ImGui::SetNextWindowPos(ImVec2(0, 0));
            ImGui::SetNextWindowSize(ImVec2((float)width, (float)height));
            ImGui::Begin("##NodeRender", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                ImGuiWindowFlags_NoBackground);

            imguiNodes.ProcessNodes();
            imguiNodes.ProcessContextMenu();
            imguiNodes.Update();

            ImGui::End();
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            nodesDirty = false;

        }

        // Render UI showing the cached texture
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        ImGui::GetIO().DisplaySize = ImVec2((float)window_width, (float)window_height);
        static bool isDraggingNodes = false;  // To make sure we dont mark nodesDirty if drag started outside of Node Editor image.

        ImGui::Begin("Node Editor");

        ImVec2 regionAvail = ImGui::GetContentRegionAvail();
        // OpenGL textures have origin at bottom - left, ImGui at top - left
        ImGui::Image((void*)(intptr_t)texture, regionAvail, ImVec2(0, 1), ImVec2(1, 0));

        
        // Mark start of node interaction
        if (ImGui::IsItemHovered()) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
                ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
                isDraggingNodes = true;
                nodesDirty = true;
            }
            if (ImGui::GetIO().MouseWheel != 0.0f) {
                nodesDirty = true;
            }
        }

        // Continue marking dirty while dragging nodes
        if (isDraggingNodes) {
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Left) ||
                ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
                nodesDirty = true;
            }
            // Stop when mouse released
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
                isDraggingNodes = false;
            }
        }

        ImGui::End();

        ImGui::Begin("FPS Counter");
        ImGui::Text("FPS: %.1f", ImGui::GetIO().Framerate);
        ImGui::End();

        ImGui::Render();
        glViewport(0, 0, (int)io.DisplaySize.x, (int)io.DisplaySize.y);
        glClearColor(clear_color.x, clear_color.y, clear_color.z, clear_color.w);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);


    }

    // Cleanup
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();

    ImGui::DestroyContext();

    SDL_GL_DeleteContext(gl_context);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}
