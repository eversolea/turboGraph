#version 330 core

// Fragment shader for rendering node rectangles with borders and title bar

in vec4 vColor;
in vec4 vTitleBarColor;
in vec2 vLocalPos;
in vec2 vPixelPos;
in vec2 vNodeSize;
in float vTitleBarHeight;
in float vBorderWidth;
in float vRounding;

out vec4 FragColor;

// Distance to rounded rectangle (SDF)
float roundedBoxSDF(vec2 pos, vec2 size, float radius) {
    vec2 q = abs(pos - size * 0.5) - size * 0.5 + radius;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
}

void main() {
    // Calculate distance to border (negative = inside, positive = outside)
    float distToBorder = roundedBoxSDF(vPixelPos, vNodeSize, vRounding);

    // Anti-aliasing: smooth transition over 1 pixel
    float edgeSmooth = fwidth(distToBorder) * 0.5;

    // Outer edge alpha (fade out beyond border)
    float outerAlpha = 1.0 - smoothstep(-edgeSmooth, edgeSmooth, distToBorder);

    // Discard pixels outside the node
    if (outerAlpha < 0.01) discard;

    // Inner edge (where border ends and fill begins)
    float innerDist = distToBorder + vBorderWidth;
    float fillMask = smoothstep(edgeSmooth, -edgeSmooth, innerDist);  // 1.0 inside, 0.0 at border

    // Choose fill color (title bar or body)
    vec4 fillColor;
    if (vPixelPos.y < vTitleBarHeight) {
        fillColor = vTitleBarColor;
    } else {
        fillColor = vColor;
    }

    // Mix border and fill with smooth transition
    vec4 borderColor = vec4(1.0, 1.0, 1.0, 1.0);  // White border
    FragColor = mix(borderColor, fillColor, fillMask);  // fillMask=0 → border, fillMask=1 → fill
    FragColor.a *= outerAlpha;  // Apply outer edge smoothing
}
