
#define IMGUI_DEFINE_MATH_OPERATORS
#define debug 0  // Enable debug features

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
#include <cstring>
#include <cstdlib>
#include <cmath>
#include "TileCache.h"
#include "nodes.h" //Also includes DataMOdel.h and LayoutEngine.h
#include "GLFunctions.h"
#include "GPURenderer.h"

#ifdef _WIN32
#include <psapi.h>
#pragma comment(lib, "psapi.lib")

// Request the discrete GPU on hybrid-graphics laptops - Windows otherwise defaults an unrecognized
// .exe to the iGPU, whose Intel driver gives a strict GL 3.0 context and no compute shaders. Both
// vendors' drivers look these up by name at process start, so they must stay exported.
// (DWORD spelled as unsigned long so this doesn't depend on windows.h being included first.)
extern "C" {
    __declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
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

        // LAST RESORT: actually shed tiles. Freezing allocation above is not sufficient on its own,
        // because past this point the working set keeps climbing WITHOUT us allocating anything - the
        // driver progressively spills already-allocated tile textures out of VRAM into system memory.
        // Measured on a 9.4 GB card: 66 tiles (8.25 GB of tile bytes) sat at a 1.01 GB working set, while
        // 200 tiles (25.0 GB) sat at 19.22 GB. Shedding is the only lever that returns memory, and it must
        // be allowed to take VISIBLE tiles - zoomed out far enough to see everything, every allocated tile
        // is visible and the normal protection makes this a no-op in exactly the case that needs it.
        const float kCriticalRAM_GB = safetyMarginGB * 0.5f;
        const int   kMinTilesToKeep = 4;   // enough to keep something on screen while we recover
        if (freeSystemRAM_GB < kCriticalRAM_GB && currentAllocated > kMinTilesToKeep) {
            int shed = (int)((kCriticalRAM_GB - freeSystemRAM_GB) / TileCache::TileSizeGB()) + 1;
            int target = currentAllocated - shed;
            if (target < kMinTilesToKeep) target = kMinTilesToKeep;
            printf("*** CRITICAL: %.1f GB free RAM is below the %.1f GB hard floor"
                   " - shedding %d of %d tiles to stay alive ***\n",
                   freeSystemRAM_GB, kCriticalRAM_GB, currentAllocated - target, currentAllocated);
            TileCache::MAX_CACHED_TILES = target;
            tileCache.EvictLRU(true);  // may free VISIBLE tiles - see EvictLRU; nothing else is left here
        }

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

// Safety check: Warn if tile count will likely exceed available memory
// Always returns success - actual enforcement happens at runtime in GetTile()
// graphHeapGB: the non-tile heap this graph occupies (data model, layout maps, node view cache, edge
// cache, spatial buckets). It competes with tiles for the same physical RAM, so it is reserved off the
// top before any tile is priced. Roughly 1.4 KB/node plus 149 B/edge, i.e. ~1.2 GB at 600k nodes /
// 3M edges - a large fraction of the safety margin, spent before the first tile exists.
int CheckTileSafety(int width, int height, const char* context = "layout", const float SAFETY_MARGIN_GB = 3.0f,
                    float graphHeapGB = 0.0f) {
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

    const float TILE_SIZE_GB = TileCache::TileSizeGB();

    // Round UP per axis: the partial right column and bottom row are real tiles that must be allocated
    // to display. Truncating dropped them from both the count and the memory estimate - a 155150x77650
    // world reported 18x9=162 tiles when it actually needs 19x10=190.
    int tilesX = TileCache::TilesToCover(width);
    int tilesY = TileCache::TilesToCover(height);
    int totalTiles = tilesX * tilesY;
    float estimatedMem_GB = totalTiles * TILE_SIZE_GB;

    // Get current system memory usage
    float totalSystemRAM_GB = GetSystemRAM_GB();
    float usedSystemRAM_GB = GetUsedPhysicalRAM_GB();
    float freeSystemRAM_GB = totalSystemRAM_GB - usedSystemRAM_GB;
    float usableRAM_GB = freeSystemRAM_GB - SAFETY_MARGIN_GB - graphHeapGB;
    if (usableRAM_GB < 0.0f) usableRAM_GB = 0.0f;

    // VRAM is a ONE-TIME CREDIT against the whole set's bytes, not a supply of extra tiles. The old
    // maxVRAMTiles + maxRAMTiles double-counted: a tile resident on the card still has a system-memory
    // copy the driver can spill back, and past VRAM saturation the working set climbs with nothing being
    // allocated. Measured: 66 tiles (8.25 GB of tile bytes) sat at a 1.01 GB working set, but 200 tiles
    // (25.0 GB) sat at 19.22 GB. So solve N * TILE_SIZE_GB - credit <= usableRAM for N.
    // Half of VRAM, conservatively: the driver also needs the framebuffer and the node/edge/text vertex
    // buffers, so the whole card is never available to tiles. Under-crediting costs a few tiles;
    // over-crediting walks back into the RAM ceiling.
    float vramCredit_GB = gpuVRAM_GB * 0.5f;
    if (vramCredit_GB < 0.0f) vramCredit_GB = 0.0f;
    int estimatedMaxTiles = (int)((usableRAM_GB + vramCredit_GB) / TILE_SIZE_GB);

    printf("\n=== TILE SAFETY CHECK (%s) ===\n", context);
    printf("World size: %i × %i pixels\n", width, height);
    printf("Tile grid: %i × %i = %d tiles (%.1f GB)\n", tilesX, tilesY, totalTiles, estimatedMem_GB);
    printf("System RAM: %.1f GB total, %.1f GB used, %.1f GB free\n",
           totalSystemRAM_GB, usedSystemRAM_GB, freeSystemRAM_GB);
    printf("Usable for tiles: %.1f GB (free - %.1f GB safety margin - %.2f GB graph structures)\n",
           usableRAM_GB, SAFETY_MARGIN_GB, graphHeapGB);
    printf("Estimated max tiles: ~%d tiles (%.1f GB usable RAM + %.1f GB VRAM credit)\n",
           estimatedMaxTiles, usableRAM_GB, vramCredit_GB);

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

// ---------------------------------------------------------------------------
// Command line options
// ---------------------------------------------------------------------------

enum Dataset {
    Dataset_LargeHierarchy = 0,  // default (matches previous hardcoded behavior)
    Dataset_Hierarchy,
    Dataset_WideHierarchy,
    Dataset_Grid,
};

struct AppConfig {
    Dataset dataset = Dataset_LargeHierarchy;
    int gridNodeCount = 200000;   // only used by Dataset_Grid
    int edgeRenderMode = 0;
};

static void PrintUsage(const char* exeName)
{
    printf("Usage: %s [options]\n\n", exeName);
    printf("Dataset (pick one, default --large-hierarchy):\n");
    printf("  --hierarchy            Simple test hierarchy (3 roots + 4 children)\n");
    printf("  --large-hierarchy      Larger test: ~900 nodes, CNN+Transformer+FPN\n");
    printf("  --wide-hierarchy       Wide test: ~1000 nodes, 10-15 per layer\n");
    printf("  --grid [N]             Grid of N nodes (default %d, rows auto-sized)\n", AppConfig().gridNodeCount);
    printf("\nOptions:\n");
    printf("  --edge-mode N          Edge render mode (default 0)\n");
    printf("  -h, --help             Show this help and exit\n");
}

// Returns false if the app should exit (help requested or bad arguments).
static bool ParseArgs(int argc, char** argv, AppConfig& cfg)
{
    const char* exeName = (argc > 0 && argv[0]) ? argv[0] : "turboGraph.exe";

    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];

        // Does the next argument look like a value rather than another flag?
        bool hasValue = (i + 1 < argc) && (argv[i + 1][0] != '-');

        if (!strcmp(arg, "-h") || !strcmp(arg, "--help")) {
            PrintUsage(exeName);
            return false;
        }
        else if (!strcmp(arg, "--hierarchy")) {
            cfg.dataset = Dataset_Hierarchy;
        }
        else if (!strcmp(arg, "--large-hierarchy")) {
            cfg.dataset = Dataset_LargeHierarchy;
        }
        else if (!strcmp(arg, "--wide-hierarchy")) {
            cfg.dataset = Dataset_WideHierarchy;
        }
        else if (!strcmp(arg, "--grid")) {
            cfg.dataset = Dataset_Grid;
            if (hasValue) {  // node count is optional: "--grid" or "--grid 500000"
                cfg.gridNodeCount = atoi(argv[++i]);
                if (cfg.gridNodeCount <= 0) {
                    printf("Error: --grid needs a positive node count\n\n");
                    PrintUsage(exeName);
                    return false;
                }
            }
        }
        else if (!strcmp(arg, "--edge-mode")) {
            if (!hasValue) {
                printf("Error: --edge-mode needs a value\n\n");
                PrintUsage(exeName);
                return false;
            }
            cfg.edgeRenderMode = atoi(argv[++i]);
        }
        else {
            printf("Error: unknown argument '%s'\n\n", arg);
            PrintUsage(exeName);
            return false;
        }
    }

    return true;
}

// Set by ParseArgs in main(), read once during node setup.
static AppConfig g_config;

int main(int argc, char** argv)
{
    // Unbuffer stdout so a redirected log survives an abnormal exit. Redirected output is block-buffered
    // by default, which silently discarded the last 4 KB - i.e. exactly the memory warnings printed just
    // before a low-memory death, the ones needed to diagnose it. _IONBF and not _IOLBF: MSVC's CRT treats
    // line buffering as full buffering, so _IOLBF would change nothing.
    setvbuf(stdout, nullptr, _IONBF, 0);

    if (!ParseArgs(argc, argv, g_config))
        return 0;

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) != 0)
    {
        printf("Error: %s\n", SDL_GetError());
        return -1;
    }

    // Decide GL+GLSL versions. Ask for 4.3 first (compute shaders), then fall back to 3.0.
#if defined(IMGUI_IMPL_OPENGL_ES2)
    struct { int major, minor; const char* glsl; } tries[] = { {2, 0, "#version 100"} };
    const int gl_profile = SDL_GL_CONTEXT_PROFILE_ES;
    const int gl_flags = 0;
#elif defined(__APPLE__)
    // Apple caps desktop GL at 4.1, so 4.3 is never available.
    struct { int major, minor; const char* glsl; } tries[] = { {3, 2, "#version 150"} };
    const int gl_profile = SDL_GL_CONTEXT_PROFILE_CORE;
    const int gl_flags = SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG;  // Always required on Mac
#else
    struct { int major, minor; const char* glsl; } tries[] = { {4, 3, "#version 150"},
                                                              {3, 0, "#version 130"} };
    const int gl_profile = SDL_GL_CONTEXT_PROFILE_CORE;
    const int gl_flags = 0;
#endif

    //MSAA works on the window, not on the FBO's. So not turning on MSAA here.
    SDL_WindowFlags window_flags =
        (SDL_WindowFlags)(SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Window* window = nullptr;
    SDL_GLContext gl_context = nullptr;
    const char* glsl_version = nullptr;

    // SDL keeps the failed attempt's pixel format on the window, so recreate the window each try.
    for (int i = 0; i < (int)(sizeof(tries) / sizeof(tries[0])) && !gl_context; i++) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, gl_flags);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, gl_profile);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, tries[i].major);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, tries[i].minor);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

        window = SDL_CreateWindow("Dear ImGui SDL2+OpenGL3 example", SDL_WINDOWPOS_CENTERED,
                                  SDL_WINDOWPOS_CENTERED, 1280, 720, window_flags);
        if (window) {
            gl_context = SDL_GL_CreateContext(window);
            if (gl_context) { glsl_version = tries[i].glsl; break; }
            SDL_DestroyWindow(window);
            window = nullptr;
        }
        printf("GL %d.%d context unavailable (%s)\n", tries[i].major, tries[i].minor, SDL_GetError());
    }
    if (!gl_context) {
        printf("Error: could not create an OpenGL context: %s\n", SDL_GetError());
        return -1;
    }

    SDL_GL_MakeCurrent(window, gl_context);
    SDL_GL_SetSwapInterval(1); // Enable vsync (disable for fps testing)

    // Log the GPU we landed on: distinguishes "driver too old" from "Windows ran us on the iGPU".
    GLint glMajor = 0, glMinor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &glMajor);
    glGetIntegerv(GL_MINOR_VERSION, &glMinor);
    printf("OpenGL %d.%d | %s | %s\n", glMajor, glMinor,
           glGetString(GL_RENDERER) ? (const char*)glGetString(GL_RENDERER) : "(unknown renderer)",
           glGetString(GL_VERSION) ? (const char*)glGetString(GL_VERSION) : "(unknown version)");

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

    // GPU rendering configuration (set to true to enable GPU-accelerated rendering)
    bool useGPURendering = true;  // Enable GPU rendering
    GPURenderer gpuRenderer;

    bool nodeSetup = false;
    bool nodesDirty = true;
    // Main loop with event-driven rendering
    bool done = false;
    bool needsRender = true;  // Force initial render
    bool isInteracting = false;  // Track if user is actively interacting
    std::vector<float> extent;
    // 3 GB, not 2: the margin is what keeps Windows from killing the process outright (it does not fail
    // the allocation first), and 2 GB proved too thin once the tile set reached this scale.
    static const float SAFETY_MARGIN_GB = 3.0f;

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

            // Step 1: Create data model (simulated backend)
            dataModel = new GraphData::DataModel();
            switch (g_config.dataset) {
            case Dataset_Hierarchy:
                dataModel->CreateTestHierarchy();  // Simple test: 3 roots + 4 children
                break;
            case Dataset_WideHierarchy:
                dataModel->CreateLargeWideTestHierarchy();  // Wide test: ~1000 nodes, 10-15 per layer
                break;
            case Dataset_Grid:
                dataModel->CreateNodesGrid(g_config.gridNodeCount);
                break;
            case Dataset_LargeHierarchy:
            default:
                dataModel->CreateLargeTestHierarchy();  // Larger test: 900 nodes, CNN+Transformer+FPN
                break;
            }

            // Step 2: Create layout engine and compute positions
            layoutEngine = new LayoutEngine();
            layoutEngine->SetGridParameters(
                150.0f,  // nodeWidth (base width before dynamic calculation)
                50.0f,   // nodeHeight
                50.0f,   // horizontalSpacing (used for layerSpacing = 2x)
                50.0f    // verticalSpacing (gap between nodes in same layer)
            );
            if (g_config.dataset == Dataset_Grid) {
                // Grid rows auto-size to a roughly square world from the node count
                int perRow = (int)ceilf(sqrtf((float)g_config.gridNodeCount));
                layoutEngine->SetNodesPerRow(perRow);
                printf("Grid layout: %d nodes, %d per row\n", g_config.gridNodeCount, perRow);
                layoutEngine->ComputeLayout(*dataModel);         // Grid layout (simple, fast)
            }
            else {
                layoutEngine->ComputeLayoutLayered(*dataModel);  // Layered layout (hierarchical, reduces crossings)
            }
            layoutEngine->SetEdgeRenderMode(g_config.edgeRenderMode);

            // Step 3: Set Architecture pointers
            graphView.SetDataModel(dataModel);
            graphView.SetLayoutengine(layoutEngine);

            // Step 3.5: Initialize GPU rendering if enabled
            // useGPURendering first: short-circuits so --gpu off skips shader compilation entirely
            // instead of compiling everything and then discarding it.
            if (useGPURendering && gpuRenderer.Initialize()) {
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
                printf(useGPURendering ? "GPU rendering unavailable, using CPU path\n"
                                       : "GPU rendering disabled (--gpu off), using CPU path\n");
            }

            // Step 4: Get world bounds from layout engine
            ImRect worldBounds = layoutEngine->GetWorldBounds();
            width = (int)worldBounds.GetWidth();
            height = (int)worldBounds.GetHeight();

            // Heap the graph's own structures occupy, reserved before tiles are priced. Read from the
            // built model rather than predicted, so it's exact for every dataset and not just the grid.
            // ~1448 B/node for the node view cache plus spatial buckets. The edge term is a conservative
            // upper bound: a CachedEdge is 120 B (dominated by GPUConnectionData's fixed 8-point control
            // array) plus its edgeIndexByNode_ entry, so 341 over-reserves. Erring high here costs tiles
            // but keeps the estimate on the safe side of the RAM ceiling.
            float graphHeapGB = (float)(((double)dataModel->GetNodes().size() * 1448.0
                                       + (double)dataModel->GetConnections().size() * 341.0) / 1073741824.0);

            // Saftey check: Warn if layout will exceed memory (non-blocking) - Actual enforcement happens at runtime in GetTile()
            int estimatedMaxTiles = CheckTileSafety(width, height, "initial setup", SAFETY_MARGIN_GB,
                                                   graphHeapGB);

            // Apply the computed budget. This used to be dropped on the floor, leaving MAX_CACHED_TILES at
            // its hardcoded default of 100 tiles (~12.5 GB) regardless of how much RAM was free - so
            // layouts needing more than 100 tiles silently stopped rendering with RAM to spare.
            // EnforceMemoryLimits() can still lower this at runtime under real memory pressure.
            if (estimatedMaxTiles > 0) {
                TileCache::MAX_CACHED_TILES = estimatedMaxTiles;
                printf("Tile cache limit: %d tiles (%.1f GB max)\n",
                       TileCache::MAX_CACHED_TILES, TileCache::MAX_CACHED_TILES * TileCache::TileSizeGB());
            }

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
#ifndef NDEBUG
            printf("Window size: %dx%d, World size: %dx%d\n", window_width, window_height, width, height);
            printf("World size from LayoutEngine: %dx%d\n", width, height);
            printf("LayoutEngine bounds: Min(%.1f, %.1f) Max(%.1f, %.1f)\n",
                   worldBounds.Min.x, worldBounds.Min.y, worldBounds.Max.x, worldBounds.Max.y);
            printf("Initial camera zoom: %.2f\n", cameraZoom);
#endif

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

#ifndef NDEBUG
        // Debug: Print visible tiles and camera state during interaction
        static int lastVisibleCount = -1;
        static float lastZoom = -1.0f;
        if ((int)visibleTiles.size() != lastVisibleCount || fabs(cameraZoom - lastZoom) > 0.01f) {
            printf("Visible tiles: %d, Zoom: %.2f, CameraOffset: (%.0f, %.0f)\n",
                   (int)visibleTiles.size(), cameraZoom, cameraOffset.x, cameraOffset.y);
            lastVisibleCount = (int)visibleTiles.size();
            lastZoom = cameraZoom;
        }
#endif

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
            // Pre-linearize the tile clear color to match the linearized node/edge colors (RGB565 tiles
            // store linear, so nodes would darken against a still-bright background otherwise).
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
            printf("[PROFILE] Dirty-tile loop: %lld ms total | %d tiles | RenderToTile sum: %lld ms | overhead (alloc/ImGui/FBO): %lld ms\n",
                   profLoopMs, profTilesRendered, profRenderToTileUs / 1000,
                   profLoopMs - (profRenderToTileUs / 1000));

            printf("Rendered %d dirty tiles (%d total allocated)\n",
                   (int)visibleTiles.size(), tileCache.GetAllocatedTileCount());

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
                // A shift-clicked EXPANDABLE parent node takes precedence over collapsing a subgraph
                // boundary it happens to sit inside. Without this, clicking a collapsed parent that
                // overlaps an expanded subgraph's boundary would collapse that subgraph instead of
                // expanding the parent you actually clicked. Only fall through to boundary-collapse
                // when the click did NOT land on an expandable node.
                ImGui::NodeView* shiftHitNode =
                    ImGui::GetIO().KeyShift ? graphView.GetNodeAt(mouseWorld) : nullptr;
                bool shiftClickedExpandable = shiftHitNode && shiftHitNode->isExpandable;

                // First check if Shift+clicked on subgraph boundary (to collapse)
                int expandedSubgraphId = graphView.GetExpandedSubgraphAt(mouseWorld);

                if (expandedSubgraphId != -1 && ImGui::GetIO().KeyShift && !shiftClickedExpandable) {
                    // Clicked on subgraph boundary - collapse it
                    
                    //TODO AUSTIN: Don't take snapshot of all nodes (up to 200k!) into oldPositions. Just store the nodes that have collpased, pluse the reappearing parent node. These are the nodes that matter for Getchangedreigons
                    std::map<int, ImVec2> oldPositions = layoutEngine->nodePositions_; //Capture old layout state
                    layoutEngine->CollapseNode(expandedSubgraphId); //Collapse the subgraph

                    //Recompute layout
                    //layoutEngine->ComputeLayout(*dataModel);
                    layoutEngine->ComputeLayoutLayered(*dataModel);

                    //Update world bounds and minZoom
                    ImRect worldBounds = layoutEngine->GetWorldBounds();
                    width = (int)worldBounds.GetWidth();
                    height = (int)worldBounds.GetHeight();

                    // Recalculate minZoom after re-layout
                    // Using nodeEditorSize (previous frame) instead of GetContentRegionAvail() b/c isn't valid yet during click handler
                    RecalculateMinZoom(minZoom, cameraZoom, nodeEditorSize, width, height);

                    //Find which regions changed (nodes + edges), then mark changed tiles dirty
                    std::vector<ImRect> changedRegions = layoutEngine->GetChangedRegions(oldPositions, dataModel->GetConnections());
                    for (const ImRect& region : changedRegions) {
                        tileCache.MarkDirty(region);
                    }

                    // Selectively clear cache: only remove collapsed parent and its children
                    const GraphData::Node* collapsedNode = dataModel->GetNode(expandedSubgraphId);
                    if (collapsedNode) {
                        // Remove all children from cache
                        for (int childId : collapsedNode->childNodeIds) {
                            auto it = graphView.nodeViewCache_.find(childId);
                            if (it != graphView.nodeViewCache_.end()) {
                                delete it->second;
                                graphView.nodeViewCache_.erase(it);
                            }
                        }
                    }
                    // Note: collapsed parent node will be recreated when it becomes active again
                    graphView.connectionCacheValid_ = false;
                    graphView.activeNodesCacheValid_ = false;
                    graphView.edgeCacheValid_ = false;
                    graphView.InvalidateNodeViews();

                    //Trigger re-render
                    nodesDirty = true;
                    needsRender = true;
                }
                else {
                    // Not on subgraph boundary, check if clicked on a node
                    ImGui::NodeView* clickedNode = graphView.GetNodeAt(mouseWorld);

                    if (clickedNode) {
                        // Check if this is an expandable node and Shift is pressed
                        if (clickedNode->isExpandable && ImGui::GetIO().KeyShift) {

                            //TODO AUSTIN: Don't take snapshot of all nodes (up to 200k!) into oldPositions. Just store the nodes that have expanded, pluse the disappearing parent node. These are the nodes that matter for Getchangedreigons
                            //Capture old layout state for dirty region detection
                            std::map<int, ImVec2> oldPositions = layoutEngine->nodePositions_;

                            //Toggle expand state in LayoutEngine
                            layoutEngine->ToggleExpand(clickedNode->nodeId);

                            //Recompute layout with new hierarchy state
                            //layoutEngine->ComputeLayout(*dataModel);
                            layoutEngine->ComputeLayoutLayered(*dataModel);

                            //Update world bounds and minZoom
                            ImRect worldBounds = layoutEngine->GetWorldBounds();
                            width = (int)worldBounds.GetWidth();
                            height = (int)worldBounds.GetHeight();

                            // Recalculate minZoom after re-layout
                            // Using nodeEditorSize (previous frame) instead of GetContentRegionAvail() b/c isn't valid yet during click handler
                            RecalculateMinZoom(minZoom, cameraZoom, nodeEditorSize, width, height);

                            //Find which regions changed (nodes + edges), mark them dirty
                            std::vector<ImRect> changedRegions = layoutEngine->GetChangedRegions(oldPositions, dataModel->GetConnections());
                            for (const ImRect& region : changedRegions) {
                                tileCache.MarkDirty(region);
                            }

                            // Selectively clear cache: only remove expanded parent (it's being replaced by children)
                            auto it = graphView.nodeViewCache_.find(clickedNode->nodeId);
                            if (it != graphView.nodeViewCache_.end()) {
                                delete it->second;
                                graphView.nodeViewCache_.erase(it);
                            }
                            // Note: children will be created fresh when GetNodeView is called for them
                            graphView.connectionCacheValid_ = false;
                            graphView.activeNodesCacheValid_ = false;
                            graphView.edgeCacheValid_ = false;
                            graphView.InvalidateNodeViews();

                            //Trigger re-render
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

                // Track old positions of selected nodes before dragging
                std::map<int, ImVec2> oldPositions;
                for (const auto& pair : graphView.nodeViewCache_) {
                    if (pair.second->state_ & ImGui::NodeStateFlag_Selected) {
                        oldPositions[pair.first] = layoutEngine->GetNodePosition(pair.first);
                    }
                }

                graphView.DragSelectedNodes(mouseDelta);

                // Update only the moved nodes' cached edges so their endpoints follow the drag without
                // re-resolving the whole graph.
                {
                    std::vector<int> movedIds;
                    movedIds.reserve(oldPositions.size());
                    for (const auto& [id, oldPos] : oldPositions) movedIds.push_back(id);
                    graphView.RefreshEdgesForNodes(movedIds);
                    graphView.MarkBucketOverride(movedIds);  // bucket entries now point at the pre-drag tile
                }

                // Mark tiles dirty that contain moved nodes + their edges (not all visible tiles!)
                std::vector<ImRect> changedRegions = layoutEngine->GetChangedRegions(oldPositions, dataModel->GetConnections());
                for (const ImRect& region : changedRegions) {
                    tileCache.MarkDirty(region);
                }

                nodesDirty = true;
                isInteracting = true;  // Dragging nodes
                needsRender = true;
            }

            // Drag finished: re-bucket from final positions so overrides don't accumulate.
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && graphView.HasBucketOverrides()) {
                graphView.InvalidateSpatialBuckets();
                nodesDirty = true;
                needsRender = true;
            }
        }

        // Reset needsRender flag after this frame (unless still interacting)
        if (!isInteracting && !nodesDirty) {
            needsRender = false;
        }

        ImGui::End();

        ImGui::Begin("FPS Counter");
        ImGui::Text("FPS: %.1f", ImGui::GetIO().Framerate);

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
