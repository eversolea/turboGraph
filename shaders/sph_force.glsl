#version 430 core

// SPH pass 2/2: forces + integrate over the ACTIVE (perturbed) subset only.
//
// Forces = pressure (spreads crowding) + viscosity (smooths velocity) + anisotropic
// home spring (pulls each node back to its fixed Sugiyama slot). Semi-implicit Euler.
// Requires pass 1 (density/pressure) to be globally complete -> memory barrier before this.
//
// Dimensionless kernels in q = r/h (see sph_density.glsl for why). Anchored particles
// contribute forces to neighbors (their density/pressure are computed in pass 1) but never move.

layout(local_size_x = 256) in;

struct Particle {
    vec2 pos;
    vec2 vel;
    vec2 home;
    vec2 halfSize;
    float density;
    float pressure;
    uint flags;
    float homeScale;   // per-particle home-spring multiplier
};

layout(std430, binding = 0) buffer ParticleBuffer { Particle particles[]; };
layout(std430, binding = 1) buffer ActiveBuffer   { uint activeIdx[];    };
// Single-uint scratch for settle detection: max per-step displacement across active particles,
// stored as float bits (monotonic for non-negative floats, so atomicMax on the bits works).
layout(std430, binding = 2) buffer SettleBuffer   { uint maxDispBits;     };
// Wake buffer (one uint per particle): the collision loop sets wake[j]=1 when an active particle
// overlaps particle j. The CPU reads this back each step and adds flagged-but-inactive particles
// to the active set, so an active node pushing into a resting node drags that node into the sim
// too (push-chains propagate outward one frame at a time).
layout(std430, binding = 3) buffer WakeBuffer     { uint wake[];          };

uniform uint  numActive;
uniform uint  numParticles;      // total particle count (collision scans ALL, not just active)
uniform float dt;
uniform float smoothingRadius;   // h, world pixels
uniform float particleMass;
uniform float viscosity;
uniform vec2  homeStiffness;     // (x, y) anisotropic spring constants
uniform float damping;
uniform float maxSpeed;          // velocity clamp (px/step) to keep it stable
uniform float collisionStrength; // hard anti-overlap push per px of box overlap (0 = disabled)
uniform float maxHomeDistance;   // hard cap on distance from fixed home (runaway safety rail)

const uint PARTICLE_ACTIVE     = 1u;
const uint PARTICLE_ANCHORED   = 2u;
const uint PARTICLE_NO_COLLIDE = 4u;
const uint PARTICLE_FADING     = 8u;

// spiky-shaped pressure gradient magnitude, dimensionless: (1 - q)^2, q = r/h.
float wPressureGrad(float r, float h) {
    if (r >= h || r <= 0.0) return 0.0;
    float q = r / h;
    float x = 1.0 - q;
    return x * x;
}

// viscosity laplacian, dimensionless: (1 - q), q = r/h.
float wViscLap(float r, float h) {
    if (r >= h) return 0.0;
    return 1.0 - r / h;
}

void main() {
    uint a = gl_GlobalInvocationID.x;
    if (a >= numActive) return;

    uint i = activeIdx[a];
    Particle p = particles[i];
    if ((p.flags & PARTICLE_ACTIVE) == 0u) return;

    float h = smoothingRadius;

    vec2 fPressure  = vec2(0.0);
    vec2 fViscosity = vec2(0.0);
    vec2 fCollision = vec2(0.0);

    // Collision participation for THIS particle:
    //  - collapsing children (FADING): exempt entirely - they pile onto the parent point.
    //  - expanding children (NO_COLLIDE, not FADING): DO collide, but only with non-children
    //    (handled per-pair below) - so they push/wake neighbors aside without blowing apart the
    //    spawn stack.
    //  - normal nodes: collide with everything except transient children.
    bool iChild    = (p.flags & PARTICLE_NO_COLLIDE) != 0u;
    bool iFading   = (p.flags & PARTICLE_FADING) != 0u;
    bool iCollides = (collisionStrength > 0.0) && !iFading;

    // SPH loop: pressure + viscosity, over the ACTIVE set only (density was computed there).
    // SKIPPED for collapsing (fading) children: they're a transient pile converging to a point, not
    // fluid - SPH pressure would spike as they bunch up and shove them apart, so they'd never pile
    // onto the parent. They move under their home spring alone.
    for (uint b = 0u; b < numActive && !iFading; b++) {
        uint j = activeIdx[b];
        if (j == i) continue;

        Particle pj = particles[j];
        vec2 diff = p.pos - pj.pos;
        float r = length(diff);
        if (r >= h) continue;

        vec2 dir = (r > 0.0001) ? diff / r : vec2(1.0, 0.0);
        float pjDensity = max(pj.density, 0.0001);

        // Symmetric pressure force (Müller 2003), dimensionless kernel gradient.
        float pressureTerm = (p.pressure + pj.pressure) / (2.0 * pjDensity);
        fPressure += dir * particleMass * pressureTerm * wPressureGrad(r, h);

        // Viscosity: pull velocity toward neighbors'.
        fViscosity += viscosity * particleMass *
                      (pj.vel - p.vel) / pjDensity * wViscLap(r, h);
    }

    // Collision loop: scans ALL particles (not just active), so an active node can push out of a
    // resting INACTIVE node - and flag it (wake[j]=1) so the CPU adds it to the active set next
    // step, letting the shove propagate. Push apart along the axis of least penetration.
    if (iCollides) {
        for (uint j = 0u; j < numParticles; j++) {
            if (j == i) continue;
            Particle pj = particles[j];
            if ((pj.flags & PARTICLE_ACTIVE) == 0u) continue;      // removed slot
            if ((pj.flags & PARTICLE_FADING) != 0u) continue;      // collapsing child: never collide

            // Child-vs-child is skipped: an expanding child must not shove sibling children (that
            // would blow apart the spawn stack), but it SHOULD push non-child neighbors aside.
            bool jChild = (pj.flags & PARTICLE_NO_COLLIDE) != 0u;
            if (iChild && jChild) continue;

            vec2 diff = p.pos - pj.pos;
            vec2 sep = abs(diff);                       // center-to-center on each axis
            vec2 minGap = p.halfSize + pj.halfSize;     // touching distance per axis
            vec2 overlap = minGap - sep;                // >0 on an axis => penetrating there
            if (overlap.x > 0.0 && overlap.y > 0.0) {
                // Separate along the least-penetrated axis (smallest push out of overlap).
                if (overlap.x < overlap.y) {
                    float s = (diff.x >= 0.0) ? 1.0 : -1.0;
                    fCollision.x += collisionStrength * overlap.x * s;
                } else {
                    float s = (diff.y >= 0.0) ? 1.0 : -1.0;
                    fCollision.y += collisionStrength * overlap.y * s;
                }
                // Wake the overlapped node so it joins the active set and can move away too.
                wake[j] = 1u;
            }
        }
    }

    // Anchored particles feed forces to neighbors but never integrate.
    if ((p.flags & PARTICLE_ANCHORED) != 0u) {
        p.vel = vec2(0.0);
        particles[i] = p;
        return;
    }

    // Home spring: F = -k * (pos - home), scaled per-particle. Normally anisotropic (stiff X /
    // loose Y) to preserve Sugiyama layers while making room vertically. But collapsing (fading)
    // children must converge tightly onto a POINT, so they use an ISOTROPIC spring (stiff X on both
    // axes) - otherwise the 4x-weaker Y lets them settle below the parent instead of on it.
    vec2 k = iFading ? vec2(homeStiffness.x, homeStiffness.x) : homeStiffness;
    vec2 fHome = -k * p.homeScale * (p.pos - p.home);

    float invDensity = 1.0 / max(p.density, 0.0001);
    // Collision is already an acceleration (per-px push), so it's NOT divided by density.
    vec2 accel = (fPressure + fViscosity) * invDensity + fHome + fCollision;

    // Semi-implicit Euler.
    p.vel += accel * dt;
    p.vel *= damping;

    float speed = length(p.vel);
    if (speed > maxSpeed) p.vel *= maxSpeed / speed;

    vec2 step = p.vel * dt;
    p.pos += step;

    // Hard safety rail: clamp distance from fixed home. Catches SPH runaways (sustained one-way
    // pressure from overlapping subgraphs launching a spring-less neighbor off to infinity). Pin
    // to the max radius and kill outward velocity so it stops instead of drifting forever.
    vec2 fromHome = p.pos - p.home;
    float distHome = length(fromHome);
    if (distHome > maxHomeDistance) {
        vec2 n = fromHome / distHome;
        p.pos = p.home + n * maxHomeDistance;
        // Remove the outward component of velocity (keep any tangential coast).
        float outward = dot(p.vel, n);
        if (outward > 0.0) p.vel -= n * outward;
    }

    particles[i] = p;

    // Settle detection: record the largest per-step move across all active particles.
    // floatBitsToUint is monotonic for values >= 0, so atomicMax on the bit pattern gives
    // the true max displacement. The CPU reads this back and freezes once it stays tiny.
    atomicMax(maxDispBits, floatBitsToUint(length(step)));
}
