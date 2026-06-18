#version 430 core

// Compute shader to generate SDF (Signed Distance Field) from bitmap font atlas
// Each thread processes one output pixel in the SDF texture

layout(local_size_x = 16, local_size_y = 16) in;

// Input: ImGui's bitmap font atlas (RGBA8, glyph data in alpha channel)
layout(binding = 0, rgba8) uniform readonly image2D inputBitmap;

// Output: SDF texture (R8, distance stored in red channel)
layout(binding = 1, r8) uniform writeonly image2D outputSDF;

// Search radius in pixels (how far to search for edges)
uniform int searchRadius = 8;

void main() {
    ivec2 texSize = imageSize(outputSDF);
    ivec2 pos = ivec2(gl_GlobalInvocationID.xy);

    // Bounds check
    if (pos.x >= texSize.x || pos.y >= texSize.y)
        return;

    // Sample center pixel from input bitmap (glyph data is in alpha channel)
    vec4 centerSample = imageLoad(inputBitmap, pos);
    float centerAlpha = centerSample.a;
    bool centerInside = centerAlpha > 0.5;  // Inside glyph if alpha > 0.5

    // Find minimum distance to nearest edge
    float minDist = float(searchRadius) * 2.0;  // Initialize to "not found"
    bool foundEdge = false;

    // Search in a square around this pixel
    for (int dy = -searchRadius; dy <= searchRadius; dy++) {
        for (int dx = -searchRadius; dx <= searchRadius; dx++) {
            ivec2 samplePos = pos + ivec2(dx, dy);

            // Skip out-of-bounds samples
            if (samplePos.x < 0 || samplePos.x >= texSize.x ||
                samplePos.y < 0 || samplePos.y >= texSize.y)
                continue;

            // Sample this pixel
            vec4 texel = imageLoad(inputBitmap, samplePos);
            float sampleAlpha = texel.a;
            bool sampleInside = sampleAlpha > 0.5;

            // If this pixel is on the opposite side (edge detected)
            if (centerInside != sampleInside) {
                float dist = length(vec2(dx, dy));
                minDist = min(minDist, dist);
                foundEdge = true;
            }
        }
    }

    // Normalize distance to [0, 1] range
    // 0.5 = edge, >0.5 = inside glyph, <0.5 = outside glyph
    float sdfValue;
    if (!foundEdge) {
        // No edge found within search radius - uniform region
        sdfValue = centerInside ? 1.0 : 0.0;
    } else {
        // Normalize distance: divide by searchRadius to get [0, 1] range
        float normalizedDist = minDist / float(searchRadius);
        sdfValue = centerInside ? (0.5 + normalizedDist * 0.5) : (0.5 - normalizedDist * 0.5);
    }

    // Clamp to valid range
    sdfValue = clamp(sdfValue, 0.0, 1.0);

    // Write to output SDF texture (store in red channel)
    imageStore(outputSDF, pos, vec4(sdfValue, 0.0, 0.0, 1.0));
}
