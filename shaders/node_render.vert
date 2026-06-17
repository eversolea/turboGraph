#version 330 core

// Vertex shader for rendering node rectangles with instanced rendering

layout(location = 0) in vec2 aVertexPos;  // Corner position: (0,0), (1,0), (1,1), (0,1)

// Per-instance attributes
layout(location = 1) in vec2 aNodePos;          // Node world position
layout(location = 2) in vec2 aNodeSize;         // Node world size
layout(location = 3) in vec4 aNodeColor;        // Node RGBA color
layout(location = 4) in vec4 aTitleBarColor;    // Title bar RGBA color
layout(location = 5) in float aTitleBarHeight;  // Title bar height in pixels
layout(location = 6) in float aBorderWidth;     // Border width in pixels
layout(location = 7) in float aRounding;        // Corner rounding in pixels

uniform vec2 worldShift;
uniform float scale;

out vec4 vColor;
out vec4 vTitleBarColor;
out vec2 vLocalPos;       // Position within node (0-1 range)
out vec2 vPixelPos;       // Position in pixels for border/rounding
out vec2 vNodeSize;       // Node size in pixels
out float vTitleBarHeight;
out float vBorderWidth;
out float vRounding;

void main() {
    // Calculate world position of this vertex
    vec2 worldPos = aNodePos + aVertexPos * aNodeSize;

    // Transform to screen space with Y-flip
    vec2 screenPos = (worldPos + worldShift) * scale;
    vec2 ndc;
    ndc.x = (screenPos.x / 8192.0) * 2.0 - 1.0;
    ndc.y = 1.0 - (screenPos.y / 8192.0) * 2.0;  // Y-flip

    gl_Position = vec4(ndc, 0.0, 1.0);

    vColor = aNodeColor;
    vTitleBarColor = aTitleBarColor;
    vLocalPos = aVertexPos;
    vPixelPos = aVertexPos * aNodeSize;  // Position in world pixels
    vNodeSize = aNodeSize;
    vTitleBarHeight = aTitleBarHeight;
    vBorderWidth = aBorderWidth;
    vRounding = aRounding;
}
