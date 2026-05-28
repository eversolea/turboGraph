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

    // Hierarchy support (expand/collapse subgraphs)
    bool isExpandable = false;      // True if node has children
    bool isExpanded = false;        // True if currently showing children
    int parentId = -1;              // -1 means root level node
    std::vector<int> childNodeIds;  // IDs of child nodes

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

// DataModel class - manages graph structure
class DataModel {
private:
    std::vector<Node> nodes_;
    std::vector<Connection> connections_;
    std::map<int, size_t> nodeIdToIndex_;  // Fast lookup by ID
    int nextNodeId_;

public:
    DataModel() : nextNodeId_(0) {}

    // Simulated backend data generation (replaces CreateNodesGrid)
    void CreateNodesGrid(int nodeCount, int nodesPerRow);

    // Node management
    int AddNode(const Node& node);
    const Node* GetNode(int nodeId) const;
    Node* GetNodeMutable(int nodeId);

    // Connection management
    void AddConnection(const Connection& conn);
    bool IsValidConnection(const Connection& conn) const;

    // Hierarchy management
    void ToggleExpand(int nodeId);
    void ExpandNode(int nodeId);
    void CollapseNode(int nodeId);
    std::vector<Node> GetActiveNodes() const;  // Returns root + expanded children
    bool IsNodeActive(int nodeId) const;       // Check if node should be rendered

    // Test data generation
    void CreateTestHierarchy();

    // Queries
    const std::vector<Node>& GetNodes() const { return nodes_; }
    const std::vector<Connection>& GetConnections() const { return connections_; }
    size_t GetNodeCount() const { return nodes_.size(); }
    size_t GetConnectionCount() const { return connections_.size(); }

    // Utility
    void Clear();
};

} // namespace GraphData
