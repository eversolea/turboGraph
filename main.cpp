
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
#include <algorithm>
#include <chrono>
#include <string>
#include <cstdlib>  // atoi
#include "TileCache.h"
#include "nodes.h" //Also includes DataMOdel.h and LayoutEngine.h
#include "GLFunctions.h"
#include "GPURenderer.h"
#include "PhysicsLayoutSimulation.h"
#include "Debug.h"

// Verbose debug output (prints, profiling, layout-engine detail dumps). Off unless --debug is passed.
bool gDebugEnabled = false;

#ifdef _WIN32
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif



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

// Get system RAM in GB (total)
float GetSystemRAM_GB() {
#ifdef _WIN32
    MEMORYSTATUSEX memInfo;
    memInfo.dwLength = sizeof(MEMORYSTATUSEX);
    GlobalMemoryStatusEx(&memInfo);
    return (float)memInfo.ullTotalPhys / (1024.0f * 1024.0f * 1024.0f);
#else
    return 16.0f;  // Conservative default for Linux/Mac
#endif
}

// Get total used physical RAM in GB (by all processes)
float GetUsedPhysicalRAM_GB() {
#ifdef _WIN32
    MEMORYSTATUSEX memInfo;
    memInfo.dwLength = sizeof(MEMORYSTATUSEX);
    GlobalMemoryStatusEx(&memInfo);
    // Total - Available = Used by all processes (no paging lies)
    DWORDLONG usedBytes = memInfo.ullTotalPhys - memInfo.ullAvailPhys;
    return (float)usedBytes / (1024.0f * 1024.0f * 1024.0f);
#else
    return 8.0f;  // Conservative default for Linux/Mac
#endif
}

//Memory Enforcer
// Returns true if memory is within safe limits, false if critically high
// STRATEGY: Check total system RAM usage (all processes) and keep safetyMarginGB free
bool EnforceMemoryLimits(TileCache& tileCache, float totalSystemRAM_GB, float safetyMarginGB, bool forceCheck = false) {
#ifdef _WIN32
    static float lastCheck = 0.0f;
    float currentTime = ImGui::GetTime();

    // Only do expensive check every 0.5 seconds (unless forced)
    if (!forceCheck && currentTime - lastCheck < 0.5f) {
        return true;  // Assume OK between checks
    }

    lastCheck = currentTime;

    // Get total physical RAM used by all processes
    float usedSystemRAM_GB = GetUsedPhysicalRAM_GB();
    float freeSystemRAM_GB = totalSystemRAM_GB - usedSystemRAM_GB;

    // Also get our process usage for informational purposes
    PROCESS_MEMORY_COUNTERS_EX pmc;
    float ourProcessGB = 0.0f;
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) {
        ourProcessGB = pmc.WorkingSetSize / (1024.0f * 1024.0f * 1024.0f);
    }

    // Two-phase memory pressure response:
    // Phase 1: Cap allocation at current level (first warning)
    // Phase 2: Gradual eviction if pressure continues (silent, 1 tile per check)
    if (freeSystemRAM_GB < safetyMarginGB) { 
        int currentAllocated = tileCache.GetAllocatedTileCount();

        if (currentAllocated == TileCache::MAX_CACHED_TILES)
        {
            // Phase 2: Already capped, now gradually evict (happens after Phase 1)
            // Decrement limit by 1 to trigger EvictLRU() to free 1 tile
            // Silent to avoid log spam on sustained pressure
            TileCache::MAX_CACHED_TILES -= 1;
        }
        else if (currentAllocated < TileCache::MAX_CACHED_TILES)
        {
            // Phase 1: First detection of memory pressure - freeze allocation at current level
            printf("\n*** WARNING: Only %.1f GB free RAM (target: %.1f GB free) ***\n",
                freeSystemRAM_GB, safetyMarginGB);
            printf("    System total: %.1f GB, Used: %.1f GB (our process: %.1f GB)\n",
                totalSystemRAM_GB, usedSystemRAM_GB, ourProcessGB);
            printf("    Capping MAX_CACHED_TILES at %d (was %d)\n",
                currentAllocated, TileCache::MAX_CACHED_TILES);
            TileCache::MAX_CACHED_TILES = currentAllocated;
            printf("    Further memory pressure will trigger gradual eviction\n");
        }
        // Note: If currentAllocated > MAX_CACHED_TILES, we do nothing. 
        //    EvictLRU should bring currentAllocated down to MAX_CACHED_TILES


        return false;  // Memory pressure detected
    }

    return true;  // Memory OK
#else
    return true;  // Non-Windows, no check
#endif
}

// Get GPU VRAM in GB
float GetGPU_VRAM_GB() {
    GLint totalMemKB = 0;

    // Try NVIDIA extension
    glGetIntegerv(0x9049, &totalMemKB);  // GL_GPU_MEMORY_INFO_TOTAL_AVAILABLE_MEMORY_NVX
    if (totalMemKB > 0) {
        return totalMemKB / (1024.0f * 1024.0f);  // KB to GB
    }

    // Try AMD extension
    GLint memInfo[4] = {0};
    glGetIntegerv(0x87FC, memInfo);  // GL_VBO_FREE_MEMORY_ATI
    if (memInfo[0] > 0) {
        return memInfo[0] / (1024.0f * 1024.0f);  // KB to GB
    }

    // Intel GPU detection (Battlemage/Arc)
    const char* renderer = (const char*)glGetString(GL_RENDERER);
    if (renderer && strstr(renderer, "Intel")) {
        GLint maxTexSize = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
        // Heuristic for discrete Intel GPUs
        if (maxTexSize >= 16384) {
            return 12.0f;  // Battlemage typically has 12GB
        }
    }

    // Fallback
    return 4.0f;
}

// Pick a default grid node count that fits available memory. The tiled-FBO renderer overcommits GPU
// tiles into a RAM-side backing store (the driver pages VRAM to RAM), so RAM - not VRAM - is the real
// ceiling; VRAM is only reported for information. Sized off free RAM minus safetyMarginGB, calibrated
// so ~14 GB usable RAM -> 300k nodes, scaling linearly. Clamped to a sane floor/ceiling.
int AutoGridNodeCount(float safetyMarginGB) {
    const float NODES_PER_USABLE_RAM_GB = 300000.0f / 14.0f;  // ~16 GB free (minus 2 GB margin) -> 300k

    float usableRAM = (GetSystemRAM_GB() - GetUsedPhysicalRAM_GB()) - safetyMarginGB;
    if (usableRAM < 0.0f) usableRAM = 0.0f;

    int nodes = (int)(usableRAM * NODES_PER_USABLE_RAM_GB);

    // Keep it in a reasonable range: enough to be interesting, not so many it's unusable.
    const int kMinNodes = 10000, kMaxNodes = 2000000;
    if (nodes < kMinNodes) nodes = kMinNodes;
    if (nodes > kMaxNodes) nodes = kMaxNodes;
    return nodes;
}

// Safety check: Warn if tile count will likely exceed available memory
// Always returns success - actual enforcement happens at runtime in GetTile()
int CheckTileSafety(int width, int height, const char* context = "layout", static const float SAFETY_MARGIN_GB = 2.0) {
    static float systemRAM_GB = GetSystemRAM_GB();
    static float gpuVRAM_GB = GetGPU_VRAM_GB();
    static bool firstRun = true;

    if (firstRun) {
        firstRun = false;
        printf("\n=== SYSTEM MEMORY ANALYSIS ===\n");
        printf("GPU: %s\n", (const char*)glGetString(GL_RENDERER));
        printf("System RAM: %.1f GB total\n", systemRAM_GB);
        printf("GPU VRAM: %.1f GB %s\n", gpuVRAM_GB,
               (gpuVRAM_GB == 4.0f || gpuVRAM_GB == 12.0f) ? "(estimated)" : "(detected)");
        printf("Note: Tile allocation enforced at runtime (stops when < %.1f GB RAM free)\n", SAFETY_MARGIN_GB);
        printf("=============================\n\n");
    }

    // Calculate tile memory: TILE_SIZE^2 pixels × 4 bytes (RGBA)
    const float TILE_SIZE_GB = (TileCache::TILE_SIZE * TileCache::TILE_SIZE * 2.0f) / (1024.0f * 1024.0f * 1024.0f);  // 2 bytes/px (RGB565)

    int tilesX = width / TileCache::TILE_SIZE;
    int tilesY = height / TileCache::TILE_SIZE;
    int totalTiles = tilesX * tilesY;
    float estimatedMem_GB = totalTiles * TILE_SIZE_GB;

    // Get current system memory usage
    float totalSystemRAM_GB = GetSystemRAM_GB();
    float usedSystemRAM_GB = GetUsedPhysicalRAM_GB();
    float freeSystemRAM_GB = totalSystemRAM_GB - usedSystemRAM_GB;
    float usableRAM_GB = freeSystemRAM_GB - SAFETY_MARGIN_GB;

    // Calculate approximate max tiles (VRAM fills first, then RAM)
    int maxVRAMTiles = (int)(gpuVRAM_GB / TILE_SIZE_GB);
    int maxRAMTiles = usableRAM_GB > 0 ? (int)(usableRAM_GB / TILE_SIZE_GB) : 0;
    int estimatedMaxTiles = maxVRAMTiles + maxRAMTiles;
     
    printf("\n=== TILE SAFETY CHECK (%s) ===\n", context);
    printf("World size: %i × %i pixels\n", width, height);
    printf("Tile grid: %i × %i = %d tiles (%.1f GB)\n", tilesX, tilesY, totalTiles, estimatedMem_GB);
    printf("System RAM: %.1f GB total, %.1f GB used, %.1f GB free\n",
           totalSystemRAM_GB, usedSystemRAM_GB, freeSystemRAM_GB);
    printf("Usable for tiles: %.1f GB (free - %.1f GB safety margin)\n",
           usableRAM_GB, SAFETY_MARGIN_GB);
    printf("Estimated max tiles: ~%d tiles (%d VRAM + %d RAM)\n",
           estimatedMaxTiles, maxVRAMTiles, maxRAMTiles);

    if (totalTiles > estimatedMaxTiles) {
        printf("\n*** WARNING: Tile rendering will not complete - will run out of memory ***\n");
        printf("    Layout needs %d tiles, but only ~%d tiles can fit in memory\n",
               totalTiles, estimatedMaxTiles);
        printf("    You will still be able to navigate the graph, but some tiles will not display.");
    }

    // Always return estimated max - runtime check will enforce the real limit
    return estimatedMaxTiles;
}

// Helper: Recalculate minZoom to fit world bounds in viewport (call on re-layout or window resize)
// Also clamps currentCameraZoom to ensure it doesn't go below minZoom
void RecalculateMinZoom(float& minZoom, float& currentCameraZoom, ImVec2 viewportSize, int worldWidth, int worldHeight) {
    // Add 10% buffer so padding is visible as breathing room
    float minZoomX = (viewportSize.x * 0.9f) / (float)worldWidth;
    float minZoomY = (viewportSize.y * 0.9f) / (float)worldHeight;
    minZoom = ImMin(minZoomX, minZoomY);

    // Clamp current zoom to new minimum (zoom in if needed to fit window)
    currentCameraZoom = ImMax(currentCameraZoom, minZoom);
}

// Command-line configuration for the graph viewer. Populated by ParseArgs() from argv; the setup code
// below reads these instead of hardcoded values.
struct AppConfig {
    bool gpuRendering = true;         // --gpu on|off
    int  edgeRenderMode = 2;          // --curve 0..3 (0=BezierDirect,1=Polyline,2=CatmullRom,3=BezierChain)
    // Dataset: one of the four test hierarchies, or the grid. "grid" also honors gridNodeCount.
    enum class Dataset { TestHierarchy, LargeTestHierarchy, LargeWideTestHierarchy, LongEdgeTest, Grid };
    Dataset dataset = Dataset::LargeTestHierarchy;
    int  gridNodeCount = 300000;      // --nodes N (only used when --data grid)
    bool gridNodeCountExplicit = false;  // true if --nodes was passed (auto-sizing is skipped then)
    bool debug = false;               // --debug: verbose prints, profiling, layout detail dumps
};

static void PrintUsage(const char* exe) {
    printf("Usage: %s [options]\n", exe);
    printf("  --gpu on|off            GPU rendering (default on)\n");
    printf("  --curve 0..3            Edge curve type: 0=BezierDirect 1=Polyline 2=CatmullRom 3=BezierChain (default 2)\n");
    printf("  --data <name>           Dataset: test | large | wide | longedge | grid (default: large) \n");
    printf("  --nodes N               Node count for --data grid (default: generates as many nodes that reasonably render with available ram/vram)\n");
    printf("  --debug                 Enable verbose debug output + profiling (default off)\n");
    printf("  --help                  Show this help and exit\n");
}

// Parse argv into cfg. Returns false if the program should exit (bad args or --help).
static bool ParseArgs(int argc, char** argv, AppConfig& cfg) {
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&](const char* name) -> const char* {
            if (i + 1 >= argc) { printf("Error: %s requires a value\n", name); return nullptr; }
            return argv[++i];
        };
        if (a == "--help" || a == "-h") { return false; }  // usage already printed at startup
        else if (a == "--debug") { cfg.debug = true; }
        else if (a == "--gpu") {
            const char* v = next("--gpu"); if (!v) return false;
            std::string s = v;
            if (s == "on" || s == "1" || s == "true")       cfg.gpuRendering = true;
            else if (s == "off" || s == "0" || s == "false") cfg.gpuRendering = false;
            else { printf("Error: --gpu expects on|off (got '%s')\n", v); return false; }
        }
        else if (a == "--curve") {
            const char* v = next("--curve"); if (!v) return false;
            int m = atoi(v);
            if (m < 0 || m > 3) { printf("Error: --curve expects 0..3 (got '%s')\n", v); return false; }
            cfg.edgeRenderMode = m;
        }
        else if (a == "--data") {
            const char* v = next("--data"); if (!v) return false;
            std::string s = v;
            if      (s == "test")     cfg.dataset = AppConfig::Dataset::TestHierarchy;
            else if (s == "large")    cfg.dataset = AppConfig::Dataset::LargeTestHierarchy;
            else if (s == "wide")     cfg.dataset = AppConfig::Dataset::LargeWideTestHierarchy;
            else if (s == "longedge") cfg.dataset = AppConfig::Dataset::LongEdgeTest;
            else if (s == "grid")     cfg.dataset = AppConfig::Dataset::Grid;
            else { printf("Error: --data expects test|large|wide|longedge|grid (got '%s')\n", v); return false; }
        }
        else if (a == "--nodes") {
            const char* v = next("--nodes"); if (!v) return false;
            int n = atoi(v);
            if (n < 1) { printf("Error: --nodes expects a positive integer (got '%s')\n", v); return false; }
            cfg.gridNodeCount = n;
            cfg.gridNodeCountExplicit = true;
        }
        else { printf("Error: unknown argument '%s'\n", a.c_str()); PrintUsage(argv[0]); return false; }
    }
    return true;
}

int main(int argc, char** argv)
{
    // Always show the available options first, regardless of how the program is invoked.
    PrintUsage(argv[0]);

    AppConfig cfg;
    if (!ParseArgs(argc, argv, cfg))
        return 0;  // --help or a parse error already printed a message
    gDebugEnabled = cfg.debug;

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

    //MSAA works on the window, not on the FBO's. So not turning on MSAA here.
    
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
    SDL_GL_SetSwapInterval(1); // Enable vsync (disable for fps testing)

    // Setup Dear ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    (void)io;

    // Configure ImGui UI font (for menus, controls, etc. - NOT for node graph text)
    // Node graph text uses pre-generated SDF atlas loaded from font.png/font.fnt
    ImFontConfig fontConfig;
    fontConfig.SizePixels = 13.0f;  // Default UI font size
    fontConfig.OversampleH = 1;
    fontConfig.OversampleV = 1;
    fontConfig.GlyphRanges = io.Fonts->GetGlyphRangesDefault();  // Full ASCII 32-127
    io.Fonts->AddFontDefault(&fontConfig);

    printf("ImGui UI font configured: size=%.1f (for menus/controls only)\n", fontConfig.SizePixels);

    // Setup Dear ImGui style
    ImGui::StyleColorsDark();
    // ImGui::StyleColorsClassic();

    // Setup Platform/Renderer backends
    ImGui_ImplSDL2_InitForOpenGL(window, gl_context);
    ImGui_ImplOpenGL3_Init(glsl_version);

    // Load OpenGL extension functions (centralized in GLFunctions.h)
    if (!InitializeGLFunctions()) {
        printf("ERROR: Failed to initialize OpenGL functions\n");
        return -1;
    }

    // Setup Tile Cache for rendering (The Tile Cache keeps track of FBO tiles that make up the whole world space)
    TileCache tileCache;
    tileCache.Initialize();

    // Graph View world space dimensions (calculated from node bounds later)
    int width;
    int height;

    ImVec4 clear_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);

    //Initialize the core library architecture
    static GraphData::DataModel* dataModel = nullptr;
    static LayoutEngine* layoutEngine = nullptr;
    static ImGui::GraphView graphView;

    // GPU rendering configuration (from --gpu on|off).
    bool useGPURendering = cfg.gpuRendering;
    GPURenderer gpuRenderer;

    // GPU physics layout simulation (SPH skeleton: press P to nudge nodes off-home).
    PhysicsLayoutSimulation physicsSim;
    bool physicsActive = false;  // true while an animation is settling (overlay draw + step)
    // Keeps the overlay drawing for ONE extra frame after commit, covering the gap until the tiles
    // re-bake (which happens at the top of the NEXT frame). Without it, the settle frame shows the
    // still-hole-punched tiles with the overlay already off -> a one-frame empty parent + stray edges.
    bool physicsOverlayLinger = false;
    // Subgraph drag: when a left-drag starts on a subgraph boundary's empty area (not on a node),
    // the whole subgraph moves as a unit. Holds the parent id being dragged (-1 = none).
    int draggedSubgraphId = -1;
    // State captured when an expand/collapse animation begins, consumed once on settle to commit
    // the animated positions into the layout (tiles + hit-test).
    bool physicsCommitPending = false;
    std::map<int, ImVec2> physicsOldPositions;  // layout snapshot before the transition
    std::map<int, ImVec2> physicsNewSizes;      // sizes for nodes appearing this transition (children)
    int physicsParentId = -1;                   // parent being expanded (removed from layout on commit)
    // Collapse-specific state (two-phase: children shrink in, then neighbors spring home).
    bool physicsCollapsePending = false;
    int  physicsCollapsePhase = 0;              // 1 = children shrinking, 2 = neighbors returning
    int  physicsCollapseParentId = -1;          // the parent reappearing after collapse
    std::vector<int> physicsCollapseChildIds;   // children removed from the sim + layout on settle
    std::vector<int> physicsCollapseNeighbors;  // neighbors that spring home in phase 2

    bool nodeSetup = false;
    bool nodesDirty = true;
    // Main loop with event-driven rendering
    bool done = false;
    bool needsRender = true;  // Force initial render
    bool isInteracting = false;  // Track if user is actively interacting
    std::vector<float> extent;
    static const float SAFETY_MARGIN_GB = 2.0f;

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

        // Camera state
        static ImVec2 cameraOffset = ImVec2(0.0f, 0.0f); //World position at top left of viewport
        static float cameraZoom = 0.5f;  // Start zoomed out (will auto-fit on first scroll)
        static float minZoom = 0.1f;  // Minimum zoom (fit entire world)

        // Track Node Editor window size from previous frame for tile visibility
        static ImVec2 nodeEditorSize = ImVec2((float)window_width, (float)window_height);

        // Process any pending events
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT) done = true;
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_RESIZED) {
                // Recalculate minZoom when SDL window is resized
                int newWidth, newHeight;
                SDL_GetWindowSize(window, &newWidth, &newHeight);
                RecalculateMinZoom(minZoom, cameraZoom, ImVec2((float)newWidth, (float)newHeight), width, height);
            }
            needsRender = true;
        }

        // Node setup (first frame only) 
        if (!nodeSetup) {
            // Need ImGui context for font system during node creation
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();

            // Step 1: Create data model (from --data, and --nodes for the grid).
            dataModel = new GraphData::DataModel();
            bool useGrid = (cfg.dataset == AppConfig::Dataset::Grid);

            // For the grid with no explicit --nodes, auto-size it to fit available VRAM+RAM and report
            // how many nodes will be rendered.
            if (useGrid && !cfg.gridNodeCountExplicit) {
                cfg.gridNodeCount = AutoGridNodeCount(SAFETY_MARGIN_GB);
                printf("Default (auto-sized) node count: rendering %d nodes "
                       "(VRAM %.1f GB, free RAM %.1f GB)\n",
                       cfg.gridNodeCount, GetGPU_VRAM_GB(), GetSystemRAM_GB() - GetUsedPhysicalRAM_GB());
            }
            switch (cfg.dataset) {
                case AppConfig::Dataset::TestHierarchy:          dataModel->CreateTestHierarchy(); break;
                case AppConfig::Dataset::LargeTestHierarchy:     dataModel->CreateLargeTestHierarchy(); break;
                case AppConfig::Dataset::LargeWideTestHierarchy: dataModel->CreateLargeWideTestHierarchy(); break;
                case AppConfig::Dataset::LongEdgeTest:           dataModel->CreateLongEdgeTest(); break;
                case AppConfig::Dataset::Grid:                   dataModel->CreateNodesGrid(cfg.gridNodeCount); break;
            }

            // Step 2: Create layout engine and compute positions
            layoutEngine = new LayoutEngine();
            layoutEngine->SetGridParameters(
                150.0f,  // nodeWidth (base width before dynamic calculation)
                50.0f,   // nodeHeight
                50.0f,   // horizontalSpacing (used for layerSpacing = 2x)
                50.0f    // verticalSpacing (gap between nodes in same layer)
            );

            // Choose layout algorithm: grid dataset uses the fast grid layout; everything else is layered.
            if (useGrid) {
                layoutEngine->SetGridNodesPerRow(std::sqrt(cfg.gridNodeCount));
                layoutEngine->ComputeGridLayout(*dataModel);
            } else {
                layoutEngine->ComputeLayoutLayered(*dataModel);  // hierarchical, reduces crossings
            }
            layoutEngine->SetEdgeRenderMode(cfg.edgeRenderMode);

            // Step 3: Set Architecture pointers
            graphView.SetDataModel(dataModel);
            graphView.SetLayoutengine(layoutEngine);

            // Step 3.5: Initialize GPU rendering if enabled
            if (gpuRenderer.Initialize() && useGPURendering) {
                graphView.SetGPURenderer(&gpuRenderer);
                graphView.SetGPURendering(true);
                printf("GPU rendering initialized successfully\n");

                // Load pre-generated SDF font atlas from Hiero
                // TODO: User needs to generate font.png and font.fnt using Hiero first
                // For now, we'll check if the files exist
                const char* fontPngPath = "font/froggerForever.png";
                const char* fontFntPath = "font/froggerForever.fnt";
                if (!gpuRenderer.LoadSDFAtlas(fontPngPath, fontFntPath)) {
                    printf("ERROR: Failed to load SDF atlas from %s and %s\n", fontPngPath, fontFntPath);
                    printf("       Please generate SDF font (using software like Hiero) and place files in the executable directory.\n");
                    printf("       Falling back to CPU rendering.\n");
                    graphView.SetGPURendering(false);
                }
            } else {
                 printf("GPU rendering unavailable, using CPU path\n");
            }

            // Step 3.6: Initialize + seed the physics layout simulation from the layout slots.
            // Only when GPU rendering is active - the sim uses compute shaders and only its overlay
            // draws it. In CPU mode expand/collapse relayout is immediate, so the sim isn't needed.
            if (useGPURendering && physicsSim.Initialize()) {
                physicsSim.SeedFromLayout(layoutEngine->nodePositions_, layoutEngine->nodeSizes_);
            }

            // Step 4: Get world bounds from layout engine
            ImRect worldBounds = layoutEngine->GetWorldBounds();
            width = (int)worldBounds.GetWidth();
            height = (int)worldBounds.GetHeight();

            // Saftey check: Warn if layout will exceed memory (non-blocking) - Actual enforcement happens at runtime in GetTile()
            int estimatedMaxTiles = CheckTileSafety(width, height, "initial setup", SAFETY_MARGIN_GB);

            // Calculate memory budget for our process
            float totalSystemRAM_GB = GetSystemRAM_GB();

            // Get baseline memory for informational purposes
#ifdef _WIN32
            PROCESS_MEMORY_COUNTERS_EX pmc;
            float baselineMemoryGB = 0.0f;
            if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) {
                baselineMemoryGB = pmc.WorkingSetSize / (1024.0f * 1024.0f * 1024.0f);
            }
#else
            float baselineMemoryGB = 2.0f;  // Conservative estimate for non-Windows
#endif

            printf("\n=== MEMORY BUDGET CALCULATION ===\n");
            printf("System total RAM: %.1f GB\n", totalSystemRAM_GB);
            printf("Our process budget: %.2f GB (total - safety)\n", totalSystemRAM_GB - SAFETY_MARGIN_GB);
            printf("Current baseline (before tiles): %.2f GB\n", baselineMemoryGB);
            printf("Budget remaining for tiles + overhead: %.2f GB\n", totalSystemRAM_GB - baselineMemoryGB - SAFETY_MARGIN_GB);
            printf("Note: Overhead (ImGui, caches) will consume part of budget\n");
            

            // Set memory limits on TileCache (runtime checks enforce these)
            tileCache.SetMemoryLimits(totalSystemRAM_GB - SAFETY_MARGIN_GB, totalSystemRAM_GB);

            printf("=================================\n\n");

            // Set initial camera zoom to fit all nodes
            //   Using window size since GetContentRegionAvail() isn't reliable during setup
            RecalculateMinZoom(minZoom, cameraZoom, ImVec2((float)window_width, (float)window_height), width, height);
            cameraZoom = minZoom;  // Force initial zoom to show entire graph
            if (gDebugEnabled) {
                printf("Window size: %dx%d, World size: %dx%d\n", window_width, window_height, width, height);
                printf("World size from LayoutEngine: %dx%d\n", width, height);
                printf("LayoutEngine bounds: Min(%.1f, %.1f) Max(%.1f, %.1f)\n",
                       worldBounds.Min.x, worldBounds.Min.y, worldBounds.Max.x, worldBounds.Max.y);
                printf("Initial camera zoom: %.2f\n", cameraZoom);
            }

            // Mark all tiles dirty for initial render
            tileCache.MarkAllDirty();

            ImGui::EndFrame();
            nodeSetup = true;
            nodesDirty = true;
        }

        // Periodic memory monitoring (calls EnforceMemoryLimits which checks every 0.5s)
        static float totalSystemRAM_GB_cached = GetSystemRAM_GB();
        EnforceMemoryLimits(tileCache, totalSystemRAM_GB_cached, SAFETY_MARGIN_GB);

        // Calculate visible tiles based on camera (using previous frame's Node Editor size)
        ImVec2 worldSize = ImVec2((float)width, (float)height);
        std::vector<Tile*> visibleTiles = tileCache.GetVisibleTiles(cameraOffset, cameraZoom, nodeEditorSize, worldSize);

        // Debug: Print visible tiles and camera state during interaction
        if (gDebugEnabled) {
            static int lastVisibleCount = -1;
            static float lastZoom = -1.0f;
            if ((int)visibleTiles.size() != lastVisibleCount || fabs(cameraZoom - lastZoom) > 0.01f) {
                printf("Visible tiles: %d, Zoom: %.2f, CameraOffset: (%.0f, %.0f)\n",
                       (int)visibleTiles.size(), cameraZoom, cameraOffset.x, cameraOffset.y);
                lastVisibleCount = (int)visibleTiles.size();
                lastZoom = cameraZoom;
            }
        }

        // Check if any visible tiles are dirty AND can be rendered
        bool anyTilesDirty = false;
        for (Tile* tile : visibleTiles) {
            if (tile->isDirty) {
                // If we're at MAX_CACHED_TILES, only render already-allocated dirty tiles
                if ((tileCache.GetAllocatedTileCount() >= TileCache::MAX_CACHED_TILES) && !tile->isAllocated) {
                    continue;  // Skip unallocated tiles when at limit
                }
                anyTilesDirty = true;
                break;
            }
        }

        // Render dirty tiles
        if (anyTilesDirty) {
            ImVec4 bg = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
            // Linearize the tile clear color to match the node/edge colors (see LinearizeForTile in
            // nodes.cpp): RGB565 tiles store linear and skip the sRGB->linear convert the old format did,
            // so bake pow(c,2.2) into the background too, or nodes would darken against a still-bright bg.
            bg = ImVec4(powf(bg.x, 2.2f), powf(bg.y, 2.2f), powf(bg.z, 2.2f), bg.w);

            // PROFILING: time the entire dirty-tile render loop
            auto profLoopStart = std::chrono::high_resolution_clock::now();
            int profTilesRendered = 0;
            long long profRenderToTileUs = 0;  // accumulated RenderToTile() time only

            for (Tile* tile : visibleTiles) {
                if (!tile->isDirty) continue;

                // Hard limit: Stop allocation if at tile cache limit
                int currentAllocated = tileCache.GetAllocatedTileCount();
                if (currentAllocated >= TileCache::MAX_CACHED_TILES) {
                    //TODO Austin: Make this warning only display once. Eventually display warning in GUI
                    //printf("INFO: Reached MAX_CACHED_TILES (%d), stopping tile allocation\n", TileCache::MAX_CACHED_TILES);
                    break;
                }

                // Check memory BEFORE each allocation (force check, bypass 0.5s throttle)
                if (!EnforceMemoryLimits(tileCache, totalSystemRAM_GB_cached, SAFETY_MARGIN_GB, true)) {
                    //TODO Austin: Make this warning only display once. Eventually display warning in GUI
                    //printf("CRITICAL: Low RAM detected, stopping tile allocation\n");
                    break;
                }

                // Allocate GL resources if not already allocated (GetVisibleTiles only creates metadata, doesn't allocate)
                if (!tile->isAllocated) {
                    tileCache.AllocateTile(tile);
                    if (!tile->isAllocated) {
                        continue;  // Allocation failed (GPU error already printed), skip this tile
                    }
                }

                // Start ImGui frame for this tile
                ImGui_ImplOpenGL3_NewFrame();
                ImGui_ImplSDL2_NewFrame();

                // Set DisplaySize to tile size BEFORE NewFrame
                ImGui::GetIO().DisplaySize = ImVec2((float)TileCache::TILE_SIZE, (float)TileCache::TILE_SIZE);

                ImGui::NewFrame();

                // Bind tile FBO and clear
                glBindFramebuffer(GL_FRAMEBUFFER, tile->fbo);
                glViewport(0, 0, TileCache::TILE_SIZE, TileCache::TILE_SIZE);
                glDisable(GL_SCISSOR_TEST);  // full-tile bake: never clip (overlay may have left a scissor set)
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

                // Render nodes to this tile (timed in isolation)
                auto profRTTStart = std::chrono::high_resolution_clock::now();
                graphView.RenderToTile(tile);
                auto profRTTEnd = std::chrono::high_resolution_clock::now();
                profRenderToTileUs += std::chrono::duration_cast<std::chrono::microseconds>(profRTTEnd - profRTTStart).count();
                profTilesRendered++;

                ImGui::End();
                ImGui::Render();  // Must call Render() to finalize ImGui frame state

                // Only upload/draw ImGui data for CPU path. GPU path renders directly, doesn't need ImGui's draw data
                if (!graphView.IsUsingGPURendering()) {
                    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                }

                // Unbind FBO after each tile render
                glBindFramebuffer(GL_FRAMEBUFFER, 0);

                tile->isDirty = false;
            }

            auto profLoopEnd = std::chrono::high_resolution_clock::now();
            long long profLoopMs = std::chrono::duration_cast<std::chrono::milliseconds>(profLoopEnd - profLoopStart).count();
            if (gDebugEnabled) {
                printf("[PROFILE] Dirty-tile loop: %lld ms total | %d tiles | RenderToTile sum: %lld ms | overhead (alloc/ImGui/FBO): %lld ms\n",
                       profLoopMs, profTilesRendered, profRenderToTileUs / 1000,
                       profLoopMs - (profRenderToTileUs / 1000));

                printf("Rendered %d dirty tiles (%d total allocated)\n",
                       (int)visibleTiles.size(), tileCache.GetAllocatedTileCount());
            }

            // Post-render memory check: RAM can spike after batch allocation
            // Force check to detect if we need to start evicting next frame
            EnforceMemoryLimits(tileCache, totalSystemRAM_GB_cached, SAFETY_MARGIN_GB, true);

            nodesDirty = false;
        }

        // Evict old tiles if over memory limit (runs every frame, not just when rendering)
        // This ensures newly visible tiles are properly marked as needing re-render
        tileCache.EvictLRU();

        // Render UI
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        ImGui::GetIO().DisplaySize = ImVec2((float)window_width, (float)window_height);

        ImGui::Begin("Node Editor", nullptr, ImGuiWindowFlags_NoBringToFrontOnFocus);

        ImVec2 regionAvail = ImGui::GetContentRegionAvail();

        // Update Node Editor size for next frame's tile visibility calculation
        nodeEditorSize = regionAvail;

        // Get window position for tile positioning
        ImVec2 windowPos = ImGui::GetCursorScreenPos();

        // Capture camera/window state for the end-of-frame physics overlay draw (below).
        ImVec2 overlayWindowPos = windowPos;
        ImVec2 overlayRegionAvail = regionAvail;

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

            // Skip tiles that were evicted (don't re-allocate them!)
            if (!tile->isAllocated) {
                // Draw placeholder for evicted tiles (light gray checkerboard)
                drawList->AddRectFilled(tileScreenMin, tileScreenMax, IM_COL32(200, 200, 200, 255));
                drawList->AddRect(tileScreenMin, tileScreenMax, IM_COL32(150, 150, 150, 255), 0.0f, 0, 2.0f);
                continue;
            }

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

            // Calculate Mouse position relative to canvas, and World position at cursor before zoom: 
            ImVec2 mouseLocalPos = ImVec2(
                mousePos.x - canvasPos.x,
                mousePos.y - canvasPos.y
            ); 
            ImVec2 worldPosAtCursor = ImVec2(
                cameraOffset.x + mouseLocalPos.x / oldZoom,
                cameraOffset.y + mouseLocalPos.y / oldZoom
            );

            // After zoom, adjust camera so same world point stays under cursor
            cameraOffset.x = worldPosAtCursor.x - mouseLocalPos.x / cameraZoom;
            cameraOffset.y = worldPosAtCursor.y - mouseLocalPos.y / cameraZoom;
        }

        // Clamp camera bounds to prevent showing empty space beyond world edges of [0,0] to [width, height]
        // With 1:1 pixel mapping: visibleWorldSize = viewportSize / zoom
        float visibleWorldWidth = regionAvail.x / cameraZoom;
        float visibleWorldHeight = regionAvail.y / cameraZoom;
        float minOffsetX = ImMax(0.0f, (float)width - visibleWorldWidth); //when bottom right of viewport -> bottom right of world
        float minOffsetY = ImMax(0.0f, (float)height - visibleWorldHeight);

        cameraOffset.x = ImClamp(cameraOffset.x, 0.0f, minOffsetX);
        cameraOffset.y = ImClamp(cameraOffset.y, 0.0f, minOffsetY);

        // We don't mark tiles dirty when camera changes - Tiles are pre-rendered and cached.
        // Tiles only become dirty when:
        // 1. First created (isDirty = true in constructor)
        // 2. User edits nodes (handled by mouse click below)

        // Track interaction state to determine if we need continuous rendering
        isInteracting = false;

        // Check if user is actively interacting
        if (ImGui::IsItemHovered()) {
            // Pan camera (Right mouse drag)
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
                isInteracting = true;  // Panning
                needsRender = true;
            }

            // Zoom camera (Mouse wheel)
            if (ImGui::GetIO().MouseWheel != 0.0f) {
                isInteracting = true;  // Zooming
                needsRender = true;
            }

            // Convert screen position to world position for node interaction
            ImVec2 mouseScreen = ImGui::GetIO().MousePos - windowPos;
            ImVec2 mouseWorld = cameraOffset + (mouseScreen / cameraZoom);

            // Select node (Left mouse click)
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                // A shift-click on a collapsed EXPANDABLE node must ALWAYS expand it, even if that
                // node sits inside another subgraph's boundary - expanding takes precedence over
                // boundary-collapse. So detect that case first and suppress the collapse branch.
                ImGui::NodeView* hoveredNode = graphView.GetNodeAt(mouseWorld);
                bool shiftExpandNode = ImGui::GetIO().KeyShift && hoveredNode &&
                                       hoveredNode->isExpandable &&
                                       !layoutEngine->IsExpanded(hoveredNode->nodeId);

                // Otherwise, check if Shift+clicked on subgraph boundary (to collapse)
                int expandedSubgraphId = shiftExpandNode ? -1 : graphView.GetExpandedSubgraphAt(mouseWorld);

                if (expandedSubgraphId != -1 && ImGui::GetIO().KeyShift) {
                    // Clicked on subgraph boundary - SPH-animated collapse. Children rush inward to
                    // the parent's slot and vanish on settle; neighbors flow back to fill the space.
                    // NO relayout: neighbors return to their EXISTING fixed homes, which keeps the
                    // nested case correct (a still-expanded outer subgraph's particles keep repelling).
                    int parentId = expandedSubgraphId;
                    const GraphData::Node* collapsedNode = dataModel->GetNode(parentId);
                    if (collapsedNode && !useGPURendering) {
                        // CPU rendering: no physics sim. Collapse and relayout immediately, then re-bake.
                        std::map<int, ImVec2> oldPositions = layoutEngine->nodePositions_;
                        layoutEngine->CollapseNode(parentId);
                        layoutEngine->ComputeLayoutLayered(*dataModel);

                        ImRect wb = layoutEngine->GetWorldBounds();
                        width = (int)wb.GetWidth();
                        height = (int)wb.GetHeight();
                        RecalculateMinZoom(minZoom, cameraZoom, nodeEditorSize, width, height);

                        std::vector<ImRect> changedRegions =
                            layoutEngine->GetChangedRegions(oldPositions, dataModel->GetConnections());
                        for (const ImRect& region : changedRegions) tileCache.MarkDirty(region);

                        // Drop the removed children's cached views.
                        for (int childId : collapsedNode->childNodeIds) {
                            auto it = graphView.nodeViewCache_.find(childId);
                            if (it != graphView.nodeViewCache_.end()) {
                                delete it->second;
                                graphView.nodeViewCache_.erase(it);
                            }
                        }
                        graphView.connectionCacheValid_ = false;
                        nodesDirty = true;
                        needsRender = true;
                    }
                    else if (collapsedNode) {
                        // Snapshot current layout for the settle-time dirty-region pass.
                        physicsOldPositions = layoutEngine->nodePositions_;

                        // Children converge on the parent's ORIGINAL fixed Sugiyama slot (where the
                        // parent will reappear) - NOT the current child centroid, which has drifted
                        // during expand. GetFixedHome returns the top-left of that slot.
                        ImVec2 parentHome = physicsSim.GetFixedHome(parentId);
                        ImVec2 parentSz   = layoutEngine->GetNodeSize(parentId);
                        ImVec2 centroid(parentHome.x + parentSz.x * 0.5f,
                                        parentHome.y + parentSz.y * 0.5f);

                        // Active subset = the collapsing children + neighbors near the centroid, so
                        // the vacated space gets filled (proximity, like expand).
                        std::vector<int> activeSubset;
                        std::vector<int> childIds;
                        for (int cid : collapsedNode->childNodeIds) {
                            childIds.push_back(cid);
                            activeSubset.push_back(cid);
                        }
                        std::vector<int> neighbors;
                        const float returnRadius = 1600.0f;
                        const float displacedThresh = 5.0f;  // px from fixed home => needs to return
                        for (const auto& [id, pos] : layoutEngine->nodePositions_) {
                            if (id < 0) continue;

                            // Skip children of ANOTHER still-expanded subgraph. They belong to an
                            // open subgraph and must keep their expanded arrangement - dragging them
                            // "home" would reset that subgraph's nodes to Sugiyama while it's open.
                            const GraphData::Node* n = dataModel->GetNode(id);
                            if (n && n->parentId >= 0 && n->parentId != parentId &&
                                layoutEngine->IsExpanded(n->parentId)) {
                                continue;
                            }

                            ImVec2 sz = layoutEngine->GetNodeSize(id);
                            float cx = pos.x + sz.x * 0.5f, cy = pos.y + sz.y * 0.5f;
                            float dx = cx - centroid.x, dy = cy - centroid.y;
                            bool nearCentroid = (dx * dx + dy * dy <= returnRadius * returnRadius);

                            // Also activate any node DISPLACED from its fixed home, however far from
                            // the centroid - a directly-adjacent block gets shoved the farthest on
                            // expand and could fall outside returnRadius, then get stranded (not
                            // integrated) while its neighbors return. If it's off its slot, it must
                            // participate so it can travel back.
                            ImVec2 fh = physicsSim.GetFixedHome(id);
                            float hdx = pos.x - fh.x, hdy = pos.y - fh.y;
                            bool displaced = (hdx * hdx + hdy * hdy > displacedThresh * displacedThresh);

                            if (nearCentroid || displaced) {
                                activeSubset.push_back(id);
                                neighbors.push_back(id);
                            }
                        }

                        physicsSim.BeginCollapse(childIds, centroid, activeSubset);
                        physicsActive = true;
                        physicsCollapsePending = true;
                        physicsCollapsePhase = 1;   // children shrinking inward
                        physicsCollapseParentId = parentId;
                        physicsCollapseChildIds = childIds;
                        physicsCollapseNeighbors = neighbors;
                        // Hole-punch the moving nodes out of the tiles (overlay draws them live).
                        graphView.SetAnimatedNodes(physicsSim.GetActiveNodeIds());
                        // Dirty their current tiles + force a re-bake so the frozen copies vanish.
                        for (int id : physicsSim.GetActiveNodeIds()) {
                            if (layoutEngine->HasNodePosition(id))
                                tileCache.MarkDirty(layoutEngine->GetNodeBounds(id));
                        }
                        graphView.connectionCacheValid_ = false;
                        nodesDirty = true;   // force the one-time re-bake that applies the hole-punch
                        needsRender = true;
                    }
                }
                else {
                    // Not on subgraph boundary, check if clicked on a node
                    ImGui::NodeView* clickedNode = graphView.GetNodeAt(mouseWorld);

                    if (clickedNode) {
                        // Check if this is an expandable node and Shift is pressed
                        if (clickedNode->isExpandable && ImGui::GetIO().KeyShift && !useGPURendering) {
                            // CPU rendering: no physics sim. Expand and relayout immediately, then re-bake.
                            int parentId = clickedNode->nodeId;
                            std::map<int, ImVec2> oldPositions = layoutEngine->nodePositions_;

                            layoutEngine->ExpandNode(parentId);
                            layoutEngine->ComputeLayoutLayered(*dataModel);

                            ImRect wb = layoutEngine->GetWorldBounds();
                            width = (int)wb.GetWidth();
                            height = (int)wb.GetHeight();
                            RecalculateMinZoom(minZoom, cameraZoom, nodeEditorSize, width, height);

                            std::vector<ImRect> changedRegions =
                                layoutEngine->GetChangedRegions(oldPositions, dataModel->GetConnections());
                            for (const ImRect& region : changedRegions) tileCache.MarkDirty(region);

                            // Drop the parent's cached view; it's replaced by its children.
                            auto it = graphView.nodeViewCache_.find(parentId);
                            if (it != graphView.nodeViewCache_.end()) {
                                delete it->second;
                                graphView.nodeViewCache_.erase(it);
                            }
                            graphView.connectionCacheValid_ = false;
                            nodesDirty = true;
                            needsRender = true;
                        }
                        else if (clickedNode->isExpandable && ImGui::GetIO().KeyShift) {
                            int parentId = clickedNode->nodeId;

                            // SPH-animated expand. The parent's fixed slot is the spawn point;
                            // children fly out from it to their mini-Sugiyama slots while SPH
                            // pressure shoves neighbors aside. Neighbors keep their fixed homes.
                            ImVec2 spawnPoint = layoutEngine->GetNodePosition(parentId);
                            ImVec2 parentSize = layoutEngine->GetNodeSize(parentId);
                            spawnPoint = ImVec2(spawnPoint.x + parentSize.x * 0.5f,
                                                spawnPoint.y + parentSize.y * 0.5f);

                            // Snapshot the current layout (neighbors' fixed homes) before expanding.
                            physicsOldPositions = layoutEngine->nodePositions_;

                            // Update hierarchy so children become active.
                            layoutEngine->ExpandNode(parentId);

                            // Mini-Sugiyama on JUST this subgraph, placed at the parent's slot.
                            // These become the children's fixed homes.
                            LayoutEngine::LayoutResult sub =
                                layoutEngine->LayoutSubgraph(*dataModel, parentId, spawnPoint);

                            // Build the target home/size set for ALL active nodes: neighbors keep
                            // their existing slots, children get their subgraph slots. (Survivors'
                            // homes are preserved inside BeginTransition; we still pass them so the
                            // particle set matches the active node list.)
                            std::map<int, ImVec2> homes = physicsOldPositions;  // neighbors
                            std::map<int, ImVec2> sizes = layoutEngine->nodeSizes_;
                            homes.erase(parentId);  // parent is replaced by its children
                            for (const auto& [cid, cpos] : sub.positions) {
                                if (cid < 0) continue;  // skip subgraph dummies
                                homes[cid] = cpos;
                                // Use the TRUE rendered size (varies by port count), not the
                                // fixed-height LayoutEngine size, so the animated overlay matches
                                // the eventual baked node dimensions.
                                const GraphData::Node* cn = dataModel->GetNode(cid);
                                sizes[cid] = cn ? graphView.GetRenderedNodeSize(*cn, cpos)
                                                : layoutEngine->GetNodeSize(cid);

                                // DEBUG: log each child's mini-Sugiyama home slot + rendered size,
                                // plus its layout box (slot -> slot+size) so we can see if two
                                // siblings' boxes overlap even though their slots differ.
                                printf("[EXPAND child] id=%d '%s' slot=(%.0f,%.0f) size=(%.0f,%.0f) box=[%.0f,%.0f -> %.0f,%.0f]\n",
                                       cid, cn ? cn->name.c_str() : "?",
                                       cpos.x, cpos.y, sizes[cid].x, sizes[cid].y,
                                       cpos.x, cpos.y, cpos.x + sizes[cid].x, cpos.y + sizes[cid].y);
                            }

                            // Active subset = children + every node physically NEAR the parent.
                            // Proximity (not graph topology) is what matters: the nodes that must
                            // yield are the ones the expanding subgraph will crowd. Radius scales
                            // with the subgraph's own extent so bigger subgraphs push more aside.
                            std::vector<int> activeSubset;
                            const GraphData::Node* parentNode = dataModel->GetNode(parentId);
                            if (parentNode) {
                                for (int cid : parentNode->childNodeIds) activeSubset.push_back(cid);
                            }
                            // Extent of the mini-Sugiyama result (how much space the children need).
                            ImVec2 subMin(FLT_MAX, FLT_MAX), subMax(-FLT_MAX, -FLT_MAX);
                            for (const auto& [cid, cpos] : sub.positions) {
                                if (cid < 0) continue;
                                subMin.x = ImMin(subMin.x, cpos.x); subMin.y = ImMin(subMin.y, cpos.y);
                                subMax.x = ImMax(subMax.x, cpos.x); subMax.y = ImMax(subMax.y, cpos.y);
                            }
                            float subW = (subMax.x > subMin.x) ? (subMax.x - subMin.x) : 0.0f;
                            float subH = (subMax.y > subMin.y) ? (subMax.y - subMin.y) : 0.0f;
                            float activateRadius = 0.5f * sqrtf(subW * subW + subH * subH) + 800.0f;
                            for (const auto& [id, hpos] : homes) {
                                float dx = hpos.x - spawnPoint.x, dy = hpos.y - spawnPoint.y;
                                if (dx * dx + dy * dy <= activateRadius * activateRadius)
                                    activeSubset.push_back(id);
                            }

                            // Give every animated node its TRUE rendered size so the overlay boxes
                            // match the eventual baked dimensions (neighbors too, not just children).
                            for (int id : activeSubset) {
                                const GraphData::Node* n = dataModel->GetNode(id);
                                if (n && homes.count(id))
                                    sizes[id] = graphView.GetRenderedNodeSize(*n, homes[id]);
                            }

                            physicsSim.BeginTransition(homes, sizes, spawnPoint, activeSubset);
                            physicsActive = true;
                            physicsCommitPending = true;
                            physicsNewSizes = std::move(sizes);  // apply to nodeSizes_ on commit
                            physicsParentId = parentId;

                            // Hole-punch: tell the tile baker to skip the moving nodes (they're
                            // drawn live by the overlay) so we don't get a frozen ghost underneath.
                            graphView.SetAnimatedNodes(physicsSim.GetActiveNodeIds());

                            // Dirty the tiles holding the about-to-move nodes (at their CURRENT
                            // baked positions) so they re-bake once WITHOUT those nodes. Otherwise
                            // the stale cached tile keeps showing a frozen duplicate under the overlay.
                            for (int id : physicsSim.GetActiveNodeIds()) {
                                if (layoutEngine->HasNodePosition(id))
                                    tileCache.MarkDirty(layoutEngine->GetNodeBounds(id));
                            }

                            // Drop the parent's cached view (replaced by children) and invalidate
                            // the connection cache so the new topology draws once we commit.
                            auto it = graphView.nodeViewCache_.find(parentId);
                            if (it != graphView.nodeViewCache_.end()) {
                                delete it->second;
                                graphView.nodeViewCache_.erase(it);
                            }
                            graphView.connectionCacheValid_ = false;
                            nodesDirty = true;   // force the one-time re-bake that applies the hole-punch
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
                        // No node under cursor. If it's inside a subgraph boundary's empty area,
                        // arm a whole-subgraph drag; otherwise clear selection.
                        int boundaryId = graphView.GetExpandedSubgraphAt(mouseWorld);
                        if (boundaryId != -1) {
                            draggedSubgraphId = boundaryId;  // topmost boundary (z-order aware)
                        } else {
                            graphView.ClearSelection();
                        }
                        needsRender = true;
                    }
                }
            }

            // Release ends any subgraph drag.
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                draggedSubgraphId = -1;
            }

            // Drag the whole subgraph (left-drag started on its boundary's empty area).
            if (draggedSubgraphId != -1 && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                ImVec2 mouseDelta = ImGui::GetIO().MouseDelta / cameraZoom;

                // Snapshot the subgraph's children old positions for dirty-region tracking.
                std::map<int, ImVec2> oldPositions;
                const GraphData::Node* sg = dataModel->GetNode(draggedSubgraphId);
                if (sg) {
                    for (int cid : sg->childNodeIds) {
                        if (layoutEngine->HasNodePosition(cid))
                            oldPositions[cid] = layoutEngine->GetNodePosition(cid);
                    }
                }

                graphView.DragSubgraph(draggedSubgraphId, mouseDelta);

                // Update the sim homes so the SPH springs pull toward the dragged-to spot, not the
                // pre-drag slot. (All-collapsed hard-resets homes to Sugiyama, so this isn't permanent.)
                if (sg) {
                    for (int cid : sg->childNodeIds) {
                        if (layoutEngine->HasNodePosition(cid))
                            physicsSim.SetHome(cid, layoutEngine->GetNodePosition(cid));
                    }
                }

                std::vector<ImRect> changedRegions = layoutEngine->GetChangedRegions(oldPositions, dataModel->GetConnections());
                for (const ImRect& region : changedRegions) {
                    tileCache.MarkDirty(region);
                }
                // Incrementally re-resolve ONLY the dragged subgraph's edges (endpoints/routes moved).
                // A full edge-cache rebuild here re-resolved all ~1M edges every frame (~540ms -> 1.6fps);
                // this touches just the moved nodes' handful of edges instead.
                if (sg) graphView.RefreshEdgeGeometryForNodes(sg->childNodeIds);
                nodesDirty = true;
                isInteracting = true;
                needsRender = true;
            }
            // Drag selected nodes (Left mouse drag) - only when not dragging a whole subgraph.
            else if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                ImVec2 mouseDelta = ImGui::GetIO().MouseDelta / cameraZoom;

                // Track old positions of selected nodes before dragging
                std::map<int, ImVec2> oldPositions;
                for (const auto& pair : graphView.nodeViewCache_) {
                    if (pair.second->state_ & ImGui::NodeStateFlag_Selected) {
                        oldPositions[pair.first] = layoutEngine->GetNodePosition(pair.first);
                    }
                }

                graphView.DragSelectedNodes(mouseDelta);

                // Update sim homes for the dragged nodes so the SPH springs target the new spot.
                for (const auto& [id, oldPos] : oldPositions) {
                    if (layoutEngine->HasNodePosition(id))
                        physicsSim.SetHome(id, layoutEngine->GetNodePosition(id));
                }

                // Mark tiles dirty that contain moved nodes + their edges (not all visible tiles!)
                std::vector<ImRect> changedRegions = layoutEngine->GetChangedRegions(oldPositions, dataModel->GetConnections());
                for (const ImRect& region : changedRegions) {
                    tileCache.MarkDirty(region);
                }

                // Incrementally re-resolve ONLY the dragged nodes' edges (endpoints/routes moved). A full
                // edge-cache rebuild here re-resolved all ~1M edges every frame (~540ms -> 1.6fps); this
                // touches just the selected nodes' handful of edges instead.
                {
                    std::vector<int> movedIds;
                    movedIds.reserve(oldPositions.size());
                    for (const auto& [id, oldPos] : oldPositions) movedIds.push_back(id);
                    graphView.RefreshEdgeGeometryForNodes(movedIds);
                }
                nodesDirty = true;
                isInteracting = true;  // Dragging nodes
                needsRender = true;
            }
        }

        // Reset needsRender flag after this frame (unless still interacting)
        if (!isInteracting && !nodesDirty) {
            needsRender = false;
        }

        ImGui::End();

        // --- Physics layout simulation (SPH skeleton) ---
        // Press Shift+P to nudge all nodes off-home; they spring back and settle.
        // (Shift-guarded so a stray P keypress doesn't kick off a full-graph sim by accident.)
        // NudgeAll marks EVERY particle active, so the sim goes O(M^2) over the whole graph. Guard it
        // to modest graphs (<50k nodes) - on the 200k-node dataset it would be unusably slow and swamp
        // the machine. The real expand/collapse path only activates a small perturbed subset, so it's
        // unaffected by this cap.
        static const int kMaxNudgeAllNodes = 50000;
        if (physicsSim.IsSupported() && ImGui::GetIO().KeyShift && ImGui::IsKeyPressed(ImGuiKey_P, false)) {
            if (physicsSim.GetParticleCount() < kMaxNudgeAllNodes) {
                physicsSim.NudgeAll(1500.0f);  // velocity impulse px/s; clamped by maxSpeed_(4000) + maxHomeDistance_(2500)
                physicsActive = true;
            } else {
                printf("P/NudgeAll skipped: %d nodes exceeds the %d-node cap for the full-graph SPH test\n",
                       physicsSim.GetParticleCount(), kMaxNudgeAllNodes);
            }
        }
        if (physicsActive) {
            // One step per frame at an enlarged dt (advances sim-time ~4x faster than wall-clock
            // for a snappy animation) - NO extra compute vs. a single 1/60 step. Safe because the
            // home springs are weak, so dt*stiffness stays well within semi-implicit Euler's
            // stability bound. If overshoot/jitter appears, lower this dt.
            physicsSim.Step(2.0f / 60.0f);
            needsRender = true;          // keep the frame loop hot while animating
            isInteracting = true;

            // Refresh the hole-punch set each step: wake-on-contact can add nodes to the active
            // set mid-animation. A newly-woken node was baked into its tile (it wasn't animated at
            // the last bake), so dirty its tile too, or it shows a frozen copy under the overlay.
            {
                const std::set<int>& nowActive = physicsSim.GetActiveNodeIds();
                for (int id : nowActive) {
                    if (!graphView.IsAnimated(id) && layoutEngine->HasNodePosition(id)) {
                        tileCache.MarkDirty(layoutEngine->GetNodeBounds(id));  // newly woken this step
                        nodesDirty = true;
                    }
                }
                graphView.SetAnimatedNodes(nowActive);
            }

            if (physicsSim.IsSettled()) {
                physicsActive = false;
                printf("PhysicsLayoutSimulation: settled\n");

                // Commit the animated result into the layout so the tiles (which currently show
                // the pre-transition state) match what the overlay was drawing, then re-bake.
                if (physicsCommitPending) {
                    physicsCommitPending = false;

                    // The expanded parent is replaced by its children - remove it from the layout.
                    if (physicsParentId != -1) {
                        layoutEngine->nodePositions_.erase(physicsParentId);
                        layoutEngine->nodeSizes_.erase(physicsParentId);
                        physicsParentId = -1;
                    }

                    // NOTE: no snap-to-home on EXPAND. Neighbors moved specifically to make room for
                    // the subgraph; the sim's collision-resolved positions ARE their correct final
                    // spots. Snapping them back to their original Sugiyama slots would undo the room
                    // they made and drop them on top of the children now occupying that space.
                    // (Snap only makes sense on COLLAPSE, where the subgraph is gone and neighbors
                    // genuinely should return home.)

                    // Overwrite active node positions with the settled particle positions.
                    // (Children gained positions; neighbors may have shifted under pressure.)
                    physicsSim.ReadBackPositions(layoutEngine->nodePositions_);

                    // Children are new to the layout - give them their sizes so GetWorldBounds and
                    // hit-testing (which do nodeSizes_.at(id)) don't throw.
                    for (const auto& [id, sz] : physicsNewSizes) {
                        layoutEngine->nodeSizes_[id] = sz;
                    }
                    physicsNewSizes.clear();

                    // World bounds / zoom may have changed as children spread out.
                    ImRect worldBounds = layoutEngine->GetWorldBounds();
                    width = (int)worldBounds.GetWidth();
                    height = (int)worldBounds.GetHeight();
                    RecalculateMinZoom(minZoom, cameraZoom, nodeEditorSize, width, height);

                    // Mark everything that moved (old + new positions) dirty and re-bake once.
                    std::vector<ImRect> changedRegions =
                        layoutEngine->GetChangedRegions(physicsOldPositions, dataModel->GetConnections());
                    for (const ImRect& region : changedRegions) {
                        tileCache.MarkDirty(region);
                    }
                    // New nodes (children) weren't in the old snapshot; mark their new tiles too.
                    for (const auto& [id, pos] : layoutEngine->nodePositions_) {
                        if (!physicsOldPositions.count(id)) {
                            tileCache.MarkDirty(layoutEngine->GetNodeBounds(id));
                        }
                    }

                    graphView.connectionCacheValid_ = false;
                    // Keep hole-punch + overlay for ONE more frame (linger) so the overlay covers the
                    // parent/edges until this re-bake actually lands next frame. Cleared in the
                    // linger-finalize step above.
                    physicsOverlayLinger = true;
                    nodesDirty = true;
                    needsRender = true;
                    physicsOldPositions.clear();
                }

                // Collapse is TWO-PHASE:
                //  Phase 1 (children shrunk into the parent): remove the children, re-inject the
                //    parent as a particle at its FIXED home, then RE-KICK so neighbors spring the
                //    rest of the way home with the children's pressure now gone. Nothing committed
                //    to the layout yet.
                //  Phase 2 (neighbors settled): commit final positions + re-bake.
                if (physicsCollapsePending && physicsCollapsePhase == 1) {
                    physicsCollapsePhase = 2;

                    // Hierarchy: node is now collapsed (children inactive in the data model).
                    layoutEngine->CollapseNode(physicsCollapseParentId);

                    // Remove children from the sim + layout + view cache.
                    physicsSim.RemoveParticles(physicsCollapseChildIds);
                    for (int cid : physicsCollapseChildIds) {
                        // Dirty the child's vacated tile so its baked body/edges clear on the next bake.
                        tileCache.MarkDirty(layoutEngine->GetNodeBounds(cid));
                        layoutEngine->nodePositions_.erase(cid);
                        layoutEngine->nodeSizes_.erase(cid);
                        auto it = graphView.nodeViewCache_.find(cid);
                        if (it != graphView.nodeViewCache_.end()) {
                            delete it->second;
                            graphView.nodeViewCache_.erase(it);
                        }
                    }

                    // Topology changed (children gone, edges now route to the collapsed parent). Invalidate
                    // the edge cache NOW - otherwise a phase-2 re-bake still holds the old child-routed
                    // edges, and since the children are no longer in the animated set they aren't hole-
                    // punched, so they bake at their old positions -> the one-frame flash of stale child
                    // edges at collapse settle. Rebuilt lazily on the next bake with parent-routed edges.
                    graphView.connectionCacheValid_ = false;

                    // Re-inject the parent as a particle sitting exactly on its fixed home. This is
                    // what makes a later expand of this same parent treat it as a survivor instead
                    // of a phantom "newcomer" that teleports to the spawn point.
                    ImVec2 parentHome = physicsSim.GetFixedHome(physicsCollapseParentId);
                    // Recreate the parent's NodeView at its home (it was deleted on expand). Without
                    // it the overlay can't draw the parent (BuildOverlayNodeText/Edges early-return
                    // with no view) -> the one-frame empty parent box + edges to (0,0). Also gives
                    // the true rendered size. Put it in nodePositions_ so hit-test/layout see it too.
                    layoutEngine->nodePositions_[physicsCollapseParentId] = parentHome;
                    const GraphData::Node* parentNode = dataModel->GetNode(physicsCollapseParentId);
                    ImVec2 parentSize = parentNode
                        ? graphView.GetRenderedNodeSize(*parentNode, parentHome)
                        : layoutEngine->GetNodeSize(physicsCollapseParentId);
                    layoutEngine->nodeSizes_[physicsCollapseParentId] = parentSize;
                    physicsSim.AddParticleAtHome(physicsCollapseParentId, parentHome, parentSize);

                    // The reappearing parent is animated too (drawn by the overlay this frame), so
                    // hole-punch it out of the tiles until settle.
                    graphView.SetAnimatedNodes(physicsSim.GetActiveNodeIds());

                    // Phase 2: let the neighbors (+ reappeared parent) spring home unobstructed.
                    // With the children gone, anyone NOT still crowded by another expanded subgraph
                    // reaches its fixed Sugiyama slot; anyone still near an expanded subgraph settles
                    // pushed-out (its particles still repel) -> nested-correct, emergently.
                    std::vector<int> phase2 = physicsCollapseNeighbors;
                    phase2.push_back(physicsCollapseParentId);
                    physicsSim.ReKick(phase2);
                    physicsActive = true;  // re-arm: the outer settle set this false; run phase 2
                }
                else if (physicsCollapsePending && physicsCollapsePhase == 2) {
                    physicsCollapsePending = false;
                    physicsCollapsePhase = 0;

                    if (layoutEngine->expandedNodes_.empty()) {
                        // This was the LAST subgraph: nothing is expanded, so the all-collapsed
                        // Sugiyama layout is the correct final state for EVERY node. Hard-guarantee
                        // it - snap all nodes exactly home regardless of drift or active-set membership.
                        physicsSim.SnapAllToHome();
                    }
                    // Otherwise (subgraphs still expanded): NO snapping at all. Neighbors keep their
                    // settled positions - even ones that happen to land near their Sugiyama slot -
                    // so nodes held out by a remaining subgraph aren't yanked home and don't overlap
                    // it. Exact-home is only guaranteed once everything is collapsed (branch above).

                    // Commit the fully-settled positions (neighbors + parent now at/near home).
                    physicsSim.ReadBackPositions(layoutEngine->nodePositions_);
                    layoutEngine->nodeSizes_[physicsCollapseParentId] =
                        layoutEngine->GetNodeSize(physicsCollapseParentId);

                    ImRect worldBounds = layoutEngine->GetWorldBounds();
                    width = (int)worldBounds.GetWidth();
                    height = (int)worldBounds.GetHeight();
                    RecalculateMinZoom(minZoom, cameraZoom, nodeEditorSize, width, height);

                    std::vector<ImRect> changedRegions =
                        layoutEngine->GetChangedRegions(physicsOldPositions, dataModel->GetConnections());
                    for (const ImRect& region : changedRegions) {
                        tileCache.MarkDirty(region);
                    }

                    graphView.connectionCacheValid_ = false;
                    // Linger one frame (see expand commit) so the overlay covers the reappearing
                    // parent + its edges until this re-bake lands next frame - fixes the one-frame
                    // empty parent + stray (0,0) edges at collapse settle.
                    physicsOverlayLinger = true;
                    nodesDirty = true;
                    needsRender = true;
                    physicsOldPositions.clear();
                    physicsCollapseChildIds.clear();
                    physicsCollapseNeighbors.clear();
                    physicsCollapseParentId = -1;
                }

                // Settled with NO pending expand/collapse commit - this is the standalone Shift+P
                // NudgeAll test. The nodes were hole-punched out of the tiles for the overlay; without
                // a commit path nothing would re-bake them or clear the animated set, so they'd vanish
                // once the overlay switches off. Commit the settled positions and re-bake via the same
                // linger path the expand/collapse commits use.
                if (!physicsCommitPending && !physicsCollapsePending) {
                    physicsSim.ReadBackPositions(layoutEngine->nodePositions_);
                    graphView.connectionCacheValid_ = false;
                    for (const auto& [id, pos] : layoutEngine->nodePositions_)
                        tileCache.MarkDirty(layoutEngine->GetNodeBounds(id));
                    physicsOverlayLinger = true;  // keep overlay one more frame; finalize clears animated set + re-bakes
                    nodesDirty = true;
                    needsRender = true;
                }
            }
        }

        ImGui::Begin("FPS Counter");
        ImGui::Text("FPS: %.1f", ImGui::GetIO().Framerate);
        ImGui::Text("Physics: %s", physicsActive ? "ACTIVE" : "settled");

        // Tile statistics (reuse worldSize from earlier in the loop)
        int allocatedTiles = tileCache.GetAllocatedTileCount();
        int visibleTileCount = tileCache.GetVisibleTiles(cameraOffset, cameraZoom,
                                                         nodeEditorSize, worldSize).size();
        ImGui::Text("Tiles: %d visible, %d allocated", visibleTileCount, allocatedTiles);
        ImGui::Text("Memory: ~%.1f GB", allocatedTiles * 134.0f / 1024.0f);  // ~134MB/tile at RGB565 (was 268 at RGBA8)

        ImGui::End();

        ImGui::Render();

        glViewport(0, 0, (int)io.DisplaySize.x, (int)io.DisplaySize.y);
        glClearColor(clear_color.x, clear_color.y, clear_color.z, clear_color.w);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        // Physics overlay: while the sim is active (or lingering one frame post-commit), draw nodes
        // directly from the particle SSBO on top of the composited tiles.
        if ((physicsActive || physicsOverlayLinger) && useGPURendering && gpuRenderer.IsSupported()) {
            ImVec2 overlayViewport((float)window_width, (float)window_height);

            // Clip the overlay to the Node Editor's content region so it can't spill over other
            // panels or outside the window. glScissor is in framebuffer pixels with a bottom-left
            // origin, so scale window->framebuffer (DPI) and flip Y.
            float fbScaleX = io.DisplaySize.x / (float)window_width;
            float fbScaleY = io.DisplaySize.y / (float)window_height;
            int scX = (int)(overlayWindowPos.x * fbScaleX);
            int scY = (int)((io.DisplaySize.y) - (overlayWindowPos.y + overlayRegionAvail.y) * fbScaleY);
            int scW = (int)(overlayRegionAvail.x * fbScaleX);
            int scH = (int)(overlayRegionAvail.y * fbScaleY);
            glEnable(GL_SCISSOR_TEST);
            glScissor(scX, scY, scW, scH);

            // Overlay EDGES: redraw edges touching an animated node at their LIVE positions, so
            // connections follow the moving nodes (they were hole-punched out of the frozen tiles).
            // Drawn BEFORE the nodes so node bodies sit on top of the edge endpoints (tile order).
            {
                std::vector<GPUConnectionData> overlayEdges;
                graphView.BuildOverlayEdges(
                    [&](int id) -> ImVec2 {
                        // Animated endpoint -> live sim position; otherwise its committed layout
                        // slot (so the fixed end of a half-moving edge stays put, not at origin).
                        if (graphView.IsAnimated(id)) return physicsSim.GetParticlePosition(id);
                        return layoutEngine->GetNodePosition(id);
                    },
                    overlayEdges);
                if (!overlayEdges.empty()) {
                    gpuRenderer.RenderEdgesGPUBuild(
                        overlayEdges, ImRect(), ImVec2(-cameraOffset.x, -cameraOffset.y),
                        cameraZoom, layoutEngine->GetEdgeRenderMode(),
                        overlayWindowPos, overlayViewport);
                }
            }

            gpuRenderer.RenderParticleNodes(
                physicsSim.GetParticleBuffer(), physicsSim.GetActiveBuffer(),
                physicsSim.GetActiveCount(),
                cameraOffset, cameraZoom, overlayWindowPos,
                ImVec2((float)window_width, (float)window_height));

            // Overlay TEXT: draw each animated node's title at its LIVE position, using the same
            // SDF path as the tiles but with the screen-space transform. Reuses RenderText's
            // generalized transform (windowPos + window viewportSize instead of tile 8192 space).
            if (gpuRenderer.IsSDFReady()) {
                std::vector<GPUCharData> overlayChars;
                uint32_t textColor = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
                for (int id : physicsSim.GetActiveNodeIds()) {
                    ImVec2 p = physicsSim.GetParticlePosition(id);  // live top-left, world space
                    // Title + input/output port labels, positioned at the node's live location.
                    graphView.BuildOverlayNodeText(id, p, textColor, overlayChars);
                }
                if (!overlayChars.empty()) {
                    gpuRenderer.RenderText(overlayChars, ImRect(),
                                           ImVec2(-cameraOffset.x, -cameraOffset.y), cameraZoom,
                                           overlayWindowPos,
                                           ImVec2((float)window_width, (float)window_height));
                }
            }

            glDisable(GL_SCISSOR_TEST);  // done clipping the overlay; don't leak into next frame

            // Linger finalize (runs AFTER this frame's overlay draw): the commit happened earlier
            // this frame but the tiles were baked stale at the top; the overlay above just covered
            // the gap. Now clear the hole-punch set + re-dirty so NEXT frame's re-bake is clean and
            // the overlay switches off with the baked tiles already correct - no empty-frame gap.
            if (physicsOverlayLinger && !physicsActive) {
                physicsOverlayLinger = false;
                graphView.ClearAnimatedNodes();
                for (const auto& [id, pos] : layoutEngine->nodePositions_)
                    tileCache.MarkDirty(layoutEngine->GetNodeBounds(id));
                nodesDirty = true;
                needsRender = true;
            }
        }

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
