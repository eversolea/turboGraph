# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

This is an **AI Model Analyzers GUI** - a high-performance node graph visualization application built with Dear ImGui, SDL2, and OpenGL3. The project successfully renders **200,000+ nodes** with interactive pan/zoom using tiled FBO rendering.

**Key Achievement**: Unlimited world size with efficient tile-based rendering - can handle hundreds of thousands of nodes without GPU texture size limits.

## Performance Optimization Strategy

### Current Optimization: Tiled FBO Rendering ✅ IMPLEMENTED

The application uses **tile-based deferred rendering** to eliminate GPU texture size limits:

1. **Tile Rendering**: Nodes are rendered into 8192×8192 tile FBOs (world divided into grid)
2. **Viewport Culling**: Only nodes within each tile's bounds are rendered (dramatic performance gain)
3. **Direct Compositing**: Tiles are composited directly to screen with camera transform (no giant display FBO)
4. **LRU Caching**: Tile cache with LRU (Least-Recently-Used) eviction protects visible tiles from removal
5. **Event-Driven Rendering**: 30 FPS idle, 60 FPS during interaction (massive GPU savings)

**Performance Impact**:
- **200k nodes**: Renders smoothly with pan/zoom
- **Idle GPU**: ~45% (compositing cached tiles at 30 FPS)
- **Interaction GPU**: ~90% (smooth 60 FPS during pan/zoom)
- **RAM**: ~6-7GB for visible tiles (25 tile limit, 268MB each)
- **No size limits**: World size unlimited (previously capped at 16384×16384)

### Key Architecture Components

**Tile System (TileCache.h/cpp)**:
- Tile size: 8192×8192 pixels
- Max cached: 25 tiles (~6.7GB)
- LRU eviction with visible tile protection
- Sparse allocation (only creates tiles containing nodes)

**Camera System (main.cpp)**:
- Zoom range: 1.0x (entire world) to 10.0x (zoomed in)
- Pan/zoom via right-drag and mouse wheel
- Camera changes don't mark tiles dirty (tiles stay cached!)

**Rendering Pipeline**:
1. **Tile Rendering** (when dirty): Render nodes→tile FBOs with culling
2. **Compositing** (every frame): Blit cached tiles to screen with camera transform
3. **UI Overlay** (every frame): FPS counter and statistics

## Architecture

### Main Entry Point: main.cpp

**Two-stage rendering:**

```cpp
// Stage 1: Render dirty tiles (expensive, only when needed)
if (nodesDirty) {
    for (Tile* tile : visibleTiles) {
        if (!tile->isDirty) continue;
        
        // Bind tile FBO and render using context-specific interface
        glBindFramebuffer(GL_FRAMEBUFFER, tile->fbo);
        graphView.RenderToTile(tile);
        
        tile->isDirty = false;
    }
}

// Stage 2: Composite tiles to screen (cheap, every frame)
for (Tile* tile : visibleTiles) {
    // Apply camera transform
    ImVec2 screenPos = (tile->worldBounds - cameraOffset) * cameraZoom + windowPos;
    drawList->AddImage(tile->texture, screenPos, ...);
}
```

### Node Graph System: nodes.h/cpp

**Rendering Context Functions** (nodes.cpp:279-319):

The codebase provides three context-specific rendering functions:

```cpp
// 1. RenderToTile() - Offscreen FBO rendering (CURRENTLY USED)
void RenderToTile(Tile* tile) {
    pos_ = (0, 0);                          // FBO origin
    world_shift_ = -tile->worldBounds.Min;  // Tile-relative shift
    scale_ = 1.0f;                          // Fixed 1:1 pixel mapping
    culling_rect_ = tile->worldBounds;      // Cull to tile bounds
    ProcessNodes();
    ProcessContextMenu();
}

// 2. RenderInteractive() - Direct screen rendering (NOT CURRENTLY USED)
void RenderInteractive(ImVec2 windowPos, ImVec2 cameraOffset, float cameraZoom) {
    pos_ = windowPos;                       // Screen window position
    world_shift_ = -cameraOffset;           // Camera pan
    scale_ = cameraZoom;                    // Camera zoom (1.0-10.0)
    culling_rect_ = ImRect();               // No culling
    ProcessNodes();
    ProcessContextMenu();
}

// 3. RenderMinimap() - Minimap rendering (PLACEHOLDER)
void RenderMinimap(ImRect minimapArea, ImVec2 worldSize) {
    pos_ = minimapArea.Min;                          // Minimap position
    world_shift_ = ImVec2(0, 0);                     // Show from origin
    scale_ = minimapArea.GetWidth() / worldSize.x;   // Fit world to minimap
    culling_rect_ = ImRect();                        // Show everything
    ProcessNodes();
}
```

**Why RenderInteractive() exists but isn't used:**
- Available as fallback for small node graphs (<1000 nodes)
- Could be faster than compositing when highly zoomed in
- Useful for debug/comparison mode
- Cleaner architecture than passing flags to a single Render() function

**Rendering Transform**:
```cpp
screen_pos = (world_pos * scale_) + pos_ + world_shift_
//Where screen_pos is node_rect, this is done in first lines of DrawNode(..)
```

Where:
- `world_pos`: Node position in world space
- `scale_`: Zoom level (1.0 for tiles, cameraZoom for interactive)
- `pos_`: Output position (0,0 for tiles, windowPos for interactive)
- `world_shift_`: Pan offset (tile-relative for tiles, -cameraOffset for interactive)

**Viewport Culling** (nodes.cpp:692-740):
```cpp
if (use_culling && !culling_rect_.Overlaps(node->area_node_))
    continue;  // Skip nodes outside tile bounds
```

This is critical for performance - without culling, every tile would render all 200k nodes!

### TileCache System: TileCache.h/cpp

**Tile Structure**:
```cpp
struct Tile {
    GLuint fbo, texture;        // OpenGL resources
    ImRect worldBounds;         // Position in world space
    bool isDirty;               // Needs re-rendering
    bool isAllocated;           // GL resources allocated
    bool isVisible_;            // Currently visible (protected from eviction)
    float lastAccessTime;       // For LRU eviction
};
```

**Key Functions**:
- `GetVisibleTiles()`: Calculates which tiles are in viewport based on camera
- `GetTile(x, y)`: Lazy allocation - creates tile only when accessed
- `EvictLRU()`: Frees oldest non-visible tiles when over memory limit
- `MarkDirty()`: Marks tiles intersecting a world rect as needing re-render

## Key Implementation Details

### UV Coordinate Flipping

**FBO textures are upside-down** (OpenGL origin bottom-left, ImGui origin top-left). We flip during compositing:

```cpp
// When compositing tiles to screen
ImVec2 uv0 = ImVec2(0.0f, 1.0f);  // Top-left in ImGui = bottom-left in OpenGL
ImVec2 uv1 = ImVec2(1.0f, 0.0f);  // Bottom-right in ImGui = top-right in OpenGL
```

### Tile Dirty Flag Management

**Tiles become dirty when:**
1. First created (constructor sets `isDirty = true`)
2. User drags nodes with left mouse button (not just clicks!)
3. Nodes are edited/moved

**Tiles DO NOT become dirty when:**
- Camera pans/zooms (tiles are pre-rendered and cached!)
- Mouse hovers or clicks without dragging
- Window resizes

This is critical - marking all tiles dirty on camera change would defeat the caching system.

### Event-Driven Rendering

**Idle mode** (no interaction):
- `SDL_WaitEventTimeout(&event, 10)` - waits up to 100ms (10 FPS)
- Composites cached tiles at 30 FPS
- GPU: ~30% (texture blits only, no tile re-rendering - at 200k nodes 5 edges)

**Interaction mode** (pan/zoom/drag/etc.):
- `SDL_PollEvent(&event)` - polls continuously for 60 FPS for smoother mouse tracking
- Re-renders tiles if dirty
- GPU: ~90% (full rendering pipeline - at 200k nodes 5 edges)

### Memory Management

**Tile memory calculation**:
- Each tile: 8192×8192 × 4 bytes (RGBA) = **268 MB**
- Max 25 cached tiles if not visible: 25 × 268 MB = **6.7 GB**
- Visible tiles protected from eviction
- LRU eviction frees oldest non-visible tiles

**Example with 200k nodes**:
- World size: ~90,000 × 44,700 units
- Total tiles: 11 × 6 = **66 tiles**
- When zoomed out: all 66 visible = **17.7 GB**
- When zoomed in, keeps 25 newest, evicts rest that aren't visible→ **6.7 GB actual usage**

## Project Structure

```
applications.analyzers.aimodel.gui/
├── CMakeLists.txt           # Build configuration with ImDrawIdx patch
├── main.cpp                 # Main entry: tile rendering + event loop + camera
├── TileCache.h/cpp          # Tile management: allocation, LRU, visibility
├── nodes.h                  # Node graph interface + constants
├── nodes.cpp                # Node rendering with viewport culling
├── imgui/                   # Dear ImGui library (git submodule)
│   ├── imgui.cpp/.h         # Core ImGui
│   ├── imconfig.h           # Modified: ImDrawIdx = unsigned int (>65k verts)
│   └── backends/            # SDL2 + OpenGL3 backends
├── sdl2/                    # SDL2 library (Windows x64)
```

## Performance Benchmarks

### Current Performance (200k nodes)

**World size**: 89,400 × 44,700 units (66 tiles total)

**Idle (zoomed out, no interaction)**:
- FPS: 10 (event-driven)
- GPU: ~30%
- RAM: ~17 GB
- Tiles rendered: 0 (all cached)

**Panning/Zooming (zoomed out, no node editing)**:
- FPS: 36 (event-driven)
- GPU: ~90%
- RAM: ~17 GB
- Tiles rendered: 0 (66 cached tiles just scaled/repositioned)

**Panning/Zooming (zoomed in, no editing)**:
- FPS: 45 (event-driven)
- GPU: ~90%
- RAM: ~17 GB
- Tiles rendered: 0 (25 cached tiles just scaled/repositioned)


**Node editing (left click)**:
- FPS: 0 initially (re-rendering visible tiles)
- Then: 60 FPS with cached tiles
- Tiles rendered: ~3-10 depending on zoom level

### Scalability

The system can theoretically handle unlimited nodes:
- **GPU limit**: Removed (no giant FBO, only 8192×8192 tiles)
- **RAM limit**: Configurable via `MAX_CACHED_TILES`
- **Performance**: Scales with viewport size, not node count
- **Tested**: 200,000 nodes working smoothly

## Build System

### Configuration (Windows)

```bash
cmake -G "Visual Studio 17 2022" -A x64 -B build
```

### Building

```bash
cmake --build build --config Release
cmake --build build --config Debug
```

### Running

```bash
./build/Release/MyImGuiProject.exe
```

### CMakeLists.txt Notes

- **ImDrawIdx Modification**: Patches `imconfig.h` to use `unsigned int` (supports >65k vertices)
- Required for 200k nodes rendering

### Adding Backend Updates

For future features like edge highlighting based on backend signals:

```cpp
// In your backend signal handler
void OnBackendSignal() {
    // Update edge state
    for (auto& edge : edges) {
        edge.highlighted = GetBackendState(edge);
    }
    
    // Mark affected tiles dirty
    ImRect changedRegion = CalculateAffectedRegion();
    tileCache.MarkDirty(changedRegion);
    
    nodesDirty = true;  // Trigger render next frame
}
```

The event-driven system will wake up and render the changes within 33ms.

## Resolved Issues ✅

1. **UV Coordinate Flipping** ✅
   - Fixed by only flipping once during compositing (not twice)
   
2. **Tile Artifacts** ✅
   - Fixed by setting `pos_=(0,0)` and `disable_input_=true` during tile rendering
   - `UpdateCanvasGeometry()` was overwriting tile transform state
   
3. **Viewport Culling** ✅
   - Implemented `culling_rect_` in nodes.cpp
   - Each tile only renders nodes within its bounds
   - Critical for performance with 200k nodes
   
4. **GPU Texture Size Limits** ✅
   - Eliminated display FBO (was 13937×7243, exceeded 16384 limit)
   - Now composite tiles directly to screen
   
5. **Memory Exhaustion** ✅
   - Implemented proper LRU eviction
   - Protected visible tiles from eviction
   - Reduced from 242 tiles (16GB) to 25 tiles (6.7GB)
   
6. **100% GPU When Idle** ✅
   - Reduced from 60 FPS to 30 FPS when idle
   - Tiles don't re-render on camera changes
   - GPU dropped from 90% to ~45% when idle

## Known Issues

1. **Tile Rendering Freeze on Click** (Workaround: Only mark dirty on drag, not click)
   - Clicking marks all visible tiles dirty
   - With 66 tiles visible: 10 second freeze to re-render all
   - Current: Commented out click handler, only drag marks dirty
   - Future: Progressive tile rendering over multiple frames

2. **Edge Rendering Across Tile Boundaries**
   - Edges connecting nodes in different tiles may not render correctly
   - Each tile renders in isolation, doesn't know about neighboring tiles
   - Future: Render edges in separate pass or expand tile culling bounds

## Future Enhancements

### High Priority

1. **Progressive Tile Rendering**
   - Render dirty tiles over multiple frames instead of all at once
   - Prevents 10-second freeze when clicking with 66 tiles visible
   - Use a queue: render 1-2 tiles per frame at 60 FPS

2. **Cross-Tile Edge Rendering**
   - Currently edges only render within single tiles
   - Solution: Render edges in separate pass or expand tile culling margin

3. **Node Editing Integration**
   - Currently left-drag marks tiles dirty (works)
   - Add proper node selection, multi-select, delete
   - Integrate with nodes.cpp state machine

### Medium Priority

4. **Adaptive Tile Size**
   - Use larger tiles when zoomed out (fewer composites)
   - Use smaller tiles when zoomed in (less re-render cost)

5. **Background Tile Rendering**
   - Render tiles on background thread
   - Upload to GPU when complete
   - Requires thread-safe ImGui context

6. **Statistics Dashboard**
   - Show tile count, cache hit rate, GPU usage
   - Visualize which tiles are dirty/visible/evicted

### Low Priority

7. **Serialization**
   - Save/load node graphs
   - Include tile cache hints for faster initial load

8. **Node LOD**
   - Simplified rendering when zoomed out
   - Full detail only when zoomed in

## Debug Tips

### Check Tile State

Add printf in main.cpp after tile rendering:
```cpp
printf("Visible: %d, Allocated: %d, Dirty: %d\n", 
       visibleTiles.size(), 
       tileCache.GetAllocatedTileCount(),
       dirtyCount);
```

### Check Camera Transform

Add printf in camera handling:
```cpp
printf("Camera: offset=(%.0f,%.0f) zoom=%.2f\n", 
       cameraOffset.x, cameraOffset.y, cameraZoom);
```

### Visualize Tile Boundaries

In tile compositing loop, add colored borders:
```cpp
drawList->AddRect(tileScreenMin, tileScreenMax, ImColor(255, 0, 0, 128), 0.0f, 0, 2.0f);
```

## Code Conventions

- **Tile state**: Always save/restore `pos_`, `world_shift_`, `scale_`, `culling_rect_`, `disable_input_`
- **UV flipping**: Only flip once, during compositing (not in display)
- **Dirty flags**: Document what triggers them (and what doesn't!)
- **Memory**: Monitor tile allocation count, ensure eviction works
- **Performance**: Test with 200k nodes to catch regressions

## Dependencies

- **Dear ImGui**: Latest (git submodule)
  - `ImDrawIdx` configured as `unsigned int`
  - Backends: SDL2 + OpenGL3
  
- **SDL2**: Windows x64 libraries
  - Event handling via `SDL_WaitEventTimeout()` for efficiency
  
- **OpenGL 3.0+**: Core profile
  - FBO extension for tile rendering
  - Texture size: 8192×8192 per tile

## Important Files

### Core Rendering
- **main.cpp:304-376** - Tile rendering loop with culling setup
- **main.cpp:400-434** - Tile compositing with camera transform
- **main.cpp:520-540** - Event-driven rendering loop

### Tile Management  
- **TileCache.cpp:129-162** - Visible tile calculation
- **TileCache.cpp:164-193** - LRU eviction with visible protection
- **TileCache.h:25-26** - Tile size and cache limit constants

### Node Rendering
- **nodes.cpp:279-290** - RenderToTile() context setup (currently used)
- **nodes.cpp:292-307** - RenderInteractive() context setup (available but unused)
- **nodes.cpp:309-319** - RenderMinimap() context setup (placeholder)
- **nodes.cpp:688-740** - Node rendering with viewport culling
- **nodes.cpp:91-144** - UpdateCanvasGeometry (disabled during tile rendering)
- **nodes.h:321-355** - DrawNode transform logic

## Working with Claude Code

**To optimize further:**
- "Implement progressive tile rendering to eliminate freeze on click"
- "Fix edge rendering across tile boundaries"
- "Add adaptive tile size based on zoom level"

**To add features:**
- "Integrate backend edge highlighting signals"
- "Add node selection and multi-select"
- "Implement save/load for node graphs"

**To debug:**
- "Why are tiles being marked dirty when they shouldn't be?"
- "Profile the tile rendering to find bottlenecks"
- "Visualize tile boundaries to debug culling"

This codebase now successfully renders 200,000+ nodes with 5 edges each, using efficient tile-based rendering. The main architectural challenges (GPU limits, memory management, performance) are solved. Future work focuses on usability (progressive rendering, edge highlighting) rather than core performance.
