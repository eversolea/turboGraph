#version 430 core

// Compute shader for generating Bezier curve vertices in parallel
// Each thread processes one edge and generates 16 interpolated points

layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

// Input: Edge data (Bezier control points)
struct EdgeData {
    vec2 p1, p2, p3, p4;  // Bezier control points
    uint color;            // ABGR packed color
    float thickness;
    vec2 padding;
};

layout(std430, binding = 0) buffer EdgeBuffer {
    EdgeData edges[];
};

// Output: Generated vertices (position + color)
struct Vertex {
    vec2 pos;
    uint color;
    vec2 padding;  // Align to 16 bytes
};

layout(std430, binding = 1) buffer VertexBuffer {
    Vertex vertices[];
};

uniform uint numEdges;

// Linear interpolation (straight lines for dummy node chains)
// Note: p2 and p3 control points are ignored for straight line rendering
vec2 cubicBezier(vec2 p1, vec2 p2, vec2 p3, vec2 p4, float t) {
    // Straight line: lerp between start (p1) and end (p4)
    return mix(p1, p4, t);

    // Original cubic Bezier math (commented out for straight lines):
    // float u = 1.0 - t;
    // float uu = u * u;
    // float uuu = uu * u;
    // float tt = t * t;
    // float ttt = tt * t;
    // return uuu * p1 + 3.0 * uu * t * p2 + 3.0 * u * tt * p3 + ttt * p4;
}

void main() {
    uint edgeIdx = gl_GlobalInvocationID.x;
    if (edgeIdx >= numEdges) return;

    EdgeData edge = edges[edgeIdx];

    const int SEGMENTS = 16;  // 17 points = 16 segments

    // Generate 17 interpolated points along the Bezier curve
    vec2 points[17];
    for (int i = 0; i <= SEGMENTS; i++) {
        float t = float(i) / float(SEGMENTS);
        points[i] = cubicBezier(edge.p1, edge.p2, edge.p3, edge.p4, t);
    }

    // Generate triangles for thick line (each segment = 2 triangles = 6 vertices)
    float halfThickness = edge.thickness * 0.5;
    uint baseVertexIdx = edgeIdx * SEGMENTS * 6;

    for (int i = 0; i < SEGMENTS; i++) {
        vec2 p0 = points[i];
        vec2 p1 = points[i + 1];

        // Calculate perpendicular direction for thickness
        vec2 dir = normalize(p1 - p0);
        vec2 perp = vec2(-dir.y, dir.x) * halfThickness;

        // Four corners of the thick line segment
        vec2 v0 = p0 - perp;
        vec2 v1 = p0 + perp;
        vec2 v2 = p1 + perp;
        vec2 v3 = p1 - perp;

        // Triangle 1: v0, v1, v2
        vertices[baseVertexIdx + i * 6 + 0].pos = v0;
        vertices[baseVertexIdx + i * 6 + 0].color = edge.color;

        vertices[baseVertexIdx + i * 6 + 1].pos = v1;
        vertices[baseVertexIdx + i * 6 + 1].color = edge.color;

        vertices[baseVertexIdx + i * 6 + 2].pos = v2;
        vertices[baseVertexIdx + i * 6 + 2].color = edge.color;

        // Triangle 2: v0, v2, v3
        vertices[baseVertexIdx + i * 6 + 3].pos = v0;
        vertices[baseVertexIdx + i * 6 + 3].color = edge.color;

        vertices[baseVertexIdx + i * 6 + 4].pos = v2;
        vertices[baseVertexIdx + i * 6 + 4].color = edge.color;

        vertices[baseVertexIdx + i * 6 + 5].pos = v3;
        vertices[baseVertexIdx + i * 6 + 5].color = edge.color;
    }
}
