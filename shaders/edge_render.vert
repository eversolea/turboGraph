#version 330 core

// Vertex shader for rendering Bezier curve edges
// General transform (uniforms decide tile-FBO vs screen-overlay), matching text_render.vert:
//   tile   -> worldShift=-tileMin, scale=1, windowPos=0,          viewportSize=(8192,8192)
//   screen -> worldShift=-cameraOffset, scale=zoom, windowPos=editorOrigin, viewportSize=window

layout(location = 0) in vec2 aPos;     // Vertex position (world space)
layout(location = 1) in vec4 aColor;   // Vertex color (RGBA)

uniform vec2 worldShift;    // pan offset added to world pos
uniform float scale;        // zoom
uniform vec2 windowPos;     // screen-pixel origin added after scaling
uniform vec2 viewportSize;  // render-target size in px for NDC

out vec4 vColor;

void main() {
    vec2 screenPos = (aPos + worldShift) * scale + windowPos;
    vec2 ndc;
    ndc.x = (screenPos.x / viewportSize.x) * 2.0 - 1.0;
    ndc.y = 1.0 - (screenPos.y / viewportSize.y) * 2.0;  // Y-flip

    gl_Position = vec4(ndc, 0.0, 1.0);
    vColor = aColor;
}
