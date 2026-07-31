#version 330 core

// Fragment shader for circle OUTLINE rendering (not filled)
// Draws a ring at the circle's edge with anti-aliasing

in vec2 vLocalPos;  // Position within quad (-1 to +1 range)
in vec4 vColor;

out vec4 FragColor;

void main() {
    // Calculate distance from center (vLocalPos ranges from -1 to +1)
    float dist = length(vLocalPos);

    // Early discard pixels far outside circle (optimization)
    if (dist > 1.05) discard;

    // Circle outline (ring) parameters
    float outerRadius = 1.0;
    float thickness = 0.35;  // Ring thickness (increased for better visibility)
    float innerRadius = outerRadius - thickness;

    // Calculate alpha for the ring
    // alpha=1.0 between innerRadius and outerRadius, fade at edges
    float edgeWidth = fwidth(dist) * 1.5;  // Anti-aliasing width
    float alpha = 0.0;

    // Outer edge: fade out
    alpha = 1.0 - smoothstep(outerRadius - edgeWidth, outerRadius, dist);

    // Inner edge: fade out (subtract interior)
    alpha -= 1.0 - smoothstep(innerRadius - edgeWidth, innerRadius, dist);

    // Apply color with ring alpha
    FragColor = vec4(vColor.rgb, vColor.a * alpha);

    // Discard fully transparent pixels
    if (FragColor.a < 0.01) discard;
}
