#version 330 core

//ASSUMES FBO + TILE SIZE IS 8192 - if this changes, must add uniform input to this shader to pass new tile size

// Vertex shader for rendering Bezier curve edges
// Transforms vertices from world space to screen space

layout(location = 0) in vec2 aPos;     // Vertex position (world space)
layout(location = 1) in vec4 aColor;   // Vertex color (RGBA)

uniform vec2 worldShift;  // Camera pan offset (tile-relative shift)
uniform float scale;      // Camera zoom (1.0 = 1:1 pixel mapping)

out vec4 vColor;

void main() {
    // Transform world coordinates to NDC with Y-flip
    vec2 screenPos = (aPos + worldShift) * scale;
    vec2 ndc;
    ndc.x = (screenPos.x / 8192.0) * 2.0 - 1.0;
    ndc.y = 1.0 - (screenPos.y / 8192.0) * 2.0;  // Y-flip: world y=0 is top, NDC y=+1 is top

    gl_Position = vec4(ndc, 0.0, 1.0);
    vColor = aColor;
}
