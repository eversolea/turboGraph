#pragma once

// GPU SPH / n-body physics simulation for organic expand/collapse subgraph layout.
//
// One particle per graph node. After Sugiyama layout runs, each node's layout slot
// becomes its fixed "home". Expanding a subgraph inserts particles (pushes neighbors
// away via SPH pressure); collapsing removes them (home springs pull neighbors back).
// Repulsion is emergent from which particles currently exist, so nested expand/collapse
// is correct with no bookkeeping. See memory/project_sph_layout.md for the full design.
//
// Positions live GPU-side in an SSBO so the compute shader owns them frame-to-frame with
// no CPU readback. Rendering reads node positions from this buffer.

#include "GLFunctions.h"  // SDL_opengl.h + GL function pointers
#include <imgui.h>        // ImVec2
#include <map>
#include <vector>

// Per-particle GPU record (std430 layout; keep 16-byte aligned).
// Mirrors the GLSL Particle struct in shaders/sph_*.glsl exactly.
struct Particle {
    ImVec2 pos;      //  0: current position (world space, top-left of node)
    ImVec2 vel;      //  8: velocity
    ImVec2 home;     // 16: fixed layout slot this particle springs back toward
    ImVec2 halfSize; // 24: half node extent (for anisotropic radius / collision)
    float  density;  // 32: SPH density (scratch, written each step)
    float  pressure; // 36: SPH pressure (scratch)
    uint32_t flags;  // 40: bit0 = active, bit1 = anchored (position locked)
    float  _pad;     // 44: pad to 48 bytes (multiple of 16)
};

// flags bits
enum ParticleFlag : uint32_t {
    PARTICLE_ACTIVE   = 1u << 0,  // participates in sim + is rendered
    PARTICLE_ANCHORED = 1u << 1,  // contributes forces to neighbors but never moves
};

class PhysicsLayoutSimulation {
public:
    PhysicsLayoutSimulation() = default;
    ~PhysicsLayoutSimulation();

    // Compile shaders + create SSBO. Requires an active GL 4.3+ context. Returns false on failure.
    bool Initialize();
    bool IsSupported() const { return isSupported_; }

    // (Re)seed particles from a layout snapshot. Called after ComputeLayout* and on
    // every expand/collapse. Sets home == pos == layout slot for each node id.
    // particleIndexById maps node id -> particle slot (dense 0..N-1).
    void SeedFromLayout(const std::map<int, ImVec2>& nodePositions,
                        const std::map<int, ImVec2>& nodeSizes);

    // Advance the simulation by one step (dispatches compute passes). No-op if settled.
    void Step(float dt);

    // True once max particle displacement/velocity has dropped below the settle threshold.
    bool IsSettled() const { return settled_; }

    // Force the sim awake (e.g. after an expand/collapse changes the particle set).
    void Kick() { settled_ = false; framesSinceKick_ = 0; }

    // DEBUG: shove every particle off its home by a pseudo-random impulse, then wake the sim.
    // Used to prove GPU motion + settle end-to-end before real SPH forces exist.
    void NudgeAll(float strength);

    // The SSBO holding Particle[] — bound by the renderer to read live positions.
    GLuint GetParticleBuffer() const { return particleBuffer_; }
    int    GetParticleCount() const { return particleCount_; }

    // Map node id <-> particle slot (slot == index into the SSBO).
    int GetParticleSlot(int nodeId) const;

    // Read one particle's position back to CPU (for hit-testing / debugging). Slow; avoid per-frame bulk use.
    ImVec2 GetParticlePosition(int nodeId) const;

private:
    GLuint CompileComputeFromFile(const char* path);

    bool     isSupported_ = false;
    bool     settled_     = true;
    int      framesSinceKick_ = 0;

    // GPU resources
    GLuint particleBuffer_    = 0;  // SSBO: Particle[]
    GLuint integrateProgram_  = 0;  // compute: home-spring + damping + integrate (skeleton; SPH added later)
    size_t particleCapacity_  = 0;  // allocated slots
    int    particleCount_     = 0;  // active slots this seed

    // id <-> slot mapping (dense). nodeId -> slot index in the SSBO.
    std::map<int, int> slotById_;
    std::vector<int>   idBySlot_;

    // Tunables (seeded from gvk sample defaults; exposed for tuning later)
    float homeStiffnessX_ = 8.0f;   // stiff X preserves Sugiyama layers
    float homeStiffnessY_ = 2.0f;   // loose Y lets nodes shove vertically
    float damping_        = 0.90f;  // per-step velocity damping
    float settleEpsilon_  = 0.25f;  // max displacement/step below which we freeze
};
