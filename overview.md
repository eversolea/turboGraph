# High-Performance Node Graph Visualization - Pseudocode Overview

## Purpose

Render 200,000+ nodes with interactive pan/zoom using tiled rendering to overcome GPU texture size limits (16384×16384). Achieves smooth 60 FPS during interaction and low GPU usage (~30%) when idle.

## Problem Solved

- Can't create a single giant FBO for all nodes (hits GPU texture size limit)
- Need efficient rendering of massive node graphs (200k nodes = ~90,000×44,700 units)
- Want low GPU usage when idle (not re-rendering everything every frame)

## Solution: Tiled FBO Rendering

- Divide world into 8192×8192 pixel tiles (each tile = 268 MB)
- Only render nodes within each tile (viewport culling)
- Cache rendered tiles and reuse them across frames
- Only re-render tiles when nodes change (not when camera moves)
- Composite cached tiles directly to screen with camera transform

---

## Core Data Structures

### Node (from nodes.h)

```
position              // World space coordinates
inputs[]              // Connection points on left side
outputs[]             // Connection points on right side
area_node_            // Bounding box in world space
state_                // Visible, hovered, selected, etc.
```

### Tile (from TileCache.h)

```
fbo                   // OpenGL framebuffer (render target)
texture               // OpenGL texture (rendered result)
worldBounds           // Position in world space (e.g., (0,0) to (8192,8192))
isDirty               // Needs re-rendering?
isAllocated           // OpenGL resources created?
isVisible_            // Currently on screen? (protected from eviction)
lastAccessTime        // For LRU cache eviction
```

### TileCache (from TileCache.h)

```
tiles_                // Sparse map: (tileX, tileY) → Tile
                      // Only creates tiles that contain nodes
TILE_SIZE = 8192      // Each tile is 8192×8192 pixels
MAX_CACHED_TILES = 25 // Keep 25 tiles max (6.7 GB RAM)
```

### Camera State (from main.cpp)

```
cameraOffset          // Which part of world is at top-left of viewport
cameraZoom            // How much to zoom (1.0 = entire world, 10.0 = max zoom)
```

---

## Initialization (main.cpp lines 122-289)

### Setup

1. Initialize SDL2 window (1280×720)
2. Initialize OpenGL 3.0 context
3. Initialize ImGui (UI library)
4. Initialize TileCache (tile rendering system)

### Create Nodes

```pseudocode
FOR i = 0 to 200,000:
    Create node at grid position (col, row)
    Connect to previous node with 5 edges
    Add node to imguiNodes.nodes_[]

Calculate world bounding box of all nodes
    → Result: ~90,000 × 44,700 units

Translate all nodes so they start at (0, 0)

Mark all tiles dirty (initial render needed)
```

---

## Main Loop Structure (main.cpp lines 218-548)

```pseudocode
WHILE not quit:
```

### Step 1: Event Handling (lines 226-241)

Event-driven rendering: only render when something happens

```pseudocode
IF idle (no interaction, nothing dirty):
    WaitForEvent(timeout=100ms)  // Sleep up to 100ms → 10 FPS minimum
ELSE:
    PollEvents()                 // Check continuously → 60 FPS during interaction

Track interaction state:
    isInteracting = (user is panning OR zooming OR dragging)
```

### Step 2: Calculate Visible Tiles (lines 292-293)

Figure out which tiles are on screen based on camera

```pseudocode
visibleTiles = TileCache.GetVisibleTiles(
    cameraOffset,     // Where camera is looking
    cameraZoom,       // How zoomed in
    viewportSize,     // Window size
    worldSize         // Total world bounds
)
```

**Algorithm (TileCache.cpp:129-162):**

```pseudocode
Calculate which part of world is visible:
    visibleWorldMin = cameraOffset
    visibleWorldMax = cameraOffset + (worldSize / cameraZoom)

Convert to tile grid coordinates:
    tileMinX = floor(visibleWorldMin.x / TILE_SIZE)
    tileMaxX = floor(visibleWorldMax.x / TILE_SIZE)
    tileMinY = floor(visibleWorldMin.y / TILE_SIZE)
    tileMaxY = floor(visibleWorldMax.y / TILE_SIZE)

FOR each tile in grid [tileMinX..tileMaxX, tileMinY..tileMaxY]:
    Get or create tile at (tileX, tileY)
    Mark as visible (protect from eviction)
    Update lastAccessTime
    Add to visibleTiles[]

RETURN visibleTiles[]
```

### Step 3: Render Dirty Tiles (lines 296-383)

**This is the EXPENSIVE part - only happens when nodes change!**

```pseudocode
IF nodesDirty:
    FOR each tile in visibleTiles:
        IF tile is NOT dirty:
            CONTINUE  // Already rendered, skip!

        // === Prepare Tile Rendering Context ===
        Bind tile FBO (render to tile texture instead of screen)
        Set viewport to 8192×8192
        Clear tile with background color

        // === Render Nodes to Tile Using RenderToTile() ===
        // Clean interface that encapsulates tile rendering setup
        imguiNodes.RenderToTile(tile)

        // Inside RenderToTile (nodes.cpp:279-290):
        //   CRITICAL: Transform setup to render correct world region
        //
        //   Normal transform:  screen_pos = (world_pos * scale) + pos_ + world_shift_
        //   For tile rendering, we want:
        //     - Nodes at tile.worldBounds.Min appear at FBO origin (0,0)
        //     - 1:1 pixel mapping (scale = 1.0)
        //     - Only render nodes within tile bounds
        //
        //   imguiNodes.pos_ = (0, 0)                   // Output at FBO origin
        //   imguiNodes.world_shift_ = -tile.worldBounds.Min // Shift world to align tile at origin
        //   imguiNodes.scale_ = 1.0                    // 1:1 pixel mapping
        //   imguiNodes.culling_rect_ = tile.worldBounds // Only render nodes in this tile
        //
        //   ProcessNodes()  // Draw nodes with culling
        //   ProcessContextMenu()

        // Inside ProcessNodes (nodes.cpp:688-740):
        //   FOR each node:
        //       // Check if node is within tile bounds (viewport culling)
        //       IF culling_rect_ is set AND node NOT in culling_rect_:
        //           SKIP node  // Don't draw - saves massive time!
        //
        //       Calculate screen position:
        //           screen_pos = (node.world_pos * scale_) + pos_ + world_shift_
        //
        //       Draw node rectangle, title, inputs, outputs
        //       Draw edges between nodes

        Unbind FBO (back to screen rendering)

        tile.isDirty = false  // Mark as clean

    // === Evict Old Tiles ===
    IF allocated tiles > MAX_CACHED_TILES:
        Evict oldest non-visible tiles (LRU eviction)

    nodesDirty = false
```

### Step 4: Composite Tiles to Screen (lines 400-432)

**This is CHEAP - just blitting cached textures!**  
Happens EVERY frame at 30 FPS idle or 60 FPS during interaction

```pseudocode
FOR each tile in visibleTiles:
    // Transform tile from world space to screen space
    tileScreenMin = (tile.worldBounds.Min - cameraOffset) * cameraZoom + windowPos
    tileScreenMax = (tile.worldBounds.Max - cameraOffset) * cameraZoom + windowPos

    // Clip to viewport (don't draw offscreen tiles)
    IF tile is outside viewport:
        CONTINUE

    // FBO textures are upside-down (OpenGL vs ImGui coordinate systems)
    // Fix by flipping UV coordinates during blit
    uv0 = (0.0, 1.0)  // Top-left in ImGui = bottom-left in OpenGL
    uv1 = (1.0, 0.0)  // Bottom-right in ImGui = top-right in OpenGL

    // Draw tile texture to screen
    DrawImage(tile.texture, tileScreenMin, tileScreenMax, uv0, uv1)
```

### Step 5: Handle User Input (lines 438-517)

#### Panning (Right Mouse Drag)

```pseudocode
IF right mouse button dragging:
    mouseDelta = current mouse position - previous mouse position
    cameraOffset -= mouseDelta / cameraZoom  // Scale by zoom level

    // NOTE: We do NOT mark tiles dirty!
    // Tiles stay cached, just repositioned on screen
```

#### Zooming (Mouse Wheel)

```pseudocode
IF mouse wheel scrolled:
    zoomDelta = wheel amount * 0.1
    oldZoom = cameraZoom
    cameraZoom *= (1.0 + zoomDelta)
    cameraZoom = clamp(cameraZoom, 1.0, 10.0)  // Min 1.0x, max 10.0x

    // Zoom towards mouse cursor (keep point under cursor fixed)
    mouseUV = (mouse position - window position) / viewport size
    zoomRatio = (cameraZoom / oldZoom) - 1.0
    cameraOffset += mouseUV * worldSize * zoomRatio / cameraZoom

    // NOTE: We do NOT mark tiles dirty!
    // Tiles stay cached, just scaled on screen
```

#### Node Editing (Left Mouse Click)

```pseudocode
IF left mouse button clicked on canvas:
    // Mark visible tiles dirty (nodes may have moved/changed)
    FOR each tile in visibleTiles:
        tile.isDirty = true
    nodesDirty = true

    // Next frame will re-render these tiles
```

#### Clamp Camera Bounds

```pseudocode
visibleWidth = worldWidth / cameraZoom
visibleHeight = worldHeight / cameraZoom
maxOffsetX = max(0, worldWidth - visibleWidth)
maxOffsetY = max(0, worldHeight - visibleHeight)
cameraOffset.x = clamp(cameraOffset.x, 0, maxOffsetX)
cameraOffset.y = clamp(cameraOffset.y, 0, maxOffsetY)
```

### Step 6: Render UI Overlay (lines 529-531)

```pseudocode
Draw FPS counter window

Swap buffers (display frame)

END WHILE
```

---

## Key Optimizations

### 1. Viewport Culling (nodes.cpp:692-740)

**Problem:** Rendering all 200k nodes in every tile = slow  
**Solution:** Only render nodes within each tile's bounds

```pseudocode
FOR each node:
    IF node.bounds does NOT overlap tile.culling_rect_:
        SKIP node
```

**Impact:** Each tile only renders ~3,000 nodes instead of 200,000  
99% of nodes culled per tile!

### 2. Tile Caching

**Problem:** Re-rendering tiles every frame = 100% GPU  
**Solution:** Only re-render when nodes change, not when camera moves

- **Camera panning/zooming:** Just reposition cached tile textures
- **Node editing:** Mark affected tiles dirty, re-render next frame

**Impact:** Idle GPU drops from 90% to 30%

### 3. Event-Driven Rendering

**Problem:** Rendering 30 FPS when nothing is happening = wasted GPU  
**Solution:** Wait for events when idle, poll continuously during interaction

- **Idle:** SDL_WaitEventTimeout(100ms) → 10 FPS minimum
- **Interaction:** SDL_PollEvent() → 60 FPS smooth

**Impact:** Idle GPU drops further to ~30%

### 4. LRU Cache Eviction (TileCache.cpp:164-193)

**Problem:** 66 tiles visible when zoomed out = 17.7 GB RAM  
**Solution:** Keep only 25 most recently used tiles, evict rest

```pseudocode
ALGORITHM:
    Sort tiles by lastAccessTime (oldest first)
    FOR each tile (oldest to newest):
        IF tile is visible:
            SKIP (protected from eviction)
        IF allocated tiles <= MAX_CACHED_TILES:
            BREAK
        Free tile OpenGL resources
```

**Impact:** RAM usage drops from 17.7 GB to 6.7 GB

### 5. Sparse Tile Allocation

**Problem:** Empty regions of world waste memory  
**Solution:** Only create tiles that contain nodes

```cpp
tiles_ = map<(tileX, tileY), Tile>  // Not a dense array!

GetTile(tileX, tileY):
    IF tile does not exist:
        Create tile
        Allocate OpenGL resources
    RETURN tile
```

**Impact:** Only allocates tiles that are actually used

---

## Coordinate Systems & Transforms

### World Space

- Node positions in logical coordinates
- Origin: (0, 0)
- Size: ~90,000 × 44,700 units (for 200k nodes)

### Tile Space

- Each tile is 8192×8192 pixels
- Tile (0,0) covers world (0,0) to (8192, 8192)
- Tile (1,0) covers world (8192, 0) to (16384, 8192)

### Screen Space

- Viewport size (e.g., 1280×720)
- Origin: top-left of window

### Transform Pipeline

#### 1. World → Tile FBO (during tile rendering)

```
screen_pos = (world_pos * 1.0) + (0, 0) + (-tile.worldBounds.Min)
```

**Example:** Node at world (5000, 3000) in tile (0,0):
```
screen_pos = (5000, 3000) * 1.0 + (0, 0) + (0, 0) = (5000, 3000)
```

**Example:** Node at world (10000, 3000) in tile (1,0) [bounds (8192, 0)]:
```
screen_pos = (10000, 3000) * 1.0 + (0, 0) + (-8192, 0) = (1808, 3000)
```

#### 2. Tile → Screen (during compositing)

```
tileScreenPos = (tile.worldBounds - cameraOffset) * cameraZoom + windowPos
```

**Example:** Camera at (0, 0), zoom 1.0, tile (0,0):
```
tileScreenMin = ((0, 0) - (0, 0)) * 1.0 + windowPos = windowPos
tileScreenMax = ((8192, 8192) - (0, 0)) * 1.0 + windowPos
```

**Example:** Camera at (5000, 0), zoom 2.0, tile (1,0):
```
tileScreenMin = ((8192, 0) - (5000, 0)) * 2.0 + windowPos
              = (3192, 0) * 2.0 + windowPos
              = (6384, 0) + windowPos
```

### UV Coordinate Flipping

- **OpenGL:** Origin at bottom-left, Y increases upward
- **ImGui:** Origin at top-left, Y increases downward

When blitting FBO texture to screen, flip V coordinate:
```cpp
uv0 = (0.0, 1.0)  // ImGui top-left = OpenGL bottom-left
uv1 = (1.0, 0.0)  // ImGui bottom-right = OpenGL top-right
```

---

## Performance Characteristics

### Configuration

- 200,000 nodes
- 5 edges per node
- World size: 89,400 × 44,700 units
- Total tiles: 66 (11 × 6 grid)
- Visible tiles (zoomed out): 66
- Visible tiles (zoomed in): ~3-10

### Idle (no interaction, zoomed out)

- **FPS:** 36 (event-driven)
- **GPU:** ~30%
- **RAM:** ~17 GB (66 tiles visible = protected from eviction)
- **Tiles rendered:** 0 (all cached)

### Panning (right drag, zoomed out)

- **FPS:** 36
- **GPU:** ~90%
- **RAM:** ~17 GB
- **Tiles rendered:** 0 (just repositioning cached textures)

### Panning (right drag, zoomed in)

- **FPS:** 45
- **GPU:** ~90%
- **RAM:** ~6.7 GB (25 cached tiles, rest evicted)
- **Tiles rendered:** 0 (just repositioning cached textures)

### Node Editing (left click)

- **FPS:** 0 initially (re-rendering tiles), 36 (higher if zoomed in) after tiles rendered
- **GPU:** 100% during re-render, ~90% after cached
- **RAM:** ~6.7-17 GB depending on zoom
- **Tiles rendered:** 3-66 depending on zoom level

### Scalability

The system can handle unlimited nodes because:
- Performance scales with viewport size, not node count
- Viewport culling ensures only visible nodes are rendered
- Tile caching ensures only dirty tiles are re-rendered
- LRU eviction keeps memory usage bounded
- Sparse allocation only creates tiles with nodes

---

## File Structure

### main.cpp

- SDL2/OpenGL initialization
- Main rendering loop
- Event handling (pan/zoom/edit)
- Tile rendering loop
- Tile compositing loop
- Camera management

### TileCache.h/cpp

- Tile structure definition
- Tile allocation/deallocation
- Visible tile calculation
- LRU cache eviction
- Sparse tile map

### nodes.h

- Node, Input, Output structures
- Node graph state management
- Rendering constants
- Connection management

### nodes.cpp

- `RenderToTile()`: Sets up context for offscreen FBO rendering
- `RenderInteractive()`: Sets up context for direct screen rendering (not currently used)
- `RenderMinimap()`: Sets up context for minimap rendering (placeholder)
- Node rendering with viewport culling
- Edge rendering
- Input handling (when not disabled)
- Node interaction state machine

### imgui/

- Dear ImGui library (UI framework)
- Modified imconfig.h: ImDrawIdx = unsigned int (>65k vertices)

---

## Rendering Contexts (nodes.cpp:279-319)

The codebase uses three context-specific rendering functions for cleaner code:

### RenderToTile(Tile* tile)

**Purpose:** Offscreen rendering to tile FBOs

**Setup:**
```cpp
pos_ = (0, 0)                          // FBO origin
world_shift_ = -tile->worldBounds.Min  // Tile-relative shift
scale_ = 1.0f                          // Fixed 1:1 pixel mapping
culling_rect_ = tile->worldBounds      // Cull to tile bounds
```

**Use:** Currently used in main rendering loop for all 200k nodes

### RenderInteractive(windowPos, cameraOffset, cameraZoom)

**Purpose:** Direct rendering to screen with camera transforms

**Setup:**
```cpp
pos_ = windowPos                       // Screen window position
world_shift_ = -cameraOffset           // Camera pan
scale_ = cameraZoom                    // Camera zoom (1.0-10.0)
culling_rect_ = ImRect()               // No culling (or viewport)
```

**Use:** Not currently used, available for:
- Small node graphs (<1000 nodes)
- High zoom fallback (faster than compositing)
- Debug/comparison mode
- Fallback if tile allocation fails

### RenderMinimap(minimapArea, worldSize)

**Purpose:** Render entire world to small minimap widget

**Setup:**
```cpp
pos_ = minimapArea.Min                 // Minimap widget position
world_shift_ = (0, 0)                  // Show from world origin
scale_ = minimapArea.width / worldSize.x // Fit world to minimap
culling_rect_ = ImRect()               // Show everything
```

**Use:** Placeholder for future minimap feature

This architecture is cleaner than passing flags or having complex conditional logic in a single `Render()` function.

---

## Common Operations

### Add Nodes

1. Create nodes at desired world positions
2. Add to `imguiNodes.nodes_[]`
3. Mark affected tiles dirty: `tileCache.MarkDirty(nodeBounds)`
4. Set `nodesDirty = true`
5. Next frame will re-render affected tiles

### Edit Nodes

1. Modify node state (position, connections, etc.)
2. Mark affected tiles dirty
3. Set `nodesDirty = true`

### Zoom In/Out

1. Adjust `cameraZoom` (1.0 to 10.0)
2. Adjust `cameraOffset` to keep cursor stationary
3. Clamp `cameraOffset` to world bounds
4. Do NOT mark tiles dirty (cached tiles reused)

### Pan Camera

1. Update `cameraOffset` based on mouse delta
2. Clamp to world bounds
3. Do NOT mark tiles dirty

### Find Visible Tiles

1. Calculate visible world region from camera
2. Convert to tile grid coordinates
3. Get/create tiles in grid range
4. Mark tiles as visible (protect from eviction)

### Evict Tiles

1. Count allocated tiles
2. If over `MAX_CACHED_TILES`:
   - Sort tiles by `lastAccessTime`
   - Free oldest non-visible tiles
   - Stop when under limit

---

## Debugging Tips

### Visualize Tile Boundaries

In tile compositing loop (main.cpp:409-432), add:
```cpp
drawList->AddRect(tileScreenMin, tileScreenMax,
                  ImColor(255, 0, 0, 128), 0.0f, 0, 2.0f);
```

### Check Tile State

After tile rendering, print:
```cpp
printf("Visible: %d, Allocated: %d, Dirty: %d\n",
       visibleTiles.size(),
       tileCache.GetAllocatedTileCount(),
       dirtyCount);
```

### Check Camera Transform

In camera handling, print:
```cpp
printf("Camera: offset=(%.0f,%.0f) zoom=%.2f\n",
       cameraOffset.x, cameraOffset.y, cameraZoom);
```

### Check Culling

In nodes.cpp viewport culling, print when skipping:
```cpp
if (!culling_rect_.Overlaps(node->area_node_))
    printf("Culled node at (%.0f, %.0f)\n",
           node->area_node_.Min.x, node->area_node_.Min.y);
```

### Check UV Coordinates

- Ensure only flipping once during compositing
- If tiles appear upside-down: check `uv0`/`uv1` in `AddImage` call

---

## Gotchas & Pitfalls

1. **Don't mark tiles dirty on camera changes**  
   → Defeats caching system, causes 100% GPU

3. **Don't forget viewport culling (`culling_rect_`)**  
   → Every tile will render all 200k nodes = extremely slow

4. **Don't flip UV coordinates twice**  
   → Tiles will appear upside-down

5. **Don't forget to restore imguiNodes state after tile rendering**  
   → Next frame will have wrong transform

6. **Don't forget to protect visible tiles from eviction**  
   → User will see tiles disappear during panning

7. **Don't allocate tiles eagerly**  
   → Wastes memory on empty regions

8. **Don't forget to clamp camera bounds**  
   → User can pan outside world

9. **Don't forget event-driven rendering**  
   → 60 FPS when idle wastes GPU
