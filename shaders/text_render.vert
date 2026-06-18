#version 330 core

// Vertex shader for SDF text rendering
// Uses instanced rendering: one instance per character

// Per-vertex attribute (shared by all instances)
layout(location = 0) in vec2 aVertexPos;  // Quad corner: (0,0), (1,0), (1,1), (0,1)

// Per-instance attributes (unique per character)
layout(location = 1) in vec2 aCharPos;    // Character world position
layout(location = 2) in vec2 aCharSize;   // Character size in pixels
layout(location = 3) in vec2 aUV0;        // Top-left UV in SDF atlas
layout(location = 4) in vec2 aUV1;        // Bottom-right UV in SDF atlas
layout(location = 5) in vec4 aColor;      // Text color (RGBA)

uniform vec2 worldShift;   // Camera pan offset
uniform float scale;       // Camera zoom

out vec2 vUV;
out vec4 vColor;

void main() {
    // Calculate world position of this vertex
    vec2 worldPos = aCharPos + aVertexPos * aCharSize;

    // Transform to screen space with camera
    vec2 screenPos = (worldPos + worldShift) * scale;

    // Convert to NDC (Normalized Device Coordinates)
    // Tile FBO is 8192x8192, map to [-1, 1]
    vec2 ndc;
    ndc.x = (screenPos.x / 8192.0) * 2.0 - 1.0;
    ndc.y = 1.0 - (screenPos.y / 8192.0) * 2.0;  // Y-flip for OpenGL

    gl_Position = vec4(ndc, 0.0, 1.0);

    // Interpolate UV coordinates based on vertex position
    vUV = mix(aUV0, aUV1, aVertexPos);
    vColor = aColor;
}
