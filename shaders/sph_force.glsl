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

uniform uint  numActive;
uniform float dt;
uniform float smoothingRadius;   // h, world pixels
uniform float particleMass;
uniform float viscosity;
uniform vec2  homeStiffness;     // (x, y) anisotropic spring constants
uniform float damping;
uniform float maxSpeed;          // velocity clamp (px/step) to keep it stable

const uint PARTICLE_ACTIVE   = 1u;
const uint PARTICLE_ANCHORED = 2u;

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

    for (uint b = 0u; b < numActive; b++) {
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

    // Anchored particles feed forces to neighbors but never integrate.
    if ((p.flags & PARTICLE_ANCHORED) != 0u) {
        p.vel = vec2(0.0);
        particles[i] = p;
        return;
    }

    // Anisotropic home spring: F = -k * (pos - home), stiff X / loose Y, scaled per-particle.
    // homeScale is firm for freshly-spawned children (fast, decisive convergence to their slots)
    // and loose for displaced neighbors (they yield to pressure instead of snapping back).
    vec2 fHome = -homeStiffness * p.homeScale * (p.pos - p.home);

    float invDensity = 1.0 / max(p.density, 0.0001);
    vec2 accel = (fPressure + fViscosity) * invDensity + fHome;

    // Semi-implicit Euler.
    p.vel += accel * dt;
    p.vel *= damping;

    float speed = length(p.vel);
    if (speed > maxSpeed) p.vel *= maxSpeed / speed;

    vec2 step = p.vel * dt;
    p.pos += step;

    particles[i] = p;

    // Settle detection: record the largest per-step move across all active particles.
    // floatBitsToUint is monotonic for values >= 0, so atomicMax on the bit pattern gives
    // the true max displacement. The CPU reads this back and freezes once it stays tiny.
    atomicMax(maxDispBits, floatBitsToUint(length(step)));
}
