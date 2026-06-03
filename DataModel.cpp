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

void DataModel::CreateLargeTestHierarchy() {
    Clear();

    // AI Model Profiler-style graph with neural network operations

    // Regular Node 0
    Node node0;
    node0.id = nextNodeId_++;
    node0.name = "Input [224x224x3]";
    node0.isExpandable = false;
    node0.parentId = -1;
    node0.outputs.push_back(Port("float32", PortType::FLOAT));

    // Expandable Node 1 (Convolution Block - 4 children with multiple ports)
    Node node1;
    node1.id = nextNodeId_++;
    node1.name = "Conv2D Block";
    node1.isExpandable = true;
    node1.parentId = -1;
    node1.inputs.push_back(Port("float32", PortType::FLOAT));
    node1.outputs.push_back(Port("float32", PortType::FLOAT));

    // Children of Node 1 (Complex convolution internals)
    Node node1_child0;
    node1_child0.id = nextNodeId_++;
    node1_child0.name = "Conv2D [3x3]";
    node1_child0.isExpandable = false;
    node1_child0.parentId = node1.id;
    node1_child0.inputs.push_back(Port("input float32", PortType::FLOAT));
    node1_child0.inputs.push_back(Port("weights float32", PortType::FLOAT));
    node1_child0.inputs.push_back(Port("bias float32", PortType::FLOAT));
    node1_child0.outputs.push_back(Port("float32", PortType::FLOAT));
    node1_child0.outputs.push_back(Port("stats float64", PortType::FLOAT));
    node1_child0.parentInputPortMap = {0, -1, -1};  // First input maps to parent
    node1_child0.parentOutputPortMap = {-1, -1}; // Both internal

    Node node1_child1;
    node1_child1.id = nextNodeId_++;
    node1_child1.name = "BatchNorm";
    node1_child1.isExpandable = false;
    node1_child1.parentId = node1.id;
    node1_child1.inputs.push_back(Port("float32", PortType::FLOAT));
    node1_child1.inputs.push_back(Port("stats float64", PortType::FLOAT));
    node1_child1.outputs.push_back(Port("float32", PortType::FLOAT));
    node1_child1.outputs.push_back(Port("mean float64", PortType::FLOAT));
    node1_child1.outputs.push_back(Port("var float64", PortType::FLOAT));
    node1_child1.parentInputPortMap = {-1, -1}; // Internal
    node1_child1.parentOutputPortMap = {-1, -1, -1}; // Internal

    Node node1_child2;
    node1_child2.id = nextNodeId_++;
    node1_child2.name = "ReLU";
    node1_child2.isExpandable = false;
    node1_child2.parentId = node1.id;
    node1_child2.inputs.push_back(Port("float32", PortType::FLOAT));
    node1_child2.outputs.push_back(Port("float32", PortType::FLOAT));
    node1_child2.parentInputPortMap = {-1}; // Internal
    node1_child2.parentOutputPortMap = {-1}; // Internal

    Node node1_child3;
    node1_child3.id = nextNodeId_++;
    node1_child3.name = "Dropout [0.2]";
    node1_child3.isExpandable = false;
    node1_child3.parentId = node1.id;
    node1_child3.inputs.push_back(Port("float32", PortType::FLOAT));
    node1_child3.outputs.push_back(Port("float32", PortType::FLOAT));
    node1_child3.parentInputPortMap = {-1}; // Internal
    node1_child3.parentOutputPortMap = {0}; // Maps to parent output

    node1.childNodeIds.push_back(node1_child0.id);
    node1.childNodeIds.push_back(node1_child1.id);
    node1.childNodeIds.push_back(node1_child2.id);
    node1.childNodeIds.push_back(node1_child3.id);

    // Regular Node 2
    Node node2;
    node2.id = nextNodeId_++;
    node2.name = "MaxPool2D [2x2]";
    node2.isExpandable = false;
    node2.parentId = -1;
    node2.inputs.push_back(Port("float32", PortType::FLOAT));
    node2.outputs.push_back(Port("float32", PortType::FLOAT));

    // Regular Node 3
    Node node3;
    node3.id = nextNodeId_++;
    node3.name = "Conv2D [5x5]";
    node3.isExpandable = false;
    node3.parentId = -1;
    node3.inputs.push_back(Port("float32", PortType::FLOAT));
    node3.outputs.push_back(Port("float32", PortType::FLOAT));

    // Expandable Node 4 (ResNet-style Add block)
    Node node4;
    node4.id = nextNodeId_++;
    node4.name = "Residual Add";
    node4.isExpandable = true;
    node4.parentId = -1;
    node4.inputs.push_back(Port("branch_a float32", PortType::FLOAT));
    node4.inputs.push_back(Port("branch_b float32", PortType::FLOAT));
    node4.outputs.push_back(Port("float32", PortType::FLOAT));

    // Children of Node 4 (Simple add operation internals)
    Node node4_child0;
    node4_child0.id = nextNodeId_++;
    node4_child0.name = "Add";
    node4_child0.isExpandable = false;
    node4_child0.parentId = node4.id;
    node4_child0.inputs.push_back(Port("a float32", PortType::FLOAT));
    node4_child0.inputs.push_back(Port("b float32", PortType::FLOAT));
    node4_child0.outputs.push_back(Port("float32", PortType::FLOAT));
    node4_child0.parentInputPortMap = {0, 1}; // Maps to both parent inputs
    node4_child0.parentOutputPortMap = {-1}; // Internal

    Node node4_child1;
    node4_child1.id = nextNodeId_++;
    node4_child1.name = "Scale [0.5]";
    node4_child1.isExpandable = false;
    node4_child1.parentId = node4.id;
    node4_child1.inputs.push_back(Port("float32", PortType::FLOAT));
    node4_child1.outputs.push_back(Port("float32", PortType::FLOAT));
    node4_child1.parentInputPortMap = {-1}; // Internal
    node4_child1.parentOutputPortMap = {0}; // Maps to parent output

    node4.childNodeIds.push_back(node4_child0.id);
    node4.childNodeIds.push_back(node4_child1.id);

    // Regular Node 5
    Node node5;
    node5.id = nextNodeId_++;
    node5.name = "Flatten";
    node5.isExpandable = false;
    node5.parentId = -1;
    node5.inputs.push_back(Port("float32", PortType::FLOAT));
    node5.outputs.push_back(Port("float32", PortType::FLOAT));

    // Regular Node 6
    Node node6;
    node6.id = nextNodeId_++;
    node6.name = "Dense [512]";
    node6.isExpandable = false;
    node6.parentId = -1;
    node6.inputs.push_back(Port("float32", PortType::FLOAT));
    node6.outputs.push_back(Port("float32", PortType::FLOAT));

    // Regular Node 7
    Node node7;
    node7.id = nextNodeId_++;
    node7.name = "Dense [256]";
    node7.isExpandable = false;
    node7.parentId = -1;
    node7.inputs.push_back(Port("float32", PortType::FLOAT));
    node7.outputs.push_back(Port("float32", PortType::FLOAT));

    // Expandable Node 8 (Attention mechanism - complex multi-input/output)
    Node node8;
    node8.id = nextNodeId_++;
    node8.name = "Multi-Head Attention";
    node8.isExpandable = true;
    node8.parentId = -1;
    node8.inputs.push_back(Port("query float32", PortType::FLOAT));
    node8.inputs.push_back(Port("key float32", PortType::FLOAT));
    node8.inputs.push_back(Port("value float32", PortType::FLOAT));
    node8.outputs.push_back(Port("float32", PortType::FLOAT));
    node8.outputs.push_back(Port("weights float64", PortType::FLOAT));

    // Children of Node 8 (Complex attention internals with many ports)
    Node node8_child0;
    node8_child0.id = nextNodeId_++;
    node8_child0.name = "Q Linear [256]";
    node8_child0.isExpandable = false;
    node8_child0.parentId = node8.id;
    node8_child0.inputs.push_back(Port("float32", PortType::FLOAT));
    node8_child0.outputs.push_back(Port("q_proj float32", PortType::FLOAT));
    node8_child0.outputs.push_back(Port("q_bias float32", PortType::FLOAT));
    node8_child0.parentInputPortMap = {0};  // Maps to query input
    node8_child0.parentOutputPortMap = {-1, -1}; // Internal

    Node node8_child1;
    node8_child1.id = nextNodeId_++;
    node8_child1.name = "K Linear [256]";
    node8_child1.isExpandable = false;
    node8_child1.parentId = node8.id;
    node8_child1.inputs.push_back(Port("float32", PortType::FLOAT));
    node8_child1.outputs.push_back(Port("k_proj float32", PortType::FLOAT));
    node8_child1.outputs.push_back(Port("k_bias float32", PortType::FLOAT));
    node8_child1.parentInputPortMap = {1};  // Maps to key input
    node8_child1.parentOutputPortMap = {-1, -1}; // Internal

    Node node8_child2;
    node8_child2.id = nextNodeId_++;
    node8_child2.name = "V Linear [256]";
    node8_child2.isExpandable = false;
    node8_child2.parentId = node8.id;
    node8_child2.inputs.push_back(Port("float32", PortType::FLOAT));
    node8_child2.outputs.push_back(Port("v_proj float32", PortType::FLOAT));
    node8_child2.outputs.push_back(Port("v_bias float32", PortType::FLOAT));
    node8_child2.parentInputPortMap = {2};  // Maps to value input
    node8_child2.parentOutputPortMap = {-1, -1}; // Internal

    Node node8_child3;
    node8_child3.id = nextNodeId_++;
    node8_child3.name = "MatMul [Q•K^T]";
    node8_child3.isExpandable = false;
    node8_child3.parentId = node8.id;
    node8_child3.inputs.push_back(Port("q float32", PortType::FLOAT));
    node8_child3.inputs.push_back(Port("k float32", PortType::FLOAT));
    node8_child3.outputs.push_back(Port("scores float32", PortType::FLOAT));
    node8_child3.parentInputPortMap = {-1, -1}; // Internal
    node8_child3.parentOutputPortMap = {-1}; // Internal

    Node node8_child4;
    node8_child4.id = nextNodeId_++;
    node8_child4.name = "Softmax";
    node8_child4.isExpandable = false;
    node8_child4.parentId = node8.id;
    node8_child4.inputs.push_back(Port("float32", PortType::FLOAT));
    node8_child4.outputs.push_back(Port("attn_weights float32", PortType::FLOAT));
    node8_child4.outputs.push_back(Port("max_value float64", PortType::FLOAT));
    node8_child4.parentInputPortMap = {-1}; // Internal
    node8_child4.parentOutputPortMap = {-1, 1}; // Second output maps to parent weights output

    Node node8_child5;
    node8_child5.id = nextNodeId_++;
    node8_child5.name = "MatMul [Attn•V]";
    node8_child5.isExpandable = false;
    node8_child5.parentId = node8.id;
    node8_child5.inputs.push_back(Port("attn float32", PortType::FLOAT));
    node8_child5.inputs.push_back(Port("v float32", PortType::FLOAT));
    node8_child5.outputs.push_back(Port("float32", PortType::FLOAT));
    node8_child5.parentInputPortMap = {-1, -1}; // Internal
    node8_child5.parentOutputPortMap = {0}; // Maps to parent output

    node8.childNodeIds.push_back(node8_child0.id);
    node8.childNodeIds.push_back(node8_child1.id);
    node8.childNodeIds.push_back(node8_child2.id);
    node8.childNodeIds.push_back(node8_child3.id);
    node8.childNodeIds.push_back(node8_child4.id);
    node8.childNodeIds.push_back(node8_child5.id);

    // Regular Node 9
    Node node9;
    node9.id = nextNodeId_++;
    node9.name = "LayerNorm";
    node9.isExpandable = false;
    node9.parentId = -1;
    node9.inputs.push_back(Port("float32", PortType::FLOAT));
    node9.outputs.push_back(Port("float32", PortType::FLOAT));

    // Regular Node 10
    Node node10;
    node10.id = nextNodeId_++;
    node10.name = "Softmax [Logits]";
    node10.isExpandable = false;
    node10.parentId = -1;
    node10.inputs.push_back(Port("float32", PortType::FLOAT));
    node10.outputs.push_back(Port("float32", PortType::FLOAT));

    // Regular Node 11
    Node node11;
    node11.id = nextNodeId_++;
    node11.name = "Output [1000 classes]";
    node11.isExpandable = false;
    node11.parentId = -1;
    node11.inputs.push_back(Port("float32", PortType::FLOAT));

    // Add all nodes to model
    nodes_.push_back(node0);
    nodes_.push_back(node1);
    nodes_.push_back(node1_child0);
    nodes_.push_back(node1_child1);
    nodes_.push_back(node1_child2);
    nodes_.push_back(node1_child3);
    nodes_.push_back(node2);
    nodes_.push_back(node3);
    nodes_.push_back(node4);
    nodes_.push_back(node4_child0);
    nodes_.push_back(node4_child1);
    nodes_.push_back(node5);
    nodes_.push_back(node6);
    nodes_.push_back(node7);
    nodes_.push_back(node8);
    nodes_.push_back(node8_child0);
    nodes_.push_back(node8_child1);
    nodes_.push_back(node8_child2);
    nodes_.push_back(node8_child3);
    nodes_.push_back(node8_child4);
    nodes_.push_back(node8_child5);
    nodes_.push_back(node9);
    nodes_.push_back(node10);
    nodes_.push_back(node11);

    // Build index
    for (size_t i = 0; i < nodes_.size(); i++) {
        nodeIdToIndex_[nodes_[i].id] = i;
    }

    // External connections (main graph flow - typical CNN architecture)
    connections_.push_back(Connection(node0.id, 0, node1.id, 0));   // Input → Conv Block
    connections_.push_back(Connection(node1.id, 0, node2.id, 0));   // Conv Block → MaxPool
    connections_.push_back(Connection(node2.id, 0, node3.id, 0));   // MaxPool → Conv2D
    connections_.push_back(Connection(node3.id, 0, node4.id, 0));   // Conv2D → Residual (branch a)
    connections_.push_back(Connection(node2.id, 0, node4.id, 1));   // MaxPool → Residual (branch b, skip connection)
    connections_.push_back(Connection(node4.id, 0, node5.id, 0));   // Residual → Flatten
    connections_.push_back(Connection(node5.id, 0, node6.id, 0));   // Flatten → Dense[512]
    connections_.push_back(Connection(node6.id, 0, node7.id, 0));   // Dense[512] → Dense[256]
    connections_.push_back(Connection(node7.id, 0, node8.id, 0));   // Dense[256] → Attention (query)
    connections_.push_back(Connection(node7.id, 0, node8.id, 1));   // Dense[256] → Attention (key)
    connections_.push_back(Connection(node7.id, 0, node8.id, 2));   // Dense[256] → Attention (value)
    connections_.push_back(Connection(node8.id, 0, node9.id, 0));   // Attention → LayerNorm
    connections_.push_back(Connection(node9.id, 0, node10.id, 0));  // LayerNorm → Softmax
    connections_.push_back(Connection(node10.id, 0, node11.id, 0)); // Softmax → Output

    // Internal connections for Node 1 (Conv2D Block)
    connections_.push_back(Connection(node1_child0.id, 0, node1_child1.id, 0));  // Conv → BatchNorm (data)
    connections_.push_back(Connection(node1_child0.id, 1, node1_child1.id, 1));  // Conv → BatchNorm (stats)
    connections_.push_back(Connection(node1_child1.id, 0, node1_child2.id, 0));  // BatchNorm → ReLU
    connections_.push_back(Connection(node1_child2.id, 0, node1_child3.id, 0));  // ReLU → Dropout

    // Internal connections for Node 4 (Residual Add)
    connections_.push_back(Connection(node4_child0.id, 0, node4_child1.id, 0));  // Add → Scale

    // Internal connections for Node 8 (Multi-Head Attention - complex graph)
    connections_.push_back(Connection(node8_child0.id, 0, node8_child3.id, 0));  // Q → MatMul[Q•K^T]
    connections_.push_back(Connection(node8_child1.id, 0, node8_child3.id, 1));  // K → MatMul[Q•K^T]
    connections_.push_back(Connection(node8_child3.id, 0, node8_child4.id, 0));  // Scores → Softmax
    connections_.push_back(Connection(node8_child4.id, 0, node8_child5.id, 0));  // Attn weights → MatMul[Attn•V]
    connections_.push_back(Connection(node8_child2.id, 0, node8_child5.id, 1));  // V → MatMul[Attn•V]

    printf("DataModel: Created AI Model Profiler Test Hierarchy\n");
    printf("  - 12 root nodes (3 expandable: Conv2D Block, Residual Add, Multi-Head Attention)\n");
    printf("  - Conv2D Block: 4 children (Conv2D, BatchNorm, ReLU, Dropout)\n");
    printf("  - Residual Add: 2 children (Add, Scale)\n");
    printf("  - Multi-Head Attention: 6 children with complex multi-input/output graph\n");
    printf("  - Total: %zu nodes, %zu connections\n", nodes_.size(), connections_.size());
}

void DataModel::Clear() {
    nodes_.clear();
    connections_.clear();
    nodeIdToIndex_.clear();
    nextNodeId_ = 0;
}

} // namespace GraphData
