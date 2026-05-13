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
        node.inputs.push_back(Port("in0", PortType::FLOAT));
        node.inputs.push_back(Port("in1", PortType::FLOAT));
        node.inputs.push_back(Port("in2", PortType::FLOAT));
        node.inputs.push_back(Port("in3", PortType::FLOAT));
        node.inputs.push_back(Port("in4", PortType::FLOAT));

        node.outputs.push_back(Port("out0", PortType::FLOAT));
        node.outputs.push_back(Port("out1", PortType::FLOAT));
        node.outputs.push_back(Port("out2", PortType::FLOAT));
        node.outputs.push_back(Port("out3", PortType::FLOAT));
        node.outputs.push_back(Port("out4", PortType::FLOAT));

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

void DataModel::ExpandNode(int nodeId) {
    // TODO: Future implementation
    // This will create child nodes and add them to the graph
    // For now, just mark as expanded
    Node* node = GetNodeMutable(nodeId);
    if (node) {
        node->isExpanded = true;
        printf("DataModel: Node %d marked as expanded (TODO: create subgraph)\n", nodeId);
    }
}

void DataModel::CollapseNode(int nodeId) {
    // TODO: Future implementation
    // This will hide/remove child nodes
    Node* node = GetNodeMutable(nodeId);
    if (node) {
        node->isExpanded = false;
        printf("DataModel: Node %d marked as collapsed (TODO: hide subgraph)\n", nodeId);
    }
}

void DataModel::Clear() {
    nodes_.clear();
    connections_.clear();
    nodeIdToIndex_.clear();
    nextNodeId_ = 0;
}

} // namespace GraphData
