#version 430 core

// NEW: Compute shader that builds edges entirely on GPU
// Input: Connection positions + color → Output: Edge data with control points, bbox, culling

layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

// Input: Connection data (polyline with up to 8 control points)
#define MAX_EDGE_POINTS 32

struct ConnectionData {
    vec2 controlPoints[MAX_EDGE_POINTS]; // Polyline: [port, node, ...dummies..., node, port]
    uint numPoints;        // Number of valid control points (2 to MAX_EDGE_POINTS)
    uint color;
    float thickness;
    float padding[3];
};

layout(std430, binding = 0) buffer ConnectionBuffer {
    ConnectionData connections[];
};

// Output: Full edge data (same format as bezier_compute.glsl input)
struct EdgeData {
    vec2 controlPoints[MAX_EDGE_POINTS]; // Pass through polyline
    uint numPoints;
    uint color;
    float thickness;
    float padding[3];
};

layout(std430, binding = 2) buffer EdgeDataBuffer {
    EdgeData edges[];
};

uniform uint numConnections;
uniform vec4 cullingRect;  // (minX, minY, maxX, maxY) - for GPU culling
uniform int useCulling;

void main() {
    uint connIdx = gl_GlobalInvocationID.x;
    if (connIdx >= numConnections) return;

    ConnectionData conn = connections[connIdx];

    // GPU Culling: calculate bounding box of entire polyline
    if (useCulling != 0) {
        // Find bbox of all control points
        float minX = 99999.0;
        float minY = 99999.0;
        float maxX = -99999.0;
        float maxY = -99999.0;

        for (uint i = 0; i < conn.numPoints; i++) {
            minX = min(minX, conn.controlPoints[i].x);
            minY = min(minY, conn.controlPoints[i].y);
            maxX = max(maxX, conn.controlPoints[i].x);
            maxY = max(maxY, conn.controlPoints[i].y);
        }

        // Check overlap with culling rect
        if (maxX < cullingRect.x || minX > cullingRect.z ||
            maxY < cullingRect.y || minY > cullingRect.w) {
            // Outside culling rect - output dummy edge (zero points)
            edges[connIdx].numPoints = 0;
            return;
        }
    }

    // Pass through polyline data (no modification needed)
    for (uint i = 0u; i < uint(MAX_EDGE_POINTS); i++) {
        edges[connIdx].controlPoints[i] = conn.controlPoints[i];
    }
    edges[connIdx].numPoints = conn.numPoints;
    edges[connIdx].color = conn.color;
    edges[connIdx].thickness = conn.thickness;
}
