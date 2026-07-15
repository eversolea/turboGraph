#version 430 core

// Skeleton integration pass for the layout physics sim.
// Phase 1: home-spring + damping + semi-implicit Euler only (NO neighbor forces yet).
// SPH density/pressure/viscosity passes are added on top of this in a later step.
//
// Each node is a particle that springs back toward its fixed layout slot ("home").
// Anisotropic stiffness (stiff X, loose Y) preserves the Sugiyama left-to-right layering
// while letting nodes shove vertically to make room. Anchored particles never move but
// (once SPH is added) still contribute forces to neighbors.

layout(local_size_x = 256) in;

struct Particle {
    vec2 pos;
    vec2 vel;
    vec2 home;
    vec2 halfSize;
    float density;
    float pressure;
    uint flags;      // bit0 active, bit1 anchored
    float _pad;
};

layout(std430, binding = 0) buffer ParticleBuffer {
    Particle particles[];
};

uniform uint  numParticles;
uniform float dt;
uniform vec2  homeStiffness;   // (x, y) anisotropic spring constants
uniform float damping;

const uint PARTICLE_ACTIVE   = 1u;
const uint PARTICLE_ANCHORED = 2u;

void main() {
    uint i = gl_GlobalInvocationID.x;
    if (i >= numParticles) return;

    Particle p = particles[i];
    if ((p.flags & PARTICLE_ACTIVE) == 0u) return;
    if ((p.flags & PARTICLE_ANCHORED) != 0u) {
        // Anchored: hold position, kill velocity. (Force contribution added with SPH.)
        p.vel = vec2(0.0);
        particles[i] = p;
        return;
    }

    // Home spring (Hooke): F = -k * (pos - home), per-axis stiffness.
    vec2 disp  = p.pos - p.home;
    vec2 force = -homeStiffness * disp;

    // Semi-implicit Euler: update velocity, then position.
    p.vel += force * dt;
    p.vel *= damping;
    p.pos += p.vel * dt;

    particles[i] = p;
}
