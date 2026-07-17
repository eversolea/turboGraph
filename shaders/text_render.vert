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

uniform vec2 worldShift;    // pan offset added to world pos (tile: -tileMin, screen: -cameraOffset)
uniform float scale;        // zoom (tile: 1.0, screen: cameraZoom)
uniform vec2 windowPos;     // screen-pixel origin added after scaling (tile: 0, screen: editor origin)
uniform vec2 viewportSize;  // render-target size in px for NDC (tile: 8192, screen: window size)

out vec2 vUV;
out vec4 vColor;

void main() {
    // Calculate world position of this vertex
    vec2 worldPos = aCharPos + aVertexPos * aCharSize;

    // General transform (works for both tile FBO and screen overlay depending on uniforms):
    //   tile   -> worldShift=-tileMin, scale=1, windowPos=0,          viewportSize=(8192,8192)
    //   screen -> worldShift=-cameraOffset, scale=zoom, windowPos=editorOrigin, viewportSize=window
    vec2 screenPos = (worldPos + worldShift) * scale + windowPos;

    // Convert to NDC (Y-flip for OpenGL top-left origin)
    vec2 ndc;
    ndc.x = (screenPos.x / viewportSize.x) * 2.0 - 1.0;
    ndc.y = 1.0 - (screenPos.y / viewportSize.y) * 2.0;

    gl_Position = vec4(ndc, 0.0, 1.0);

    // Interpolate UV coordinates based on vertex position
    vUV = mix(aUV0, aUV1, aVertexPos);
    vColor = aColor;
}
