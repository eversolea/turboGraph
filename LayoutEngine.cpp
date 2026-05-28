#include "LayoutEngine.h"
#include <cstdio>
#include <chrono>
#include <algorithm>
#include <functional>

#define IMGUI_DEFINE_MATH_OPERATORS
#include <imgui.h>
#include <imgui_internal.h>

void LayoutEngine::ComputeLayout(const GraphData::DataModel& model) {
    auto start = std::chrono::high_resolution_clock::now();

    nodePositions_.clear();
    nodeSizes_.clear();

    // Only layout ACTIVE nodes (root + expanded children)
    std::vector<GraphData::Node> activeNodes = GetActiveNodes(model);

    // Add padding around the entire layout
    float layoutPadding = 100.0f;

    // Grid layout (same logic as original CreateNodesGrid)
    for (size_t i = 0; i < activeNodes.size(); i++) {
        int col = i % nodesPerRow_;
        int row = i / nodesPerRow_;

        ImVec2 pos;
        pos.x = layoutPadding + col * (nodeWidth_ + horizontalSpacing_);
        pos.y = layoutPadding + row * (nodeHeight_ + verticalSpacing_);

        nodePositions_[activeNodes[i].id] = pos;
        nodeSizes_[activeNodes[i].id] = ImVec2(nodeWidth_, nodeHeight_);
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    printf("LayoutEngine: Computed layout for %zu active nodes in %lld ms\n",
           activeNodes.size(), duration.count());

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

std::vector<GraphData::Node> LayoutEngine::GetActiveNodes(const GraphData::DataModel& model) const {
    std::vector<GraphData::Node> activeNodes;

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
            activeNodes.push_back(*node);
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

std::vector<ImRect> LayoutEngine::GetChangedRegions(const std::map<int, ImVec2>& oldPositions) const {
    std::vector<ImRect> regions;

    // Nodes that moved or appeared
    for (const auto& [id, newPos] : nodePositions_) {
        if (oldPositions.count(id)) {
            // Node existed before
            if (oldPositions.at(id) != newPos) {
                // Node moved - mark both old and new positions dirty
                ImVec2 size = nodeSizes_.at(id);
                regions.push_back(ImRect(oldPositions.at(id), oldPositions.at(id) + size));
                regions.push_back(ImRect(newPos, newPos + size));
            }
            // else: node didn't move, no change
        } else {
            // New node appeared (was collapsed, now expanded)
            ImVec2 size = nodeSizes_.at(id);
            regions.push_back(ImRect(newPos, newPos + size));
        }
    }

    // Nodes that disappeared (were expanded, now collapsed)
    for (const auto& [id, oldPos] : oldPositions) {
        if (!nodePositions_.count(id)) {
            // Node no longer in layout - use default size
            ImVec2 size(nodeWidth_, nodeHeight_);
            regions.push_back(ImRect(oldPos, oldPos + size));
        }
    }

    return regions;
}

void LayoutEngine::SetGridParameters(float nodeW, float nodeH, float hSpacing, float vSpacing, int perRow) {
    nodeWidth_ = nodeW;
    nodeHeight_ = nodeH;
    horizontalSpacing_ = hSpacing;
    verticalSpacing_ = vSpacing;
    nodesPerRow_ = perRow;
}
