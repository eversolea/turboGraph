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
#include <cstdint>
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
    // Marks ALL particles active (so every one feels SPH forces) and kicks.
    void NudgeAll(float strength);

    // Define the perturbed subset the sim actually integrates. Only these particles feel
    // SPH forces and move; everyone else stays pinned at home. This is the O(M^2) lever:
    // expand/collapse populates it with just the disturbed neighborhood, not all N nodes.
    // Pass node ids; ids not in the current seed are ignored.
    void SetActiveSubset(const std::vector<int>& nodeIds);

    // The SSBO holding Particle[] — bound by the renderer to read live positions.
    GLuint GetParticleBuffer() const { return particleBuffer_; }
    int    GetParticleCount() const { return particleCount_; }

    // Map node id <-> particle slot (slot == index into the SSBO).
    int GetParticleSlot(int nodeId) const;

    // Read one particle's position back to CPU (for hit-testing / debugging). Slow; avoid per-frame bulk use.
    ImVec2 GetParticlePosition(int nodeId) const;

private:
    GLuint CompileComputeFromFile(const char* path);
    void   UploadActive(const std::vector<uint32_t>& slots);

    bool     isSupported_ = false;
    bool     settled_     = true;
    int      framesSinceKick_ = 0;

    // GPU resources
    GLuint particleBuffer_    = 0;  // SSBO binding 0: Particle[]
    GLuint activeBuffer_      = 0;  // SSBO binding 1: uint[] indices of the perturbed subset
    GLuint densityProgram_    = 0;  // compute pass 1: density + pressure
    GLuint forceProgram_      = 0;  // compute pass 2: forces + integrate
    size_t particleCapacity_  = 0;  // allocated slots
    int    particleCount_     = 0;  // active slots this seed
    int    activeCount_       = 0;  // size of the perturbed subset the sim integrates
    size_t activeCapacity_    = 0;  // allocated slots in activeBuffer_

    // id <-> slot mapping (dense). nodeId -> slot index in the SSBO.
    std::map<int, int> slotById_;
    std::vector<int>   idBySlot_;

    // Tunables. Kernels are dimensionless (q = r/h) so magnitude lives in these constants.
    // Scaled for node-world-space (pixels; node ~150x50). Tune live once running.
    float homeStiffnessX_  = 8.0f;    // stiff X preserves Sugiyama layers
    float homeStiffnessY_  = 2.0f;    // loose Y lets nodes shove vertically
    float damping_         = 0.90f;   // per-step velocity damping
    float settleEpsilon_   = 0.25f;   // max displacement/step below which we freeze
    float smoothingRadius_ = 250.0f;  // h: neighbor influence radius (~1.5x node width)
    float particleMass_    = 1.0f;    // SPH mass
    float gasConstant_     = 40.0f;   // pressure stiffness (repulsion strength)
    float restDensity_     = 3.0f;    // target density; pressure kicks in above this
    float viscosity_       = 6.0f;    // velocity smoothing
    float maxSpeed_        = 4000.0f; // velocity clamp (px/sec) for stability
};
