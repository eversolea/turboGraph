#pragma once

#include <vector>
#include <string>
#include <map>

////////////////////////////////////////////////////////////////////////////////
// DataModel - Pure graph structure (no positions, no rendering)
// Represents the backend data: nodes, ports, connections
////////////////////////////////////////////////////////////////////////////////

namespace GraphData {

// Port data type enum
enum class PortType {
    INT,
    FLOAT,
    BOOL,
    STRING,
    VECTOR,
    IMAGE,
    TEXT,
    GENERIC
};

// Port structure (input or output)
struct Port {
    std::string name;
    PortType type;

    Port(const std::string& n, PortType t) : name(n), type(t) {}
};

// Node structure (pure data, no view state)
struct Node {
    int id;
    std::string name;
    std::vector<Port> inputs;
    std::vector<Port> outputs;

    // Hierarchy support (structure only - expand state is in LayoutEngine)
    bool isExpandable = false;      // True if node has children (data)
    int parentId = -1;              // -1 means root level node (data)
    std::vector<int> childNodeIds;  // IDs of child nodes (data)

    // Port mapping: which parent ports this child represents
    // Value -1 = internal-only port (no parent connection)
    // Value >= 0 = represents parent port at that index
    std::vector<int> parentInputPortMap;   // Maps child input[i] → parent input[parentInputPortMap[i]]
    std::vector<int> parentOutputPortMap;  // Maps child output[i] → parent output[parentOutputPortMap[i]]

    Node() : id(-1) {}
    Node(int nodeId, const std::string& nodeName)
        : id(nodeId), name(nodeName) {}
};

// Connection structure (topology only)
struct Connection {
    int sourceNodeId;
    int sourcePortIndex;
    int targetNodeId;
    int targetPortIndex;

    Connection()
        : sourceNodeId(-1), sourcePortIndex(-1),
          targetNodeId(-1), targetPortIndex(-1) {}

    Connection(int srcNode, int srcPort, int dstNode, int dstPort)
        : sourceNodeId(srcNode), sourcePortIndex(srcPort),
          targetNodeId(dstNode), targetPortIndex(dstPort) {}
};

// Build the node CreateNodesGrid() generates for the given id (name + 5 typed inputs/outputs).
// Shared so the grid auto-sizer can measure a representative node's width without building a model.
Node MakeGridNode(int id);

// DataModel class - manages graph structure
class DataModel {
private:
    std::vector<Node> nodes_;
    std::vector<Connection> connections_;
    std::map<int, size_t> nodeIdToIndex_;  // Fast lookup by ID
    int nextNodeId_;

public:
    DataModel() : nextNodeId_(0) {}

    // Simulated backend data generation
    void CreateNodesGrid(int nodeCount);

    // Node management
    int AddNode(const Node& node);
    const Node* GetNode(int nodeId) const;
    Node* GetNodeMutable(int nodeId);

    // Connection management
    void AddConnection(const Connection& conn);
    bool IsValidConnection(const Connection& conn) const;

    // Test data generation
    void CreateTestHierarchy();
    void CreateLargeTestHierarchy();
    void CreateLargeWideTestHierarchy();  // Wide graph with many nodes per layer
    void CreateLongEdgeTest();            // Minimal: long skip edge to test polyline subsampling

    // Port mapping helpers (for connection substitution)
    const Node* FindChildProvidingOutputPort(int parentId, int parentPortIdx) const;
    const Node* FindChildAcceptingInputPort(int parentId, int parentPortIdx) const;
    int FindChildPortIndex(const std::vector<int>& portMap, int parentPortIdx) const;

    // Queries
    const std::vector<Node>& GetNodes() const { return nodes_; }
    const std::vector<Connection>& GetConnections() const { return connections_; }
    size_t GetNodeCount() const { return nodes_.size(); }
    size_t GetConnectionCount() const { return connections_.size(); }

    // Utility
    void Clear();
};

} // namespace GraphData
