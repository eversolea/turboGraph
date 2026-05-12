#pragma once
//https://gist.github.com/sphaero/5042d4ef83b451455eb93afbca0fe080
#define IMGUI_DEFINE_MATH_OPERATORS

#include "imgui.h"
#include "imgui_internal.h"
#include <cstdint>
#include <unordered_map>

// Forward declarations
struct Tile;

namespace ImGui
{
	////////////////////////////////////////////////////////////////////////////////

	enum ImGuiNodesConnectorType_
	{
		ImGuiNodesConnectorType_None = 0,
		ImGuiNodesConnectorType_Invisible,
		ImGuiNodesConnectorType_Generic,
		ImGuiNodesConnectorType_Int,
		ImGuiNodesConnectorType_Float, 
		ImGuiNodesConnectorType_Vector,
		ImGuiNodesConnectorType_Image,
		ImGuiNodesConnectorType_Text
	};

	enum ImGuiNodesNodeType_
	{
		ImGuiNodesNodeType_None = 0,
		ImGuiNodesNodeType_Generic,
		ImGuiNodesNodeType_Generator,
		ImGuiNodesNodeType_Test
	};

	enum ImGuiNodesConnectorStateFlag_
	{
		ImGuiNodesConnectorStateFlag_Default	= 0,
		ImGuiNodesConnectorStateFlag_Visible	= 1 << 0,
		ImGuiNodesConnectorStateFlag_Hovered	= 1 << 1,
		ImGuiNodesConnectorStateFlag_Consider	= 1 << 2,
        ImGuiNodesConnectorStateFlag_Dragging	= 1 << 3
	};

    enum ImGuiNodesConnectionStateFlag_
    {
        ImGuiNodesConnectionStateFlag_Default	= 0,
        ImGuiNodesConnectionStateFlag_Hovered	= 1 << 0,
        ImGuiNodesConnectionStateFlag_Selected	= 1 << 1,
        ImGuiNodesConnectionStateFlag_Consider	= 1 << 2
    };

	enum ImGuiNodesNodeStateFlag_
	{
		ImGuiNodesNodeStateFlag_Default			= 0,
		ImGuiNodesNodeStateFlag_Visible			= 1 << 0,
		ImGuiNodesNodeStateFlag_Hovered			= 1 << 1,
		ImGuiNodesNodeStateFlag_Marked			= 1 << 2,
		ImGuiNodesNodeStateFlag_Selected		= 1 << 3,
		ImGuiNodesNodeStateFlag_Collapsed		= 1 << 4,
		ImGuiNodesNodeStateFlag_Disabled		= 1 << 5
	};

	enum ImGuiNodesState_
	{
		ImGuiNodesState_Default	= 0,
		ImGuiNodesState_HoveringNode,
		ImGuiNodesState_HoveringInput,
		ImGuiNodesState_HoveringOutput,
        ImGuiNodesState_Dragging,
        ImGuiNodesState_DraggingInput,
        ImGuiNodesState_DraggingOutput,
        ImGuiNodesState_Selecting,
        ImGuiNodesState_HoveringConnection
    };

	////////////////////////////////////////////////////////////////////////////////

	typedef unsigned int ImGuiNodesConnectorType;
	typedef unsigned int ImGuiNodesNodeType;

	typedef unsigned int ImGuiNodesConnectorState;
    typedef unsigned int ImGuiNodesConnectionState;
    typedef unsigned int ImGuiNodesNodeState;

	typedef unsigned int ImGuiNodesState;

	////////////////////////////////////////////////////////////////////////////////

	// connector text name heights factors
	static const float ImGuiNodesConnectorDotDiameter = 0.7f; // connectors dot diameter
	static const float ImGuiNodesConnectorDotPadding = 0.35f; // connectors dot left/right sides padding
	static const float ImGuiNodesConnectorDistance = 1.5f; // vertical distance between connectors centers
	
	// title text name heights factors
	static const float ImGuiNodesHSeparation = 1.7f; // extra horizontal separation inbetween IOs
	static const float ImGuiNodesVSeparation = 1.5f; // total IOs area separation from title and node bottom edge
	static const float ImGuiNodesTitleHight = 2.0f;

	struct ImGuiNodesNode;
	struct ImGuiNodesInput;
	struct ImGuiNodesOutput;
    struct ImGuiNodesConnectionPair;

    struct PairHash {
        size_t operator()(const std::pair<void*, void*>& p) const {
            return std::hash<void*>()(p.first) ^ (std::hash<void*>()(p.second) << 1);
        }
    };

	////////////////////////////////////////////////////////////////////////////////

	struct ImGuiNodesInput
	{
		ImVec2 pos_;
		ImRect area_input_;
		ImRect area_name_;
		ImGuiNodesConnectorType type_;
		ImGuiNodesConnectorState state_;
        ImGuiNodesNode* owner;
        uint8_t   connections_;
		const char* name_;

		inline void TranslateInput(ImVec2 delta)
		{
			pos_ += delta;
			area_input_.Translate(delta);
			area_name_.Translate(delta);
		}

		inline void DrawInput(ImDrawList* draw_list, ImVec2 offset, float scale) const
		{
			if (type_ == ImGuiNodesConnectorType_Invisible)
				return;

			if (state_ & ImGuiNodesConnectorStateFlag_Hovered && !(state_ & ImGuiNodesConnectorStateFlag_Consider))
				draw_list->AddRectFilled((area_input_.Min * scale) + offset, (area_input_.Max * scale) + offset, ImColor(0.0f, 0.0f, 1.0f, 0.5f));

            if (state_ & (ImGuiNodesConnectorStateFlag_Consider | ImGuiNodesConnectorStateFlag_Dragging))
				draw_list->AddRectFilled((area_input_.Min * scale) + offset, (area_input_.Max * scale) + offset, ImColor(0.0f, 1.0f, 0.0f, 0.5f));

			ImColor color = ImColor(1.0f, 1.0f, 1.0f, 1.0f);

			bool consider_fill = false;
            consider_fill |= bool(state_ & ImGuiNodesConnectorStateFlag_Dragging);
			consider_fill |= bool(state_ & ImGuiNodesConnectorStateFlag_Hovered && state_ & ImGuiNodesConnectorStateFlag_Consider);
			
			if (consider_fill)
				color = ImColor(0.0f, 1.0f, 0.0f, 1.0f);

            consider_fill |= bool(connections_);

			if (consider_fill)
				draw_list->AddCircleFilled((pos_ * scale) + offset, (ImGuiNodesConnectorDotDiameter * 0.5f) * area_name_.GetHeight() * scale, color);
			else
				draw_list->AddCircle((pos_ * scale) + offset, (ImGuiNodesConnectorDotDiameter * 0.5f) * area_name_.GetHeight() * scale, color);

			ImGui::SetCursorScreenPos((area_name_.Min * scale) + offset);
			ImGui::Text(name_);
		}

		ImGuiNodesInput(const char* name, ImGuiNodesConnectorType type)
		{
			type_ = type;
			state_ = ImGuiNodesConnectorStateFlag_Default;
			name_ = name;

			area_name_.Min = ImVec2(0.0f, 0.0f);
			area_name_.Max = ImGui::CalcTextSize(name);

			area_input_.Min = ImVec2(0.0f, 0.0f);
			area_input_.Max.x = ImGuiNodesConnectorDotPadding + ImGuiNodesConnectorDotDiameter + ImGuiNodesConnectorDotPadding;
			area_input_.Max.y = ImGuiNodesConnectorDistance;
			area_input_.Max *= area_name_.GetHeight();

			ImVec2 offset = ImVec2(0.0f, 0.0f) - area_input_.GetCenter();
            offset.x = -2.0f;  //put connectors slightly over the border

			area_name_.Translate(ImVec2(area_input_.GetWidth(), (area_input_.GetHeight() - area_name_.GetHeight()) * 0.5f));

			area_input_.Max.x += area_name_.GetWidth();
			area_input_.Max.x += ImGuiNodesConnectorDotPadding * area_name_.GetHeight();

			area_input_.Translate(offset);
			area_name_.Translate(offset);
            connections_ = 0;
		}
	};

	struct ImGuiNodesOutput
	{
		ImVec2 pos_;
		ImRect area_output_;
		ImRect area_name_;
		ImGuiNodesConnectorType type_;
		ImGuiNodesConnectorState state_;
		const char* name_;
		unsigned int connections_;

		inline void TranslateOutput(ImVec2 delta)
		{
			pos_ += delta;
			area_output_.Translate(delta);
			area_name_.Translate(delta);
		}

		inline void DrawOutput(ImDrawList* draw_list, ImVec2 offset, float scale) const
		{
			if (type_ == ImGuiNodesConnectorType_Invisible)
				return;

			if (state_ & ImGuiNodesConnectorStateFlag_Hovered && !(state_ & ImGuiNodesConnectorStateFlag_Consider))
				draw_list->AddRectFilled((area_output_.Min * scale) + offset, (area_output_.Max * scale) + offset, ImColor(0.0f, 0.0f, 1.0f, 0.5f));

            if (state_ & (ImGuiNodesConnectorStateFlag_Consider | ImGuiNodesConnectorStateFlag_Dragging))
				draw_list->AddRectFilled((area_output_.Min * scale) + offset, (area_output_.Max * scale) + offset, ImColor(0.0f, 1.0f, 0.0f, 0.5f));

			ImColor color = ImColor(1.0f, 1.0f, 1.0f, 1.0f);

			bool consider_fill = false;
            consider_fill |= bool(state_ & ImGuiNodesConnectorStateFlag_Dragging);
			consider_fill |= bool(state_ & ImGuiNodesConnectorStateFlag_Hovered && state_ & ImGuiNodesConnectorStateFlag_Consider);

			if (consider_fill)
				color = ImColor(0.0f, 1.0f, 0.0f, 1.0f);

			consider_fill |= bool(connections_ > 0);

			if (consider_fill)
				draw_list->AddCircleFilled((pos_ * scale) + offset, (ImGuiNodesConnectorDotDiameter * 0.5f) * area_name_.GetHeight() * scale, color);
			else
				draw_list->AddCircle((pos_ * scale) + offset, (ImGuiNodesConnectorDotDiameter * 0.5f) * area_name_.GetHeight() * scale, color);

			ImGui::SetCursorScreenPos((area_name_.Min * scale) + offset);
			ImGui::Text(name_);
		}

		ImGuiNodesOutput(const char* name, ImGuiNodesConnectorType type)
		{
			type_ = type;
			state_ = ImGuiNodesConnectorStateFlag_Default;
			connections_ = 0;
			name_ = name;

			area_name_.Min = ImVec2(0.0f, 0.0f) - ImGui::CalcTextSize(name);
			area_name_.Max = ImVec2(0.0f, 0.0f);

			area_output_.Min.x = ImGuiNodesConnectorDotPadding + ImGuiNodesConnectorDotDiameter + ImGuiNodesConnectorDotPadding;
			area_output_.Min.y = ImGuiNodesConnectorDistance;
			area_output_.Min *= -area_name_.GetHeight();
			area_output_.Max = ImVec2(0.0f, 0.0f);

			ImVec2 offset = ImVec2(0.0f, 0.0f) - area_output_.GetCenter();
            offset.x = 2.0f; //put connectors slightly over the border

			area_name_.Translate(ImVec2(area_output_.Min.x, (area_output_.GetHeight() - area_name_.GetHeight()) * -0.5f));

			area_output_.Min.x -= area_name_.GetWidth();
			area_output_.Min.x -= ImGuiNodesConnectorDotPadding * area_name_.GetHeight();

			area_output_.Translate(offset);
			area_name_.Translate(offset);
		}
	};

	struct ImGuiNodesNode
	{
    public:
		ImRect area_node_;
		ImRect area_name_;
		float title_height_;
		float body_height_;
		ImGuiNodesNodeState state_;
		ImGuiNodesNodeType type_;
		const char* name_;
		ImVector<ImGuiNodesInput*> inputs_;
		ImVector<ImGuiNodesOutput*> outputs_;

		inline void TranslateNode(ImVec2 delta, bool selected_only = false)
		{
			if (selected_only && !(state_ & ImGuiNodesNodeStateFlag_Selected))
				return;

			area_node_.Translate(delta);
			area_name_.Translate(delta);

			for (int input_idx = 0; input_idx < inputs_.size(); ++input_idx)
				inputs_[input_idx]->TranslateInput(delta);
		
			for (int output_idx = 0; output_idx < outputs_.size(); ++output_idx)
				outputs_[output_idx]->TranslateOutput(delta);
		}

		inline void BuildNodeGeometry(ImVec2 inputs_size, ImVec2 outputs_size)
		{
			body_height_ = ImMax(inputs_size.y, outputs_size.y) + (ImGuiNodesVSeparation * area_name_.GetHeight());

			area_node_.Min = ImVec2(0.0f, 0.0f);
			area_node_.Max = ImVec2(0.0f, 0.0f);
			area_node_.Max.x += inputs_size.x + outputs_size.x;
			area_node_.Max.x += ImGuiNodesHSeparation * area_name_.GetHeight();
			area_node_.Max.y += title_height_ + body_height_;

			area_name_.Translate(ImVec2((area_node_.GetWidth() - area_name_.GetWidth()) * 0.5f, ((title_height_ - area_name_.GetHeight()) * 0.5f)));

			ImVec2 inputs = area_node_.GetTL();
			inputs.y += title_height_ + (ImGuiNodesVSeparation * area_name_.GetHeight() * 0.5f);
			for (int input_idx = 0; input_idx < inputs_.size(); ++input_idx)
			{
				inputs_[input_idx]->TranslateInput(inputs - inputs_[input_idx]->area_input_.GetTL());
				inputs.y += inputs_[input_idx]->area_input_.GetHeight();
			}

			ImVec2 outputs = area_node_.GetTR();
			outputs.y += title_height_ + (ImGuiNodesVSeparation * area_name_.GetHeight() * 0.5f);
			for (int output_idx = 0; output_idx < outputs_.size(); ++output_idx)
			{
				outputs_[output_idx]->TranslateOutput(outputs - outputs_[output_idx]->area_output_.GetTR());
				outputs.y += outputs_[output_idx]->area_output_.GetHeight();
			}
		}

		inline void DrawNode(ImDrawList* draw_list, ImVec2 offset, float scale) const
		{
			if (!(state_ & ImGuiNodesNodeStateFlag_Visible))
				return;

			//NODE SCREEN POSITION CALCULATION:
			//screen_pos = (world_pos * scale) + pos_ + world_shift_
			//where node_rect is screen_pos, and original node_rect is world_pos
			ImRect node_rect = area_node_;
			node_rect.Min *= scale;
			node_rect.Max *= scale;
			node_rect.Translate(offset);

			float rounding = title_height_ * scale * 0.3f;
			int rounding_corners_flags = state_ & ImGuiNodesNodeStateFlag_Collapsed ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersTop;

			draw_list->AddRectFilled(node_rect.Min, node_rect.Max, ImColor(0.5f, 0.5f, 0.5f, 0.5f), rounding, rounding_corners_flags);
			draw_list->AddRectFilled(node_rect.Min, node_rect.GetTR() + ImVec2(0.0f, title_height_ * scale), ImColor(0.5f, 0.5f, 0.5f, 0.5f), rounding, rounding_corners_flags);
			

			if (!(state_ & ImGuiNodesNodeStateFlag_Collapsed))
			{
				for (int input_idx = 0; input_idx < inputs_.size(); ++input_idx)
					inputs_[input_idx]->DrawInput(draw_list, offset, scale);

				for (int output_idx = 0; output_idx < outputs_.size(); ++output_idx)
					outputs_[output_idx]->DrawOutput(draw_list, offset, scale);
			}

			ImGui::SetCursorScreenPos((area_name_.Min * scale) + offset);
			ImGui::Text(name_);

			if (state_ & (ImGuiNodesNodeStateFlag_Marked | ImGuiNodesNodeStateFlag_Selected))
				draw_list->AddRectFilled(node_rect.Min, node_rect.Max, ImColor(1.0f, 1.0f, 1.0f, 0.25f), rounding, rounding_corners_flags);
			else
				if (state_ & ImGuiNodesNodeStateFlag_Hovered)
					draw_list->AddRect(node_rect.Min, node_rect.Max, ImColor(1.0f, 1.0f, 1.0f, 0.5f), rounding, rounding_corners_flags);
		}

		ImGuiNodesNode(const char* name, ImGuiNodesNodeType type)
		{
			name_ = name;
			type_ = type;
			state_ = ImGuiNodesNodeStateFlag_Default;

			area_name_.Min = ImVec2(0.0f, 0.0f);
			area_name_.Max = ImGui::CalcTextSize(name);
			title_height_ = ImGuiNodesTitleHight * area_name_.GetHeight();
		}

        ImGuiNodesNode()
        {
            name_ = "Untitled";
            type_ = ImGuiNodesNodeType_Generic;
            state_ = ImGuiNodesNodeStateFlag_Default;

            area_name_.Min = ImVec2(0.0f, 0.0f);
            area_name_.Max = ImGui::CalcTextSize(name_);
            title_height_ = ImGuiNodesTitleHight * area_name_.GetHeight();
        }

	};

    struct ImGuiNodesConnectionPair {
        ImGuiNodesNode* input_node;
        ImGuiNodesInput* input;
        ImGuiNodesNode* output_node;
        ImGuiNodesOutput* output;
        ImGuiNodesConnectionState state;
    };

	////////////////////////////////////////////////////////////////////////////////

	static const int ImGuiNodesNamesMaxLen = 32;
	static const int ImGuiNodesConnectionsMaxNumber = 16;

	struct ImGuiNodesConnectionDesc
	{
		char name_[ImGuiNodesNamesMaxLen];
		ImGuiNodesConnectorType type_;
	};
	
	struct ImGuiNodesNodeDesc
	{
		char name_[ImGuiNodesNamesMaxLen];
		ImGuiNodesNodeType type_;
		ImGuiNodesConnectionDesc inputs_[ImGuiNodesConnectionsMaxNumber];
		ImGuiNodesConnectionDesc outputs_[ImGuiNodesConnectionsMaxNumber];
	};

	////////////////////////////////////////////////////////////////////////////////

	struct ImGuiNodes //Node Graph renderer
	{
	public:
		ImVec2 mouse_;
		ImVec2 pos_;
		ImVec2 size_;
		ImVec2 world_shift_; // world_shift_ shifts which part of the world appears at the FBO origin. If a tile's bounds start at (384,�0), we set world_shift_ = -(384, 0) 
		float scale_;
		ImRect culling_rect_;  // Optional culling bounds in world space (empty = no culling)

		////////////////////////////////////////////////////////////////////////////////

		ImGuiNodesState state_;

		ImRect area_;
		ImGuiNodesNode* element_node_;
		ImGuiNodesInput* element_input_;
		ImGuiNodesOutput* element_output_;
        ImGuiNodesConnectionPair* element_conn_;

		////////////////////////////////////////////////////////////////////////////////

		ImVector<ImGuiNodesNode*> nodes_;
		ImVector<ImGuiNodesNodeDesc> nodes_desc_;
        ImVector<ImGuiNodesConnectionPair> nodes_connections_;
        std::unordered_map<std::pair<void*, void*>, ImGuiNodesConnectionPair*, PairHash> connection_lookup_;

		////////////////////////////////////////////////////////////////////////////////
	
	public:
		bool UpdateCanvasGeometry(ImDrawList* draw_list);
		ImGuiNodesNode* UpdateNodesFromCanvas();
        ImGuiNodesConnectionPair* UpdateConnectionsFromCanvas();
        ImGuiNodesNode* CreateNodeFromDesc(ImGuiNodesNodeDesc* desc, ImVec2 pos);

		inline bool ConnectionMatrix(ImGuiNodesNode* input_node, ImGuiNodesNode* output_node, ImGuiNodesInput* input, ImGuiNodesOutput* output)
		{
			//UNREFERENCED_PARAMETER(input_node);
			//UNREFERENCED_PARAMETER(output_node);

            // if connection already exists?
            if ( findConnection(input, output) != NULL )
                return false;
            // if connection is valid
			if (input->type_ == output->type_)
				return true;

			if (input->type_ == ImGuiNodesConnectorType_Generic)
				return true;

			if (output->type_ == ImGuiNodesConnectorType_Generic)
				return true;

			return false;
		}
        inline ImGuiNodesConnectionPair* findConnection(ImGuiNodesInput* input, ImGuiNodesOutput* output)
        {
            auto it = connection_lookup_.find({ input, output });
            return (it != connection_lookup_.end()) ? it->second : NULL;
        }
        //this is O(n) unoptiized code!
        //inline ImGuiNodesConnectionPair* findConnection(ImGuiNodesInput* input, ImGuiNodesOutput* output)
        //{
        //    ImVector<ImGuiNodesConnectionPair>::iterator it = nodes_connections_.begin();
        //    while (it != nodes_connections_.end() )
        //    {
        //        if (it->input == input && it->output == output) return &*it;
        //        ++it; 
        //    }
        //    return NULL;
        //}

	public:
		// High-level rendering methods for different contexts
		void RenderToTile(struct Tile* tile);
		void RenderInteractive(ImVec2 windowPos, ImVec2 cameraOffset, float cameraZoom);
		void RenderMinimap(ImRect minimapArea, ImVec2 worldSize);

		// Interaction helpers (called from main.cpp)
		ImGuiNodesNode* GetNodeAt(ImVec2 worldPos);
		void SelectNode(ImGuiNodesNode* node, bool addToSelection = false);
		void ClearSelection();
		void DragSelectedNodes(ImVec2 worldDelta);

		// Internal rendering
		void ProcessNodes();
		void ProcessContextMenu();

		ImGuiNodes()
		{
			scale_ = 1.0f;
			state_ = ImGuiNodesState_Default;
			element_node_ = NULL;
			element_input_ = NULL;
			element_output_ = NULL;

			////////////////////////////////////////////////////////////////////////////////

            ImGuiNodesNodeDesc nd = {
				"TestTest", ImGuiNodesNodeType_Generic,
			
				{	// inputs
					{ "Float", ImGuiNodesConnectorType_Float },
					{ "Int", ImGuiNodesConnectorType_Int },
                    { "Float", ImGuiNodesConnectorType_Float },
                    { "Float", ImGuiNodesConnectorType_Float },
                    { "Int", ImGuiNodesConnectorType_Int },
				},
			
				{	// outputs
                    { "Float", ImGuiNodesConnectorType_Float },
                    { "Int", ImGuiNodesConnectorType_Int },
                    { "Float", ImGuiNodesConnectorType_Float },
                    { "Float", ImGuiNodesConnectorType_Float },
                    { "Int", ImGuiNodesConnectorType_Int },
				}		
            };
            nodes_desc_.push_back( nd );

            ImGuiNodesNodeDesc nd2 = {
				"InputBox", ImGuiNodesNodeType_Generic,

				{	// inputs
					{ "Float1", ImGuiNodesConnectorType_Float },
					{ "Float2", ImGuiNodesConnectorType_Float },
					{ "Int1", ImGuiNodesConnectorType_Int },
					{ "Int2", ImGuiNodesConnectorType_Int },
					{ "", ImGuiNodesConnectorType_Invisible },
					{ "GenericSink", ImGuiNodesConnectorType_Generic },
					{ "", ImGuiNodesConnectorType_Invisible },
					{ "Vector", ImGuiNodesConnectorType_Vector },
					{ "Image", ImGuiNodesConnectorType_Image },
					{ "Text", ImGuiNodesConnectorType_Text }				
				},

				{	// outputs
					{ "TextStream", ImGuiNodesConnectorType_Text },
					{ "", ImGuiNodesConnectorType_Invisible },
					{ "Float", ImGuiNodesConnectorType_Float },
					{ "", ImGuiNodesConnectorType_Invisible },
					{ "Int", ImGuiNodesConnectorType_Int }
				}
            };
            nodes_desc_.push_back( nd2 );

            ImGuiNodesNodeDesc nd3 = {
				"OutputBox", ImGuiNodesNodeType_Generic,

				{	// inputs
					{ "GenericSink1", ImGuiNodesConnectorType_Generic },
					{ "GenericSink2", ImGuiNodesConnectorType_Generic },
					{ "", ImGuiNodesConnectorType_Invisible },
					{ "Float", ImGuiNodesConnectorType_Float },
					{ "Int", ImGuiNodesConnectorType_Int },
					{ "Text", ImGuiNodesConnectorType_Text },

				},

				{	// outputs
					{ "Vector", ImGuiNodesConnectorType_Vector },
					{ "Image", ImGuiNodesConnectorType_Image },
					{ "Text", ImGuiNodesConnectorType_Text },
					{ "", ImGuiNodesConnectorType_Invisible },
					{ "Float", ImGuiNodesConnectorType_Float },
					{ "Int", ImGuiNodesConnectorType_Int },
					{ "", ImGuiNodesConnectorType_Invisible },
					{ "", ImGuiNodesConnectorType_Invisible },
					{ "", ImGuiNodesConnectorType_Invisible },
					{ "Generic", ImGuiNodesConnectorType_Generic }
				}
            };
            nodes_desc_.push_back( nd3 );

			////////////////////////////////////////////////////////////////////////////////
		}

		~ImGuiNodes()
		{
			for (int node_idx = 0; node_idx < nodes_.size(); ++node_idx)
			{
				ImGuiNodesNode* node = nodes_[node_idx];

				for (int input_idx = 0; input_idx < node->inputs_.size(); ++input_idx)
					delete node->inputs_[input_idx];

				for (int output_idx = 0; output_idx < node->outputs_.size(); ++output_idx)
					delete node->outputs_[output_idx];

				delete node;
			}
		}
	};

	////////////////////////////////////////////////////////////////////////////////
}
