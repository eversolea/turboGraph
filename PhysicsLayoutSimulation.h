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
#include <set>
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
    float  homeScale;// 44: per-particle home-spring multiplier (firm for children, loose for neighbors)
};

// flags bits
enum ParticleFlag : uint32_t {
    PARTICLE_ACTIVE     = 1u << 0,  // participates in sim + is rendered
    PARTICLE_ANCHORED   = 1u << 1,  // contributes forces to neighbors but never moves
    PARTICLE_NO_COLLIDE = 1u << 2,  // transient child (expanding/collapsing): skip hard collision
                                    // so it can spawn/pile at a point without being shoved apart
    PARTICLE_FADING     = 1u << 3,  // collapsing child: fade its alpha out as it nears the centroid
                                    // (smooth handoff to the reappearing parent)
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
    void Kick() { settled_ = false; framesSinceKick_ = 0; quietFrames_ = 0; }

    // DEBUG: shove every particle off its home by a pseudo-random impulse, then wake the sim.
    // Marks ALL particles active (so every one feels SPH forces) and kicks.
    void NudgeAll(float strength);

    // Define the perturbed subset the sim actually integrates. Only these particles feel
    // SPH forces and move; everyone else stays pinned at home. This is the O(M^2) lever:
    // expand/collapse populates it with just the disturbed neighborhood, not all N nodes.
    // Pass node ids; ids not in the current seed are ignored.
    void SetActiveSubset(const std::vector<int>& nodeIds);

    // Begin an expand/collapse animation. Rebuilds the particle set to exactly `homes`:
    //   - a node that already existed keeps its CURRENT position + velocity (so it animates
    //     from where it visually is, not a snap);
    //   - a newly-appearing node (in `homes` but not the current set, e.g. a freshly-expanded
    //     child) spawns at `spawnPoint` + a tiny deterministic jitter, so it flies out from the
    //     parent's collapsed slot and the SPH pressure gradient has a direction.
    // `homes` are the FIXED targets each node springs toward (neighbors keep their original
    // slots; children get their mini-Sugiyama slots). `activeSubset` is the only set that moves.
    // Kicks the sim awake.
    void BeginTransition(const std::map<int, ImVec2>& homes,
                         const std::map<int, ImVec2>& sizes,
                         ImVec2 spawnPoint,
                         const std::vector<int>& activeSubset);

    // Begin a COLLAPSE animation (reverse of expand). The children of `collapsedIds` rush inward
    // to `centroid` (firm spring) and are removed once settled; meanwhile their SPH pressure fades
    // so neighbors flow BACK toward their fixed homes to fill the vacated space. Neighbors get a
    // (gentle) home spring re-enabled here - it was zero during expand. Nested-correct: any node
    // still crowded by an OUTER expanded subgraph's particles settles pushed-out, not fully home,
    // because those particles still exist and still repel.
    //   collapsedIds : the child node ids that will shrink into the parent and disappear.
    //   centroid     : where the children converge (the reappearing parent's slot center).
    //   activeSubset : the perturbed set that integrates (children + nearby neighbors).
    // Children are NOT removed here (they animate first); the caller removes them on settle.
    void BeginCollapse(const std::vector<int>& collapsedIds,
                       ImVec2 centroid,
                       const std::vector<int>& activeSubset);

    // Remove a set of node ids from the particle set (called on collapse settle, after the
    // children have visually shrunk into the parent). Rebuilds the dense slot map.
    void RemoveParticles(const std::vector<int>& nodeIds);

    // Re-inject a single node as a particle sitting exactly on `home` (used to bring a collapsed
    // parent back into the sim so the NEXT expand sees it as a survivor, not a phantom newcomer).
    void AddParticleAtHome(int nodeId, ImVec2 home, ImVec2 size);

    // Snap every particle within `threshold` px of its fixed home exactly onto that home (zeroing
    // velocity). Nodes farther than `threshold` are left where they are - they're genuinely
    // displaced by a still-expanded subgraph and must stay pushed out (nested-correct). Called on
    // collapse settle so "free" nodes land precisely on their Sugiyama slots, which pure SPH
    // equilibrium can't reach (residual neighbor pressure + a gentle return spring settle short).
    void SnapSettledToHome(float threshold);
    float GetSnapDistance() const { return snapDistance_; }

    // Unconditionally place EVERY particle exactly on its fixed Sugiyama home (zero velocity).
    // Called when the last subgraph collapses: with nothing expanded, the all-collapsed Sugiyama
    // layout IS the correct final state for every node, so guarantee it regardless of how far a
    // node drifted or whether it was in the active set.
    void SnapAllToHome();

    // Each node's ORIGINAL fixed Sugiyama slot (all-collapsed layout), captured at seed time and
    // never overwritten by physics. The persistent source of truth for where a node springs back
    // to. Returns (0,0) if unknown.
    ImVec2 GetFixedHome(int nodeId) const;

    // Update a node's fixed home (and its live particle position) - used when the user drags a node
    // or a whole subgraph, so the SPH springs pull toward the new location instead of snapping it
    // back to the pre-drag slot. No-op if the node isn't a particle. Safe to call while settled.
    void SetHome(int nodeId, ImVec2 home);

    // Wake the sim for a second settle pass (e.g. collapse phase 2: after children are removed,
    // let neighbors spring the rest of the way to their fixed homes). Marks the given subset active.
    void ReKick(const std::vector<int>& activeSubset) { SetActiveSubset(activeSubset); Kick(); }

    // Active-subset index buffer + size, for the renderer to overlay ONLY the moving nodes.
    GLuint GetActiveBuffer() const { return activeBuffer_; }
    int    GetActiveCount() const { return activeCount_; }

    // The node ids currently in the active set (moving this animation). The tile baker uses this
    // to hole-punch: it skips these nodes/edges so they don't appear frozen under the live overlay.
    const std::set<int>& GetActiveNodeIds() const { return activeIds_; }

    // The SSBO holding Particle[] — bound by the renderer to read live positions.
    GLuint GetParticleBuffer() const { return particleBuffer_; }
    int    GetParticleCount() const { return particleCount_; }

    // Map node id <-> particle slot (slot == index into the SSBO).
    int GetParticleSlot(int nodeId) const;

    // Read one particle's position back to CPU (for hit-testing / debugging). Slow; avoid per-frame bulk use.
    ImVec2 GetParticlePosition(int nodeId) const;

    // Bulk readback of all live particle positions into nodeId -> pos. Used once on settle to
    // commit the animated result into the layout (tiles + hit-test). Slow (GPU->CPU); not per-frame.
    void ReadBackPositions(std::map<int, ImVec2>& outPositions) const;

private:
    GLuint CompileComputeFromFile(const char* path);
    void   UploadActive(const std::vector<uint32_t>& slots);

    bool     isSupported_ = false;
    bool     settled_     = true;
    int      framesSinceKick_ = 0;
    int      quietFrames_     = 0;  // consecutive steps with max displacement < settleEpsilon_

    // GPU resources
    GLuint particleBuffer_    = 0;  // SSBO binding 0: Particle[]
    GLuint activeBuffer_      = 0;  // SSBO binding 1: uint[] indices of the perturbed subset
    GLuint settleBuffer_      = 0;  // SSBO binding 2: single uint, max per-step displacement (float bits)
    GLuint wakeBuffer_        = 0;  // SSBO binding 3: uint[] per particle, set when overlapped (wake-on-contact)
    GLuint densityProgram_    = 0;  // compute pass 1: density + pressure
    GLuint forceProgram_      = 0;  // compute pass 2: forces + integrate
    size_t particleCapacity_  = 0;  // allocated slots
    size_t wakeCapacity_      = 0;  // allocated slots in wakeBuffer_
    int    particleCount_     = 0;  // active slots this seed
    int    activeCount_       = 0;  // size of the perturbed subset the sim integrates
    size_t activeCapacity_    = 0;  // allocated slots in activeBuffer_
    std::set<int> activeIds_;       // node ids currently in the active set (for wake-on-contact dedup)

    // id <-> slot mapping (dense). nodeId -> slot index in the SSBO.
    std::map<int, int> slotById_;
    std::vector<int>   idBySlot_;

    // Persistent original Sugiyama slot per node id (all-collapsed layout). Source of truth for
    // home springs; captured at seed, augmented when children spawn, never overwritten by physics.
    std::map<int, ImVec2> fixedHomes_;

    // Tunables. Kernels are dimensionless (q = r/h) so magnitude lives in these constants.
    // Scaled for node-world-space (pixels; node ~150x50). Tune live once running.
    // Home springs must be WEAK enough that SPH pressure can push a neighbor a real distance
    // (hundreds of px) before the spring pulls it back - otherwise neighbors barely leave home
    // and the subgraph can't open space. X kept stiffer than Y so Sugiyama layer ordering is
    // preserved while nodes make room mostly by spreading vertically.
    float homeStiffnessX_  = 1.0f;    // stiff-ish X preserves Sugiyama layer order
    float homeStiffnessY_  = 0.25f;   // loose Y lets nodes shove vertically to make room
    // Per-particle home-spring multipliers (applied on top of the anisotropic base above):
    float childHomeScale_    = 2.5f;  // firm: children converge decisively to their subgraph slots
    float collapseHomeScale_ = 3.0f;  // firm: children rush inward to the parent centroid on collapse
    // Firm return spring on collapse: neighbors are actively PULLED home by the sim (must dominate
    // residual SPH pressure, which otherwise shoves them farther out). This makes the homeward
    // motion real/organic instead of a hover-then-teleport.
    float neighborReturnScale_ = 2.5f;
    // Snap-to-home radius: nodes within this of their fixed home land exactly on it at settle.
    // Wide enough to (a) erase the slow asymptotic tail - we can freeze the sim early and snap the
    // last stretch, and (b) catch stragglers that froze just off their Sugiyama slot. Still far
    // smaller than the displacement a real expanded subgraph causes, so pushed-out nodes aren't
    // wrongly yanked home (nested-correct).
    float snapDistance_        = 120.0f;
    // Neighbors have NO home spring during expand: they're shoved aside by SPH pressure and stay
    // put (SPH force is zero beyond the smoothing radius, so damping coasts them to a stop). A
    // nonzero spring would tug them back as pressure fades -> the distracting "yank". Their fixed
    // home is still stored for the collapse animation, which will re-enable the spring to pull
    // them back in.
    float neighborHomeScale_ = 0.0f;  // no spring on expand -> no yank, just make space
    float damping_         = 0.90f;   // per-step velocity damping (higher = calmer, less bounce)
    float settleEpsilon_   = 3.0f;    // px: freeze once per-step motion is small (not near-zero) -
                                      // ends the slow asymptotic tail; the wide snap lands the rest
    int   settleQuietNeeded_ = 8;     // consecutive quiet frames required before we freeze
    int   settleMaxFrames_   = 6000;  // hard safety cap on sim steps (with substepping, ~12s wall)
    float smoothingRadius_ = 600.0f;  // h: neighbor influence radius (~3-4 node widths)
    float particleMass_    = 1.0f;    // SPH mass
    float gasConstant_     = 120.0f;  // pressure stiffness (repulsion strength)
    float restDensity_     = 1.0f;    // low target -> nodes keep repelling until well spread out
    float viscosity_       = 6.0f;    // velocity smoothing
    float maxSpeed_        = 4000.0f; // velocity clamp (px/sec) for stability
    // Hard safety rail: no node may drift farther than this from its fixed home. Catches SPH
    // runaways (e.g. a neighbor with no home spring sitting in sustained overlapping-subgraph
    // pressure launching off in -Y). A node at the limit is pinned there with outward velocity
    // killed, so it stops instead of drifting for 30s. Generous so legitimate spreading is unaffected.
    float maxHomeDistance_ = 2500.0f;
    float collisionStrength_ = 30.0f; // hard anti-overlap push (accel per px of box overlap);
                                      // skipped for PARTICLE_NO_COLLIDE (transient children)
};
