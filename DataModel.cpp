#include "DataModel.h"
#include <cstdio>

namespace GraphData {

void DataModel::CreateNodesGrid(int nodeCount, int nodesPerRow) {
    Clear();

    // Generate nodes
    for (int i = 0; i < nodeCount; i++) {
        Node node;
        node.id = nextNodeId_++;
        node.name = "Node " + std::to_string(node.id);

        // Create ports (matching current setup: 5 inputs, 5 outputs)
        node.inputs.push_back(Port("Float", PortType::FLOAT));
        node.inputs.push_back(Port("Int", PortType::INT));
        node.inputs.push_back(Port("Float", PortType::FLOAT));
        node.inputs.push_back(Port("Float", PortType::FLOAT));
        node.inputs.push_back(Port("Int", PortType::INT));

        node.outputs.push_back(Port("Float", PortType::FLOAT));
        node.outputs.push_back(Port("Int", PortType::INT));
        node.outputs.push_back(Port("Float", PortType::FLOAT));
        node.outputs.push_back(Port("Float", PortType::FLOAT));
        node.outputs.push_back(Port("Int", PortType::INT));

        // Add to model
        size_t index = nodes_.size();
        nodes_.push_back(node);
        nodeIdToIndex_[node.id] = index;

        // Connect to previous node with 5 edges (matching current setup)
        if (i > 0) {
            int prevNodeId = nodes_[i - 1].id;

            for (int edge = 0; edge < 5; edge++) {
                Connection conn(prevNodeId, edge, node.id, edge);
                connections_.push_back(conn);
            }
        }
    }

    printf("DataModel: Created %d nodes with %zu connections\n",
           nodeCount, connections_.size());
}

int DataModel::AddNode(const Node& node) {
    Node newNode = node;
    if (newNode.id == -1) {
        newNode.id = nextNodeId_++;
    }

    size_t index = nodes_.size();
    nodes_.push_back(newNode);
    nodeIdToIndex_[newNode.id] = index;

    return newNode.id;
}

const Node* DataModel::GetNode(int nodeId) const {
    auto it = nodeIdToIndex_.find(nodeId);
    if (it == nodeIdToIndex_.end()) {
        return nullptr;
    }
    return &nodes_[it->second];
}

Node* DataModel::GetNodeMutable(int nodeId) {
    auto it = nodeIdToIndex_.find(nodeId);
    if (it == nodeIdToIndex_.end()) {
        return nullptr;
    }
    return &nodes_[it->second];
}

void DataModel::AddConnection(const Connection& conn) {
    if (!IsValidConnection(conn)) {
        printf("Warning: Invalid connection attempted\n");
        return;
    }
    connections_.push_back(conn);
}

bool DataModel::IsValidConnection(const Connection& conn) const {
    const Node* srcNode = GetNode(conn.sourceNodeId);
    const Node* dstNode = GetNode(conn.targetNodeId);

    if (!srcNode || !dstNode) {
        return false;
    }

    if (conn.sourcePortIndex < 0 || conn.sourcePortIndex >= (int)srcNode->outputs.size()) {
        return false;
    }

    if (conn.targetPortIndex < 0 || conn.targetPortIndex >= (int)dstNode->inputs.size()) {
        return false;
    }

    // Could add type checking here:
    // const Port& srcPort = srcNode->outputs[conn.sourcePortIndex];
    // const Port& dstPort = dstNode->inputs[conn.targetPortIndex];
    // return srcPort.type == dstPort.type;

    return true;
}


void DataModel::CreateTestHierarchy() {
    Clear();

    // Pattern A (Pipeline) Test:
    // Node 1 → Node 2 (expandable) → Node 3
    // Node 2 expands into: Node 4 → Node 5 → Node 7
    //                              Node 6 ↗

    // Root Node 1
    Node node1;
    node1.id = nextNodeId_++;
    node1.name = "Node 1";
    node1.isExpandable = false;
    node1.parentId = -1;
    node1.inputs.push_back(Port("Int", PortType::INT));
    node1.outputs.push_back(Port("Int", PortType::INT));

    // Root Node 2 (expandable, with 4 children in pipeline)
    Node node2;
    node2.id = nextNodeId_++;
    node2.name = "Node 2";
    node2.isExpandable = true;
    node2.parentId = -1;
    node2.inputs.push_back(Port("Int", PortType::INT));
    node2.outputs.push_back(Port("Float", PortType::FLOAT));

    // Root Node 3
    Node node3;
    node3.id = nextNodeId_++;
    node3.name = "Node 3";
    node3.isExpandable = false;
    node3.parentId = -1;
    node3.inputs.push_back(Port("Float", PortType::FLOAT));
    node3.outputs.push_back(Port("Float", PortType::FLOAT));

    // Children of Node 2 (Pattern A: Pipeline)

    // Node 4: First child (accepts parent input)
    Node node4;
    node4.id = nextNodeId_++;
    node4.name = "Node 4";
    node4.isExpandable = false;
    node4.parentId = node2.id;
    node4.inputs.push_back(Port("Int", PortType::INT));
    node4.outputs.push_back(Port("Bool", PortType::BOOL));
    node4.outputs.push_back(Port("Float", PortType::FLOAT));
    // Port mapping: input[0] represents parent input[0], outputs are internal
    node4.parentInputPortMap = {0};      // input[0] = parent input[0]
    node4.parentOutputPortMap = {-1, -1}; // both outputs are internal

    // Node 5: Middle child (internal connections only)
    Node node5;
    node5.id = nextNodeId_++;
    node5.name = "Node 5";
    node5.isExpandable = false;
    node5.parentId = node2.id;
    node5.inputs.push_back(Port("Bool", PortType::BOOL));
    node5.outputs.push_back(Port("Int", PortType::INT));
    // Port mapping: all internal
    node5.parentInputPortMap = {-1};  // input from Node 4
    node5.parentOutputPortMap = {-1}; // output to Node 7

    // Node 6: Middle child (internal connections only)
    Node node6;
    node6.id = nextNodeId_++;
    node6.name = "Node 6";
    node6.isExpandable = false;
    node6.parentId = node2.id;
    node6.inputs.push_back(Port("Float", PortType::FLOAT));
    node6.outputs.push_back(Port("Int", PortType::INT));
    // Port mapping: all internal
    node6.parentInputPortMap = {-1};  // input from Node 4
    node6.parentOutputPortMap = {-1}; // output to Node 7

    // Node 7: Last child (provides parent output)
    Node node7;
    node7.id = nextNodeId_++;
    node7.name = "Node 7";
    node7.isExpandable = false;
    node7.parentId = node2.id;
    node7.inputs.push_back(Port("Int", PortType::INT));
    node7.inputs.push_back(Port("Int", PortType::INT));
    node7.outputs.push_back(Port("Float", PortType::FLOAT));
    // Port mapping: inputs are internal, output[0] represents parent output[0]
    node7.parentInputPortMap = {-1, -1}; // inputs from Node 5, Node 6
    node7.parentOutputPortMap = {0};     // output[0] = parent output[0]

    // Update Node 2 with child IDs
    node2.childNodeIds.push_back(node4.id);
    node2.childNodeIds.push_back(node5.id);
    node2.childNodeIds.push_back(node6.id);
    node2.childNodeIds.push_back(node7.id);

    // Add all nodes to model
    nodes_.push_back(node1);
    nodes_.push_back(node2);
    nodes_.push_back(node3);
    nodes_.push_back(node4);
    nodes_.push_back(node5);
    nodes_.push_back(node6);
    nodes_.push_back(node7);

    // Build index
    for (size_t i = 0; i < nodes_.size(); i++) {
        nodeIdToIndex_[nodes_[i].id] = i;
    }

    // External connections (when Node 2 collapsed)
    connections_.push_back(Connection(node1.id, 0, node2.id, 0));  // Node 1 → Node 2
    connections_.push_back(Connection(node2.id, 0, node3.id, 0));  // Node 2 → Node 3

    // Internal connections (within Node 2's children)
    connections_.push_back(Connection(node4.id, 0, node5.id, 0));  // Node 4 bool → Node 5
    connections_.push_back(Connection(node4.id, 1, node6.id, 0));  // Node 4 float → Node 6
    connections_.push_back(Connection(node5.id, 0, node7.id, 0));  // Node 5 → Node 7 input[0]
    connections_.push_back(Connection(node6.id, 0, node7.id, 1));  // Node 6 → Node 7 input[1]

    printf("DataModel: Created Pattern A (Pipeline) test hierarchy\n");
    printf("  - 3 root nodes (Node 1, Node 2 [expandable], Node 3)\n");
    printf("  - Node 2 contains 4 children (pipeline: 4→5,6→7)\n");
    printf("  - Total: %zu nodes, %zu connections\n", nodes_.size(), connections_.size());
}

// Find which child provides the given parent output port
const Node* DataModel::FindChildProvidingOutputPort(int parentId, int parentPortIdx) const {
    const Node* parent = GetNode(parentId);
    if (!parent) return nullptr;

    for (int childId : parent->childNodeIds) {
        const Node* child = GetNode(childId);
        if (!child) continue;

        // Check if this child's parentOutputPortMap contains the parent port index
        for (size_t i = 0; i < child->parentOutputPortMap.size(); i++) {
            if (child->parentOutputPortMap[i] == parentPortIdx) {
                return child;  // This child provides parent output[parentPortIdx]
            }
        }
    }

    return nullptr;  // No child provides this port
}

// Find which child accepts the given parent input port
const Node* DataModel::FindChildAcceptingInputPort(int parentId, int parentPortIdx) const {
    const Node* parent = GetNode(parentId);
    if (!parent) return nullptr;

    for (int childId : parent->childNodeIds) {
        const Node* child = GetNode(childId);
        if (!child) continue;

        // Check if this child's parentInputPortMap contains the parent port index
        for (size_t i = 0; i < child->parentInputPortMap.size(); i++) {
            if (child->parentInputPortMap[i] == parentPortIdx) {
                return child;  // This child accepts parent input[parentPortIdx]
            }
        }
    }

    return nullptr;  // No child accepts this port
}

// Find which child port index corresponds to the parent port index
int DataModel::FindChildPortIndex(const std::vector<int>& portMap, int parentPortIdx) const {
    for (size_t i = 0; i < portMap.size(); i++) {
        if (portMap[i] == parentPortIdx) {
            return i;  // Child port[i] represents parent port[parentPortIdx]
        }
    }
    return -1;  // Not found
}

void DataModel::Clear() {
    nodes_.clear();
    connections_.clear();
    nodeIdToIndex_.clear();
    nextNodeId_ = 0;
}

} // namespace GraphData
