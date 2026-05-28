#include "DataModel.h"
#include <cstdio>
#include <functional>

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

void DataModel::ToggleExpand(int nodeId) {
    Node* node = GetNodeMutable(nodeId);
    if (node && node->isExpandable) {
        node->isExpanded = !node->isExpanded;
        printf("DataModel: Node %d toggled to %s\n", nodeId,
               node->isExpanded ? "expanded" : "collapsed");
    }
}

void DataModel::ExpandNode(int nodeId) {
    Node* node = GetNodeMutable(nodeId);
    if (node && node->isExpandable) {
        node->isExpanded = true;
        printf("DataModel: Node %d expanded\n", nodeId);
    }
}

void DataModel::CollapseNode(int nodeId) {
    Node* node = GetNodeMutable(nodeId);
    if (node && node->isExpandable) {
        node->isExpanded = false;
        printf("DataModel: Node %d collapsed\n", nodeId);
    }
}

std::vector<Node> DataModel::GetActiveNodes() const {
    std::vector<Node> activeNodes;

    // Helper lambda for recursive traversal
    std::function<void(int)> addNodeAndChildren = [&](int nodeId) {
        const Node* node = GetNode(nodeId);
        if (!node) return;

        activeNodes.push_back(*node);

        // If expanded, recursively add children
        if (node->isExpanded && node->isExpandable) {
            for (int childId : node->childNodeIds) {
                addNodeAndChildren(childId);
            }
        }
    };

    // Start with all root nodes (parentId == -1)
    for (const Node& node : nodes_) {
        if (node.parentId == -1) {
            addNodeAndChildren(node.id);
        }
    }

    return activeNodes;
}

bool DataModel::IsNodeActive(int nodeId) const {
    const Node* node = GetNode(nodeId);
    if (!node) return false;

    // Root nodes are always active
    if (node->parentId == -1) return true;

    // Check if all ancestors are expanded
    int currentId = node->parentId;
    while (currentId != -1) {
        const Node* parent = GetNode(currentId);
        if (!parent) return false;

        if (!parent->isExpanded) return false;  // Parent collapsed, we're hidden

        currentId = parent->parentId;
    }

    return true;  // All ancestors expanded
}

void DataModel::CreateTestHierarchy() {
    Clear();

    // Create root node 1 (expandable, with 3 children)
    Node root1;
    root1.id = nextNodeId_++;
    root1.name = "Root Node 1";
    root1.isExpandable = true;
    root1.isExpanded = false;
    root1.parentId = -1;
    root1.inputs.push_back(Port("Float", PortType::FLOAT));
    root1.outputs.push_back(Port("Float", PortType::FLOAT));

    // Create root node 2 (no children)
    Node root2;
    root2.id = nextNodeId_++;
    root2.name = "Root Node 2";
    root2.isExpandable = false;
    root2.parentId = -1;
    root2.inputs.push_back(Port("Float", PortType::FLOAT));
    root2.outputs.push_back(Port("Float", PortType::FLOAT));

    // Create root node 3 (expandable, with 2 children)
    Node root3;
    root3.id = nextNodeId_++;
    root3.name = "Root Node 3";
    root3.isExpandable = true;
    root3.isExpanded = false;
    root3.parentId = -1;
    root3.inputs.push_back(Port("Float", PortType::FLOAT));
    root3.outputs.push_back(Port("Float", PortType::FLOAT));

    // Children of root1
    Node child1_1;
    child1_1.id = nextNodeId_++;
    child1_1.name = "Child 1.1";
    child1_1.isExpandable = false;
    child1_1.parentId = root1.id;
    child1_1.inputs.push_back(Port("Float", PortType::FLOAT));
    child1_1.outputs.push_back(Port("Float", PortType::FLOAT));

    Node child1_2;
    child1_2.id = nextNodeId_++;
    child1_2.name = "Child 1.2";
    child1_2.isExpandable = false;
    child1_2.parentId = root1.id;
    child1_2.inputs.push_back(Port("Float", PortType::FLOAT));
    child1_2.outputs.push_back(Port("Float", PortType::FLOAT));

    Node child1_3;
    child1_3.id = nextNodeId_++;
    child1_3.name = "Child 1.3";
    child1_3.isExpandable = false;
    child1_3.parentId = root1.id;
    child1_3.inputs.push_back(Port("Float", PortType::FLOAT));
    child1_3.outputs.push_back(Port("Float", PortType::FLOAT));

    // Update root1 with child IDs
    root1.childNodeIds.push_back(child1_1.id);
    root1.childNodeIds.push_back(child1_2.id);
    root1.childNodeIds.push_back(child1_3.id);

    // Children of root3
    Node child3_1;
    child3_1.id = nextNodeId_++;
    child3_1.name = "Child 3.1";
    child3_1.isExpandable = false;
    child3_1.parentId = root3.id;
    child3_1.inputs.push_back(Port("Float", PortType::FLOAT));
    child3_1.outputs.push_back(Port("Float", PortType::FLOAT));

    Node child3_2;
    child3_2.id = nextNodeId_++;
    child3_2.name = "Child 3.2";
    child3_2.isExpandable = false;
    child3_2.parentId = root3.id;
    child3_2.inputs.push_back(Port("Float", PortType::FLOAT));
    child3_2.outputs.push_back(Port("Float", PortType::FLOAT));

    // Update root3 with child IDs
    root3.childNodeIds.push_back(child3_1.id);
    root3.childNodeIds.push_back(child3_2.id);

    // Add all nodes to model
    nodes_.push_back(root1);
    nodes_.push_back(root2);
    nodes_.push_back(root3);
    nodes_.push_back(child1_1);
    nodes_.push_back(child1_2);
    nodes_.push_back(child1_3);
    nodes_.push_back(child3_1);
    nodes_.push_back(child3_2);

    // Build index
    for (size_t i = 0; i < nodes_.size(); i++) {
        nodeIdToIndex_[nodes_[i].id] = i;
    }

    // Create connections
    connections_.push_back(Connection(root2.id, 0, root3.id, 0));
    connections_.push_back(Connection(child1_1.id, 0, child1_2.id, 0));
    connections_.push_back(Connection(child1_2.id, 0, child1_3.id, 0));

    printf("DataModel: Created test hierarchy with %zu nodes (%d roots, %d children)\n",
           nodes_.size(), 3, 5);
}

void DataModel::Clear() {
    nodes_.clear();
    connections_.clear();
    nodeIdToIndex_.clear();
    nextNodeId_ = 0;
}

} // namespace GraphData
