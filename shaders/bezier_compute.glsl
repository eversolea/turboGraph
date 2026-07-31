#version 430 core

// Compute shader for generating Catmull-Rom spline vertices in parallel
// Each thread processes one edge polyline and generates smooth curve through all points

layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

// Input: Edge data (polyline control points for Catmull-Rom)
#define MAX_EDGE_POINTS 32

struct EdgeData {
    vec2 controlPoints[MAX_EDGE_POINTS]; // Polyline: [port, node, ...dummies..., node, port]
    uint numPoints;        // Number of valid control points (2 to MAX_EDGE_POINTS)
    uint color;            // ABGR packed color
    float thickness;
    float padding[3];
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

layout(std430, binding = 3) buffer VertexOffsetBuffer {
    uint vertexOffsets[];  // Per-edge vertex start offset (prefix sum)
};

uniform uint numEdges;
uniform int edgeRenderMode;  // 0=BezierDirect, 1=Polyline, 2=CatmullRom, 3=BezierChain

// Linear interpolation (straight line)
vec2 linearInterp(vec2 p1, vec2 p2, float t) {
    return mix(p1, p2, t);
}

// Catmull-Rom spline segment evaluation
// Given 4 control points (p0, p1, p2, p3), evaluates smooth curve from p1 to p2
// The curve passes through p1 and p2, using p0 and p3 to calculate tangents
vec2 catmullRom(vec2 p0, vec2 p1, vec2 p2, vec2 p3, float t) {
    float t2 = t * t;
    float t3 = t2 * t;

    // Catmull-Rom basis matrix (tau = 0.5 for uniform parameterization)
    vec2 result = 0.5 * (
        (2.0 * p1) +
        (-p0 + p2) * t +
        (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 +
        (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3
    );

    return result;
}

// Cubic Bezier curve (for chained Bezier mode)
// p1 and p2 are endpoints, control points calculated from neighbors
vec2 cubicBezier(vec2 p0, vec2 p1, vec2 p2, vec2 p3, float t) {
    // Calculate control points: 1/3 of the way from endpoint toward neighbor
    vec2 cp1 = p1 + (p2 - p0) * 0.16667;  // p1 + (tangent from p0 to p2) / 6
    vec2 cp2 = p2 - (p3 - p1) * 0.16667;  // p2 - (tangent from p1 to p3) / 6

    // Standard cubic Bezier formula
    float u = 1.0 - t;
    float uu = u * u;
    float uuu = uu * u;
    float tt = t * t;
    float ttt = tt * t;

    return uuu * p1 + 3.0 * uu * t * cp1 + 3.0 * u * tt * cp2 + ttt * p2;
}

void main() {
    uint edgeIdx = gl_GlobalInvocationID.x;
    if (edgeIdx >= numEdges) return;

    EdgeData edge = edges[edgeIdx];

    const int SEGMENTS = 16;  // Points per spline segment

    // Degenerate/culled edge (edge_build_compute sets numPoints=0 when an edge is culled).
    // We MUST NOT early-return: the CPU reserved this edge's vertex span (from its pre-cull
    // point count) and glDrawArrays draws the whole span. The vertex buffer is persistent, so
    // leaving the span untouched would draw STALE triangles from a previous frame -> ghost/
    // leftover edges after expand/collapse or panning. Collapse the whole reserved span to a
    // degenerate point (zero-area triangles) so nothing is rasterized.
    if (edge.numPoints < 2) {
        // vertexOffsets has numEdges+1 entries; the trailing sentinel = totalVertices, so
        // [offset[edgeIdx], offset[edgeIdx+1]) bounds this edge's reserved span for EVERY edge
        // (including the last). Zero it to degenerate points so nothing rasterizes.
        uint base    = vertexOffsets[edgeIdx];
        uint spanEnd = vertexOffsets[edgeIdx + 1u];
        for (uint v = base; v < spanEnd; v++) {
            vertices[v].pos = vec2(0.0);
            vertices[v].color = 0u;  // fully transparent
        }
        return;
    }

    // Total output points: (numPoints - 1) segments * 16 points each + 1 final point
    int totalSegments = int(edge.numPoints) - 1;
    int totalPoints = totalSegments * SEGMENTS + 1;

    // Generate smooth curve through all control points using Catmull-Rom
    vec2 points[512];  // Max: 32 control points = 31 segments * 16 + 1 = 497 points
    int pointIdx = 0;

    for (int seg = 0; seg < totalSegments; seg++) {
        // Get 4 control points for this segment
        vec2 p0, p1, p2, p3;

        // p1 and p2 are the current segment endpoints
        p1 = edge.controlPoints[seg];
        p2 = edge.controlPoints[seg + 1];

        // p0: previous point (or duplicate p1 if at start)
        if (seg == 0) {
            p0 = p1 - (p2 - p1);  // Reflect tangent for natural endpoint
        } else {
            p0 = edge.controlPoints[seg - 1];
        }

        // p3: next point (or duplicate p2 if at end)
        if (seg == totalSegments - 1) {
            p3 = p2 + (p2 - p1);  // Reflect tangent for natural endpoint
        } else {
            p3 = edge.controlPoints[seg + 2];
        }

        // Interpolate SEGMENTS points from p1 to p2 using selected mode
        for (int i = 0; i < SEGMENTS; i++) {
            float t = float(i) / float(SEGMENTS);

            if (edgeRenderMode == 0) {
                // Mode 0: Classic Bezier with horizontal control points.
                // p1 is the source OUTPUT (right side of its node), p2 is the dest INPUT (left side of
                // its node). Push each handle OUTWARD from its node so the curve exits/enters the ports
                // from outside: +x off the output, -x into the input.
                vec2 cp1 = p1 + vec2(+50.0, 0.0);  // leave the source output rightward
                vec2 cp2 = p2 + vec2(-50.0, 0.0);  // approach the dest input from the left

                // Standard cubic Bezier
                float u = 1.0 - t;
                float uu = u * u;
                float uuu = uu * u;
                float tt = t * t;
                float ttt = tt * t;
                points[pointIdx++] = uuu * p1 + 3.0 * uu * t * cp1 + 3.0 * u * tt * cp2 + ttt * p2;
            } else if (edgeRenderMode == 1) {
                // Mode 1: Polyline (linear interpolation)
                points[pointIdx++] = linearInterp(p1, p2, t);
            } else if (edgeRenderMode == 2) {
                // Mode 2: Catmull-Rom spline (default)
                points[pointIdx++] = catmullRom(p0, p1, p2, p3, t);
            } else if (edgeRenderMode == 3) {
                // Mode 3: Chained Bezier curves
                points[pointIdx++] = cubicBezier(p0, p1, p2, p3, t);
            } else {
                // Unknown mode: fallback to linear
                points[pointIdx++] = linearInterp(p1, p2, t);
            }
        }
    }

    // Add final point
    points[pointIdx++] = edge.controlPoints[edge.numPoints - 1];

    // Generate triangles for thick line (each segment = 2 triangles = 6 vertices)
    float halfThickness = edge.thickness * 0.5;

    // Use sparse packing: read vertex offset from buffer (no waste!)
    uint baseVertexIdx = vertexOffsets[edgeIdx];

    // Write actual edge segments (only what we need, tightly packed) - "sparse vertex packing"
    for (int i = 0; i < totalPoints - 1; i++) {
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

    //sparse packing means we only write what we need
}
