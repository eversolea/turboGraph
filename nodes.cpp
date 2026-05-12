
#include "nodes.h"
#include "TileCache.h"

namespace ImGui
{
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

	ImGuiNodesNode* ImGuiNodes::CreateNodeFromDesc(ImGuiNodesNodeDesc* desc, ImVec2 pos)
	{
		ImGuiNodesNode* node = new ImGuiNodesNode(desc->name_, desc->type_);
		
		ImVec2 inputs;
		ImVec2 outputs;

		////////////////////////////////////////////////////////////////////////////////

		for (int input_idx = 0; input_idx < ImGuiNodesConnectionsMaxNumber; ++input_idx)
		{
			if (desc->inputs_[input_idx].type_ == ImGuiNodesConnectorType_None)
				break;

			ImGuiNodesInput* input = new ImGuiNodesInput(desc->inputs_[input_idx].name_, desc->inputs_[input_idx].type_);

			inputs.x = ImMax(inputs.x, input->area_input_.GetWidth());
			inputs.y += input->area_input_.GetHeight();
			node->inputs_.push_back(input);
		}

		for (int output_idx = 0; output_idx < ImGuiNodesConnectionsMaxNumber; ++output_idx)
		{
			if (desc->outputs_[output_idx].type_ == ImGuiNodesConnectorType_None)
				break;
		
			ImGuiNodesOutput* output = new ImGuiNodesOutput(desc->outputs_[output_idx].name_, desc->outputs_[output_idx].type_);
		
			outputs.x = ImMax(outputs.x, output->area_output_.GetWidth());
			outputs.y += output->area_output_.GetHeight();
			node->outputs_.push_back(output);
		}

		////////////////////////////////////////////////////////////////////////////////
		
		node->BuildNodeGeometry(inputs, outputs);
		node->TranslateNode(pos - node->area_node_.GetCenter());
		node->state_ |= ImGuiNodesNodeStateFlag_Visible | ImGuiNodesNodeStateFlag_Hovered;

		return node;	
	}

	void ImGuiNodes::ProcessNodes()
	{
		ImDrawList* draw_list = ImGui::GetWindowDrawList();
		ImVec2 offset = pos_ + world_shift_;

		////////////////////////////////////////////////////////////////////////////////

		ImGui::SetWindowFontScale(scale_);

		// Check if culling is enabled (culling_rect_ has non-zero area)
		bool use_culling = (culling_rect_.GetWidth() > 0.0f && culling_rect_.GetHeight() > 0.0f);

		int nodes_culled = 0;
		int nodes_rendered = 0;

        for ( int conn_idx = 0; conn_idx < nodes_connections_.size(); ++conn_idx )
        {
            ImGuiNodesConnectionPair conn = nodes_connections_[conn_idx];

			// Cull connections: skip if both endpoints are outside the culling rect
			if (use_culling)
			{
				bool input_visible = culling_rect_.Contains(conn.input->pos_);
				bool output_visible = culling_rect_.Contains(conn.output->pos_);
				if (!input_visible && !output_visible)
					continue;  // Both endpoints outside culling rect, skip this connection
			}

            ImVec2 p1 = offset + (conn.input->pos_ * scale_);
            ImVec2 p2 = p1 + (ImVec2(-50.0f, 0.0f) * scale_);

            ImVec2 p4 = offset + (conn.output->pos_ * scale_);
            ImVec2 p3 = p4 + (ImVec2(+50.0f, 0.0f) * scale_);

            if ( conn.state == ImGuiNodesConnectionStateFlag_Hovered )
                draw_list->AddBezierCubic(p1, p2, p3, p4, ImColor(1.0f, 0.7f, 0.0f, 1.0f), 2.0f * scale_);
            else
                draw_list->AddBezierCubic(p1, p2, p3, p4, ImColor(1.0f, 1.0f, 1.0f, 1.0f), 2.0f * scale_);
        }

		for (int node_idx = 0; node_idx < nodes_.size(); ++node_idx)
		{
			ImGuiNodesNode* node = nodes_[node_idx];

			// Cull nodes: skip if node is outside the culling rect
			if (use_culling && !culling_rect_.Overlaps(node->area_node_))
			{
				nodes_culled++;
				continue;
			}

			nodes_rendered++;
			node->DrawNode(draw_list, offset, scale_);
		}

#if debug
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

	void ImGuiNodes::ProcessContextMenu()
	{
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));

		if (ImGui::BeginPopup("NodesContextMenu"))
		{
			for (int node_idx = 0; node_idx < nodes_desc_.size(); ++node_idx)
				if (ImGui::MenuItem(nodes_desc_[node_idx].name_))
				{
					ImGuiNodesNode* node = CreateNodeFromDesc(&nodes_desc_[node_idx], (mouse_ - world_shift_ - pos_) / scale_);
					nodes_.push_back(node);
				}

			ImGui::EndPopup();
		}

		ImGui::PopStyleVar();
	}

	////////////////////////////////////////////////////////////////////////////////
	// High-level rendering methods
	////////////////////////////////////////////////////////////////////////////////

	void ImGuiNodes::RenderToTile(Tile* tile)
{
	// Set up tile rendering context
	pos_ = ImVec2(0, 0);
	world_shift_ = -tile->worldBounds.Min;
	scale_ = 1.0f;
	culling_rect_ = tile->worldBounds;

	// Render nodes to tile FBO
	ProcessNodes();
	ProcessContextMenu();
}

void ImGuiNodes::RenderInteractive(ImVec2 windowPos, ImVec2 cameraOffset, float cameraZoom)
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

void ImGuiNodes::RenderMinimap(ImRect minimapArea, ImVec2 worldSize)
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

ImGuiNodesNode* ImGuiNodes::GetNodeAt(ImVec2 worldPos)
{
	// Search nodes back to front (last drawn = top)
	for (int i = nodes_.size() - 1; i >= 0; --i)
	{
		if (nodes_[i]->area_node_.Contains(worldPos))
		{
			return nodes_[i];
		}
	}
	return nullptr;
}

void ImGuiNodes::SelectNode(ImGuiNodesNode* node, bool addToSelection)
{
	if (!node) return;

	if (!addToSelection)
	{
		// Clear existing selection
		for (auto* n : nodes_)
		{
			n->state_ &= ~ImGuiNodesNodeStateFlag_Selected;
		}
	}

	// Select the node
	node->state_ |= ImGuiNodesNodeStateFlag_Selected;
}

void ImGuiNodes::ClearSelection()
{
	for (auto* node : nodes_)
	{
		node->state_ &= ~ImGuiNodesNodeStateFlag_Selected;
	}
}

void ImGuiNodes::DragSelectedNodes(ImVec2 worldDelta)
{
	for (auto* node : nodes_)
	{
		if (node->state_ & ImGuiNodesNodeStateFlag_Selected)
		{
			node->TranslateNode(worldDelta, false);
		}
	}
}

}  // namespace ImGui
