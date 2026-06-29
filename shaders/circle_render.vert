#version 330 core

// Vertex shader for circle rendering (edge endpoints)
// Uses instanced rendering: draws quads, fragment shader makes them circular

// Per-vertex attributes (unit quad: 0,0 to 1,1)
layout(location = 0) in vec2 vertexPos;  // Quad corner (0-1 range)

// Per-instance attributes (circle data)
layout(location = 1) in vec2 center;     // Circle center in world space
layout(location = 2) in float radius;    // Circle radius in pixels
layout(location = 3) in vec4 color;      // Circle color

// Uniforms
uniform vec2 worldShift;  // Camera pan offset
uniform float scale;      // Camera zoom

// Output to fragment shader
out vec2 vLocalPos;       // Position within quad (-1 to +1 for distance check)
out vec4 vColor;

void main() {
    // Build quad in world space: expand from center by radius
    // vertexPos ranges from (0,0) to (1,1), we want (-1,-1) to (+1,+1) for local coords
    vec2 quadOffset = (vertexPos - 0.5) * 2.0;
    vec2 worldPos = center + quadOffset * radius;

    // Transform to screen space with camera (same as edge/node shaders)
    vec2 screenPos = (worldPos + worldShift) * scale;

    // Convert to NDC (normalized device coordinates) using tile size 8192
    vec2 ndc;
    ndc.x = (screenPos.x / 8192.0) * 2.0 - 1.0;
    ndc.y = 1.0 - (screenPos.y / 8192.0) * 2.0;  // Y-flip: world y=0 is top, NDC y=+1 is top

    gl_Position = vec4(ndc, 0.0, 1.0);

    // Pass local position to fragment shader for circle distance check
    vLocalPos = quadOffset;
    vColor = color;
}
