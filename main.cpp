
//CURRENT ISSUES:
//Tiles are made for nodes, but not edges. If edges are present, the tile should be drawn as well.

#define IMGUI_DEFINE_MATH_OPERATORS

#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_opengl3.h>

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
#include "nodes.h" //Also includes DataMOdel.h and LayoutEngine.h



// Calculate bounding box of all nodes
ImVec2 CalculateNodesBounds(const ImGui::GraphView& graphView, ImVec2& outMin, ImVec2& outMax)
{
    outMin = ImVec2(std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
    outMax = ImVec2(std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest());

    for (const std::pair<const int, ImGui::NodeView*> pair : graphView.nodeViewCache_)
    {
        const ImGui::NodeView* node = pair.second;
        outMin.x = ImMin(outMin.x, node->area_node_.Min.x);
        outMin.y = ImMin(outMin.y, node->area_node_.Min.y);
        outMax.x = ImMax(outMax.x, node->area_node_.Max.x);
        outMax.y = ImMax(outMax.y, node->area_node_.Max.y);
    }

    return ImVec2(outMax.x - outMin.x, outMax.y - outMin.y); // Return size
}


// OLD IMPLEMENTATION (kept for reference, now commented out)
/*
void CreateNodesGrid(ImGui::GraphView& graphView, int n, int rowLength = 10)
{
    // ... old code ...
}
*/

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

    ImVec4 clear_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);

    //Initialize the core library architecture
    static GraphData::DataModel* dataModel = nullptr;
    static LayoutEngine* layoutEngine = nullptr;
    static ImGui::GraphView graphView;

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
        }

        // Process any pending events
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT) done = true;
            needsRender = true;
        }

        // Camera state (declared here so visible tiles can be calculated)
        static ImVec2 cameraOffset = ImVec2(0.0f, 0.0f);
        static float cameraZoom = 0.5f;  // Start zoomed out (will auto-fit on first scroll)
        static float minZoom = 0.1f;  // Minimum zoom (fit entire world)

        // Track Node Editor window size from previous frame for tile visibility
        static ImVec2 nodeEditorSize = ImVec2((float)window_width, (float)window_height);

        // Node setup (first frame only) 
        if (!nodeSetup) {
            // Need ImGui context for font system during node creation
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();

            // === NEW ARCHITECTURE: DataModel + LayoutEngine ===
            printf("\n=== Initializing NEW Architecture ===\n");

            // Step 1: Create data model (simulated backend)
            dataModel = new GraphData::DataModel();
            //dataModel->CreateNodesGrid(49,7);  // 1000 nodes, 33 per row
            //dataModel->CreateTestHierarchy();  // Simple test: 3 roots + 4 children
            dataModel->CreateLargeTestHierarchy();  // Larger test: 11 roots + 8 children

            // Step 2: Create layout engine and compute positions
            layoutEngine = new LayoutEngine();
            layoutEngine->SetGridParameters(150.0f, 200.0f, 35.0f, 0.0f, 7); //33 for 200k
            layoutEngine->SetNodesPerRow(20); //447 for 200k

            // Choose layout algorithm:
            //layoutEngine->ComputeLayout(*dataModel);          // Grid layout (simple, fast)
            layoutEngine->ComputeLayoutLayered(*dataModel);  // Layered layout (hierarchical, reduces crossings)

            // Step 3: Set Architecture pointers
            graphView.SetDataModel(dataModel);
            graphView.SetLayoutengine(layoutEngine);

            // Step 4: Get world bounds from layout engine (replaces CalculateNodesBounds)
            ImRect worldBounds = layoutEngine->GetWorldBounds();
            width = (int)worldBounds.GetWidth();
            height = (int)worldBounds.GetHeight();

            // Set initial camera zoom to fit all nodes (padding already in world bounds)
            // Use window size since GetContentRegionAvail() isn't reliable during setup
            // Add 10% buffer so the padding is visible as breathing room, not just at edge of viewport
            printf("Window size: %dx%d, World size: %dx%d\n", window_width, window_height, width, height);
            float minZoomX = ((float)window_width * 0.9f) / (float)width;
            float minZoomY = ((float)window_height * 0.9f) / (float)height;
            minZoom = ImMin(minZoomX, minZoomY);
            cameraZoom = minZoom;

            printf("World size from LayoutEngine: %dx%d\n", width, height);
            printf("LayoutEngine bounds: Min(%.1f, %.1f) Max(%.1f, %.1f)\n",
                   worldBounds.Min.x, worldBounds.Min.y, worldBounds.Max.x, worldBounds.Max.y);
            printf("Initial camera zoom: %.2f\n", cameraZoom);

            // OLD: Debug code that calculated bounds from nodeViewCache (which is empty at init)
            //ImVec2 boundsMin, boundsMax;
            //ImVec2 boundsSize = CalculateNodesBounds(graphView, boundsMin, boundsMax);
            //printf("Actual node bounds: Min(%.1f, %.1f) Max(%.1f, %.1f) Size(%.1f, %.1f)\n",
            //       boundsMin.x, boundsMin.y, boundsMax.x, boundsMax.y, boundsSize.x, boundsSize.y);
            //width = (int)boundsSize.x;
            //height = (int)boundsSize.y;
            //printf("Updated world size to actual bounds: %dx%d\n", width, height);



            printf("=== Architecture initialized successfully ===\n\n");

            // Mark all tiles dirty for initial render
            tileCache.MarkAllDirty();

            ImGui::EndFrame();
            nodeSetup = true;
            nodesDirty = true;
        }

        // Calculate visible tiles based on camera (using previous frame's Node Editor size)
        ImVec2 worldSize = ImVec2((float)width, (float)height);
        std::vector<Tile*> visibleTiles = tileCache.GetVisibleTiles(cameraOffset, cameraZoom, nodeEditorSize, worldSize);

        // Debug: Print visible tiles and camera state during interaction
        static int lastVisibleCount = -1;
        static float lastZoom = -1.0f;
        if ((int)visibleTiles.size() != lastVisibleCount || fabs(cameraZoom - lastZoom) > 0.01f) {
            printf("Visible tiles: %d, Zoom: %.2f, CameraOffset: (%.0f, %.0f)\n",
                   (int)visibleTiles.size(), cameraZoom, cameraOffset.x, cameraOffset.y);
            lastVisibleCount = (int)visibleTiles.size();
            lastZoom = cameraZoom;
        }

        // Check if any visible tiles are dirty (either from node changes or re-allocation)
        bool anyTilesDirty = false;
        for (Tile* tile : visibleTiles) {
            if (tile->isDirty) {
                anyTilesDirty = true;
                break;
            }
        }

        // Render dirty tiles
        if (anyTilesDirty) {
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

                // Create fullscreen window for rendering (unique name per tile to avoid imgui state contamination)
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

                // Render nodes to this tile
                graphView.RenderToTile(tile);

                ImGui::End();
                ImGui::Render();
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

                // Unbind FBO after each tile render
                glBindFramebuffer(GL_FRAMEBUFFER, 0);

                tile->isDirty = false;
            }

            printf("Rendered %d tiles (%d allocated total)\n",
                   (int)visibleTiles.size(), tileCache.GetAllocatedTileCount());

            nodesDirty = false;
        }

        // Evict old tiles if over memory limit (runs every frame, not just when rendering)
        // This ensures newly visible tiles are properly marked as needing re-render
        tileCache.EvictLRU();
        //printf("After eviction: %d tiles still allocated (target was %d)\n",
        //    tileCache.GetAllocatedTileCount(), tileCache.MAX_CACHED_TILES);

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
            // screen_pos = (world_pos - cameraOffset) * cameraZoom + windowPos

            ImVec2 tileWorldMin = tile->worldBounds.Min;
            ImVec2 tileWorldMax = tile->worldBounds.Max;

            // Apply camera transform: translate and scale (maintain aspect ratio!)
            ImVec2 tileScreenMin = (tileWorldMin - cameraOffset) * cameraZoom + windowPos;
            ImVec2 tileScreenMax = (tileWorldMax - cameraOffset) * cameraZoom + windowPos;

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

            // Clamp zoom: minZoom = entire world visible, 10.0 = zoomed in 10x
            cameraZoom = ImMax(minZoom, ImMin(cameraZoom, 10.0f));

            // Zoom towards mouse cursor position (keep world point under cursor stationary)
            ImVec2 mousePos = ImGui::GetIO().MousePos;
            ImVec2 canvasPos = windowPos;  // Use the canvas position from earlier

            // Mouse position relative to canvas
            ImVec2 mouseLocalPos = ImVec2(
                mousePos.x - canvasPos.x,
                mousePos.y - canvasPos.y
            );

            // World position at cursor before zoom: worldPos = cameraOffset + (mouseLocalPos / oldZoom)
            ImVec2 worldPosAtCursor = ImVec2(
                cameraOffset.x + mouseLocalPos.x / oldZoom,
                cameraOffset.y + mouseLocalPos.y / oldZoom
            );

            // After zoom, adjust camera so same world point stays under cursor
            cameraOffset.x = worldPosAtCursor.x - mouseLocalPos.x / cameraZoom;
            cameraOffset.y = worldPosAtCursor.y - mouseLocalPos.y / cameraZoom;
        }

        // Clamp camera bounds to prevent showing empty space beyond world edges
        // With 1:1 pixel mapping: visibleWorldSize = viewportSize / zoom
        float visibleWorldWidth = regionAvail.x / cameraZoom;
        float visibleWorldHeight = regionAvail.y / cameraZoom;

        // Clamp so we never show beyond [0,0] to [width, height]
        // Min offset: when right/bottom edge of viewport reaches world right/bottom
        float minOffsetX = ImMax(0.0f, (float)width - visibleWorldWidth);
        float minOffsetY = ImMax(0.0f, (float)height - visibleWorldHeight);

        cameraOffset.x = ImClamp(cameraOffset.x, 0.0f, minOffsetX);
        cameraOffset.y = ImClamp(cameraOffset.y, 0.0f, minOffsetY);

        // NOTE: We don't mark tiles dirty when camera changes!
        // Tiles are pre-rendered and cached. Camera movement just changes which tiles we display.
        // Tiles only become dirty when:
        // 1. First created (isDirty = true in constructor)
        // 2. User edits nodes (handled by mouse click below)

        // Track interaction state to determine if we need continuous rendering
        bool isCurrentlyInteracting = false;

        // Check if user is actively interacting
        if (ImGui::IsItemHovered()) {
            // Pan camera (Right mouse drag)
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
                isCurrentlyInteracting = true;  // Panning
                needsRender = true;
            }

            // Zoom camera (Mouse wheel)
            if (ImGui::GetIO().MouseWheel != 0.0f) {
                isCurrentlyInteracting = true;  // Zooming
                needsRender = true;
            }

            // Convert screen position to world position for node interaction
            ImVec2 mouseScreen = ImGui::GetIO().MousePos - windowPos;
            ImVec2 mouseWorld = cameraOffset + (mouseScreen / cameraZoom);

            // Select node (Left mouse click)
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                // First check if Shift+clicked on subgraph boundary (to collapse)
                int expandedSubgraphId = graphView.GetExpandedSubgraphAt(mouseWorld);

                if (expandedSubgraphId != -1 && ImGui::GetIO().KeyShift) {
                    // Clicked on subgraph boundary - collapse it
                    // 1. Capture old layout state
                    std::map<int, ImVec2> oldPositions = layoutEngine->nodePositions_;

                    // 2. Collapse the subgraph
                    layoutEngine->CollapseNode(expandedSubgraphId);

                    // 3. Recompute layout
                   //layoutEngine->ComputeLayout(*dataModel);
                    layoutEngine->ComputeLayoutLayered(*dataModel);

                    // 4. Update world bounds and minZoom
                    ImRect worldBounds = layoutEngine->GetWorldBounds();
                    width = (int)worldBounds.GetWidth();
                    height = (int)worldBounds.GetHeight();
                    // Use nodeEditorSize (previous frame) instead of GetContentRegionAvail()
                    // which isn't valid yet during click handler
                    // Add 10% buffer so padding is visible
                    float minZoomX = (nodeEditorSize.x * 0.9f) / (float)width;
                    float minZoomY = (nodeEditorSize.y * 0.9f) / (float)height;
                    minZoom = ImMin(minZoomX, minZoomY);

                    // 5. Find which regions changed
                    std::vector<ImRect> changedRegions = layoutEngine->GetChangedRegions(oldPositions);

                    // 5. Mark only affected tiles dirty
                    for (const ImRect& region : changedRegions) {
                        tileCache.MarkDirty(region);
                    }

                    // 6. Clear node view cache
                    for (auto& pair : graphView.nodeViewCache_) {
                        delete pair.second;
                    }
                    graphView.nodeViewCache_.clear();

                    // 7. Invalidate connection cache
                    graphView.connectionCacheValid_ = false;

                    // 8. Trigger re-render
                    nodesDirty = true;
                    needsRender = true;
                }
                else {
                    // Not on subgraph boundary, check if clicked on a node
                    ImGui::NodeView* clickedNode = graphView.GetNodeAt(mouseWorld);

                    if (clickedNode) {
                        // Check if this is an expandable node and Shift is pressed
                        if (clickedNode->isExpandable && ImGui::GetIO().KeyShift) {
                        // 1. Capture old layout state for dirty region detection
                        std::map<int, ImVec2> oldPositions = layoutEngine->nodePositions_;

                        // 2. Toggle expand state in LayoutEngine
                        layoutEngine->ToggleExpand(clickedNode->nodeId);

                        // 3. Recompute layout with new hierarchy state
                        //layoutEngine->ComputeLayout(*dataModel);
                        layoutEngine->ComputeLayoutLayered(*dataModel);

                        // 4. Update world bounds and minZoom
                        ImRect worldBounds = layoutEngine->GetWorldBounds();
                        width = (int)worldBounds.GetWidth();
                        height = (int)worldBounds.GetHeight();
                        // Use nodeEditorSize (previous frame) instead of GetContentRegionAvail()
                        // which isn't valid yet during click handler
                        // Add 10% buffer so padding is visible
                        float minZoomX = (nodeEditorSize.x * 0.9f) / (float)width;
                        float minZoomY = (nodeEditorSize.y * 0.9f) / (float)height;
                        minZoom = ImMin(minZoomX, minZoomY);

                        // 5. Find which regions changed
                        std::vector<ImRect> changedRegions = layoutEngine->GetChangedRegions(oldPositions);

                        // 5. Mark only affected tiles dirty
                        for (const ImRect& region : changedRegions) {
                            tileCache.MarkDirty(region);
                        }

                        // 6. Clear node view cache (nodes appeared/disappeared)
                        for (auto& pair : graphView.nodeViewCache_) {
                            delete pair.second;
                        }
                        graphView.nodeViewCache_.clear();

                        // 7. Invalidate connection cache (connections need to remap)
                        graphView.connectionCacheValid_ = false;

                        // 8. Trigger re-render
                        nodesDirty = true;
                        needsRender = true;
                        } else {
                            // Select node (hold Ctrl to add to selection)
                            bool addToSelection = ImGui::GetIO().KeyCtrl;
                            graphView.SelectNode(clickedNode, addToSelection);

                            // Mark tiles containing this node dirty
                            tileCache.MarkDirty(clickedNode->area_node_);
                            nodesDirty = true;
                            needsRender = true;
                        }
                    } else {
                        // Clicked empty space - clear selection
                        graphView.ClearSelection();
                        needsRender = true;
                    }
                }
            }

            // Drag selected nodes (Left mouse drag)
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                ImVec2 mouseDelta = ImGui::GetIO().MouseDelta / cameraZoom;
                graphView.DragSelectedNodes(mouseDelta);

                // Mark all visible tiles dirty (nodes moved)
                for (Tile* tile : visibleTiles) {
                    tile->isDirty = true;
                }

                nodesDirty = true;
                isCurrentlyInteracting = true;  // Dragging nodes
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
