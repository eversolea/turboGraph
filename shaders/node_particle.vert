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

void main() {
    Particle p = particles[gl_InstanceID];

    // Cull inactive particles by collapsing the quad to a degenerate point.
    if ((p.flags & PARTICLE_ACTIVE) == 0u) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);  // offscreen
        return;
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
    float titleH = min(nodeSize.y * 0.3, 18.0);
    vColor          = vec4(0.30, 0.30, 0.30, 0.90);
    vTitleBarColor  = vec4(0.50, 0.50, 0.50, 0.90);
    vLocalPos       = corner;
    vPixelPos       = corner * nodeSize;   // frag SDF works in node-local pixels
    vNodeSize       = nodeSize;
    vTitleBarHeight = titleH;
    vBorderWidth    = 2.0;
    vRounding       = titleH * 0.3;
}
