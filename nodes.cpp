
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

	bool ImGuiNodes::UpdateCanvasGeometry(ImDrawList * draw_list)
	{
		ImGuiIO& io = ImGui::GetIO();

		pos_ = ImGui::GetWindowPos();
		size_ = ImGui::GetWindowSize();
		mouse_ = ImGui::GetMousePos();

		ImRect canvas(pos_, pos_ + size_);
		
		if (!ImGui::IsMouseDown(0) && canvas.Contains(mouse_))
		{
			if (ImGui::IsMouseDragging(1))
				scroll_ += io.MouseDelta;

			if (io.KeyShift && !io.KeyCtrl)
				scroll_.x += io.MouseWheel * 16.0f;

			if (!io.KeyShift && !io.KeyCtrl)
				scroll_.y += io.MouseWheel * 16.0f;

			if (!io.KeyShift && io.KeyCtrl)
			{
				ImVec2 focus = (mouse_ - scroll_ - pos_) / scale_;

				if (io.MouseWheel < 0.0f)
					for (float zoom = io.MouseWheel; zoom < 0.0f; zoom += 1.0f)
						scale_ = ImMax(0.01f, scale_ / 1.05f);

				if (io.MouseWheel > 0.0f)
					for (float zoom = io.MouseWheel; zoom > 0.0f; zoom -= 1.0f)
						scale_ = ImMin(3.0f, scale_ * 1.05f);

				ImVec2 shift = scroll_ + (focus * scale_);
				scroll_ += mouse_ - shift - pos_;
			}

			if (ImGui::IsMouseReleased(1))
				if (io.MouseDragMaxDistanceSqr[1] < (io.MouseDragThreshold * io.MouseDragThreshold))
					ImGui::OpenPopup("NodesContextMenu");
		}

		////////////////////////////////////////////////////////////////////////////////

		const float grid = 64.0f * scale_;

		for (float x = fmodf(scroll_.x, grid); x < size_.x; x += grid)
			draw_list->AddLine(ImVec2(x, 0.0f) + pos_, ImVec2(x, size_.y) + pos_, ImColor(0.5f, 0.5f, 0.5f, 0.1f));
			
		for (float y = fmodf(scroll_.y, grid); y < size_.y; y += grid)
			draw_list->AddLine(ImVec2(0.0f, y) + pos_, ImVec2(size_.x, y) + pos_, ImColor(0.5f, 0.5f, 0.5f, 0.1f));

		return true;
	}

	ImGuiNodesNode* ImGuiNodes::UpdateNodesFromCanvas()
	{
		ImGuiIO& io = ImGui::GetIO();

		ImVec2 offset = pos_ + scroll_;
		ImRect canvas(pos_, pos_ + size_);
		ImGuiNodesNode* hovered_node = NULL;

		for (int node_idx = 0; node_idx < nodes_.size(); ++node_idx)
		{
			ImGuiNodesNode* node = nodes_[node_idx];

			ImRect node_rect = node->area_node_;
			node_rect.Min *= scale_;
			node_rect.Max *= scale_;
			node_rect.Translate(offset);

			node_rect.ClipWith(canvas);

			if (canvas.Overlaps(node_rect))
			{
				node->state_ |= ImGuiNodesNodeStateFlag_Visible;
				node->state_ &= ~ImGuiNodesNodeStateFlag_Hovered;
			}
			else
			{
				node->state_ &= ~(ImGuiNodesNodeStateFlag_Visible | ImGuiNodesNodeStateFlag_Hovered | ImGuiNodesNodeStateFlag_Marked);
				continue;
			}

			////////////////////////////////////////////////////////////////////////////////

			if (!hovered_node && node_rect.Contains(mouse_))
				hovered_node = node;

			////////////////////////////////////////////////////////////////////////////////

			for (int input_idx = 0; input_idx < node->inputs_.size(); ++input_idx)
			{
				ImGuiNodesInput* input = node->inputs_[input_idx];

				if (input->type_ == ImGuiNodesConnectorType_Invisible)
					continue;

                input->state_ &= ~(ImGuiNodesConnectorStateFlag_Hovered | ImGuiNodesConnectorStateFlag_Consider | ImGuiNodesConnectorStateFlag_Dragging);

                if (state_ == ImGuiNodesState_DraggingInput)
				{
					if (input == element_input_)
                        input->state_ |= ImGuiNodesConnectorStateFlag_Dragging;

					continue;
				}				

                if (state_ == ImGuiNodesState_DraggingOutput)
				{
					if (element_node_ == node)
						continue;

					if (ConnectionMatrix(node, element_node_, input, element_output_))
						input->state_ |= ImGuiNodesConnectorStateFlag_Consider;
				}

				if (!hovered_node || hovered_node != node)
					continue;

				ImRect input_rect = input->area_input_;
				input_rect.Min *= scale_;
				input_rect.Max *= scale_;
				input_rect.Translate(offset);

				if (input_rect.Contains(mouse_))
				{
                    if (state_ != ImGuiNodesState_DraggingOutput)
					{
						input->state_ |= ImGuiNodesConnectorStateFlag_Hovered;
						continue;
					}
					
					if (input->state_ & ImGuiNodesConnectorStateFlag_Consider)
						input->state_ |= ImGuiNodesConnectorStateFlag_Hovered;
				}				
			}

			////////////////////////////////////////////////////////////////////////////////
			
			for (int output_idx = 0; output_idx < node->outputs_.size(); ++output_idx)
			{
				ImGuiNodesOutput* output = node->outputs_[output_idx];

				if (output->type_ == ImGuiNodesConnectorType_Invisible)
					continue;

                output->state_ &= ~(ImGuiNodesConnectorStateFlag_Hovered | ImGuiNodesConnectorStateFlag_Consider | ImGuiNodesConnectorStateFlag_Dragging);

                if (state_ == ImGuiNodesState_DraggingOutput)
				{
					if (output == element_output_)
                        output->state_ |= ImGuiNodesConnectorStateFlag_Dragging;

					continue;
				}

                if (state_ == ImGuiNodesState_DraggingInput)
				{
					if (element_node_ == node)
						continue;

					if (ConnectionMatrix(element_node_, node, element_input_, output))
						output->state_ |= ImGuiNodesConnectorStateFlag_Consider;
				}

				if (!hovered_node || hovered_node != node)
					continue;
				
				ImRect output_rect = output->area_output_;
				output_rect.Min *= scale_;
				output_rect.Max *= scale_;
				output_rect.Translate(offset);

				if (output_rect.Contains(mouse_))
				{
                    if (state_ != ImGuiNodesState_DraggingInput)
					{
						output->state_ |= ImGuiNodesConnectorStateFlag_Hovered;
						continue;
					}

					if (output->state_ & ImGuiNodesConnectorStateFlag_Consider)
						output->state_ |= ImGuiNodesConnectorStateFlag_Hovered;
				}
			}

			////////////////////////////////////////////////////////////////////////////////
				
			if (state_ == ImGuiNodesState_Selecting)
			{
				if (io.KeyCtrl && area_.Overlaps(node_rect))
				{
					node->state_ |= ImGuiNodesNodeStateFlag_Marked;
					continue;
				}

				if (!io.KeyCtrl && area_.Contains(node_rect))
				{
					node->state_ |= ImGuiNodesNodeStateFlag_Marked;
					continue;
				}

				node->state_ &= ~ImGuiNodesNodeStateFlag_Marked;
			}		
		}

		////////////////////////////////////////////////////////////////////////////////

		if (hovered_node)
			hovered_node->state_ |= ImGuiNodesNodeStateFlag_Hovered;

		return hovered_node;
	}

    ImGuiNodesConnectionPair* ImGuiNodes::UpdateConnectionsFromCanvas()
    {
        ImGuiNodesConnectionPair* ret = NULL;
        ImVector<ImGuiNodesConnectionPair>::iterator it = nodes_connections_.begin();
        while ( it != nodes_connections_.end() )
        {
            // TODO: optimise this by first checking within canvas and checking within bezier bbox
            if ( ret == NULL )
            {
                ImVec2 p1, p2, p3, p4;
                p1 = (it->output->pos_ + pos_) * scale_;
                p2 = p1 + (ImVec2(+50.0f, 0.0f) * scale_);
                p3 = (it->input->pos_ + pos_) * scale_;
                p4 = p3 + (ImVec2(-50.0f, 0.0f) * scale_);
                const float distance_squared = GetSquaredDistanceToBezierCurve(mouse_, p1, p2, p3, p4);

                if (distance_squared < (10.0f * 10.0f) )
                {
                    it->state = ImGuiNodesConnectionStateFlag_Hovered;
                    ret = &*it;
                }
                else
                {
                    it->state = ImGuiNodesConnectionStateFlag_Default;
                }
            }
            else
            {
                it->state = ImGuiNodesConnectionStateFlag_Default;
            }
            ++it;
        }
        return ret;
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

	void ImGuiNodes::Update()
	{
		ImGuiIO& io = ImGui::GetIO();
		
		////////////////////////////////////////////////////////////////////////////////

		if (!disable_input_ && UpdateCanvasGeometry(ImGui::GetWindowDrawList()))
		{
			ImGuiNodesNode* hovered_node = UpdateNodesFromCanvas();
            ImGuiNodesConnectionPair* hovered_conn = NULL;
            bool consider_hover = state_ == ImGuiNodesState_Default;
			consider_hover |= state_ == ImGuiNodesState_HoveringNode;
			consider_hover |= state_ == ImGuiNodesState_HoveringInput;
			consider_hover |= state_ == ImGuiNodesState_HoveringOutput;
            consider_hover |= state_ == ImGuiNodesState_HoveringConnection;

			////////////////////////////////////////////////////////////////////////////////

			if (hovered_node && consider_hover)
			{
				element_input_ = NULL;
				element_output_ = NULL;

				for (int input_idx = 0; input_idx < hovered_node->inputs_.size(); ++input_idx)
				{
					if (hovered_node->inputs_[input_idx]->state_ & ImGuiNodesConnectorStateFlag_Hovered)
					{
						element_input_ = hovered_node->inputs_[input_idx];
						state_ = ImGuiNodesState_HoveringInput;
						break;
					}
				}						
				
				for (int output_idx = 0; output_idx < hovered_node->outputs_.size(); ++output_idx)
				{
					if (hovered_node->outputs_[output_idx]->state_ & ImGuiNodesConnectorStateFlag_Hovered)
					{
						element_output_ = hovered_node->outputs_[output_idx];
						state_ = ImGuiNodesState_HoveringOutput;
						break;
					}
				}					

				if (!element_input_ && !element_output_)
					state_ = ImGuiNodesState_HoveringNode;	
			}

			////////////////////////////////////////////////////////////////////////////////

            if (state_ == ImGuiNodesState_DraggingInput)
			{
				element_output_ = NULL;
			
				if (hovered_node)
					for (int output_idx = 0; output_idx < hovered_node->outputs_.size(); ++output_idx)
					{
						ImGuiNodesConnectorState state = hovered_node->outputs_[output_idx]->state_;

						if (state & ImGuiNodesConnectorStateFlag_Hovered && state & ImGuiNodesConnectorStateFlag_Consider)
							element_output_ = hovered_node->outputs_[output_idx];
					}
			}
			
            if (state_ == ImGuiNodesState_DraggingOutput)
			{
				element_input_ = NULL;
			
				if (hovered_node)
					for (int input_idx = 0; input_idx < hovered_node->inputs_.size(); ++input_idx)
					{
						ImGuiNodesConnectorState state = hovered_node->inputs_[input_idx]->state_;

						if (state & ImGuiNodesConnectorStateFlag_Hovered && state & ImGuiNodesConnectorStateFlag_Consider)
							element_input_ = hovered_node->inputs_[input_idx];
					}
			}

			////////////////////////////////////////////////////////////////////////////////

			if (consider_hover)
			{
				element_node_ = hovered_node;
                // we can only hover a connection if we're in ImGuiNodesState_Default
                hovered_conn = UpdateConnectionsFromCanvas();

				if (!hovered_node)
                {
                    if ( hovered_conn )
                    {
                        state_ = ImGuiNodesState_HoveringConnection;
                        element_conn_ = hovered_conn;
                    }
                    else
                        state_ = ImGuiNodesState_Default;
                }
            }
		}		

		////////////////////////////////////////////////////////////////////////////////

		if (ImGui::IsMouseDoubleClicked(0))
		{
			switch (state_)
			{
				case ImGuiNodesState_Default:
				{
					for (int node_idx = 0; node_idx < nodes_.size(); ++node_idx)
						nodes_[node_idx]->state_ &= ~(ImGuiNodesNodeStateFlag_Selected | ImGuiNodesNodeStateFlag_Marked | ImGuiNodesNodeStateFlag_Hovered);
				} break;

				case ImGuiNodesState_HoveringInput:
				case ImGuiNodesState_HoveringOutput:
				case ImGuiNodesState_HoveringNode:
				{
					if (element_node_->state_ & ImGuiNodesNodeStateFlag_Collapsed)
					{					
						element_node_->state_ &= ~ImGuiNodesNodeStateFlag_Collapsed;
						element_node_->area_node_.Max.y += element_node_->body_height_;
						element_node_->TranslateNode(ImVec2(0.0f, element_node_->body_height_ * -0.5f));
					}
					else
					{
						element_node_->state_ |= ImGuiNodesNodeStateFlag_Collapsed;
						element_node_->area_node_.Max.y -= element_node_->body_height_;
						element_node_->TranslateNode(ImVec2(0.0f, element_node_->body_height_ * 0.5f));
					}

                    state_ = ImGuiNodesState_Dragging;
				} break;
                case ImGuiNodesState_HoveringConnection:
                {
                    // Delete connection
                    element_conn_->input->connections_--;
                    element_conn_->output->connections_--;
                    nodes_connections_.erase(element_conn_);
                    element_conn_ = NULL;
                } break;
			}
			return;
		}

		if (ImGui::IsMouseClicked(0))
		{
			switch (state_)
			{				
				case ImGuiNodesState_HoveringNode:
				{
					if (io.KeyCtrl)
						element_node_->state_ ^= ImGuiNodesNodeStateFlag_Selected;
					if (io.KeyShift)
						element_node_->state_ |= ImGuiNodesNodeStateFlag_Selected;

                    state_ = ImGuiNodesState_Dragging;
					return;
				}

				case ImGuiNodesState_HoveringInput:
				{
                    state_ = ImGuiNodesState_DraggingInput;
					return;
				}

				case ImGuiNodesState_HoveringOutput:
				{
                    state_ = ImGuiNodesState_DraggingOutput;
					return;
				}
			}

			return;
		}

		if (ImGui::IsMouseDragging(0))
		{
			switch (state_)
			{
				case ImGuiNodesState_Default:
				{
					ImRect canvas(pos_, pos_ + size_);
					if (!canvas.Contains(mouse_))
						return;

					ImVec2 pos = mouse_ - ImGui::GetMouseDragDelta(0);
					area_ = ImRect(pos, pos);

					if (!io.KeyShift)
						for (int node_idx = 0; node_idx < nodes_.size(); ++node_idx)
							nodes_[node_idx]->state_ &= ~(ImGuiNodesNodeStateFlag_Selected | ImGuiNodesNodeStateFlag_Marked);

					state_ = ImGuiNodesState_Selecting;
					return;
				}

				case ImGuiNodesState_Selecting:
				{
					ImVec2 pos = mouse_ - ImGui::GetMouseDragDelta(0);

					area_.Min = ImMin(pos, mouse_);
					area_.Max = ImMax(pos, mouse_);

					return;
				}

                case ImGuiNodesState_Dragging:
				{
					if (!(element_node_->state_ & ImGuiNodesNodeStateFlag_Selected))
						element_node_->TranslateNode(io.MouseDelta / scale_, false);
					else
						for (int node_idx = 0; node_idx < nodes_.size(); ++node_idx)
							nodes_[node_idx]->TranslateNode(io.MouseDelta / scale_, true);

					return;
				}

                case ImGuiNodesState_DraggingInput:
				{
					ImVec2 offset = pos_ + scroll_;

					ImVec2 p1 = offset + (element_input_->pos_ * scale_);
					ImVec2 p2 = p1 + (ImVec2(-50.0f, 0.0f) * scale_);

					ImVec2 p4 = element_output_ ? (offset + (element_output_->pos_ * scale_)) : mouse_;
					ImVec2 p3 = p4 + (ImVec2(+50.0f, 0.0f) * scale_);

					ImGui::GetWindowDrawList()->AddBezierCubic(p1, p2, p3, p4, ImColor(0.0f, 1.0f, 0.0f, 1.0f), 2.0f * scale_);

					return;
				}

                case ImGuiNodesState_DraggingOutput:
				{
					ImVec2 offset = pos_ + scroll_;

					ImVec2 p1 = offset + (element_output_->pos_ * scale_);
					ImVec2 p2 = p1 + (ImVec2(+50.0f, 0.0f) * scale_);

					ImVec2 p4 = element_input_ ? (offset + (element_input_->pos_ * scale_)) : mouse_;
					ImVec2 p3 = p4 + (ImVec2(-50.0f, 0.0f) * scale_);

					ImGui::GetWindowDrawList()->AddBezierCubic(p1, p2, p3, p4, ImColor(0.0f, 1.0f, 0.0f, 1.0f), 2.0f * scale_);

					return;
				}
			}

			return;
		}

		if (ImGui::IsMouseReleased(0))
		{
			switch (state_)
			{
				case ImGuiNodesState_Selecting:
				{
					area_ = ImRect();

					for (int node_idx = 0; node_idx < nodes_.size(); ++node_idx)
						if (nodes_[node_idx]->state_ & ImGuiNodesNodeStateFlag_Marked)
						{
							nodes_[node_idx]->state_ |= ImGuiNodesNodeStateFlag_Selected;
							nodes_[node_idx]->state_ &= ~ImGuiNodesNodeStateFlag_Marked;
						}

					state_ = ImGuiNodesState_Default;
					return;
				}

                case ImGuiNodesState_Dragging:
				{
					state_ = ImGuiNodesState_HoveringNode;
					return;
				}

                case ImGuiNodesState_DraggingInput:
                case ImGuiNodesState_DraggingOutput:
				{
					if (element_input_ && element_output_)
					{
                        // prevent duplicate
                        if ( findConnection(element_input_, element_output_) == NULL )
                        {
                            ImGuiNodesConnectionPair conn; // = ImGuiNodesConnectionPair();
                            conn.input = element_input_;
                            conn.output = element_output_;
                            conn.input->connections_++;
                            conn.output->connections_++;
                            conn.state = ImGuiNodesConnectionStateFlag_Default;
                            nodes_connections_.push_back(conn);
                        }
                        // Trigger new connection!!!
					}

					state_ = ImGuiNodesState_Default;
					return;
				}
			}

			return;
		}
	}

	void ImGuiNodes::ProcessNodes()
	{
		ImDrawList* draw_list = ImGui::GetWindowDrawList();
		ImVec2 offset = pos_ + scroll_;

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
		ImGui::Text("Scroll: %.2f, %.2f", scroll_.x, scroll_.y);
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
					ImGuiNodesNode* node = CreateNodeFromDesc(&nodes_desc_[node_idx], (mouse_ - scroll_ - pos_) / scale_);
					nodes_.push_back(node);
				}

			ImGui::EndPopup();
		}

		ImGui::PopStyleVar();
	}
}
