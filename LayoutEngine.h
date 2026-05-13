#pragma once

#include "DataModel.h"
#include <map>

// Forward declare ImGui types (avoid full include in header)
struct ImVec2;
struct ImRect;

////////////////////////////////////////////////////////////////////////////////
// LayoutEngine - Computes node positions (separation between data and view)
// Can be swapped with different layout algorithms (grid, force-directed, etc.)
////////////////////////////////////////////////////////////////////////////////

class LayoutEngine {
protected:
    std::map<int, ImVec2> nodePositions_;
    std::map<int, ImVec2> nodeSizes_;

    // Grid layout parameters (matching current CreateNodesGrid)
    float nodeWidth_ = 150.0f;
    float nodeHeight_ = 200.0f;
    float horizontalSpacing_ = 50.0f;
    float verticalSpacing_ = 50.0f;
    int nodesPerRow_ = 100;

public:
    LayoutEngine() = default;
    virtual ~LayoutEngine() = default;

    // Primary layout computation (virtual for future override)
    virtual void ComputeLayout(const GraphData::DataModel& model);

    // Boilerplate for future incremental layout updates
    virtual void OnExpandNode(int nodeId, const GraphData::DataModel& model);
    virtual void OnCollapseNode(int nodeId, const GraphData::DataModel& model);

    // Position queries
    ImVec2 GetNodePosition(int nodeId) const;
    ImVec2 GetNodeSize(int nodeId) const;
    bool HasNodePosition(int nodeId) const;

    // Utility
    ImRect GetWorldBounds() const;
    void Clear();

    // Configuration (for grid layout)
    void SetGridParameters(float nodeW, float nodeH, float hSpacing, float vSpacing, int perRow);
    void SetNodesPerRow(int perRow) { nodesPerRow_ = perRow; }
};
