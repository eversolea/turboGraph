#include "LayoutEngine.h"
#include <cstdio>
#include <chrono>
#include <algorithm>

#define IMGUI_DEFINE_MATH_OPERATORS
#include <imgui.h>
#include <imgui_internal.h>

void LayoutEngine::ComputeLayout(const GraphData::DataModel& model) {
    auto start = std::chrono::high_resolution_clock::now();

    nodePositions_.clear();
    nodeSizes_.clear();

    // Only layout ACTIVE nodes (root + expanded children)
    std::vector<GraphData::Node> activeNodes = model.GetActiveNodes();

    // Grid layout (same logic as original CreateNodesGrid)
    for (size_t i = 0; i < activeNodes.size(); i++) {
        int col = i % nodesPerRow_;
        int row = i / nodesPerRow_;

        ImVec2 pos;
        pos.x = col * (nodeWidth_ + horizontalSpacing_);
        pos.y = row * (nodeHeight_ + verticalSpacing_);

        nodePositions_[activeNodes[i].id] = pos;
        nodeSizes_[activeNodes[i].id] = ImVec2(nodeWidth_, nodeHeight_);
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    printf("LayoutEngine: Computed layout for %zu active nodes in %lld ms\n",
           activeNodes.size(), duration.count());
}

void LayoutEngine::OnExpandNode(int nodeId, const GraphData::DataModel& model) {
    // TODO: Future - recompute layout for affected region only
    // For now, recompute entire layout (simple but works)
    printf("LayoutEngine: Recomputing layout after expand node %d\n", nodeId);
    ComputeLayout(model);
}

void LayoutEngine::OnCollapseNode(int nodeId, const GraphData::DataModel& model) {
    // TODO: Future - recompute layout for affected region only
    printf("LayoutEngine: Recomputing layout after collapse node %d\n", nodeId);
    ComputeLayout(model);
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

    return ImRect(min, max);
}

void LayoutEngine::Clear() {
    nodePositions_.clear();
    nodeSizes_.clear();
}

void LayoutEngine::SetGridParameters(float nodeW, float nodeH, float hSpacing, float vSpacing, int perRow) {
    nodeWidth_ = nodeW;
    nodeHeight_ = nodeH;
    horizontalSpacing_ = hSpacing;
    verticalSpacing_ = vSpacing;
    nodesPerRow_ = perRow;
}
