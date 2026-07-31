# applications.analyzers.aimodel.gui
AI Model Analyzers frontend

We use OpenGL in the following places:
  - GPURenderer.cpp (298 calls) — the bulk: shader compile/link, SSBO/VBO/VAO setup, 5 draw pipelines (nodes,
  edges, text, circles, particles), 3 compute passes.
  - PhysicsLayoutSimulation.cpp (118) — SPH compute + SSBOs.
  - TileCache.cpp (21) — FBO/texture allocation.
  - main.cpp (18) — context, per-tile FBO bind/clear/viewport, the frame loop.
  - nodes.cpp (0 GL) — pure logic; untouched. Same for LayoutEngine, DataModel.