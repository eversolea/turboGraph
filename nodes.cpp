
#include "nodes.h"
#include "TileCache.h"
#include "GPURenderer.h"
#include <algorithm>
#include <unordered_map>
#include <chrono>

namespace ImGui
{
    // Pre-linearize a tile-baked color (pow(c,2.2)) to compensate for RGB565's linear (non-sRGB) store.
    // Alpha is left alone. Apply only to colors baked into tiles.
    static inline ImVec4 LinearizeForTile(const ImVec4& c) {
        return ImVec4(powf(c.x, 2.2f), powf(c.y, 2.2f), powf(c.z, 2.2f), c.w);
    }

    template<int n>
    struct BezierWeights
    {
        constexpr BezierWeights() : x_(), y_(), z_(), w_()
        {
            for (int i = 1; i <= n; ++i)
            {
                float t = (float)i / (float)(n + 1);
                float u = 1.0f - t;

                x_[i - 1] = u * u * u;
                y_[i - 1] = 3 * u * u * t;
                z_[i - 1] = 3 * u * t * t;
                w_[i - 1] = t * t * t;
            }
        }

        float x_[n];
        float y_[n];
        float z_[n];
        float w_[n];
    };

    static constexpr auto bezier_weights_ = BezierWeights<16>();

    float ImVec2Dot(const ImVec2& S1, const ImVec2& S2)
    {
        return (S1.x * S2.x + S1.y * S2.y);
    }

    float GetSquaredDistancePointSegment(const ImVec2& P, const ImVec2& S1, const ImVec2& S2)
    {
        const float l2 = (S1.x - S2.x) * (S1.x - S2.x) + (S1.y - S2.y) * (S1.y - S2.y);

        if (l2 < 1.0f)
        {
            return (P.x - S2.x) * (P.x - S2.x) + (P.y - S2.y) * (P.y - S2.y);
        }

        ImVec2 PS1(P.x - S1.x, P.y - S1.y);
        ImVec2 T(S2.x - S1.x, S2.y - S2.y);

        const float tf = ImVec2Dot(PS1, T) / l2;
        const float minTf = 1.0f < tf ? 1.0f : tf;
        const float t = 0.0f > minTf ? 0.0f : minTf;

        T.x = S1.x + T.x * t;
        T.y = S1.y + T.y * t;

        return (P.x - T.x) * (P.x - T.x) + (P.y - T.y) * (P.y - T.y);
    }

    float GetSquaredDistanceToBezierCurve(const ImVec2& point, const ImVec2& p1, const ImVec2& p2, const ImVec2& p3, const ImVec2& p4)
    {
        float minSquaredDistance = FLT_MAX;
        float tmp;

        ImVec2 L = p1;
        ImVec2 temp;

        for (int i = 1; i < 16 - 1; ++i)
        {
            const ImVec4& W = ImVec4(bezier_weights_.x_[i], bezier_weights_.y_[i], bezier_weights_.z_[i], bezier_weights_.w_[i]);

            temp.x = W.x * p1.x + W.y * p2.x + W.z * p3.x + W.w * p4.x;
            temp.y = W.x * p1.y + W.y * p2.y + W.z * p3.y + W.w * p4.y;

            tmp = GetSquaredDistancePointSegment(point, L, temp);

            if (minSquaredDistance > tmp)
            {
                minSquaredDistance = tmp;
            }

            L = temp;
        }

        tmp = GetSquaredDistancePointSegment(point, L, p4);

        if (minSquaredDistance > tmp)
        {
            minSquaredDistance = tmp;
        }

        return minSquaredDistance;
    }

	NodeView* GraphView::CreateNodeFromDesc(NodeViewDesc* desc, ImVec2 pos)
	{
		NodeView* node = new NodeView(desc->name_, desc->type_);
		
		ImVec2 inputs;
		ImVec2 outputs;

		////////////////////////////////////////////////////////////////////////////////

		for (int input_idx = 0; input_idx < ImGuiNodesConnectionsMaxNumber; ++input_idx)
		{
			if (desc->inputs_[input_idx].type_ == ImGuiNodesConnectorType_None)
				break;

			NodesInput* input = new NodesInput(desc->inputs_[input_idx].name_, desc->inputs_[input_idx].type_);

			inputs.x = ImMax(inputs.x, input->area_input_.GetWidth());
			inputs.y += input->area_input_.GetHeight();
			node->inputs_.push_back(input);
		}

		for (int output_idx = 0; output_idx < ImGuiNodesConnectionsMaxNumber; ++output_idx)
		{
			if (desc->outputs_[output_idx].type_ == ImGuiNodesConnectorType_None)
				break;
		
			NodesOutput* output = new NodesOutput(desc->outputs_[output_idx].name_, desc->outputs_[output_idx].type_);
		
			outputs.x = ImMax(outputs.x, output->area_output_.GetWidth());
			outputs.y += output->area_output_.GetHeight();
			node->outputs_.push_back(output);
		}

		////////////////////////////////////////////////////////////////////////////////
		
		node->BuildNodeGeometry(inputs, outputs);
		node->TranslateNode(pos); //
		node->state_ |= NodeStateFlag_Visible | NodeStateFlag_Hovered;

		return node;	
	}

	// Retrieves cached NodeView for the given nodeID, or creates and caches it if not found
	NodeView* GraphView::GetNodeView(const GraphData::Node& dataNode, ImVec2 position) {
		auto it = ImGui::GraphView::nodeViewCache_.find(dataNode.id);
		if (it != nodeViewCache_.end()) {
			// Update hierarchy state even for cached nodes (expand state may have changed)
			it->second->isExpandable = dataNode.isExpandable;
			it->second->isExpanded = layoutEngine->IsExpanded(dataNode.id);

			// Update position from LayoutEngine (source of truth for both layout and drag)
			if (layoutEngine->HasNodePosition(dataNode.id)) {
				ImVec2 layoutPos = layoutEngine->GetNodePosition(dataNode.id);
				ImVec2 delta = layoutPos - it->second->area_node_.Min;
				if (delta.x != 0.0f || delta.y != 0.0f) {
					it->second->TranslateNode(delta);
				}
			}

			return it->second;  // Return cached object
		}

		// Create new NodeView from relevant dataNode data
		NodeViewDesc desc = {};

		strncpy(desc.name_, dataNode.name.c_str(), ImGuiNodesNamesMaxLen - 1);
		desc.name_[ImGuiNodesNamesMaxLen - 1] = '\0';
		//desc.type_ = NodeType_Generic;  //When we introduce node types, use this

		// Map inputs
		for (size_t i = 0; i < dataNode.inputs.size() && i < ImGuiNodesConnectionsMaxNumber; i++) {
			strncpy(desc.inputs_[i].name_, dataNode.inputs[i].name.c_str(), 31);
			desc.inputs_[i].name_[31] = '\0';
			desc.inputs_[i].type_ = MapPortTypeToConnectorType(dataNode.inputs[i].type);
		}

		// Map outputs
		for (size_t i = 0; i < dataNode.outputs.size() && i < ImGuiNodesConnectionsMaxNumber; i++) {
			strncpy(desc.outputs_[i].name_, dataNode.outputs[i].name.c_str(), 31);
			desc.outputs_[i].name_[31] = '\0';
			desc.outputs_[i].type_ = MapPortTypeToConnectorType(dataNode.outputs[i].type);
		}

		NodeView* viewNode = CreateNodeFromDesc(&desc, position);
		// Note: viewNode->name_ already set by CreateNodeFromDesc (points to desc.name_)
		// Do NOT reassign here to dataNode.name.c_str() - that would create a dangling pointer!
		viewNode->nodeId = dataNode.id;

		// Copy hierarchy state for expand/collapse indicator
		viewNode->isExpandable = dataNode.isExpandable;
		viewNode->isExpanded = layoutEngine->IsExpanded(dataNode.id);

		// Apply dynamic size from LayoutEngine by rebuilding geometry
		ImVec2 calculatedSize = layoutEngine->GetNodeSize(dataNode.id);

		// Calculate current input/output sizes
		ImVec2 inputsSize(0, 0);
		ImVec2 outputsSize(0, 0);
		for (const auto* input : viewNode->inputs_) {
			inputsSize.x = ImMax(inputsSize.x, input->area_input_.GetWidth());
			inputsSize.y += input->area_input_.GetHeight();
		}
		for (const auto* output : viewNode->outputs_) {
			outputsSize.x = ImMax(outputsSize.x, output->area_output_.GetWidth());
			outputsSize.y += output->area_output_.GetHeight();
		}

		// Force the node to be EXACTLY the width LayoutEngine calculated
		// BuildNodeGeometry calculates: width = inputsSize.x + outputsSize.x + separator
		// We need: finalWidth = desiredWidth
		// So: inputsSize.x + outputsSize.x = desiredWidth - separator
		float separator = ImGuiNodesHSeparation * viewNode->area_name_.GetHeight();
		float desiredWidth = calculatedSize.x;
		float desiredIOWidth = desiredWidth - separator;

		// Scale inputs and outputs proportionally to fill desired width
		float currentIOWidth = inputsSize.x + outputsSize.x;
		if (currentIOWidth > 0) {
			float scale = desiredIOWidth / currentIOWidth;
			inputsSize.x *= scale;
			outputsSize.x *= scale;
		} else {
			// No inputs/outputs - split width evenly
			inputsSize.x = desiredIOWidth * 0.5f;
			outputsSize.x = desiredIOWidth * 0.5f;
		}

		// Reset area_name_ to origin before rebuilding (BuildNodeGeometry uses relative Translate)
		ImVec2 nameSize = viewNode->area_name_.GetSize();
		viewNode->area_name_.Min = ImVec2(0.0f, 0.0f);
		viewNode->area_name_.Max = nameSize;

		// Rebuild geometry with adjusted dimensions
		viewNode->BuildNodeGeometry(inputsSize, outputsSize);
		viewNode->TranslateNode(position);

		nodeViewCache_[dataNode.id] = viewNode;
		return viewNode;
	}

	// Helper to map DataModel PortType to ImGui ConnectorType
	ImGuiNodesConnectorType GraphView::MapPortTypeToConnectorType(GraphData::PortType portType) {
		switch (portType) {
		case GraphData::PortType::INT: return ImGuiNodesConnectorType_Int;
		case GraphData::PortType::FLOAT: return ImGuiNodesConnectorType_Float;
		case GraphData::PortType::BOOL: return ImGuiNodesConnectorType_Bool;
		default: return ImGuiNodesConnectorType_Generic;
		}
	}

	// Builds connection cache from DataModel to avoid 2M map lookups per frame
	// Includes connection substitution for expanded nodes (port mapping)
	void GraphView::BuildConnectionCache() {
		nodes_connections_.clear();
		connection_lookup_.clear();

		// Build cached connections from DataModel with substitution
		for (const auto& conn : dataModel->GetConnections()) {
			int actualSrcNodeId = conn.sourceNodeId;
			int actualSrcPort = conn.sourcePortIndex;
			int actualDstNodeId = conn.targetNodeId;
			int actualDstPort = conn.targetPortIndex;

			// Substitute source if parent is expanded
			if (layoutEngine->IsExpanded(conn.sourceNodeId)) {
				const GraphData::Node* child = dataModel->FindChildProvidingOutputPort(
					conn.sourceNodeId, conn.sourcePortIndex);

				if (!child) continue;  // No child provides this port = hidden connection

				actualSrcNodeId = child->id;
				actualSrcPort = dataModel->FindChildPortIndex(child->parentOutputPortMap, conn.sourcePortIndex);

				if (actualSrcPort < 0) continue;  // Port mapping failed
			}

			// Substitute target if parent is expanded
			if (layoutEngine->IsExpanded(conn.targetNodeId)) {
				const GraphData::Node* child = dataModel->FindChildAcceptingInputPort(
					conn.targetNodeId, conn.targetPortIndex);

				if (!child) continue;  // No child accepts this port = hidden connection

				actualDstNodeId = child->id;
				actualDstPort = dataModel->FindChildPortIndex(child->parentInputPortMap, conn.targetPortIndex);

				if (actualDstPort < 0) continue;  // Port mapping failed
			}

			// Look up cached NodeView objects for actual (substituted) nodes
			auto srcIt = nodeViewCache_.find(actualSrcNodeId);
			auto dstIt = nodeViewCache_.find(actualDstNodeId);

			// Skip if either node not in cache (not active)
			if (srcIt == nodeViewCache_.end() || dstIt == nodeViewCache_.end())
				continue;

			NodeView* srcView = srcIt->second;
			NodeView* dstView = dstIt->second;

			// Validate port indices
			if (actualSrcPort >= srcView->outputs_.size() ||
				actualDstPort >= dstView->inputs_.size())
				continue;

			// Build connection pair with cached pointers
			NodesConnectionPair connPair;
			connPair.output_node = srcView;
			connPair.output = srcView->outputs_[actualSrcPort];
			connPair.input_node = dstView;
			connPair.input = dstView->inputs_[actualDstPort];
			connPair.state = ImGuiNodesConnectionStateFlag_Default;

			nodes_connections_.push_back(connPair);
			connection_lookup_[{connPair.input, connPair.output}] =
				&nodes_connections_.back();
		}
	}

	void GraphView::ProcessNodes()
	{
		ImDrawList* draw_list = ImGui::GetWindowDrawList();
		ImVec2 offset = pos_ + world_shift_;

		////////////////////////////////////////////////////////////////////////////////

		ImGui::SetWindowFontScale(scale_);

		// Check if culling is enabled (culling_rect_ has non-zero area)
		bool use_culling = (culling_rect_.GetWidth() > 0.0f && culling_rect_.GetHeight() > 0.0f);

		int nodes_culled = 0;
		int nodes_rendered = 0;

		// Track expanded parent nodes to draw boundaries
		std::vector<int> expandedParentIds;

		// PROFILING accumulators (static: summed across all tiles this render pass)
		static long long profGetActiveUs = 0, profNodeLoopUs = 0, profConnCacheUs = 0, profConnLoopUs = 0;
		static int profProcessNodesCalls = 0;

		// First pass: Render active nodes (root + expanded children)
		auto profGAStart = std::chrono::high_resolution_clock::now();
		std::vector<const GraphData::Node*> activeNodes = layoutEngine->GetActiveNodes(*dataModel);
		profGetActiveUs += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::high_resolution_clock::now() - profGAStart).count();

		auto profNLStart = std::chrono::high_resolution_clock::now();
		for (const GraphData::Node* dataNode : activeNodes)
		{
			// Get position + size from LayoutEngine
			ImVec2 pos = layoutEngine->GetNodePosition(dataNode->id);

			NodeView* viewNode = GetNodeView(*dataNode, pos);

			// Track if this node's parent is expanded (to draw boundary later)
			if (dataNode->parentId != -1 && layoutEngine->IsExpanded(dataNode->parentId)) {
				// Check if we've already added this parent
				if (std::find(expandedParentIds.begin(), expandedParentIds.end(), dataNode->parentId) == expandedParentIds.end()) {
					expandedParentIds.push_back(dataNode->parentId);
				}
			}

			// culling world space nodes out if outside of tile space
			if (use_culling && !culling_rect_.Overlaps(viewNode->area_node_)) {
				nodes_culled++;
				continue;
			}
			nodes_rendered++;
			viewNode->DrawNode(draw_list, offset, scale_);
		}

		// Draw subgraph boundaries for expanded parents (found in first pass)
		for (int parentId : expandedParentIds) {
			const GraphData::Node* parent = dataModel->GetNode(parentId);
			if (!parent) continue;

			// Calculate bounding box of all children
			ImVec2 min(FLT_MAX, FLT_MAX);
			ImVec2 max(-FLT_MAX, -FLT_MAX);

			for (int childId : parent->childNodeIds) {
				ImRect childBounds = layoutEngine->GetNodeBounds(childId);
				if (childBounds.GetWidth() > 0) {  // Valid bounds
					min.x = ImMin(min.x, childBounds.Min.x);
					min.y = ImMin(min.y, childBounds.Min.y);
					max.x = ImMax(max.x, childBounds.Max.x);
					max.y = ImMax(max.y, childBounds.Max.y);
				}
			}

			// Add padding around subgraph
			float padding = 20.0f;
			min.x -= padding;
			min.y -= padding;
			max.x += padding;
			max.y += padding;

			// Transform to screen space
			ImVec2 screenMin = (min * scale_) + offset;
			ImVec2 screenMax = (max * scale_) + offset;

			// Draw dark blue boundary with some transparency
			draw_list->AddRect(screenMin, screenMax,
				ImColor(0.2f, 0.3f, 0.8f, 0.6f), 0.0f, 0, 3.0f * scale_);

			// Draw filled rect with low alpha for visual grouping
			draw_list->AddRectFilled(screenMin, screenMax,
				ImColor(0.2f, 0.3f, 0.8f, 0.1f));
		}

		profNodeLoopUs += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::high_resolution_clock::now() - profNLStart).count();

        // Second pass: Render connections (now that all NodeViews exist)
        // Build connection cache if needed (avoids 2M map lookups per frame)
        auto profCCStart = std::chrono::high_resolution_clock::now();
        if (!connectionCacheValid_) {
            BuildConnectionCache();
            connectionCacheValid_ = true;
        }
        profConnCacheUs += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::high_resolution_clock::now() - profCCStart).count();

        // Render connections from cached array (fast!)
        auto profCLStart = std::chrono::high_resolution_clock::now();
        for (const auto& conn : nodes_connections_)
        {
            // Calculate Bezier control points in world space (before transform)
            ImVec2 p1_world = conn.input->pos_;
            ImVec2 p2_world = p1_world + ImVec2(-50.0f, 0.0f);
            ImVec2 p4_world = conn.output->pos_;
            ImVec2 p3_world = p4_world + ImVec2(+50.0f, 0.0f);

            // Cull connections: check if edge bounding box overlaps culling rect
            if (use_culling)
            {
                // Calculate bounding box of all 4 Bezier control points
                ImVec2 edgeMin(ImMin(ImMin(p1_world.x, p2_world.x), ImMin(p3_world.x, p4_world.x)),
                               ImMin(ImMin(p1_world.y, p2_world.y), ImMin(p3_world.y, p4_world.y)));
                ImVec2 edgeMax(ImMax(ImMax(p1_world.x, p2_world.x), ImMax(p3_world.x, p4_world.x)),
                               ImMax(ImMax(p1_world.y, p2_world.y), ImMax(p3_world.y, p4_world.y)));
                ImRect edgeBounds(edgeMin, edgeMax);

                // Skip if edge bounding box doesn't overlap culling rect
                if (!culling_rect_.Overlaps(edgeBounds))
                    continue;
            }

            // Transform to screen space
            ImVec2 p1 = offset + (p1_world * scale_);
            ImVec2 p2 = offset + (p2_world * scale_);
            ImVec2 p3 = offset + (p3_world * scale_);
            ImVec2 p4 = offset + (p4_world * scale_);

            // Draw connection with state-based color
            if (conn.state == ImGuiNodesConnectionStateFlag_Hovered)
                draw_list->AddBezierCubic(p1, p2, p3, p4, ImColor(1.0f, 0.7f, 0.0f, 1.0f), 2.0f * scale_);
            else
                draw_list->AddBezierCubic(p1, p2, p3, p4, ImColor(1.0f, 1.0f, 1.0f, 1.0f), 2.0f * scale_);
        }
		profConnLoopUs += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::high_resolution_clock::now() - profCLStart).count();

		// PROFILING: report accumulated breakdown every N tiles (covers a full render pass)
		profProcessNodesCalls++;
		if (profProcessNodesCalls % 10 == 0) {
			printf("[PROFILE ProcessNodes x%d] GetActiveNodes: %lld ms | NodeLoop: %lld ms | ConnCacheBuild: %lld ms | ConnLoop: %lld ms\n",
			       profProcessNodesCalls,
			       profGetActiveUs / 1000, profNodeLoopUs / 1000,
			       profConnCacheUs / 1000, profConnLoopUs / 1000);
		}

		//DELETE ME
		//for (int node_idx = 0; node_idx < nodes_.size(); ++node_idx)
		//{
		//	NodeView* node = nodes_[node_idx];
		//
		//	// Cull nodes: skip if node is outside the culling rect
		//	if (use_culling && !culling_rect_.Overlaps(node->area_node_))
		//	{
		//		nodes_culled++;
		//		continue;
		//	}
		//
		//	node->DrawNode(draw_list, offset, scale_);
		//}

#ifndef NDEBUG
		if (use_culling && nodes_culled > 0)
		{
			// Debug: print culling stats (only first time to avoid spam)
			static int debug_count = 0;
			if (debug_count++ < 10)
			{
				printf("    Culling: rendered %d nodes, culled %d nodes (culling rect: %.0f,%.0f-%.0f,%.0f)\n",
					   nodes_rendered, nodes_culled,
					   culling_rect_.Min.x, culling_rect_.Min.y,
					   culling_rect_.Max.x, culling_rect_.Max.y);
			}
		}
#endif

		ImGui::SetWindowFontScale(1.0f);

		////////////////////////////////////////////////////////////////////////////////

		if (state_ == ImGuiNodesState_Selecting)
		{
            //Optimization: Cache verts instead of sending every frame
            //Send all vect comps to the gpu
			draw_list->AddRectFilled(area_.Min, area_.Max, ImColor(1.0f, 1.0f, 0.0f, 0.1f)); 
			draw_list->AddRect(area_.Min, area_.Max, ImColor(1.0f, 1.0f, 0.0f, 0.5f));
		}

		////////////////////////////////////////////////////////////////////////////////


		ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
		ImGui::NewLine();

		switch (state_)
		{
			case ImGuiNodesState_Default: ImGui::Text("ImGuiNodesState_Default"); break;
			case ImGuiNodesState_HoveringNode: ImGui::Text("ImGuiNodesState_HoveringNode"); break;
			case ImGuiNodesState_HoveringInput: ImGui::Text("ImGuiNodesState_HoveringInput"); break;
			case ImGuiNodesState_HoveringOutput: ImGui::Text("ImGuiNodesState_HoveringOutput"); break;
            case ImGuiNodesState_Dragging: ImGui::Text("ImGuiNodesState_Dragging"); break;
            case ImGuiNodesState_DraggingInput: ImGui::Text("ImGuiNodesState_DraggingInput"); break;
            case ImGuiNodesState_DraggingOutput: ImGui::Text("ImGuiNodesState_DraggingOutput"); break;
			case ImGuiNodesState_Selecting: ImGui::Text("ImGuiNodesState_Selecting"); break;
            case ImGuiNodesState_HoveringConnection: ImGui::Text("ImGuiNodesState_HoveringConnection"); break;
            default: ImGui::Text("UNKNOWN"); break;
		}

		ImGui::NewLine();

		ImGui::Text("Position: %.2f, %.2f", pos_.x, pos_.y);
		ImGui::Text("Size: %.2f, %.2f", size_.x, size_.y);
		ImGui::Text("Mouse: %.2f, %.2f", mouse_.x, mouse_.y);
		ImGui::Text("Scroll: %.2f, %.2f", world_shift_.x, world_shift_.y);
		ImGui::Text("Scale: %.2f", scale_);

		ImGui::NewLine();

		if (element_node_)
			ImGui::Text("Element_node: %s", element_node_->name_);
		if (element_input_)
			ImGui::Text("Element_input: %s", element_input_->name_);
		if (element_output_)
			ImGui::Text("Element_output: %s", element_output_->name_);


		////////////////////////////////////////////////////////////////////////////////
	}

	void GraphView::ProcessContextMenu()
	{
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));

		if (ImGui::BeginPopup("NodesContextMenu"))
		{
			for (int node_idx = 0; node_idx < nodes_desc_.size(); ++node_idx)
				if (ImGui::MenuItem(nodes_desc_[node_idx].name_))
				{
					//New way to add nodes (will have no connections!): (layout engine decides pos)
					// GraphData::Node newNode(nextId, "NewNode");
					//dataModel->AddNode(newNode);

					//Old way to make nodes:
					//NodeView* node = CreateNodeFromDesc(&nodes_desc_[node_idx], (mouse_ - world_shift_ - pos_) / scale_);
					//nodes_.push_back(node);
				}

			ImGui::EndPopup();
		}

		ImGui::PopStyleVar();
	}

	// Recompute one cached edge's polyline + bounding box from the current node/connector positions,
	// using the resolved ids/ports already stored on the entry (no expand/collapse substitution).
	void GraphView::ResolveCachedEdge(int index)
	{
		CachedEdge& e = edgeCache_[index];
		std::vector<ImVec2> routePoints = layoutEngine->GetEdgeRoutePoints(e.srcNodeId, e.dstNodeId);
		if (routePoints.size() < 2) { e.conn.numPoints = 0; return; }

		// Snap endpoints to the live port connector positions read from the node views.
		auto sit = nodeViewCache_.find(e.srcNodeId);
		if (sit != nodeViewCache_.end() && sit->second &&
		    e.srcPort >= 0 && e.srcPort < (int)sit->second->outputs_.size() && sit->second->outputs_[e.srcPort])
			routePoints[0] = sit->second->outputs_[e.srcPort]->pos_;
		auto dit = nodeViewCache_.find(e.dstNodeId);
		if (dit != nodeViewCache_.end() && dit->second &&
		    e.dstPort >= 0 && e.dstPort < (int)dit->second->inputs_.size() && dit->second->inputs_[e.dstPort])
			routePoints.back() = dit->second->inputs_[e.dstPort]->pos_;

		// Route bounding box, padded for the ~50px control-point offset the GPU adds when curving.
		ImVec2 bbMin = routePoints[0], bbMax = routePoints[0];
		for (const ImVec2& p : routePoints) {
			bbMin.x = ImMin(bbMin.x, p.x); bbMin.y = ImMin(bbMin.y, p.y);
			bbMax.x = ImMax(bbMax.x, p.x); bbMax.y = ImMax(bbMax.y, p.y);
		}
		const float edgeCullMargin = 64.0f;
		e.bbMin = ImVec2(bbMin.x - edgeCullMargin, bbMin.y - edgeCullMargin);
		e.bbMax = ImVec2(bbMax.x + edgeCullMargin, bbMax.y + edgeCullMargin);

		// Pack the polyline (up to 8 control points) into the GPU connection record.
		GPUConnectionData& gpuConn = e.conn;
		gpuConn = GPUConnectionData{};
		size_t numPointsToCopy = (routePoints.size() <= 8) ? routePoints.size() : 8;
		for (size_t i = 0; i < numPointsToCopy; i++)
			gpuConn.controlPoints[i] = routePoints[i];
		gpuConn.numPoints = static_cast<uint32_t>(numPointsToCopy);
		gpuConn.color = ImGui::ColorConvertFloat4ToU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f));  // White
		gpuConn.thickness = 2.0f;  // world-space width
	}

	// Resolve every connection to world-space edge geometry once, and index edges by endpoint node so a
	// moved node's edges can be updated without rebuilding the whole set. Requires the node-view cache to
	// be populated for all active nodes (RenderToTile ensures this before calling).
	void GraphView::BuildEdgeCache()
	{
		edgeCache_.clear();
		edgeIndexByNode_.clear();
		edgeCache_.reserve(dataModel->GetConnections().size());

		// Endpoints are read from node views, so every active node needs one first.
		if (!nodeViewsSynced_) SyncNodeViews();

		for (const auto& conn : dataModel->GetConnections()) {
			int srcNodeId = conn.sourceNodeId;
			int dstNodeId = conn.targetNodeId;
			int srcPort = conn.sourcePortIndex;
			int dstPort = conn.targetPortIndex;

			// Substitute an expanded parent's port with the child that carries it.
			if (layoutEngine->IsExpanded(srcNodeId)) {
				const GraphData::Node* child = dataModel->FindChildProvidingOutputPort(srcNodeId, conn.sourcePortIndex);
				if (child) {
					srcNodeId = child->id;
					srcPort = dataModel->FindChildPortIndex(child->parentOutputPortMap, conn.sourcePortIndex);
				} else continue;
			}
			if (layoutEngine->IsExpanded(dstNodeId)) {
				const GraphData::Node* child = dataModel->FindChildAcceptingInputPort(dstNodeId, conn.targetPortIndex);
				if (child) {
					dstNodeId = child->id;
					dstPort = dataModel->FindChildPortIndex(child->parentInputPortMap, conn.targetPortIndex);
				} else continue;
			}

			int index = (int)edgeCache_.size();
			CachedEdge e;
			e.srcNodeId = srcNodeId; e.dstNodeId = dstNodeId;
			e.srcPort = srcPort;     e.dstPort = dstPort;
			edgeCache_.push_back(e);
			ResolveCachedEdge(index);
			if (edgeCache_[index].conn.numPoints < 2) { edgeCache_.pop_back(); continue; }  // unroutable

			edgeIndexByNode_[srcNodeId].push_back(index);
			if (dstNodeId != srcNodeId) edgeIndexByNode_[dstNodeId].push_back(index);
		}

		spatialBucketsValid_ = false;  // edge indices moved -> buckets stale
	}

	// Update only the cached edges touching the given nodes (e.g. after a drag), so their endpoints
	// follow without re-resolving the whole graph. No-op if the cache isn't built yet.
	void GraphView::RefreshEdgesForNodes(const std::vector<int>& movedNodeIds)
	{
		if (!edgeCacheValid_ || edgeCache_.empty()) return;
		std::set<int> toUpdate;
		for (int nodeId : movedNodeIds) {
			auto it = edgeIndexByNode_.find(nodeId);
			if (it == edgeIndexByNode_.end()) continue;
			for (int idx : it->second) toUpdate.insert(idx);
		}
		for (int idx : toUpdate) ResolveCachedEdge(idx);
	}

	// Populate the node-view cache for every active node. Tile-invariant, so it runs once per bake
	// rather than once per tile. Must complete before any tile renders: edge geometry and subgraph
	// boundary boxes read positions of nodes outside the tile being drawn.
	void GraphView::SyncNodeViews()
	{
		if (!activeNodesCacheValid_) {
			activeNodesCache_ = layoutEngine->GetActiveNodes(*dataModel);
			activeNodesCacheValid_ = true;
		}

		for (const GraphData::Node* dataNode : activeNodesCache_) {
			if (layoutEngine->HasNodePosition(dataNode->id))
				GetNodeView(*dataNode, layoutEngine->GetNodePosition(dataNode->id));
		}

		// An expanded parent's subgraph boundary box is measured from its children's views. A child that
		// is itself expanded isn't in the active list, so sync it explicitly.
		for (int parentId : layoutEngine->expandedNodes_) {
			const GraphData::Node* parent = dataModel->GetNode(parentId);
			if (!parent) continue;
			for (int childId : parent->childNodeIds) {
				const GraphData::Node* child = dataModel->GetNode(childId);
				if (child && layoutEngine->HasNodePosition(childId))
					GetNodeView(*child, layoutEngine->GetNodePosition(childId));
			}
		}

		nodeViewsSynced_ = true;
		spatialBucketsValid_ = false;  // node views moved or appeared -> buckets stale
	}

	// Inclusive tile range covering a world rect. Integer division truncates toward zero, so negative
	// coordinates must clamp to 0 or off-world geometry lands in the origin tile's bucket.
	static inline void TileRangeForRect(const ImVec2& mn, const ImVec2& mx,
	                                    int& x0, int& y0, int& x1, int& y1)
	{
		const float TS = (float)TileCache::TILE_SIZE;
		x0 = mn.x < 0.0f ? 0 : (int)(mn.x / TS);
		y0 = mn.y < 0.0f ? 0 : (int)(mn.y / TS);
		x1 = mx.x < 0.0f ? 0 : (int)(mx.x / TS);
		y1 = mx.y < 0.0f ? 0 : (int)(mx.y / TS);
	}

	void GraphView::BuildNodeBuckets()
	{
		nodeIdsByTile_.clear();
		for (const auto& pair : nodeViewCache_) {
			const NodeView* node = pair.second;
			if (!node || !(node->state_ & NodeStateFlag_Visible)) continue;

			int x0, y0, x1, y1;
			TileRangeForRect(node->area_node_.Min, node->area_node_.Max, x0, y0, x1, y1);
			for (int ty = y0; ty <= y1; ++ty)
				for (int tx = x0; tx <= x1; ++tx)
					nodeIdsByTile_[std::make_pair(tx, ty)].push_back(pair.first);
		}
	}

	void GraphView::BuildEdgeBuckets()
	{
		edgeIdxByTile_.clear();
		bucketOverrideNodeIds_.clear();  // a full rebuild buckets current positions, absorbing overrides
		bucketOverrideEdgeIdxs_.clear();

		for (int i = 0; i < (int)edgeCache_.size(); ++i) {
			const CachedEdge& e = edgeCache_[i];
			if (e.conn.numPoints < 2) continue;

			int x0, y0, x1, y1;
			TileRangeForRect(e.bbMin, e.bbMax, x0, y0, x1, y1);
			for (int ty = y0; ty <= y1; ++ty)
				for (int tx = x0; tx <= x1; ++tx)
					edgeIdxByTile_[std::make_pair(tx, ty)].push_back(i);
		}
	}

	void GraphView::MarkBucketOverride(const std::vector<int>& movedNodeIds)
	{
		for (int nodeId : movedNodeIds) {
			bucketOverrideNodeIds_.insert(nodeId);
			auto it = edgeIndexByNode_.find(nodeId);
			if (it == edgeIndexByNode_.end()) continue;
			for (int idx : it->second) bucketOverrideEdgeIdxs_.insert(idx);
		}
	}

	////////////////////////////////////////////////////////////////////////////////
	// High-level rendering methods
	////////////////////////////////////////////////////////////////////////////////

	void GraphView::RenderToTile(Tile* tile)
{
	// Set up tile rendering context
	pos_ = ImVec2(0, 0);
	world_shift_ = -tile->worldBounds.Min;
	scale_ = 1.0f;
	culling_rect_ = tile->worldBounds;

	// Sync every active node's view once per bake, not once per tile.
	if (!nodeViewsSynced_)
		SyncNodeViews();

	// Expanded parent nodes whose subgraph boundary may fall in this tile.
	std::vector<int> expandedParentIds(layoutEngine->expandedNodes_.begin(), layoutEngine->expandedNodes_.end());

	// Choose rendering path: GPU or CPU
	if (useGPURendering_ && gpuRenderer_ && gpuRenderer_->IsSupported()) {
		// GPU rendering path (OpenGL 4.3+ compute shaders)

		// Rebuild connection cache if needed (same as CPU path)
		if (!connectionCacheValid_) {
			BuildConnectionCache();
			connectionCacheValid_ = true;
		}

		// GPU BUILD APPROACH: Upload lightweight connection data (positions + color)
		// CPU does: quick bbox culling to filter connections
		// GPU does: control point calc, precise culling, tessellation, rendering

		bool use_culling = (culling_rect_.GetWidth() > 0.0f && culling_rect_.GetHeight() > 0.0f);

		// Resolve the whole graph's edge geometry once; each tile then culls from it. A moved node's
		// edges are patched in place (see RefreshEdgesForNodes) so this full build only runs on a
		// topology change.
		if (!edgeCacheValid_) {
			BuildEdgeCache();
			edgeCacheValid_ = true;
		}

		// Bucket nodes and edges by tile so each tile iterates only its own candidates.
		if (!spatialBucketsValid_) {
			BuildNodeBuckets();
			BuildEdgeBuckets();
			spatialBucketsValid_ = true;
		}

		// This tile's bucket keys. Buckets are tile-granular while culling_rect_ may be a sub-rect, so
		// the exact bbox test below is still required - it just runs on a handful of candidates now.
		static const std::vector<int> kNoIds;
		const int tileX = (int)(tile->worldBounds.Min.x / (float)TileCache::TILE_SIZE);
		const int tileY = (int)(tile->worldBounds.Min.y / (float)TileCache::TILE_SIZE);
		const auto tileKey = std::make_pair(tileX, tileY);
		auto nbIt = nodeIdsByTile_.find(tileKey);
		const std::vector<int>& tileNodeIds = (nbIt != nodeIdsByTile_.end()) ? nbIt->second : kNoIds;
		auto ebIt = edgeIdxByTile_.find(tileKey);
		const std::vector<int>& tileEdgeIdxs = (ebIt != edgeIdxByTile_.end()) ? ebIt->second : kNoIds;

		// Collect the edges + endpoint circles that overlap this tile.
		std::vector<GPUCircleData> gpuCircles;
		std::vector<GPUConnectionData>& gpuConnections = tileConnScratch_;
		gpuConnections.clear();  // keeps the capacity earlier tiles grew
		gpuCircles.reserve(tileEdgeIdxs.size() * 2);
		const float dotRadius = (ImGuiNodesConnectorDotDiameter * 0.5f) * 19.0f;

		auto addEdge = [&](const CachedEdge& e) {
			if (e.conn.numPoints < 2) return;
			if (use_culling && !culling_rect_.Overlaps(ImRect(e.bbMin, e.bbMax)))
				return;

			gpuConnections.push_back(e.conn);

			GPUCircleData startCircle{};
			startCircle.center = e.conn.controlPoints[0];
			startCircle.radius = dotRadius;
			startCircle.color = e.conn.color;
			gpuCircles.push_back(startCircle);

			GPUCircleData endCircle{};
			endCircle.center = e.conn.controlPoints[e.conn.numPoints - 1];
			endCircle.radius = dotRadius;
			endCircle.color = e.conn.color;
			gpuCircles.push_back(endCircle);
		};

		for (int idx : tileEdgeIdxs) {
			if (bucketOverrideEdgeIdxs_.count(idx)) continue;  // drawn by the override pass below
			addEdge(edgeCache_[idx]);
		}
		// Dragged edges: bucketed under a stale tile, so test them against every tile.
		for (int idx : bucketOverrideEdgeIdxs_)
			addEdge(edgeCache_[idx]);

		// Render edges (GPU builds everything!)
		if (!gpuConnections.empty()) {
			int edgeMode = layoutEngine->GetEdgeRenderMode();
			gpuRenderer_->RenderEdgesGPUBuild(gpuConnections, culling_rect_, world_shift_, scale_, edgeMode);
		}

		// Convert nodes to GPU format
		std::vector<GPUNodeData> gpuNodes;
		gpuNodes.reserve(tileNodeIds.size() + bucketOverrideNodeIds_.size());

		// This tile's bucketed nodes, plus dragged nodes (bucketed under a stale tile).
		std::vector<int> nodeDrawIds;
		nodeDrawIds.reserve(tileNodeIds.size() + bucketOverrideNodeIds_.size());
		for (int id : tileNodeIds)
			if (!bucketOverrideNodeIds_.count(id)) nodeDrawIds.push_back(id);
		for (int id : bucketOverrideNodeIds_)
			nodeDrawIds.push_back(id);

		// use_culling already defined above for edge culling

		for (int nodeId : nodeDrawIds) {
			auto nvIt = nodeViewCache_.find(nodeId);
			if (nvIt == nodeViewCache_.end() || !nvIt->second) continue;
			const NodeView* node = nvIt->second;

			// Skip invisible or culled nodes
			if (!(node->state_ & NodeStateFlag_Visible))
				continue;

			if (use_culling && !culling_rect_.Overlaps(node->area_node_))
				continue;

			GPUNodeData nodeData;
			nodeData.pos = node->area_node_.Min;
			nodeData.size = node->area_node_.GetSize();

			// Node body color (dark gray). Linearized for the RGB565 tiles (see LinearizeForTile).
			nodeData.color = ImGui::ColorConvertFloat4ToU32(LinearizeForTile(ImVec4(0.3f, 0.3f, 0.3f, 0.9f)));

			// Title bar color (lighter gray, matching ImGui style)
			nodeData.titleBarColor = ImGui::ColorConvertFloat4ToU32(LinearizeForTile(ImVec4(0.5f, 0.5f, 0.5f, 0.9f)));

			// Title bar height (same calculation as ImGui: title_height_ = ImGuiNodesTitleHight * area_name_.GetHeight())
			nodeData.titleBarHeight = node->title_height_;

			// White border always visible
			nodeData.borderWidth = 2.0f;

			// Corner rounding (matching ImGui style: title_height * 0.3)
			nodeData.rounding = node->title_height_ * 0.3f;

			nodeData.padding = 0.0f;

			gpuNodes.push_back(nodeData);
		}

		// Render nodes to current FBO
		if (!gpuNodes.empty()) {
			gpuRenderer_->RenderNodeRects(gpuNodes, culling_rect_, world_shift_, scale_);
		}

		// Render text using SDF atlas (if ready)
		if (gpuRenderer_->IsSDFReady()) {
			std::vector<GPUCharData> gpuChars;
			gpuChars.reserve(nodeDrawIds.size() * 50);  // Rough estimate: 50 chars per node (title + inputs + outputs)

			
			const float FONT_SCALE = 18.0f / 32.0f; //32 is the original SDF glyph font size from the .png

			// Helper lambda to add text characters to the buffer
			auto AddTextChars = [&](const char* text, ImVec2 startPos, uint32_t color) {
				float cursorX = startPos.x;
				float cursorY = startPos.y;

				for (const char* s = text; *s; s++) {
					unsigned int c = (unsigned int)(unsigned char)*s;  // Cast to unsigned char first!
					if (c < 32 || c >= 128) continue;  // Skip control characters and non-ASCII (UTF-8 continuation bytes)

					// Get glyph from BMFont (pre-generated SDF atlas)
					const BMGlyph* glyph = gpuRenderer_->GetGlyph(c);
					if (!glyph) {
						// DEBUG: Print missing glyphs
						static int missingCount = 0;
						if (missingCount++ < 10) {
							printf("WARNING: Missing glyph for '%c' (code %u) in text '%s'\n", (char)c, c, text);
						}
						continue;
					}

					// Calculate character quad (BMFont uses xoffset/yoffset instead of X0/Y0)
					// Apply font scaling to match desired UI size
					float x0 = cursorX + (glyph->xoffset * FONT_SCALE);
					float y0 = cursorY + (glyph->yoffset * FONT_SCALE);
					float x1 = x0 + (glyph->width * FONT_SCALE);
					float y1 = y0 + (glyph->height * FONT_SCALE);

					// Skip zero-size glyphs (e.g., space)
					if (glyph->width > 0 && glyph->height > 0) {
						GPUCharData charData;
						charData.pos = ImVec2(x0, y0);
						charData.size = ImVec2(x1 - x0, y1 - y0);
						charData.uv0 = glyph->uv0;
						charData.uv1 = glyph->uv1;
						charData.color = color;
						charData.padding[0] = 0.0f;
						charData.padding[1] = 0.0f;
						charData.padding[2] = 0.0f;
						gpuChars.push_back(charData);
					}

					// Advance cursor (also scaled)
					cursorX += (glyph->xadvance * FONT_SCALE);
				}
			};

			for (int nodeId : nodeDrawIds) {
				auto nvIt = nodeViewCache_.find(nodeId);
				if (nvIt == nodeViewCache_.end() || !nvIt->second) continue;
				const NodeView* node = nvIt->second;
				const GraphData::Node* dataNode = dataModel->GetNode(nodeId);
				if (!dataNode) continue;

				// Skip invisible or culled nodes
				if (!culling_rect_.Overlaps(node->area_node_))
					continue;

				// DEBUG: Print color being used (once)
				static bool printedColor = false;
				if (!printedColor) {
					uint32_t whiteColor = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
					ImVec4 colorVec = ImGui::ColorConvertU32ToFloat4(whiteColor);
					printf("DEBUG: Text color RGBA = (%.2f, %.2f, %.2f, %.2f), packed = 0x%08X\n",
					       colorVec.x, colorVec.y, colorVec.z, colorVec.w, whiteColor);
					printedColor = true;
				}

				// Use dark text color for readability on light gray nodes
				// RGB(0.15, 0.15, 0.15) = dark gray, almost black
				uint32_t textColor = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f));

				// 1. Render node title
				const char* titleText = dataNode->name.c_str();
				ImVec2 titlePos = node->area_node_.Min + ImVec2(8.0f, 4.0f);  // Padding inside node
				AddTextChars(titleText, titlePos, textColor);

				// 2. Render "+" symbol for expandable (collapsed) nodes
				if (!dataNode->childNodeIds.empty() && layoutEngine && !layoutEngine->IsExpanded(nodeId)) {
					// Position: right side of title bar, slightly inset
					float plusSymbolX = node->area_node_.Max.x - 20.0f;  // 20px from right edge
					float plusSymbolY = node->area_node_.Min.y + 4.0f;   // Same Y as title
					ImVec2 plusPos = ImVec2(plusSymbolX, plusSymbolY);
					AddTextChars("+", plusPos, textColor);
				}

				// 3. Render input connector labels
				for (int input_idx = 0; input_idx < node->inputs_.size(); ++input_idx) {
					const NodesInput* input = node->inputs_[input_idx];
					if (input->type_ == ImGuiNodesConnectorType_Invisible)
						continue;

					// Position matches DrawInput: area_name_.Min
					ImVec2 inputTextPos = input->area_name_.Min;
					AddTextChars(input->name_, inputTextPos, textColor);
				}

				// 4. Render output connector labels
				for (int output_idx = 0; output_idx < node->outputs_.size(); ++output_idx) {
					const NodesOutput* output = node->outputs_[output_idx];
					if (output->type_ == ImGuiNodesConnectorType_Invisible)
						continue;

					// Position matches DrawOutput: area_name_.Min
					ImVec2 outputTextPos = output->area_name_.Min;
					AddTextChars(output->name_, outputTextPos, textColor);
				}
			}

			// DEBUG: Print first few characters being rendered (once)
			static bool printedChars = false;
			if (!printedChars && !gpuChars.empty()) {
				printf("DEBUG: First 3 characters being rendered:\n");
				for (int i = 0; i < 3 && i < gpuChars.size(); i++) {
					const GPUCharData& ch = gpuChars[i];
					ImVec4 colorVec = ImGui::ColorConvertU32ToFloat4(ch.color);
					printf("  Char %d: pos=(%.1f,%.1f) size=(%.1f,%.1f) uv0=(%.3f,%.3f) uv1=(%.3f,%.3f) color=RGBA(%.2f,%.2f,%.2f,%.2f)\n",
					       i, ch.pos.x, ch.pos.y, ch.size.x, ch.size.y,
					       ch.uv0.x, ch.uv0.y, ch.uv1.x, ch.uv1.y,
					       colorVec.x, colorVec.y, colorVec.z, colorVec.w);
				}
				printedChars = true;
			}

			// Render all characters
			if (!gpuChars.empty()) {
				gpuRenderer_->RenderText(gpuChars, culling_rect_, world_shift_, scale_);
			}
		}

		// Render subgraph boundaries (blue rectangles around expanded parent nodes)
		std::vector<ImRect> subgraphBounds;
		for (int parentId : expandedParentIds) {
			const GraphData::Node* parent = dataModel->GetNode(parentId);
			if (!parent) continue;

			// Calculate bounding box of all children using ACTUAL RENDERED BOUNDS
			ImVec2 min(FLT_MAX, FLT_MAX);
			ImVec2 max(-FLT_MAX, -FLT_MAX);

			for (int childId : parent->childNodeIds) {
				// Use actual rendered bounds from nodeViewCache, not LayoutEngine
				// (LayoutEngine uses fixed height, but rendered nodes vary by input/output count).
				// Use find(), NOT operator[] - the latter inserts a null entry for an uncached child,
				// which later crashes when other code dereferences it.
				auto cvit = nodeViewCache_.find(childId);
				NodeView* childNode = (cvit != nodeViewCache_.end()) ? cvit->second : nullptr;
				if (childNode && childNode->area_node_.GetWidth() > 0) {
					min.x = ImMin(min.x, childNode->area_node_.Min.x);
					min.y = ImMin(min.y, childNode->area_node_.Min.y);
					max.x = ImMax(max.x, childNode->area_node_.Max.x);
					max.y = ImMax(max.y, childNode->area_node_.Max.y);
				}
			}

			printf("Subgraph boundary for parent %d BEFORE padding: min=(%.1f, %.1f) max=(%.1f, %.1f)\n",
				parentId, min.x, min.y, max.x, max.y);

			// Add padding around subgraph
			float padding = 20.0f;
			min.x -= padding;
			min.y -= padding;
			max.x += padding;
			max.y += padding;

			printf("Subgraph boundary for parent %d AFTER padding: min=(%.1f, %.1f) max=(%.1f, %.1f)\n",
				parentId, min.x, min.y, max.x, max.y);

			subgraphBounds.push_back(ImRect(min, max));
		}

		// Render subgraph bounds (if any)
		if (!subgraphBounds.empty()) {
			ImU32 outlineColor = ImGui::ColorConvertFloat4ToU32(LinearizeForTile(ImVec4(0.2f, 0.3f, 0.8f, 0.6f)));
			gpuRenderer_->RenderSubgraphBounds(subgraphBounds, culling_rect_, world_shift_, scale_,
			                                    outlineColor, 3.0f / scale_);
		}

		// Render circle endpoints LAST (on top of everything)
		if (!gpuCircles.empty()) {
			gpuRenderer_->RenderCircles(gpuCircles, culling_rect_, world_shift_, scale_);
		}

		ProcessContextMenu();
	} else {
		// CPU rendering path (ImGui draw lists)
		ProcessNodes();
		ProcessContextMenu();
	}
}

void GraphView::RenderInteractive(ImVec2 windowPos, ImVec2 cameraOffset, float cameraZoom)
{
	// Set up interactive rendering context
	pos_ = windowPos;
	world_shift_ = -cameraOffset;
	scale_ = cameraZoom;
	culling_rect_ = ImRect();  // No culling, or could set to viewport bounds

	// Update mouse state for interaction helpers
	mouse_ = ImGui::GetMousePos();
	size_ = ImGui::GetContentRegionAvail();

	// Render nodes to screen
	ProcessNodes();
	ProcessContextMenu();
}

void GraphView::RenderMinimap(ImRect minimapArea, ImVec2 worldSize)
{
	// Set up minimap rendering context
	pos_ = minimapArea.Min;
	world_shift_ = ImVec2(0, 0);  // Show from world origin
	scale_ = minimapArea.GetWidth() / worldSize.x;  // Fit world to minimap
	culling_rect_ = ImRect();  // Show everything

	// Render nodes to minimap (could skip connections for clarity)
	ProcessNodes();
}

////////////////////////////////////////////////////////////////////////////////
// Interaction helpers (called from main.cpp)
////////////////////////////////////////////////////////////////////////////////

NodeView* GraphView::GetNodeAt(ImVec2 worldPos)
{
	//Search cached nodes in reverse order (last inserted = drawn on top)
	//This way top-most (last drawn) node will be selected when multiple nodes overlap
	for (auto it = nodeViewCache_.rbegin(); it != nodeViewCache_.rend(); ++it)
	{
		NodeView* node = it->second;
		if (node && node->area_node_.Contains(worldPos))  // guard: cache may hold a null entry
		{
			return node;
		}
	}
	return nullptr;
}

int GraphView::GetExpandedSubgraphAt(ImVec2 worldPos)
{
	// Check if worldPos is inside any expanded subgraph boundary
	for (size_t i = 0; i < dataModel->GetNodeCount(); i++) {
		const GraphData::Node* node = dataModel->GetNode(i);
		if (!node) continue;

		// Check if this node is expanded
		if (layoutEngine->IsExpanded(node->id) && node->isExpandable) {
			// Calculate bounding box of all children (same logic as rendering)
			ImVec2 min(FLT_MAX, FLT_MAX);
			ImVec2 max(-FLT_MAX, -FLT_MAX);

			for (int childId : node->childNodeIds) {
				ImRect childBounds = layoutEngine->GetNodeBounds(childId);
				if (childBounds.GetWidth() > 0) {
					min.x = ImMin(min.x, childBounds.Min.x);
					min.y = ImMin(min.y, childBounds.Min.y);
					max.x = ImMax(max.x, childBounds.Max.x);
					max.y = ImMax(max.y, childBounds.Max.y);
				}
			}

			// Add padding (same as rendering)
			float padding = 20.0f;
			min.x -= padding;
			min.y -= padding;
			max.x += padding;
			max.y += padding;

			// Check if worldPos is inside boundary
			ImRect boundary(min, max);
			if (boundary.Contains(worldPos)) {
				return node->id;  // Return parent ID
			}
		}
	}

	return -1;  // Not clicked on any subgraph boundary
}

void GraphView::SelectNode(NodeView* node, bool addToSelection)
{
	if (!node) return;

	if (!addToSelection)
	{
		// Clear existing selection from all cached nodes
		for (auto& pair : nodeViewCache_)
		{
			pair.second->state_ &= ~NodeStateFlag_Selected;
		}
	}

	// Select the node
	node->state_ |= NodeStateFlag_Selected;
}

void GraphView::ClearSelection()
{
	for (auto& pair : nodeViewCache_)
	{
		pair.second->state_ &= ~NodeStateFlag_Selected;
	}
}

void GraphView::DragSelectedNodes(ImVec2 worldDelta)
{
	for (auto& pair : nodeViewCache_)
	{
		NodeView* node = pair.second;
		if (node->state_ & NodeStateFlag_Selected)
		{
			node->TranslateNode(worldDelta, false);

			// Update LayoutEngine position (make it the source of truth)
			if (layoutEngine) {
				layoutEngine->nodePositions_[node->nodeId] = node->area_node_.Min;
			}
		}
	}
}

}  // namespace ImGui
