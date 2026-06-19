#version 430 core

// NEW: Compute shader that builds edges entirely on GPU
// Input: Connection positions + color → Output: Edge data with control points, bbox, culling

layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

// Input: Connection data (start/end positions + color/thickness)
struct ConnectionData {
    vec2 p1;             // Start position (output connector on source node)
    vec2 p4;             // End position (input connector on dest node)
    uint color;
    float thickness;
    vec2 padding;
};

layout(std430, binding = 0) buffer ConnectionBuffer {
    ConnectionData connections[];
};

// Output: Full edge data (same format as GPUEdgeData)
struct EdgeData {
    vec2 p1, p2, p3, p4;  // Bezier control points
    uint color;
    float thickness;
    vec2 padding;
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

    // Get connector positions
    vec2 p1_world = conn.p1;
    vec2 p4_world = conn.p4;

    // Calculate Bezier control points (same logic as CPU)
    vec2 p2_world = p1_world + vec2(-50.0, 0.0);
    vec2 p3_world = p4_world + vec2(+50.0, 0.0);

    // GPU Culling (optional - replaces 16 ImMin/ImMax calls on CPU!)
    if (useCulling != 0) {
        // Calculate edge bounding box
        float minX = min(min(p1_world.x, p2_world.x), min(p3_world.x, p4_world.x));
        float minY = min(min(p1_world.y, p2_world.y), min(p3_world.y, p4_world.y));
        float maxX = max(max(p1_world.x, p2_world.x), max(p3_world.x, p4_world.x));
        float maxY = max(max(p1_world.y, p2_world.y), max(p3_world.y, p4_world.y));

        // Check overlap with culling rect
        if (maxX < cullingRect.x || minX > cullingRect.z ||
            maxY < cullingRect.y || minY > cullingRect.w) {
            // Outside culling rect - output dummy edge
            edges[connIdx].p1 = vec2(-99999, -99999);
            edges[connIdx].p2 = vec2(-99999, -99999);
            edges[connIdx].p3 = vec2(-99999, -99999);
            edges[connIdx].p4 = vec2(-99999, -99999);
            return;
        }
    }

    // Output edge data
    edges[connIdx].p1 = p1_world;
    edges[connIdx].p2 = p2_world;
    edges[connIdx].p3 = p3_world;
    edges[connIdx].p4 = p4_world;
    edges[connIdx].color = conn.color;
    edges[connIdx].thickness = conn.thickness;
}
