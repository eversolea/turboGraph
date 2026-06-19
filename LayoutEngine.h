#pragma once

#include "DataModel.h"
#include <map>
#include <set>

// Forward declare ImGui types (avoid full include in header)
struct ImVec2;
struct ImRect;

////////////////////////////////////////////////////////////////////////////////
// LayoutEngine - Computes node positions (separation between data and view)
// Can be swapped with different layout algorithms (grid, force-directed, etc.)
////////////////////////////////////////////////////////////////////////////////

class LayoutEngine {
public:
    std::map<int, ImVec2> nodePositions_;
    std::map<int, ImVec2> nodeSizes_;

    // Expand/collapse state (view state, not data)
    std::set<int> expandedNodes_;  // Set of node IDs that are currently expanded

    // Grid layout parameters (matching current CreateNodesGrid)
    float nodeWidth_ = 150.0f;
    float nodeHeight_ = 200.0f;
    float horizontalSpacing_ = 50.0f;
    float verticalSpacing_ = 50.0f;
    int nodesPerRow_ = 100;

public:
    LayoutEngine() = default;
    ~LayoutEngine() = default;

    // Grid layout - simple positioning in rows and columns
    void ComputeLayout(const GraphData::DataModel& model);

    // Layered layout - hierarchical layout following edge direction
    // Based on simplified Sugiyama algorithm (topological sort + crossing reduction)
    void ComputeLayoutLayered(const GraphData::DataModel& model);

    // Hierarchy management (expand/collapse state + active node calculation)
    void ToggleExpand(int nodeId);
    void ExpandNode(int nodeId);
    void CollapseNode(int nodeId);
    bool IsExpanded(int nodeId) const;
    std::vector<const GraphData::Node*> GetActiveNodes(const GraphData::DataModel& model) const;
    bool IsNodeActive(int nodeId, const GraphData::DataModel& model) const;

    // Position queries
    ImVec2 GetNodePosition(int nodeId) const;
    ImVec2 GetNodeSize(int nodeId) const;
    bool HasNodePosition(int nodeId) const;

    // Dirty region detection (for expand/collapse optimization. Defintely more room for optmization)
    ImRect GetNodeBounds(int nodeId) const;
    std::vector<ImRect> GetChangedRegions(const std::map<int, ImVec2>& oldPositions,
                                           const std::vector<GraphData::Connection>& connections) const;

    // Utility
    ImRect GetWorldBounds() const;
    void Clear();

    // Configuration (for grid layout)
    void SetGridParameters(float nodeW, float nodeH, float hSpacing, float vSpacing);
    void SetNodesPerRow(int perRow) { nodesPerRow_ = perRow; }
};
