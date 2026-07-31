#version 430 core

// Node overlay vertex shader: reads live positions from the physics particle SSBO
// and draws each node as a screen-space quad with the camera transform.
// Attribute-less: quad corners generated from gl_VertexID, particle from gl_InstanceID.
// Pairs with node_render.frag (same varyings).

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

layout(std430, binding = 0) buffer ParticleBuffer {
    Particle particles[];
};
// Active-subset index list: the overlay draws ONLY these (the moving nodes), matching the tile
// hole-punch. Inactive nodes stay shown by their baked tile - drawing an overlay box over them
// would cover their baked text (they have no overlay text). One instance per active index.
layout(std430, binding = 1) buffer ActiveBuffer {
    uint activeIdx[];
};

uniform vec2  cameraOffset;   // world coord at top-left of viewport
uniform float cameraZoom;
uniform vec2  windowPos;      // screen-pixel offset of the node-editor content region
uniform vec2  viewportSize;   // framebuffer size in pixels

out vec4 vColor;
out vec4 vTitleBarColor;
out vec2 vLocalPos;
out vec2 vPixelPos;
out vec2 vNodeSize;
out float vTitleBarHeight;
out float vBorderWidth;
out float vRounding;

const uint PARTICLE_ACTIVE = 1u;
const uint PARTICLE_FADING = 8u;   // collapsing child: alpha fades to 0 as it reaches its home

void main() {
    // gl_InstanceID indexes the ACTIVE list, not the whole particle array - so only moving nodes
    // are drawn (inactive nodes remain shown by their baked tiles).
    Particle p = particles[activeIdx[gl_InstanceID]];

    // Safety: skip if somehow flagged inactive.
    if ((p.flags & PARTICLE_ACTIVE) == 0u) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);  // offscreen
        return;
    }

    // Fade factor for collapsing children: 1 when far from home, ramping to 0 over the last
    // `fadeStart` px of the approach so they dissolve into the reappearing parent. Non-fading
    // particles stay fully opaque.
    float fade = 1.0;
    if ((p.flags & PARTICLE_FADING) != 0u) {
        const float fadeStart = 300.0;   // px from home at which fade-out begins
        float dist = length(p.pos - p.home);
        fade = clamp(dist / fadeStart, 0.0, 1.0);
    }

    // Quad corner (two triangles) from vertex id: 0,0 1,0 1,1 / 0,0 1,1 0,1
    vec2 corners[6] = vec2[6](
        vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(1.0, 1.0),
        vec2(0.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0)
    );
    vec2 corner = corners[gl_VertexID];

    vec2 nodeSize = p.halfSize * 2.0;
    vec2 worldPos = p.pos + corner * nodeSize;

    // world -> screen pixels -> NDC (Y-flip for top-left origin)
    vec2 screenPx = (worldPos - cameraOffset) * cameraZoom + windowPos;
    vec2 ndc;
    ndc.x = (screenPx.x / viewportSize.x) * 2.0 - 1.0;
    ndc.y = 1.0 - (screenPx.y / viewportSize.y) * 2.0;
    gl_Position = vec4(ndc, 0.0, 1.0);

    // Style (hardcoded for the skeleton; matches the CPU path's look closely enough).
    // Colors are pre-linearized (pow(c,2.2)) to match the RGB565 tiles: the baked node colors got the
    // same treatment (see LinearizeForTile in nodes.cpp), so the overlay must use the linearized values
    // too or the animated nodes look brighter than the tiles they sit on. 0.30->0.0703, 0.50->0.2176.
    float titleH = min(nodeSize.y * 0.3, 18.0);
    vColor          = vec4(0.0703, 0.0703, 0.0703, 0.90 * fade);
    vTitleBarColor  = vec4(0.2176, 0.2176, 0.2176, 0.90 * fade);
    vLocalPos       = corner;
    vPixelPos       = corner * nodeSize;   // frag SDF works in node-local pixels
    vNodeSize       = nodeSize;
    vTitleBarHeight = titleH;
    vBorderWidth    = 2.0;
    vRounding       = titleH * 0.3;
}
