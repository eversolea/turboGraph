#version 330 core

// Fragment shader for SDF text rendering
// Samples from SDF atlas and applies smooth alpha threshold

in vec2 vUV;
in vec4 vColor;

uniform sampler2D sdfAtlas;  // SDF texture (single channel, distance in red)

out vec4 FragColor;

void main() {
    // Sample SDF value from atlas (stored in red channel)
    float dist = texture(sdfAtlas, vUV).r;

    // SDF encoding: 0.5 = edge, >0.5 = inside, <0.5 = outside
    // Convert to alpha with smooth threshold
    float edgeWidth = 0.1;  // Fixed edge width for testing
    float alpha = smoothstep(0.5 - edgeWidth, 0.5 + edgeWidth, dist);

    // Apply text color with SDF-derived alpha
    FragColor = vColor * vec4(1.0, 1.0, 1.0, alpha);

    // Discard fully transparent pixels (optimization)
    if (FragColor.a < 0.01) discard;
}
