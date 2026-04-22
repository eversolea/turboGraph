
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

    ImVec4 clear_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);

    static ImGui::ImGuiNodes imguiNodes;
    //std::vector<ImGui::ImGuiNodesNode> nodesLinear;  // Not pointers!
    bool nodeSetup = false;
    // Main loop
    bool done = false;
    std::vector<float> extent;
    while (!done)
    {
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT)
                done = true;
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE &&
                event.window.windowID == SDL_GetWindowID(window))
                done = true;
        }

        // Start the Dear ImGui frame
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        if (!nodeSetup)
        {
            //Setup Nodes
            //CreateNodesGrid(imguiNodes, 200000, 400);
            //nodesLinear.resize(1000000);
            //for (int i = 0; i < 1000000; ++i) {
            //    nodesLinear[i].BuildNodeGeometry(ImVec2(100, 100), ImVec2(100, 100));
            //    int row = i / 1000;
            //    int col = i % 1000;
            //
            //    // Position nodes spaced by 200 units horizontally and 100 units vertically, adjusted by scale
            //    ImVec2 position = ImVec2(col * 200.f, row * 100.f) / imguiNodes.scale_;
            //    nodesLinear[i].area_name_.Translate(position);
            //    nodesLinear[i].area_node_.Translate(position);
            //    // Store pointers to linearArray elements
            //
            //    imguiNodes.nodes_.push_back(&nodesLinear[i]);
            //}
            CreateNodesGrid(imguiNodes, 200000, 150);
            nodeSetup = true;
            imguiNodes.Update();
        }

        if (ImGui::Begin("Node Editor")) {
            
            imguiNodes.ProcessNodes();
            imguiNodes.ProcessContextMenu();
            imguiNodes.Update();
        }
        ImGui::GetIO().ConfigWindowsMoveFromTitleBarOnly = true;

        ImGui::End();   

        ImGui::Begin("FPS Counter");
        ImGui::Text("FPS: %.1f", ImGui::GetIO().Framerate);
        ImGui::End();

        // Rendering
        ImGui::Render();
        glViewport(0, 0, (int)io.DisplaySize.x, (int)io.DisplaySize.y);
        glClearColor(
            clear_color.x * clear_color.w,
            clear_color.y * clear_color.w,
            clear_color.z * clear_color.w,
            clear_color.w);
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
