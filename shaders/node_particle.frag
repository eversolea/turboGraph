#version 330 core

// Fragment shader for the PHYSICS OVERLAY nodes (expand/collapse animation).
// Identical to node_render.frag EXCEPT the white border inherits the node's alpha, so a fading
// collapsing child dissolves its border along with its body (no leftover opaque outline). Kept
// separate from node_render.frag so the shared/baked path and the subgraph boundary rect - which
// intentionally use an opaque border over a low-alpha fill - are unaffected.

in vec4 vColor;
in vec4 vTitleBarColor;
in vec2 vLocalPos;
in vec2 vPixelPos;
in vec2 vNodeSize;
in float vTitleBarHeight;
in float vBorderWidth;
in float vRounding;

out vec4 FragColor;

float roundedBoxSDF(vec2 pos, vec2 size, float radius) {
    vec2 q = abs(pos - size * 0.5) - size * 0.5 + radius;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
}

void main() {
    float distToBorder = roundedBoxSDF(vPixelPos, vNodeSize, vRounding);
    float edgeSmooth = fwidth(distToBorder) * 0.5;
    float outerAlpha = 1.0 - smoothstep(-edgeSmooth, edgeSmooth, distToBorder);
    if (outerAlpha < 0.01) discard;

    float innerDist = distToBorder + vBorderWidth;
    float fillMask = smoothstep(edgeSmooth, -edgeSmooth, innerDist);

    vec4 fillColor;
    if (vPixelPos.y < vTitleBarHeight) {
        fillColor = vTitleBarColor;
    } else {
        fillColor = vColor;
    }

    // Border alpha follows the node's alpha so the fade covers the outline too.
    vec4 borderColor = vec4(1.0, 1.0, 1.0, fillColor.a);
    FragColor = mix(borderColor, fillColor, fillMask);
    FragColor.a *= outerAlpha;
}
