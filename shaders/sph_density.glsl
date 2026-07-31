#version 430 core

// SPH pass 1/2: density + pressure over the ACTIVE (perturbed) subset only.
//
// Brute-force O(M^2) over the M active particles (M = perturbed neighborhood, not all N).
// Fine while M is small; a spatial grid replaces this loop only if we ever simulate all
// 200k at once. Density must be globally complete before the force pass runs (the force
// pass reads neighbors' densities) -> caller inserts a memory barrier between the two.
//
// Kernels are DIMENSIONLESS (evaluated in q = r/h, shape in [0,1]). The usual poly6/spiky
// normalization constants (1/h^9 etc.) collapse to ~1e-9 at pixel scale, so we fold the
// physical magnitude into tunable mass/gasConstant/restDensity instead.

layout(local_size_x = 256) in;

struct Particle {
    vec2 pos;
    vec2 vel;
    vec2 home;
    vec2 halfSize;
    float density;
    float pressure;
    uint flags;
    float homeScale;
};

layout(std430, binding = 0) buffer ParticleBuffer { Particle particles[]; };
layout(std430, binding = 1) buffer ActiveBuffer   { uint activeIdx[];    };

uniform uint  numActive;
uniform float smoothingRadius;   // h, in world pixels
uniform float particleMass;
uniform float gasConstant;
uniform float restDensity;

// poly6-shaped density kernel, dimensionless: (1 - q^2)^3, q = r/h.
float wDensity(float r, float h) {
    if (r >= h) return 0.0;
    float q = r / h;
    float x = 1.0 - q * q;
    return x * x * x;
}

void main() {
    uint a = gl_GlobalInvocationID.x;
    if (a >= numActive) return;

    uint i = activeIdx[a];
    Particle p = particles[i];
    float h = smoothingRadius;

    float density = 0.0;
    for (uint b = 0u; b < numActive; b++) {
        uint j = activeIdx[b];
        vec2 d = p.pos - particles[j].pos;
        density += particleMass * wDensity(length(d), h);   // includes self at r=0 (== mass)
    }

    density = max(density, 0.0001);
    particles[i].density  = density;
    particles[i].pressure = gasConstant * max(density - restDensity, 0.0);
}
