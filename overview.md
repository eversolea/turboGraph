# High-Performance Node Graph Visualization - Pseudocode Overview

## Purpose

Render 200,000+ nodes with interactive pan/zoom using tiled rendering to overcome GPU texture size limits (16384×16384). Achieves smooth 60 FPS during interaction and low GPU usage (~30%) when idle.

## Problem Solved

- Can't create a single giant FBO for all nodes (hits GPU texture size limit)
- Need efficient rendering of massive node graphs (200k nodes = ~90,000×44,700 units)
- Want low GPU usage when idle (not re-rendering everything every frame)

## Solution: Tiled FBO Rendering

**Rendering:** Divide world into 8192×8192 pixel tiles (each tile = 268 MB)
- Only render nodes within each tile (viewport culling)
- Cache rendered tiles and reuse them across frames
- Only re-render tiles when nodes change (not when camera moves)
- Composite cached tiles directly to screen with camera transform

**Architecture:** Separate data, layout, and rendering layers
- DataModel: Pure graph structure (nodes, ports, connections)
- LayoutEngine: Position calculation service (swappable algorithms)
- GraphView: Rendering layer (tiles, culling, drawing)

---

## Architecture 

### Three-Layer Separation

```
┌──────────────────────────────────────────┐
│  DataModel (Backend / Pure Data)         │
│  Files: DataModel.h/cpp                  │
│  ├── Node: id, name, ports, hierarchy    │
│  ├── Port: name, type (int/float/etc)    │
│  ├── Connection: source→target topology  │
│  └── Methods: CreateNodesGrid(),         │
│      ExpandNode(), CollapseNode()        │
└──────────────────────────────────────────┘
                ↓ provides graph to
┌──────────────────────────────────────────┐
│  LayoutEngine (Position Service)         │
│  Files: LayoutEngine.h/cpp               │
│  ├── ComputeLayout(DataModel)            │
│  ├── GetNodePosition(id) → ImVec2        │
│  ├── GetWorldBounds() → ImRect           │
│  ├── Grid algorithm (current)            │
│  └── Virtual methods (swappable later)   │
└──────────────────────────────────────────┘
                ↓ provides positions to
┌──────────────────────────────────────────┐
│  Bridge: CreateNodesFromArchitecture()   │
│  File: main.cpp                          │  (temporary adapter that will be removed when we can directly getNodes and getPosition within GraphView (GraphView) )
│  Converts: DataModel+Layout → GraphView │
└──────────────────────────────────────────┘
                ↓ feeds
┌──────────────────────────────────────────┐
│  GraphView (Rendering Layer)            │
│  Files: nodes.h/cpp                      │
│  ├── RenderToTile() - tile FBO rendering │
│  ├── ProcessNodes() - draw nodes/edges   │
│  ├── Viewport culling                    │
│  └── Input handling                      │
└──────────────────────────────────────────┘
```

### Why This Architecture?

**Clean Separation:**
- DataModel: No positions, no rendering - just graph structure
- LayoutEngine: No rendering - just position calculation
- GraphView (GraphView): Rendering only - data comes from architecture

**Swappable Backend:**
```cpp
// Current: Simulated backend
dataModel->CreateNodesGrid(1000, 33);

// Future: Real backend
dataModel->LoadFromBackend(backendClient.FetchNodes());
// Rest of code unchanged!
```

**Swappable Layout Algorithms:**
```cpp
// Current: Grid layout
LayoutEngine* layout = new LayoutEngine();

// Future: Force-directed layout
LayoutEngine* layout = new ForceDirectedLayout();
// Polymorphism - rest of code unchanged!
```

**Expand/Collapse Ready:**
- Both DataModel and LayoutEngine have boilerplate methods
- When real backend provides subgraphs, just implement the TODOs

---

## Core Data Structures

### Node  (Data Model layer - DataModel.h)

**Backend Data**
```cpp
struct Node {
    int id;
    std::string name;
    std::vector<Port> inputs;
    std::vector<Port> outputs;
    bool isExpanded;              // For expand/collapse
    int parentNodeId;             // Hierarchy support
    std::vector<int> childNodeIds;
};

struct Port {
    std::string name;
    PortType type;  // INT, FLOAT, BOOL, STRING, etc.
};

struct Connection {
    int sourceNodeId, sourcePortIndex;
    int targetNodeId, targetPortIndex;
};
```

### GraphViewNode (GraphView rendering Layer - nodes.h)

**View Data (Rendering State):**
```
position              // World space coordinates (from LayoutEngine)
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
// Step 1: Create backend data model
dataModel = new DataModel()
dataModel.CreateNodesGrid(1000, 33)  // 1000 nodes, 33 per row
    → Creates Node structs with 5 inputs, 5 outputs each
    → Creates 4995 Connection structs (1000 nodes × 5 edges - first node)

// Step 2: Compute layout positions
layoutEngine = new LayoutEngine()
layoutEngine.SetGridParameters(nodeW=150, nodeH=200, hSpacing=50, vSpacing=50, perRow=33)
layoutEngine.ComputeLayout(dataModel)
    → Calculates position for each node ID
    → Grid layout: pos = (col * (nodeW + hSpacing), row * (nodeH + vSpacing))
    → Result: 0ms for 1000 nodes

// Step 3: Adapter - Convert to use by GraphView (GraphView rendering layer)... this adapter will be removed eventually so it only needs layoutengine.GetPosition and dataModel.GetNodes, not graphView.nodes_
CreateNodesFromArchitecture(graphView, dataModel, layoutEngine)
    FOR each node in dataModel:
        pos = layoutEngine.GetNodePosition(node.id)
        viewNode = graphView.CreateNodeFromDesc(&descriptor, pos)
        graphView.nodes_.push_back(viewNode)
    
    FOR each connection in dataModel:
        Create GraphViewConnectionPair
        Link input/output nodes
        Add to graphView.nodes_connections_

// Step 4: Get world bounds from layout
worldBounds = layoutEngine.GetWorldBounds()
    → Result: 6550×7700 for 1000 nodes in 33-column grid

Mark all tiles dirty (initial render needed)
```

**Performance:**
- DataModel creation: <1ms
- Layout computation: 0ms
- Bridge conversion: ~1ms
- Total overhead: **Negligible**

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
        graphView.RenderToTile(tile)

        // Inside RenderToTile (nodes.cpp:279-290):
        //   CRITICAL: Transform setup to render correct world region
        //
        //   Normal transform:  screen_pos = (world_pos * scale) + pos_ + world_shift_
        //   For tile rendering, we want:
        //     - Nodes at tile.worldBounds.Min appear at FBO origin (0,0)
        //     - 1:1 pixel mapping (scale = 1.0)
        //     - Only render nodes within tile bounds
        //
        //   graphView.pos_ = (0, 0)                   // Output at FBO origin
        //   graphView.world_shift_ = -tile.worldBounds.Min // Shift world to align tile at origin
        //   graphView.scale_ = 1.0                    // 1:1 pixel mapping
        //   graphView.culling_rect_ = tile.worldBounds // Only render nodes in this tile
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
**Solution:** Keep only ____ most recently used tiles, evict rest (set to 66 right now, but can decrease to like 25)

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

### 6. RGB565 Tile Format (TileCache.cpp:56-63)

**Problem:** 32-bit SRGB8_ALPHA8 tiles cost 256 MB each, so RAM capped the node count at ~300k
**Solution:** Store tiles as 16-bit RGB565 (2 bytes/pixel instead of 4)

Safe to drop alpha: tiles are cleared opaque and tile the world with no gaps, so the composite
blit never reads a tile's own alpha. No change to the tiling, render, or composite paths.

**Impact:** Tile cost halves 256 MB → 128 MB, roughly doubling the node ceiling (~300k → 650k)

**Tradeoff:** There is no 16-bit sRGB format, so this is a *linear* store — the GPU no longer does
the sRGB→linear convert on sample. Baked colors are pre-darkened by `pow(c, 2.2)` in
`LinearizeForTile()` (nodes.cpp:19) to compensate. Apply that only to tile-baked colors; overlay
colors draw to the default framebuffer and never shifted.

### 7. Hoisting Tile-Invariant Work (nodes.cpp:872, :931)

**Problem:** Two expensive operations ran *inside* the per-tile loop despite producing identical
results for every tile. Both were O(nodes × tiles) — at 650k nodes × 200 tiles that's ~130M rect
tests to draw the same pixels either way.

**Solution:** Run each once per bake instead of once per tile

- `SyncNodeViews()` — populates `nodeViewCache_` + `expandedParentIds_`, guarded by `nodeViewsSynced_`
- `BuildEdgeRenderCache()` — resolves every edge's world geometry, guarded by `edgeRenderCacheValid_`

Per-tile work drops to the cheap part only: reject edges whose precomputed bbox misses the tile,
then upload.

**Correctness constraint:** the sync must complete *fully* before any tile renders. Edge geometry
and subgraph-boundary boxes read positions of nodes *outside* the current tile, so culling this
per-tile would drop edges and half-draw nodes straddling a seam.

### 8. Spatial Bucketing (nodes.cpp:434-489, :940)

**Problem:** Even with the hoist above, each tile still *scanned the whole graph* and culled — the
tile count was a multiplier on all node and edge work.

**Solution:** Bucket each node/edge once into the tiles it overlaps; each tile then iterates only
its own bucket

```pseudocode
BuildNodeBuckets():                       // nodeIdsByTile_ from nodeViewCache_
    FOR each visible node:
        FOR each tile its area_node_ overlaps:
            bucket[tile].push(node id)

RenderToTile(tile):
    FOR each node id in bucket[tile]:     // not all 650k nodes
        exact bbox test, then draw
```

**Impact:** Converts O(nodes × tiles) → O(nodes + tiles). Combined with #7, startup dropped from
**~60 s to ~3 s** at 650k nodes (~20×). Startup is the worst case because every tile is dirty at once.

**Note:** Buckets are tile-granular (whole 8192² cells) while `culling_rect_` may be a sub-rect, so
the exact bbox test after the bucket lookup is still required — it just runs on a handful of
candidates instead of the whole graph.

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


###Pre-GPU Rendering (Debug)

#### Idle (no interaction, zoomed out)

- **FPS:** 36 (event-driven)
- **GPU:** ~30%
- **RAM:** ~17 GB (66 tiles visible = protected from eviction)
- **Tiles rendered:** 0 (all cached)

#### Panning (right drag, zoomed out)

- **FPS:** 36
- **GPU:** ~90%
- **RAM:** ~17 GB
- **Tiles rendered:** 0 (just repositioning cached textures)

#### Panning (right drag, zoomed in)

- **FPS:** 45
- **GPU:** ~90%
- **RAM:** ~6.7 GB (25 cached tiles, rest evicted)
- **Tiles rendered:** 0 (just repositioning cached textures)

#### Node Editing (left click)

- **FPS:** 0 initially (re-rendering tiles), 36 (higher if zoomed in) after tiles rendered
- **GPU:** 100% during re-render, ~90% after cached
- **RAM:** ~6.7-17 GB depending on zoom
- **Tiles rendered:** 3-66 depending on zoom level

###Post-GPU Rendering (Debug)

#### Idle (no interaction, zoomed out)

- **FPS:** 63 (event-driven)
- **GPU:** ~30%
- **RAM:** ~27 GB (66 tiles visible = protected from eviction)
- **Tiles rendered:** 0 (all cached)

#### Panning (right drag, zoomed out)

- **FPS:** 92
- **GPU:** ~95%
- **RAM:** ~27 GB
- **Tiles rendered:** 0 (just repositioning cached textures)

#### Panning (right drag, zoomed in)

- **FPS:** 5000
- **GPU:** ~90%
- **RAM:** ~6.7 GB (25 cached tiles, rest evicted)
- **Tiles rendered:** 0 (just repositioning cached textures)

#### Node Editing (left click)

- **FPS:** 2
- **GPU:** 100% during re-render, ~95% after cached
- **RAM:** ~27GB
- **Tiles rendered:** 3-66 depending on zoom level



### Scalability

The system can handle unlimited nodes because:
- Performance scales with viewport size, not node count
- Viewport culling ensures only visible nodes are rendered
- Spatial bucketing keeps per-tile cost independent of total graph size
- Tile caching ensures only dirty tiles are re-rendered
- LRU eviction keeps memory usage bounded
- Sparse allocation only creates tiles with nodes

**Current ceiling: ~650k nodes** on 32 GB RAM / 10 GB VRAM (Windows 11 x64), set by RAM — each
8192² RGB565 tile costs 128 MB (see optimization #6).
---

## File Structure

### DataModel.h/cpp (NEW - Backend Layer)

**Purpose:** Graph data structure (simulated backend right now)

**Key Components:**
- `Node` struct: id, name, inputs[], outputs[], hierarchy (isExpanded, parentId, childIds)
- `Port` struct: name, type (INT, FLOAT, BOOL, STRING, VECTOR, IMAGE, TEXT, GENERIC)
- `Connection` struct: sourceNodeId/Port → targetNodeId/Port
- `DataModel` class: Manages nodes and connections

**Key Methods:**
- `CreateNodesGrid(count, perRow)`: Simulated backend data generation
- `AddNode(node)`, `GetNode(id)`: Node management
- `AddConnection(conn)`, `IsValidConnection()`: Connection management with type checking
- `ExpandNode(id)`, `CollapseNode(id)`: Boilerplate for subgraph expansion (TODO)

**Performance:** O(1) node lookup via ID map

### LayoutEngine.h/cpp (NEW - Position Service)

**Purpose:** Calculates node positions (view-independent)

**Key Components:**
- `std::map<int, ImVec2> nodePositions_`: Position cache
- `std::map<int, ImVec2> nodeSizes_`: Size cache
- Grid layout parameters: nodeWidth, nodeHeight, spacing, nodesPerRow

**Key Methods:**
- `ComputeLayout(DataModel)`: Calculate all positions (virtual - swappable)
- `GetNodePosition(id)`, `GetNodeSize(id)`: Query positions for rendering
- `GetWorldBounds()`: Calculate total world rectangle
- `OnExpandNode()`, `OnCollapseNode()`: Boilerplate for incremental relayout (TODO)
- `SetGridParameters()`: Configure grid layout

**Performance:** Grid layout is O(n), 0ms for 1000 nodes

**Future:** Can subclass for ForceDirectedLayout, HierarchicalLayout, etc.

### main.cpp

- SDL2/OpenGL initialization
- Main rendering loop
- Event handling (pan/zoom/edit)
- Tile rendering loop
- Tile compositing loop
- Camera management
- **NEW:** `CreateNodesFromArchitecture()` bridge function
- **NEW:** DataModel and LayoutEngine initialization

### TileCache.h/cpp

- Tile structure definition
- Tile allocation/deallocation
- Visible tile calculation
- LRU cache eviction
- Sparse tile map

### nodes.h

- **GraphViewNode** (Rendering Layer): position, inputs, outputs, area_node, state
- Input, Output structures (visual connectors)
- Node graph rendering state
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
2. Add to `graphView.nodes_[]`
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

5. **Don't forget to restore graphView state after tile rendering**  
   → Next frame will have wrong transform

6. **Don't forget to protect visible tiles from eviction**  
   → User will see tiles disappear during panning

7. **Don't allocate tiles eagerly**  
   → Wastes memory on empty regions

8. **Don't forget to clamp camera bounds**  
   → User can pan outside world

9. **Don't forget event-driven rendering**  
   → 60 FPS when idle wastes GPU

---

## Current ToDo's

1. Fix apsect ratio bug
2. Get subgraph working without layout change, then implement re-layout algorithm in layoutEngine
0. Use GPU for ProcessNodes->RenderToTile rendering, not CPU (drawlist uses cpu). Will be big task
3. Once patrick finishes SPH+nbody simulation, implement that


When we get real backend, integrate that
```

**Phase 2: Expand/Collapse Implementation (2-3 days)**

Current boilerplate:
```cpp
void DataModel::ExpandNode(int nodeId) {
    // TODO: Create child nodes from backend
    node->isExpanded = true;
}

void LayoutEngine::OnExpandNode(int nodeId) {
    // TODO: Incremental layout (currently recomputes all)
    ComputeLayout(model);
}
```

Implementation needed:
1. Add UI button to nodes
2. Backend call to fetch subgraph
3. DataModel creates child nodes
4. LayoutEngine recomputes affected region
5. Regenerate view with CreateNodesFromArchitecture()
6. Mark affected tiles dirty

**Phase 3: Force-Directed Layout (3-5 days)**
```cpp
class ForceDirectedLayout : public LayoutEngine {
    void ComputeLayout(const DataModel& model) override {
        // Fruchterman-Reingold algorithm
        for (int iter = 0; iter < maxIterations; iter++) {
            ApplyRepulsionForces();
            ApplyAttractionForces();
            UpdatePositions();
        }
    }
};

// Swap in main.cpp:
LayoutEngine* layoutEngine = new ForceDirectedLayout();
```

**Phase 4 (Optional): GraphView Rendering Layer**

Currently using bridge pattern (DataModel+Layout → Bridge → GraphView).
Could replace GraphView rendering with new GraphView class, but **not urgent** - bridge works great!