
//CURRENT ISSUES:
//Tiles are made for nodes, but not edges. If edges are present, the tile should be drawn as well.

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
#include <limits>
#include "TileCache.h"


// Calculate bounding box of all nodes
ImVec2 CalculateNodesBounds(const ImGui::ImGuiNodes& imguiNodes, ImVec2& outMin, ImVec2& outMax)
{
    outMin = ImVec2(std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
    outMax = ImVec2(std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest());

    for (const auto* node : imguiNodes.nodes_)
    {
        outMin.x = ImMin(outMin.x, node->area_node_.Min.x);
        outMin.y = ImMin(outMin.y, node->area_node_.Min.y);
        outMax.x = ImMax(outMax.x, node->area_node_.Max.x);
        outMax.y = ImMax(outMax.y, node->area_node_.Max.y);
    }

    return ImVec2(outMax.x - outMin.x, outMax.y - outMin.y); // Return size
}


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
    typedef GLenum(*PFNGLCHECKFRAMEBUFFERSTATUSPROC)(GLenum);

    auto glGenFramebuffers = (PFNGLGENFRAMEBUFFERSPROC)SDL_GL_GetProcAddress("glGenFramebuffers");
    auto glBindFramebuffer = (PFNGLBINDFRAMEBUFFERPROC)SDL_GL_GetProcAddress("glBindFramebuffer");
    auto glFramebufferTexture2D = (PFNGLFRAMEBUFFERTEXTURE2DPROC)SDL_GL_GetProcAddress("glFramebufferTexture2D");
    auto glCheckFramebufferStatus = (PFNGLCHECKFRAMEBUFFERSTATUSPROC)SDL_GL_GetProcAddress("glCheckFramebufferStatus");

    // Setup Tile Cache for rendering (replaces single FBO)
    TileCache tileCache;
    tileCache.Initialize(SDL_GL_GetProcAddress);

    // Node graph world space dimensions (calculated from node bounds later)
    int width = 13937;
    int height = 7243;

    // No display FBO needed - we'll composite tiles directly to the screen!

    ImVec4 clear_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);

    static ImGui::ImGuiNodes imguiNodes;
    //std::vector<ImGui::ImGuiNodesNode> nodesLinear;  // Not pointers!
    bool nodeSetup = false;
    bool nodesDirty = true;
    // Main loop with event-driven rendering
    bool done = false;
    bool needsRender = true;  // Force initial render
    bool isInteracting = false;  // Track if user is actively interacting
    std::vector<float> extent;

    while (!done)
    {
        // Get actual window size for UI rendering (not FBO)
        int window_width, window_height;
        SDL_GetWindowSize(window, &window_width, &window_height);

        // Event-driven rendering: wait for events when idle, poll continuously during interaction
        SDL_Event event;

        if (!needsRender && !isInteracting && !nodesDirty) {
            // Idle: wait up to 100ms for event (allows 10 FPS, for less GPU utilization go lower)
            if (SDL_WaitEventTimeout(&event, 100)) {
                ImGui_ImplSDL2_ProcessEvent(&event);
                if (event.type == SDL_QUIT) done = true;
                needsRender = true;  // Event occurred, render tiles
            }
            // Timeout: render UI at 30 FPS (half the GPU usage of 60 FPS)
        }

        // Process any pending events
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT) done = true;
            needsRender = true;
        }

        // Camera state (declared here so visible tiles can be calculated)
        static ImVec2 cameraOffset = ImVec2(0.0f, 0.0f);
        static float cameraZoom = 1.0f;  // 1.0 = show entire world, >1.0 = zoom in, <1.0 = zoom out

        // Track Node Editor window size from previous frame for tile visibility
        static ImVec2 nodeEditorSize = ImVec2((float)window_width, (float)window_height);

        // Node setup (first frame only)
        if (!nodeSetup) {
            // Need ImGui context for font system during node creation
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();

            CreateNodesGrid(imguiNodes, 200000, 447);

            // Calculate bounding box of all nodes
            ImVec2 boundsMin, boundsMax;
            ImVec2 boundsSize = CalculateNodesBounds(imguiNodes, boundsMin, boundsMax);

            printf("Bounds: Min(%.1f, %.1f) Max(%.1f, %.1f) Size(%.1f, %.1f)\n",
                boundsMin.x, boundsMin.y, boundsMax.x, boundsMax.y, boundsSize.x, boundsSize.y);

            // Offset all nodes so they start at (0,0)
            ImVec2 offset = ImVec2(0, 0) - boundsMin;
            for (auto* node : imguiNodes.nodes_) {
                node->TranslateNode(offset);
            }
            printf("Offset all nodes by (%.1f, %.1f) to start at origin\n", offset.x, offset.y);

            // Update world size
            width = (int)boundsSize.x;
            height = (int)boundsSize.y;

            printf("World size: %dx%d (tiles only, no giant FBO)\n", width, height);

            // Mark all tiles dirty for initial render
            tileCache.MarkAllDirty();

            // Initialize culling rect to empty (no culling by default)
            imguiNodes.culling_rect_ = ImRect();
            imguiNodes.disable_input_ = false;

            ImGui::EndFrame();
            nodeSetup = true;
            nodesDirty = true;
        }

        // Calculate visible tiles based on camera (using previous frame's Node Editor size)
        ImVec2 worldSize = ImVec2((float)width, (float)height);
        std::vector<Tile*> visibleTiles = tileCache.GetVisibleTiles(cameraOffset, cameraZoom, nodeEditorSize, worldSize);

        // Render dirty tiles
        if (nodesDirty) {
            ImVec4 bg = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);

            for (Tile* tile : visibleTiles) {
                if (!tile->isDirty) continue;

                // Start ImGui frame for this tile
                ImGui_ImplOpenGL3_NewFrame();
                ImGui_ImplSDL2_NewFrame();

                // Set DisplaySize to tile size BEFORE NewFrame
                ImGui::GetIO().DisplaySize = ImVec2((float)TileCache::TILE_SIZE, (float)TileCache::TILE_SIZE);

                ImGui::NewFrame();

                // Bind tile FBO and clear
                glBindFramebuffer(GL_FRAMEBUFFER, tile->fbo);
                glViewport(0, 0, TileCache::TILE_SIZE, TileCache::TILE_SIZE);
                glClearColor(bg.x, bg.y, bg.z, bg.w);
                glClear(GL_COLOR_BUFFER_BIT);

                // Create fullscreen window for rendering (unique name per tile to avoid state contamination)
                char windowName[64];
                snprintf(windowName, sizeof(windowName), "##TileRender_%d_%d",
                         (int)(tile->worldBounds.Min.x / TileCache::TILE_SIZE),
                         (int)(tile->worldBounds.Min.y / TileCache::TILE_SIZE));

                ImGui::SetNextWindowPos(ImVec2(0, 0));
                ImGui::SetNextWindowSize(ImVec2((float)TileCache::TILE_SIZE, (float)TileCache::TILE_SIZE));
                ImGui::Begin(windowName, nullptr,
                    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                    ImGuiWindowFlags_NoBackground);

                // Temporarily adjust pos_, scroll_, scale_, culling_rect_, and disable input for this tile
                // NOTE: Rendering transform is: screen_pos = (world_pos * scale) + pos_ + scroll_
                // To render a tile at (0,0) at 1:1 scale: pos_=(0,0), scroll_=-tile.worldBounds.Min, scale_=1.0
                ImVec2 oldPos = imguiNodes.pos_;
                ImVec2 oldScroll = imguiNodes.scroll_;
                float oldScale = imguiNodes.scale_;
                ImRect oldCullingRect = imguiNodes.culling_rect_;
                bool oldDisableInput = imguiNodes.disable_input_;

                imguiNodes.pos_ = ImVec2(0, 0);
                imguiNodes.scroll_ = -tile->worldBounds.Min;
                imguiNodes.scale_ = 1.0f;  // Tiles always render at 1:1 scale
                imguiNodes.culling_rect_ = tile->worldBounds;  // Only render nodes within this tile
                imguiNodes.disable_input_ = true;  // Prevent UpdateCanvasGeometry from overwriting our settings

#if debug
                // Debug: Print tile rendering info
                printf("  Rendering tile bounds (%.0f,%.0f)-(%.0f,%.0f), pos=(%.0f,%.0f), scroll=(%.0f,%.0f), scale=%.2f\n",
                       tile->worldBounds.Min.x, tile->worldBounds.Min.y,
                       tile->worldBounds.Max.x, tile->worldBounds.Max.y,
                       imguiNodes.pos_.x, imguiNodes.pos_.y,
                       imguiNodes.scroll_.x, imguiNodes.scroll_.y,
                       imguiNodes.scale_);
#endif

                imguiNodes.ProcessNodes();
                imguiNodes.ProcessContextMenu();
                imguiNodes.Update();

                // Restore state
                imguiNodes.pos_ = oldPos;
                imguiNodes.scroll_ = oldScroll;
                imguiNodes.scale_ = oldScale;
                imguiNodes.culling_rect_ = oldCullingRect;
                imguiNodes.disable_input_ = oldDisableInput;

                ImGui::End();
                ImGui::Render();
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

                // Unbind FBO after each tile render
                glBindFramebuffer(GL_FRAMEBUFFER, 0);

                tile->isDirty = false;
            }

            // Evict old tiles if over memory limit (no compositing needed - done during display)
            tileCache.EvictLRU();

            printf("Rendered %d tiles (%d allocated total)\n",
                   (int)visibleTiles.size(), tileCache.GetAllocatedTileCount());

            nodesDirty = false;
        }

        // Render UI
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        ImGui::GetIO().DisplaySize = ImVec2((float)window_width, (float)window_height);

        ImGui::Begin("Node Editor");

        ImVec2 regionAvail = ImGui::GetContentRegionAvail();

        // Update Node Editor size for next frame's tile visibility calculation
        nodeEditorSize = regionAvail;

        // Get window position for tile positioning
        ImVec2 windowPos = ImGui::GetCursorScreenPos();

        // Always composite tiles to screen - the tiles themselves are cached textures
        // The expensive part (rendering nodes into FBO tiles) only happens when nodesDirty=true
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        // Calculate visible world region based on camera
        ImVec2 visibleWorldMin = cameraOffset;
        ImVec2 visibleWorldMax = cameraOffset + (ImVec2((float)width, (float)height) / cameraZoom);

        for (Tile* tile : visibleTiles) {
            // Transform tile world bounds to screen space
            // screen_pos = (world_pos - cameraOffset) * (viewport_size / world_size) * cameraZoom + windowPos

            ImVec2 tileWorldMin = tile->worldBounds.Min;
            ImVec2 tileWorldMax = tile->worldBounds.Max;

            // Apply camera transform: translate and scale
            ImVec2 tileScreenMin = (tileWorldMin - cameraOffset) * cameraZoom * (regionAvail / ImVec2((float)width, (float)height)) + windowPos;
            ImVec2 tileScreenMax = (tileWorldMax - cameraOffset) * cameraZoom * (regionAvail / ImVec2((float)width, (float)height)) + windowPos;

            // Clip to viewport
            ImVec2 viewportMin = windowPos;
            ImVec2 viewportMax = windowPos + regionAvail;
            if (tileScreenMax.x < viewportMin.x || tileScreenMin.x > viewportMax.x ||
                tileScreenMax.y < viewportMin.y || tileScreenMin.y > viewportMax.y)
                continue;  // Tile not visible, skip

            // FBO textures are upside-down (OpenGL origin is bottom-left, ImGui is top-left)
            ImVec2 uv0 = ImVec2(0.0f, 1.0f);  // Top-left in ImGui = bottom-left in OpenGL
            ImVec2 uv1 = ImVec2(1.0f, 0.0f);  // Bottom-right in ImGui = top-right in OpenGL

            drawList->AddImage((void*)(intptr_t)tile->texture, tileScreenMin, tileScreenMax, uv0, uv1);
        }

        // Create invisible button for input handling
        ImGui::SetCursorScreenPos(windowPos);
        ImGui::InvisibleButton("##canvas", regionAvail);
     
        // Handle pan (Right mouse drag)
        if (ImGui::IsItemHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
            ImVec2 mouseDelta = ImGui::GetIO().MouseDelta * 2;
            // Scale mouse delta by zoom (more zoomed = faster pan in texture space)
            cameraOffset.x -= mouseDelta.x / cameraZoom;
            cameraOffset.y -= mouseDelta.y / cameraZoom;
        }
     
        // Handle zoom (mouse wheel)
        if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f) {
            float zoomDelta = ImGui::GetIO().MouseWheel * 0.1f;
            float oldZoom = cameraZoom;
            cameraZoom *= (1.0f + zoomDelta);
            // Clamp zoom: 1.0 = entire world fits in viewport, 10.0 = zoomed in 10x
            // Don't allow zooming out past 1.0 (showing more than the entire world)
            cameraZoom = ImMax(1.0f, ImMin(cameraZoom, 10.0f)); // Clamp zoom [1.0x to 10x]
     
            // Zoom towards mouse cursor position (keep point under cursor stationary)
            ImVec2 mousePos = ImGui::GetIO().MousePos;
            ImVec2 windowPos = ImGui::GetWindowPos();
            ImVec2 contentMin = ImGui::GetWindowContentRegionMin();
            ImVec2 localMousePos = ImVec2(
                mousePos.x - windowPos.x - contentMin.x,
                mousePos.y - windowPos.y - contentMin.y
            );
     
            // Calculate mouse position in normalized texture coordinates [0,1]
            ImVec2 mouseUV = ImVec2(
                localMousePos.x / regionAvail.x,
                localMousePos.y / regionAvail.y
            );
     
            // Adjust camera offset to keep point under cursor fixed
            float zoomRatio = cameraZoom / oldZoom - 1.0f;
            cameraOffset.x += mouseUV.x * (float)width * zoomRatio / cameraZoom;
            cameraOffset.y += mouseUV.y * (float)height * zoomRatio / cameraZoom;
        }
     
        // Clamp camera bounds to prevent panning/zooming outside texture
        // Calculate visible texture size in texture space based on zoom
        float visibleWidth = (float)width / cameraZoom;
        float visibleHeight = (float)height / cameraZoom;
        
        // Clamp offset so we never show outside [0, 0] to [width, height]
        // When zoomed out (zoom < 1), prevent showing past edges
        // When zoomed in (zoom > 1), allow panning but don't go past edges
        float maxOffsetX = ImMax(0.0f, (float)width - visibleWidth);
        float maxOffsetY = ImMax(0.0f, (float)height - visibleHeight);
        
        cameraOffset.x = ImClamp(cameraOffset.x, 0.0f, maxOffsetX);
        cameraOffset.y = ImClamp(cameraOffset.y, 0.0f, maxOffsetY);

        // NOTE: We don't mark tiles dirty when camera changes!
        // Tiles are pre-rendered and cached. Camera movement just changes which tiles we display.
        // Tiles only become dirty when:
        // 1. First created (isDirty = true in constructor)
        // 2. User edits nodes (handled by mouse click below)

        // Track interaction state to determine if we need continuous rendering
        bool isCurrentlyInteracting = false;

        // Check if user is actively interacting
        if (ImGui::IsItemHovered()) {
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
                isCurrentlyInteracting = true;  // Panning
                needsRender = true;
            }
            if (ImGui::GetIO().MouseWheel != 0.0f) {
                isCurrentlyInteracting = true;  // Zooming
                needsRender = true;
            }
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                // Mark visible tiles dirty for editing
                for (Tile* tile : visibleTiles) {
                    tile->isDirty = true;
                }
                nodesDirty = true;
                needsRender = true;
            }
        }

        // Update interaction flag for next frame
        isInteracting = isCurrentlyInteracting;

        // Reset needsRender flag after this frame (unless still interacting)
        if (!isInteracting && !nodesDirty) {
            needsRender = false;
        }

        ImGui::End();

        ImGui::Begin("FPS Counter");
        ImGui::Text("FPS: %.1f", ImGui::GetIO().Framerate);
        ImGui::End();

        ImGui::Render();

        
        // Debug: Check what DisplaySize was used for rendering
        //ImVec2 renderDisplaySize = ImGui::GetIO().DisplaySize;
        //printf("Rendering to FBO with DisplaySize: %.0f x %.0f (FBO actual: %d x %d)\n", renderDisplaySize.x, renderDisplaySize.y, width, height);
 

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
