#include "LayoutEngine.h"
#include <cstdio>
#include <chrono>
#include <algorithm>
#include <functional>

// Additional includes for layered layout algorithm
#include <map>
#include <set>
#include <vector>
#include <queue>

#define IMGUI_DEFINE_MATH_OPERATORS
#include <imgui.h>
#include <imgui_internal.h>

// Helper function: Calculate node width based on text length
static float CalculateNodeWidth(const GraphData::Node& node, float minWidth = 150.0f) {
    ImFont* font = ImGui::GetFont();
    if (!font) {
        printf("WARNING: ImGui font not available, using default width\n");
        return 150.0f;  // Fallback if font not initialized
    }

    float fontSize = ImGui::GetFontSize();

    // Measure TITLE text width
    ImVec2 titleSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, node.name.c_str());
    float titlePadding = 24.0f;  // Left/right padding (12px each side)
    float iconSpace = node.isExpandable ? 28.0f : 0.0f;  // Space for +/- icon
    float titleWidth = titleSize.x + titlePadding + iconSpace;

    // Measure INPUT/OUTPUT label widths (this is what was missing!)
    float maxInputWidth = 0.0f;
    float maxOutputWidth = 0.0f;

    for (const auto& input : node.inputs) {
        ImVec2 labelSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, input.name.c_str());
        // Add connector dot space + padding (from NodesInput constructor logic)
        float connectorDotSpace = (0.4f + 0.7f + 0.4f) * fontSize;  // padding + dot + padding
        float inputWidth = labelSize.x + connectorDotSpace + (0.4f * fontSize);  // extra padding
        maxInputWidth = std::max(maxInputWidth, inputWidth);
    }

    for (const auto& output : node.outputs) {
        ImVec2 labelSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, output.name.c_str());
        // Add connector dot space + padding (from NodesOutput constructor logic)
        float connectorDotSpace = (0.4f + 0.7f + 0.4f) * fontSize;  // padding + dot + padding
        float outputWidth = labelSize.x + connectorDotSpace + (0.4f * fontSize);  // extra padding
        maxOutputWidth = std::max(maxOutputWidth, outputWidth);
    }

    // Node width = inputs + separator + outputs (from BuildNodeGeometry logic)
    float separator = 1.7f * fontSize;  // ImGuiNodesHSeparation
    float ioWidth = maxInputWidth + separator + maxOutputWidth;

    // Final width is the maximum of title width and I/O width
    float calculatedWidth = std::max(titleWidth, ioWidth);

    // Ensure minimum width
    return std::max(minWidth, calculatedWidth);
}

void LayoutEngine::ComputeLayout(const GraphData::DataModel& model) {
    auto start = std::chrono::high_resolution_clock::now();

    nodePositions_.clear();
    nodeSizes_.clear();

    // Only layout ACTIVE nodes (root + expanded children)
    std::vector<const GraphData::Node*> activeNodes = GetActiveNodes(model);

    // Add padding around the entire layout
    float layoutPadding = 100.0f;

    printf("\nComputeLayout: Calculating widths for %zu nodes\n", activeNodes.size());

    // First pass: Calculate node sizes and organize by column
    int numRows = (activeNodes.size() + nodesPerRow_ - 1) / nodesPerRow_;
    std::vector<float> columnMaxWidths(nodesPerRow_, 0.0f);

    for (size_t i = 0; i < activeNodes.size(); i++) {
        const GraphData::Node* node = activeNodes[i];  // Now a pointer!
        float nodeWidth = CalculateNodeWidth(*node);
        nodeSizes_[node->id] = ImVec2(nodeWidth, nodeHeight_);

        // Track max width per column
        int col = i % nodesPerRow_;
        columnMaxWidths[col] = std::max(columnMaxWidths[col], nodeWidth);
    }

    // Calculate cumulative X positions for each column
    std::vector<float> columnXPositions(nodesPerRow_);
    columnXPositions[0] = layoutPadding;
    for (int col = 1; col < nodesPerRow_; col++) {
        columnXPositions[col] = columnXPositions[col - 1] + columnMaxWidths[col - 1] + horizontalSpacing_;
    }

    // Second pass: Grid layout positioning using column positions
    for (size_t i = 0; i < activeNodes.size(); i++) {
        int col = i % nodesPerRow_;
        int row = i / nodesPerRow_;

        ImVec2 pos;
        pos.x = columnXPositions[col];
        pos.y = layoutPadding + row * (nodeHeight_ + verticalSpacing_);

        nodePositions_[activeNodes[i]->id] = pos;
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    printf("LayoutEngine: Computed layout for %zu active nodes in %lld ms\n",
           activeNodes.size(), duration.count());
}


void LayoutEngine::ComputeLayoutLayered(const GraphData::DataModel& model) {
    auto start = std::chrono::high_resolution_clock::now();

    nodePositions_.clear();
    nodeSizes_.clear();

    // Only layout ACTIVE nodes (root + expanded children)
    std::vector<const GraphData::Node*> activeNodes = GetActiveNodes(model);

    if (activeNodes.empty()) {
        printf("LayoutEngine: No active nodes to layout\n");
        return;
    }

#ifndef NDEBUG
    printf("\n=== ComputeLayoutLayered Debug ===\n");
    printf("Active nodes (%zu total):\n", activeNodes.size());
    for (const GraphData::Node* node : activeNodes) {
        printf("  Node %d: '%s' (parent=%d, expandable=%d)\n",
               node->id, node->name.c_str(), node->parentId, node->isExpandable);
    }
#endif

    // Build adjacency lists for active nodes only
    std::map<int, std::vector<int>> outgoing;  // nodeId -> [target nodeIds]
    std::map<int, std::vector<int>> incoming;  // nodeId -> [source nodeIds]
    std::map<int, const GraphData::Node*> nodeById;

    for (const GraphData::Node* node : activeNodes) {
        nodeById[node->id] = node;
        outgoing[node->id] = {};
        incoming[node->id] = {};
    }

    // Build edge lists with connection substitution for expanded nodes
    printf("\nProcessing connections (with substitution for expanded nodes):\n");
    int connectionCount = 0;
    int substitutedCount = 0;

    for (const auto& conn : model.GetConnections()) {
        //Actual_ are the real node data to use after substitution, vs conn.sourceNodeId
        // (which might be an expanded/inactive node)
        int actualSrcNodeId = conn.sourceNodeId;
        int actualSrcPort = conn.sourcePortIndex;
        int actualDstNodeId = conn.targetNodeId;
        int actualDstPort = conn.targetPortIndex;

        bool srcSubstituted = false;
        bool dstSubstituted = false;

        // Substitute source if it's expanded (not in active nodes)
        // Must do this because the expanded node dissapears and is replaced by the subgraph it represents
        if (nodeById.count(conn.sourceNodeId) == 0) {
            // Source node is not active (likely expanded) - find child that provides this output
            const GraphData::Node* child = model.FindChildProvidingOutputPort(
                conn.sourceNodeId, conn.sourcePortIndex);

            if (child && nodeById.count(child->id)) {
                actualSrcNodeId = child->id;
                actualSrcPort = model.FindChildPortIndex(child->parentOutputPortMap, conn.sourcePortIndex);
                srcSubstituted = true;
            } else {
                // No active child provides this port - skip connection
                continue;
            }
        }

        // Substitute target if it's expanded (not in active nodes)
        if (nodeById.count(conn.targetNodeId) == 0) {
            // Target node is not active (likely expanded) - find child that accepts this input
            const GraphData::Node* child = model.FindChildAcceptingInputPort(
                conn.targetNodeId, conn.targetPortIndex);

            if (child && nodeById.count(child->id)) {
                actualDstNodeId = child->id;
                actualDstPort = model.FindChildPortIndex(child->parentInputPortMap, conn.targetPortIndex);
                dstSubstituted = true;
            } else {
                // No active child accepts this port - skip connection
                continue;
            }
        }

        // Now we have actual active node IDs - add the connection
        if (nodeById.count(actualSrcNodeId) && nodeById.count(actualDstNodeId)) {
            const GraphData::Node* srcNode = nodeById[actualSrcNodeId];
            const GraphData::Node* dstNode = nodeById[actualDstNodeId];

#ifndef NDEBUG
            if (srcSubstituted || dstSubstituted) {
                printf("  [SUBSTITUTED] ");
                substitutedCount++;
            } else {
                printf("  ");
            }

            printf("%s (id=%d) -> %s (id=%d)",
                   srcNode->name.c_str(), actualSrcNodeId,
                   dstNode->name.c_str(), actualDstNodeId);

            if (srcSubstituted) {
                printf(" [src: %d->%d]", conn.sourceNodeId, actualSrcNodeId);
            }
            if (dstSubstituted) {
                printf(" [dst: %d->%d]", conn.targetNodeId, actualDstNodeId);
            }
            printf("\n");
#endif

            outgoing[actualSrcNodeId].push_back(actualDstNodeId);
            incoming[actualDstNodeId].push_back(actualSrcNodeId);
            connectionCount++;
        }
    }
    printf("Total connections: %d (%d substituted)\n", connectionCount, substitutedCount);

    // Phase 1: Layer Assignment (Topological Sort with Longest Path)
    printf("\nPhase 1: Layer Assignment\n");
    std::map<int, int> nodeLayers;  // nodeId -> layer index
    std::map<int, int> inDegree;

    // Calculate in-degrees
    printf("In-degrees:\n");
    for (const GraphData::Node* node : activeNodes) {
        inDegree[node->id] = incoming[node->id].size();
        printf("  Node %d (%s): in-degree=%d\n",
               node->id, node->name.c_str(), inDegree[node->id]);
    }

    // BFS-based topological sort with layer assignment
    std::queue<int> queue;
    printf("\nStarting nodes (in-degree = 0):\n");
    for (const GraphData::Node* node : activeNodes) {
        if (inDegree[node->id] == 0) {
            queue.push(node->id);
            nodeLayers[node->id] = 0;  // Start at layer 0
            printf("  Node %d (%s) -> Layer 0\n", node->id, node->name.c_str());
        }
    }

    int maxLayer = 0;
    printf("\nLayer assignment process:\n");
    while (!queue.empty()) {
        int currentId = queue.front();
        queue.pop();

        int currentLayer = nodeLayers[currentId];
        const GraphData::Node* currentNode = nodeById[currentId];

        for (int targetId : outgoing[currentId]) {
            // Assign target to next layer (longest path)
            int proposedLayer = currentLayer + 1;
            if (nodeLayers.count(targetId) == 0 || nodeLayers[targetId] < proposedLayer) {
                const GraphData::Node* targetNode = nodeById[targetId];
                printf("  %s (layer %d) -> %s: assign layer %d\n",
                       currentNode->name.c_str(), currentLayer,
                       targetNode->name.c_str(), proposedLayer);
                nodeLayers[targetId] = proposedLayer;
                maxLayer = std::max(maxLayer, proposedLayer);
            }

            inDegree[targetId]--;
            if (inDegree[targetId] == 0) {
                queue.push(targetId);
            }
        }
    }

    // Handle cycles (nodes not yet assigned)
    printf("\nChecking for cycles:\n");
    for (const GraphData::Node* node : activeNodes) {
        if (nodeLayers.count(node->id) == 0) {
            nodeLayers[node->id] = maxLayer + 1;
            printf("  Node %d (%s) has cycle, placing at layer %d\n",
                   node->id, node->name.c_str(), maxLayer + 1);
        }
    }

    printf("\nFinal layer assignments:\n");
    for (const GraphData::Node* node : activeNodes) {
        printf("  Layer %d: Node %d (%s, parent=%d)\n",
               nodeLayers[node->id], node->id, node->name.c_str(), node->parentId);
    }

    // Phase 2: Organize nodes by layer
    printf("\nPhase 2: Organizing nodes by layer\n");
    std::vector<std::vector<int>> layers(maxLayer + 2);  // Extra layer for cycles
    for (const GraphData::Node* node : activeNodes) {
        int layer = nodeLayers[node->id];
        layers[layer].push_back(node->id);
    }

    // Print layer organization
    for (size_t layerIdx = 0; layerIdx < layers.size(); layerIdx++) {
        if (layers[layerIdx].empty()) continue;
        printf("  Layer %zu (%zu nodes):\n", layerIdx, layers[layerIdx].size());
        for (int nodeId : layers[layerIdx]) {
            const GraphData::Node* node = nodeById[nodeId];
            printf("    - Node %d: %s (parent=%d)\n", nodeId, node->name.c_str(), node->parentId);
        }
    }

    // Phase 3: Simple crossing reduction (median heuristic - 1 pass)
    // For each layer, sort nodes by median position of their neighbors in previous layer
    for (int layerIdx = 1; layerIdx <= maxLayer; layerIdx++) {
        std::vector<std::pair<float, int>> nodeMedians;  // (median position, nodeId)

        for (int nodeId : layers[layerIdx]) {
            // Find positions of incoming nodes in previous layer
            std::vector<int> incomingPositions;
            for (int srcId : incoming[nodeId]) {
                if (nodeLayers[srcId] == layerIdx - 1) {
                    // Find position of srcId in previous layer
                    auto it = std::find(layers[layerIdx - 1].begin(),
                                       layers[layerIdx - 1].end(), srcId);
                    if (it != layers[layerIdx - 1].end()) {
                        incomingPositions.push_back(it - layers[layerIdx - 1].begin());
                    }
                }
            }

            // Calculate median position
            float median = 0.0f;
            if (!incomingPositions.empty()) {
                std::sort(incomingPositions.begin(), incomingPositions.end());
                size_t mid = incomingPositions.size() / 2;
                if (incomingPositions.size() % 2 == 0) {
                    median = (incomingPositions[mid - 1] + incomingPositions[mid]) / 2.0f;
                } else {
                    median = incomingPositions[mid];
                }
            } else {
                // No incoming edges, use current position as median
                auto it = std::find(layers[layerIdx].begin(), layers[layerIdx].end(), nodeId);
                median = static_cast<float>(it - layers[layerIdx].begin());
            }

            nodeMedians.push_back({median, nodeId});
        }

        // Sort by median position
        std::sort(nodeMedians.begin(), nodeMedians.end());

        // Update layer with sorted order
        layers[layerIdx].clear();
        for (const auto& [median, nodeId] : nodeMedians) {
            layers[layerIdx].push_back(nodeId);
        }
    }

    // Phase 4: Coordinate Assignment (Left-to-Right flow with dynamic widths)
    printf("\nPhase 4: Coordinate Assignment\n");
    float layoutPadding = 100.0f;
    float layerSpacing = horizontalSpacing_ * 2.0f;  // More horizontal space between layers

    // First pass: Calculate node sizes and max width per layer
    std::vector<float> maxLayerWidths(layers.size(), 0.0f);
    for (size_t layerIdx = 0; layerIdx < layers.size(); layerIdx++) {
        const auto& layer = layers[layerIdx];
        for (int nodeId : layer) {
            const GraphData::Node* node = nodeById[nodeId];
            float nodeWidth = CalculateNodeWidth(*node);
            nodeSizes_[nodeId] = ImVec2(nodeWidth, nodeHeight_);
            maxLayerWidths[layerIdx] = std::max(maxLayerWidths[layerIdx], nodeWidth);
            printf("  Node %d (%s): width=%.1f\n", nodeId, node->name.c_str(), nodeWidth);
        }
    }

    // Second pass: Position nodes using accumulated layer widths
    float currentX = layoutPadding;
    for (size_t layerIdx = 0; layerIdx < layers.size(); layerIdx++) {
        const auto& layer = layers[layerIdx];

        if (layer.empty()) continue;

        float yStart = layoutPadding;  // Top-aligned

        // Position nodes in this layer
        for (size_t i = 0; i < layer.size(); i++) {
            int nodeId = layer[i];

            ImVec2 pos;
            pos.x = currentX;
            pos.y = yStart + i * (nodeHeight_ + verticalSpacing_);

            nodePositions_[nodeId] = pos;
        }

        // Advance X position by max width in this layer + spacing
        currentX += maxLayerWidths[layerIdx] + layerSpacing;
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    printf("LayoutEngine: Computed layered layout for %zu active nodes (%d layers) in %lld ms\n",
           activeNodes.size(), maxLayer + 1, duration.count());
}

void LayoutEngine::ToggleExpand(int nodeId) {
    if (expandedNodes_.count(nodeId)) {
        expandedNodes_.erase(nodeId);
        printf("LayoutEngine: Node %d collapsed\n", nodeId);
    } else {
        expandedNodes_.insert(nodeId);
        printf("LayoutEngine: Node %d expanded\n", nodeId);
    }
}

void LayoutEngine::ExpandNode(int nodeId) {
    expandedNodes_.insert(nodeId);
    printf("LayoutEngine: Node %d expanded\n", nodeId);
}

void LayoutEngine::CollapseNode(int nodeId) {
    expandedNodes_.erase(nodeId);
    printf("LayoutEngine: Node %d collapsed\n", nodeId);
}

bool LayoutEngine::IsExpanded(int nodeId) const {
    return expandedNodes_.count(nodeId) > 0;
}

std::vector<const GraphData::Node*> LayoutEngine::GetActiveNodes(const GraphData::DataModel& model) const {
    std::vector<const GraphData::Node*> activeNodes;

    // Helper lambda for recursive traversal
    std::function<void(int)> addNodeAndChildren = [&](int nodeId) {
        const GraphData::Node* node = model.GetNode(nodeId);
        if (!node) return;

        // If expanded, REPLACE parent with children (don't add parent)
        if (IsExpanded(nodeId) && node->isExpandable) {
            for (int childId : node->childNodeIds) {
                addNodeAndChildren(childId);
            }
        } else {
            // Not expanded (or not expandable): add this node
            activeNodes.push_back(node);  // Store pointer, not copy!
        }
    };

    // Start with all root nodes (parentId == -1)
    for (size_t i = 0; i < model.GetNodeCount(); i++) {
        const GraphData::Node* node = model.GetNode(i);
        if (node && node->parentId == -1) {
            addNodeAndChildren(node->id);
        }
    }

    return activeNodes;
}

bool LayoutEngine::IsNodeActive(int nodeId, const GraphData::DataModel& model) const {
    const GraphData::Node* node = model.GetNode(nodeId);
    if (!node) return false;

    // Root nodes are always active
    if (node->parentId == -1) return true;

    // Check if all ancestors are expanded
    int currentId = node->parentId;
    while (currentId != -1) {
        const GraphData::Node* parent = model.GetNode(currentId);
        if (!parent) return false;

        if (!IsExpanded(currentId)) return false;  // Parent collapsed, we're hidden

        currentId = parent->parentId;
    }

    return true;  // All ancestors expanded
}

ImVec2 LayoutEngine::GetNodePosition(int nodeId) const {
    auto it = nodePositions_.find(nodeId);
    if (it != nodePositions_.end()) {
        return it->second;
    }
    return ImVec2(0, 0);
}

ImVec2 LayoutEngine::GetNodeSize(int nodeId) const {
    auto it = nodeSizes_.find(nodeId);
    if (it != nodeSizes_.end()) {
        return it->second;
    }
    return ImVec2(nodeWidth_, nodeHeight_);
}

bool LayoutEngine::HasNodePosition(int nodeId) const {
    return nodePositions_.find(nodeId) != nodePositions_.end();
}

ImRect LayoutEngine::GetWorldBounds() const {
    if (nodePositions_.empty()) {
        return ImRect(ImVec2(0, 0), ImVec2(0, 0));
    }

    ImVec2 min(FLT_MAX, FLT_MAX);
    ImVec2 max(-FLT_MAX, -FLT_MAX);

    for (const auto& [id, pos] : nodePositions_) {
        ImVec2 size = nodeSizes_.at(id);

        min.x = std::min(min.x, pos.x);
        min.y = std::min(min.y, pos.y);
        max.x = std::max(max.x, pos.x + size.x);
        max.y = std::max(max.y, pos.y + size.y);
    }

    printf("LayoutEngine::GetWorldBounds: Before padding - min=(%.0f, %.0f), max=(%.0f, %.0f)\n",
           min.x, min.y, max.x, max.y);

    // Add padding to the right and bottom edges
    float layoutPadding = 100.0f;
    max.x += layoutPadding;
    max.y += layoutPadding;

    printf("LayoutEngine::GetWorldBounds: After padding - max=(%.0f, %.0f)\n", max.x, max.y);

    // Min already includes padding (nodes start at layoutPadding, layoutPadding)
    // But ensure we include origin for proper bounds
    min.x = 0.0f;
    min.y = 0.0f;

    return ImRect(min, max);
}

void LayoutEngine::Clear() {
    nodePositions_.clear();
    nodeSizes_.clear();
}

ImRect LayoutEngine::GetNodeBounds(int nodeId) const {
    if (!HasNodePosition(nodeId)) {
        return ImRect(ImVec2(0, 0), ImVec2(0, 0));
    }
    ImVec2 pos = nodePositions_.at(nodeId);
    ImVec2 size = nodeSizes_.at(nodeId);
    return ImRect(pos, pos + size);
}

std::vector<ImRect> LayoutEngine::GetChangedRegions(const std::map<int, ImVec2>& oldPositions,
                                                     const std::vector<GraphData::Connection>& connections) const {
    std::vector<ImRect> regions;

    // Detect if this is a single-node drag (skip expensive "new nodes" check)
    bool isUpdateADrag = oldPositions.size() == 1;

    //Only iterate through moved nodes
    for (const auto& [id, oldPos] : oldPositions) {
        if (nodePositions_.count(id)) {
            // Node still exists - check if it moved
            ImVec2 newPos = nodePositions_.at(id);
            if (oldPos != newPos) {
                // Node moved - mark both old and new positions dirty
                ImVec2 size = nodeSizes_.at(id);
                regions.push_back(ImRect(oldPos, oldPos + size));
                regions.push_back(ImRect(newPos, newPos + size));
            }
        } else {
            // Node disappeared (was expanded, now collapsed)
            ImVec2 size(nodeWidth_, nodeHeight_);
            regions.push_back(ImRect(oldPos, oldPos + size));
        }
    }

    // Check for newly appeared nodes (were collapsed, now expanded), skipping for single-node drag
    if (!isUpdateADrag) {
        for (const auto& [id, newPos] : nodePositions_) {
            if (!oldPositions.count(id)) {
                // New node appeared
                ImVec2 size = nodeSizes_.at(id);
                regions.push_back(ImRect(newPos, newPos + size));
            }
        }
    }

    // STEP 2: Add edge bounding boxes for all moved nodes
    // This fixes the edge culling bug where edges crossing tiles weren't marked dirty
    for (const auto& [movedNodeId, oldPos] : oldPositions) {
        // Find all connections involving this moved node
        for (const auto& conn : connections) {
            if (conn.sourceNodeId == movedNodeId || conn.targetNodeId == movedNodeId) {
                // Get source and dest positions
                ImVec2 srcPos, dstPos;

                if (nodePositions_.count(conn.sourceNodeId) && nodePositions_.count(conn.targetNodeId)) {
                    srcPos = nodePositions_.at(conn.sourceNodeId);
                    dstPos = nodePositions_.at(conn.targetNodeId);

                    // Calculate edge bounding box (with control point offset ±50)
                    float minX = ImMin(srcPos.x, dstPos.x) - 50.0f;
                    float maxX = ImMax(srcPos.x, dstPos.x) + 50.0f;
                    float minY = ImMin(srcPos.y, dstPos.y);
                    float maxY = ImMax(srcPos.y, dstPos.y);

                    regions.push_back(ImRect(ImVec2(minX, minY), ImVec2(maxX, maxY)));
                }
            }
        }
    }

    return regions;
}

void LayoutEngine::SetGridParameters(float nodeW, float nodeH, float hSpacing, float vSpacing) {
    nodeWidth_ = nodeW;
    nodeHeight_ = nodeH;
    horizontalSpacing_ = hSpacing;
    verticalSpacing_ = vSpacing;
}
