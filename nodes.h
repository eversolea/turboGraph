#pragma once
//https://gist.github.com/sphaero/5042d4ef83b451455eb93afbca0fe080
#define IMGUI_DEFINE_MATH_OPERATORS

#include "imgui.h"
#include "imgui_internal.h"
#include <cstdint>
#include <unordered_map>
#include <set>
#include <functional>
#include "DataModel.h"
#include "LayoutEngine.h"
#include "GPURenderer.h"  // GPUConnectionData / MAX_EDGE_POINTS for the per-tile edge upload

// Forward declarations
struct Tile;
class GPURenderer;
struct GPUCharData;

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
		ImGuiNodesConnectorType_Text,
		ImGuiNodesConnectorType_Bool
	};

	enum NodeType_
	{
		NodeType_None = 0,
		NodeType_Generic,
		NodeType_Generator,
		NodeType_Test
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

    // Edge rendering mode (controls how edges route through graph)
    enum EdgeRenderMode_
    {
        EdgeRenderMode_BezierDirect = 0,     // Original: Bezier curve, ignores dummy nodes (port→port)
        EdgeRenderMode_PolylineDummy,        // Straight lines through dummy node positions
        EdgeRenderMode_CatmullRomDummy,      // Catmull-Rom spline through dummy nodes (CURRENT)
        EdgeRenderMode_BezierChain           // Chained Bezier segments through dummy nodes
    };

	enum NodeStateFlag_
	{
		NodeStateFlag_Default			= 0,
		NodeStateFlag_Visible			= 1 << 0,
		NodeStateFlag_Hovered			= 1 << 1,
		NodeStateFlag_Marked			= 1 << 2,
		NodeStateFlag_Selected		= 1 << 3,
		NodeStateFlag_Collapsed		= 1 << 4,
		NodeStateFlag_Disabled		= 1 << 5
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
	typedef unsigned int NodeType;

	typedef unsigned int ImGuiNodesConnectorState;
    typedef unsigned int ImGuiNodesConnectionState;
    typedef unsigned int NodeState;

	typedef unsigned int ImGuiNodesState;

	////////////////////////////////////////////////////////////////////////////////

	// String buffer sizes
	static const int ImGuiNodesNamesMaxLen = 32;
	static const int ImGuiNodesConnectionsMaxNumber = 16;

	// connector text name heights factors
	static const float ImGuiNodesConnectorDotDiameter = 0.7f; // connectors dot diameter
	static const float ImGuiNodesConnectorDotPadding = 0.35f; // connectors dot left/right sides padding
	static const float ImGuiNodesConnectorDistance = 1.5f; // vertical distance between connectors centers

	// title text name heights factors
	static const float ImGuiNodesHSeparation = 1.7f; // extra horizontal separation inbetween IOs
	static const float ImGuiNodesVSeparation = 1.5f; // total IOs area separation from title and node bottom edge
	static const float ImGuiNodesTitleHight = 2.0f;

	struct NodeView;
	struct NodesInput;
	struct NodesOutput;
    struct NodesConnectionPair;

    struct PairHash {
        size_t operator()(const std::pair<void*, void*>& p) const {
            return std::hash<void*>()(p.first) ^ (std::hash<void*>()(p.second) << 1);
        }
    };

	////////////////////////////////////////////////////////////////////////////////

	struct NodesInput
	{
		ImVec2 pos_;
		ImRect area_input_;
		ImRect area_name_;
		ImGuiNodesConnectorType type_;
		ImGuiNodesConnectorState state_;
        NodeView* owner;
        uint8_t   connections_;
		char name_[ImGuiNodesNamesMaxLen];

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

		NodesInput(const char* name, ImGuiNodesConnectorType type)
		{
			type_ = type;
			state_ = ImGuiNodesConnectorStateFlag_Default;
			strncpy(name_, name, ImGuiNodesNamesMaxLen - 1);
			name_[ImGuiNodesNamesMaxLen - 1] = '\0';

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

	struct NodesOutput
	{
		ImVec2 pos_;
		ImRect area_output_;
		ImRect area_name_;
		ImGuiNodesConnectorType type_;
		ImGuiNodesConnectorState state_;
		char name_[ImGuiNodesNamesMaxLen];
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

		NodesOutput(const char* name, ImGuiNodesConnectorType type)
		{
			type_ = type;
			state_ = ImGuiNodesConnectorStateFlag_Default;
			connections_ = 0;
			strncpy(name_, name, ImGuiNodesNamesMaxLen - 1);
			name_[ImGuiNodesNamesMaxLen - 1] = '\0';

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

	struct NodeView
	{
    public:
		int nodeId = -1;  // ID from DataModel (for mapping back to data)
		ImRect area_node_;
		ImRect area_name_;
		float title_height_;
		float body_height_;
		NodeState state_;
		NodeType type_;
		char name_[ImGuiNodesNamesMaxLen];  // Store name in buffer, not pointer
		ImVector<NodesInput*> inputs_;
		ImVector<NodesOutput*> outputs_;

		// Hierarchy support (for expand/collapse indicator)
		bool isExpandable = false;
		bool isExpanded = false;

		inline void TranslateNode(ImVec2 delta, bool selected_only = false)
		{
			if (selected_only && !(state_ & NodeStateFlag_Selected))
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
			if (!(state_ & NodeStateFlag_Visible))
				return;

			//NODE SCREEN POSITION CALCULATION:
			//screen_pos = (world_pos * scale) + pos_ + world_shift_
			//where node_rect is screen_pos, and original node_rect is world_pos
			ImRect node_rect = area_node_;
			node_rect.Min *= scale;
			node_rect.Max *= scale;
			node_rect.Translate(offset);

			float rounding = title_height_ * scale * 0.3f;
			int rounding_corners_flags = state_ & NodeStateFlag_Collapsed ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersTop;

			draw_list->AddRectFilled(node_rect.Min, node_rect.Max, ImColor(0.5f, 0.5f, 0.5f, 0.5f), rounding, rounding_corners_flags);
			draw_list->AddRectFilled(node_rect.Min, node_rect.GetTR() + ImVec2(0.0f, title_height_ * scale), ImColor(0.5f, 0.5f, 0.5f, 0.5f), rounding, rounding_corners_flags);
			

			if (!(state_ & NodeStateFlag_Collapsed))
			{
				for (int input_idx = 0; input_idx < inputs_.size(); ++input_idx)
					inputs_[input_idx]->DrawInput(draw_list, offset, scale);

				for (int output_idx = 0; output_idx < outputs_.size(); ++output_idx)
					outputs_[output_idx]->DrawOutput(draw_list, offset, scale);
			}

			ImGui::SetCursorScreenPos((area_name_.Min * scale) + offset);
			ImGui::Text(name_);

			// Draw expand/collapse indicator for expandable nodes
			if (isExpandable) {
				const char* icon = isExpanded ? "-" : "+";

				// Position icon in top-right corner of title bar
				ImVec2 iconPos = node_rect.GetTR() - ImVec2(20.0f * scale, 5.0f * scale);
				ImGui::SetCursorScreenPos(iconPos);
				ImGui::Text(icon);
			}

			if (state_ & (NodeStateFlag_Marked | NodeStateFlag_Selected))
				draw_list->AddRectFilled(node_rect.Min, node_rect.Max, ImColor(1.0f, 1.0f, 1.0f, 0.25f), rounding, rounding_corners_flags);
			else
				if (state_ & NodeStateFlag_Hovered)
					draw_list->AddRect(node_rect.Min, node_rect.Max, ImColor(1.0f, 1.0f, 1.0f, 0.5f), rounding, rounding_corners_flags);
		}

		NodeView(const char* name, NodeType type)
		{
			strncpy(name_, name, ImGuiNodesNamesMaxLen - 1);
			name_[ImGuiNodesNamesMaxLen - 1] = '\0';
			type_ = type;
			state_ = NodeStateFlag_Default;

			area_name_.Min = ImVec2(0.0f, 0.0f);
			area_name_.Max = ImGui::CalcTextSize(name_);
			title_height_ = ImGuiNodesTitleHight * area_name_.GetHeight();
		}

        NodeView()
        {
            strncpy(name_, "Untitled", ImGuiNodesNamesMaxLen - 1);
            name_[ImGuiNodesNamesMaxLen - 1] = '\0';
            type_ = NodeType_Generic;
            state_ = NodeStateFlag_Default;

            area_name_.Min = ImVec2(0.0f, 0.0f);
            area_name_.Max = ImGui::CalcTextSize(name_);
            title_height_ = ImGuiNodesTitleHight * area_name_.GetHeight();
        }

	};

    struct NodesConnectionPair {
        NodeView* input_node;
        NodesInput* input;
        NodeView* output_node;
        NodesOutput* output;
        ImGuiNodesConnectionState state;
    };

	////////////////////////////////////////////////////////////////////////////////

	struct ImGuiNodesConnectionDesc
	{
		char name_[ImGuiNodesNamesMaxLen];
		ImGuiNodesConnectorType type_;
	};
	
	struct NodeViewDesc
	{
		char name_[ImGuiNodesNamesMaxLen];
		NodeType type_;
		ImGuiNodesConnectionDesc inputs_[ImGuiNodesConnectionsMaxNumber];
		ImGuiNodesConnectionDesc outputs_[ImGuiNodesConnectionsMaxNumber];
	};

	////////////////////////////////////////////////////////////////////////////////

	struct GraphView //Node Graph renderer
	{
	public:

		GraphData::DataModel* dataModel;
		LayoutEngine* layoutEngine;

		// GPU rendering support
		GPURenderer* gpuRenderer_ = nullptr;  // Optional GPU renderer (set via SetGPURenderer)
		bool useGPURendering_ = false;        // Toggle: false = CPU (ImGui), true = GPU (compute shaders)

		////////////////////////////////////////////////////////////////////////////////

		ImVec2 mouse_;
		ImVec2 pos_;
		ImVec2 size_;
		ImVec2 world_shift_; // world_shift_ shifts which part of the world appears at the FBO origin. If a tile's bounds start at (384,�0), we set world_shift_ = -(384, 0) 
		float scale_;
		ImRect culling_rect_;  // Optional culling bounds in world space (empty = no culling)

		////////////////////////////////////////////////////////////////////////////////

		ImGuiNodesState state_;

		ImRect area_;
		NodeView* element_node_;
		NodesInput* element_input_;
		NodesOutput* element_output_;
        NodesConnectionPair* element_conn_;

		////////////////////////////////////////////////////////////////////////////////

		// nodes_ removed - now using nodeViewCache_ instead
		ImVector<NodeViewDesc> nodes_desc_;
        ImVector<NodesConnectionPair> nodes_connections_;
        std::unordered_map<std::pair<void*, void*>, NodesConnectionPair*, PairHash> connection_lookup_;

		////////////////////////////////////////////////////////////////////////////////
	
	public:
		bool UpdateCanvasGeometry(ImDrawList*	draw_list);
		NodeView* UpdateNodesFromCanvas();
        NodesConnectionPair* UpdateConnectionsFromCanvas();
        NodeView* CreateNodeFromDesc(NodeViewDesc* desc, ImVec2 pos);

		inline bool ConnectionMatrix(NodeView* input_node, NodeView* output_node, NodesInput* input, NodesOutput* output)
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
        inline NodesConnectionPair* findConnection(NodesInput* input, NodesOutput* output)
        {
            auto it = connection_lookup_.find({ input, output });
            return (it != connection_lookup_.end()) ? it->second : NULL;
        }

	public:
		// High-level rendering methods for different contexts
		void RenderToTile(struct Tile* tile);
		void RenderInteractive(ImVec2 windowPos, ImVec2 cameraOffset, float cameraZoom);
		void RenderMinimap(ImRect minimapArea, ImVec2 worldSize);

		// True RENDERED size of a node (varies by input/output count), from its NodeView geometry -
		// creating the view if needed. LayoutEngine::GetNodeSize uses a FIXED height, so the overlay
		// must use this to match the eventual baked node dimensions. `pos` seeds a freshly-created view.
		ImVec2 GetRenderedNodeSize(const GraphData::Node& dataNode, ImVec2 pos);

		// Build SDF char quads (title + port labels) for an animated node, positioned at its LIVE
		// world top-left `livePos`. Reuses the node's cached connector geometry, offset from its
		// baked position to livePos, so overlay text matches the baked layout exactly. Appends to
		// `out`. Used by the expand/collapse overlay to draw text on moving nodes.
		void BuildOverlayNodeText(int nodeId, ImVec2 livePos, uint32_t color,
		                          std::vector<GPUCharData>& out) const;

		// Build GPUConnectionData for every edge that touches an animated node, using LIVE endpoint
		// positions (via livePos(nodeId) -> world top-left) so edges follow the moving nodes. Mirrors
		// the tile edge-build (substitution, dummy routing) but offsets an animated node's cached
		// port positions by (livePos - bakedTopLeft). Appends to `out`. `livePos` should return the
		// baked position for non-animated endpoints.
		void BuildOverlayEdges(const std::function<ImVec2(int)>& livePos,
		                       std::vector<GPUConnectionData>& out) const;

		// Interaction helpers (called from main.cpp)
		NodeView* GetNodeAt(ImVec2 worldPos);
		int GetExpandedSubgraphAt(ImVec2 worldPos);  // Returns parent ID if clicked on subgraph boundary, -1 otherwise
		void SelectNode(NodeView* node, bool addToSelection = false);
		void ClearSelection();
		void DragSelectedNodes(ImVec2 worldDelta);

		// Translate every child of an expanded subgraph by worldDelta (drag the whole subgraph as a
		// unit). Updates both the NodeView geometry and the LayoutEngine position source-of-truth.
		void DragSubgraph(int parentId, ImVec2 worldDelta);

		// Internal rendering
		void ProcessNodes();
		void ProcessContextMenu();

		//Architectural functions
		void SetDataModel(GraphData::DataModel* DataModel)
		{
			dataModel = DataModel;
		}

		void SetLayoutengine(LayoutEngine* LayoutEngine)
		{
			layoutEngine = LayoutEngine;
		}

		// GPU rendering control
		void SetGPURenderer(GPURenderer* renderer)
		{
			gpuRenderer_ = renderer;
		}

		void SetGPURendering(bool enabled)
		{
			useGPURendering_ = enabled;
		}

		bool IsUsingGPURendering() const
		{
			return useGPURendering_ && gpuRenderer_ != nullptr;
		}

		// Cache of computed geometry values (connector positions, text metrics, bounding boxes) for all nodes
		// Using std::map (not unordered_map) to preserve insertion order for correct hit testing
		std::map<int, NodeView*> nodeViewCache_;

		// Flag to track if connection cache is valid (invalidate when DataModel connections change)
		bool connectionCacheValid_ = false;

		// nodeViewCache_/expandedParentIds_ are in sync with the DataModel + LayoutEngine. The sync walks
		// every active node (GetActiveNodes + 3 map lookups each), which is tile-invariant, so it runs
		// once per bake instead of once per tile - it was O(nodes x tiles) and dominated bake time at
		// high node/tile counts. Cleared by InvalidateNodeViews() whenever positions or topology change.
		bool nodeViewsSynced_ = false;
		std::vector<int> expandedParentIds_;   // expanded parents found during the sync (boundary boxes)

		// Force the next SyncNodeViews() to re-walk the graph. Call after anything that moves nodes or
		// changes topology (layout, drag, expand/collapse, physics readback).
		void InvalidateNodeViews() { nodeViewsSynced_ = false; }
		void SyncNodeViews();   // populate nodeViewCache_ + expandedParentIds_ (idempotent, guarded)

		// Separate validity flag for edgeRenderCache_ (the world-space edge GEOMETRY). This is finer-
		// grained than connectionCacheValid_: a node DRAG doesn't change edge topology (the connection
		// cache's cached NodeView pointers stay valid - connectors move with the node), but it DOES move
		// the resolved edge routes/endpoints, so only the geometry needs re-resolving. Rebuilding the
		// connection cache on every drag frame is what tanked drag FPS: it rebuilds a ~1M-entry std::map
		// (connection_lookup_) per frame. Invalidating just this on drag avoids that. Any change that
		// invalidates connectionCacheValid_ implies the geometry is stale too (see RenderToTile).
		bool edgeRenderCacheValid_ = false;

		// Fully-resolved edge geometry, computed ONCE per layout and reused by every tile. Building a
		// GPUConnectionData requires expand/collapse port substitution, GetEdgeRoutePoints (map lookups +
		// a vector alloc), and port-position lookups - all tile-INVARIANT (world space; the shader applies
		// the per-tile transform). Doing it per tile meant ~1M edges x ~75 tiles = tens of millions of
		// heavy iterations per bake. Now each tile just runs the cheap bbox cull over this cache.
		// Rebuilt lazily when connectionCacheValid_ is false (same trigger as BuildConnectionCache).
		//
		// Polylines are VARIABLE-LENGTH, held in one shared pool. The GPU struct must be fixed-size (it
		// mirrors a GLSL struct) but the cache needn't be, and most edges are 2-point straight lines, so an
		// inline MAX_EDGE_POINTS array would be mostly padding: 312 B vs 64 B per straight edge, which at
		// millions of edges outweighs the tiles it feeds. GPUConnectionData is materialized only in the
		// per-tile scratch buffer (tileConnScratch_), which holds one tile's edges rather than all of them.
		std::vector<ImVec2> edgePointPool_;  // all polylines, back to back; CachedEdge indexes into this
		struct CachedEdge {
			uint32_t pointOffset = 0;  // start of this edge's points in edgePointPool_
			uint32_t numPoints = 0;    // points at that offset (0 = unroutable, and no slot allocated yet)
			uint32_t color = 0;
			float    thickness = 0.0f;
			ImVec2 bbMin, bbMax;       // world-space route bbox (already padded for the GPU control-point bow)
			int    srcNodeId, dstNodeId;  // resolved (post-substitution) ids, for the per-tile animation hole-punch
			int    srcPort, dstPort;   // resolved port indices (needed to re-resolve endpoints on an incremental drag)
		};
		std::vector<CachedEdge> edgeRenderCache_;
		// Fill a fixed-size GPU struct from a cached edge, subsampling if the polyline is longer than the
		// shader's control-point array. Called per tile for the edges that tile actually draws.
		void FillGPUConnection(const CachedEdge& ce, GPUConnectionData& out) const;
		// Index: resolved node id -> indices into edgeRenderCache_ of every edge touching it. Lets a node
		// drag re-resolve ONLY that node's handful of edges instead of rebuilding all ~1M (the drag hot path).
		std::map<int, std::vector<int>> edgeIndexByNode_;
		// Per-tile upload staging buffers. Members (not locals) so their heap blocks are reused across
		// tiles: each is cleared and refilled per tile, keeping capacity from the previous one.
		// These used to be locals reserved at whole-graph size (nodeViewCache_.size() * 50 chars,
		// edgeRenderCache_.size() edges) even though one tile holds only a small fraction of the graph -
		// ~1.5 GB of malloc/memset/free per tile at 400k nodes, which dominated bake time once the tile
		// count rose. Reserve is now driven by what a tile actually emitted, so it converges after the
		// first few tiles and stops churning.
		std::vector<GPUConnectionData> tileConnScratch_;
		std::vector<GPUNodeData>       tileNodeScratch_;
		std::vector<GPUCharData>       tileCharScratch_;
		std::vector<GPUCircleData>     tileCircleScratch_;

		// SPATIAL BUCKETS: world tile coord -> the nodes / edges that touch that tile.
		//
		// Without these, every tile's bake scanned the ENTIRE graph three times (nodeViewCache_ for
		// rects, nodeViewCache_ again for text, edgeRenderCache_ for edges) and threw away ~99% of it
		// on a cull test. That is O(nodes x tiles): at 600k nodes / 195 tiles the profile showed 20.1 s
		// of RenderToTile against only 5.3 s of actual GL allocation. Bucketing once per bake makes it
		// O(nodes + tiles) - each tile now iterates only its own contents.
		//
		// Keyed by (tileX, tileY) = floor(world / TILE_SIZE), matching TileCache::GetTile()'s grid, so a
		// tile looks up its own bucket directly from its worldBounds. A node/edge spanning a seam is
		// listed in EVERY tile it overlaps (duplicated, not split) - that's what keeps seam-straddling
		// geometry drawn identically in both tiles. Values are indices/pointers into nodeViewCache_ and
		// edgeRenderCache_, so these must be rebuilt whenever either is rebuilt.
		std::map<std::pair<int,int>, std::vector<int>> nodeIdsByTile_;   // node ids (into nodeViewCache_)
		std::map<std::pair<int,int>, std::vector<int>> edgeIdxByTile_;   // indices into edgeRenderCache_
		bool spatialBucketsValid_ = false;
		void BuildNodeBuckets();  // nodeIdsByTile_ from nodeViewCache_ (call after SyncNodeViews)
		void BuildEdgeBuckets();  // edgeIdxByTile_ from edgeRenderCache_ (call after BuildEdgeRenderCache)

		// BUCKET OVERRIDES: nodes/edges whose bucket membership is stale because a DRAG moved them
		// without rebuilding the caches. A drag can't afford a full bucket rebuild per frame (that's the
		// O(nodes + edges) cost the buckets exist to pay only once), and it can't be ignored either - a
		// node dragged into a new tile isn't in that tile's bucket, so it would vanish from the bake.
		// Instead every tile draws its bucket PLUS these, and skips them inside the bucket loop so
		// nothing draws twice (node bodies are alpha 0.9, so a double-draw would visibly darken).
		// Both lists are tiny (the selected nodes) and the exact culling_rect_ test still decides what
		// actually lands, so no removal or dedup against the old tile is needed. Cleared on full rebuild.
		std::set<int>    bucketOverrideNodeIds_;
		std::vector<int> bucketOverrideEdgeIdxs_;
		// Mark these nodes (and every edge touching them) as bucket overrides. Called by the drag paths.
		void MarkBucketOverride(const std::vector<int>& movedNodeIds);
		// Tile-coord range a world rect covers, clamped to >= 0 (world coords are non-negative).
		static void TileRangeForRect(const ImVec2& mn, const ImVec2& mx,
		                             int& x0, int& y0, int& x1, int& y1);

		// Full rebuild: populates edgeRenderCache_ + edgeIndexByNode_ from the layout.
		void BuildEdgeRenderCache();
		void ResolveEdgeGeometry(CachedEdge& ce);  // recompute one edge's polyline+bbox from CURRENT positions
		// Incremental update: re-resolve just the edges touching the given (moved) nodes. Called on drag so
		// edges follow without the full-graph rebuild that tanked drag FPS. No-op if the cache isn't built.
		void RefreshEdgeGeometryForNodes(const std::vector<int>& movedNodeIds);

		// Node ids currently being animated by the physics sim (expand/collapse). These are drawn
		// LIVE by the GPU overlay from the particle SSBO, so tile baking SKIPS them (nodes, their
		// edges, circles, text) - otherwise they'd appear twice: once frozen in the tile at their
		// old position, once moving in the overlay ("ghost-doubling"). Empty when idle -> everything
		// bakes normally. Set each frame during an animation, cleared on settle/commit.
		std::set<int> animatedNodeIds_;
		void SetAnimatedNodes(const std::set<int>& ids) { animatedNodeIds_ = ids; }
		void ClearAnimatedNodes() { animatedNodeIds_.clear(); }
		bool IsAnimated(int nodeId) const { return animatedNodeIds_.count(nodeId) != 0; }

		// Retrieves cached NodeView for the given nodeID, or creates and caches it if not found
		NodeView* GetNodeView(const GraphData::Node& dataNode, ImVec2 position);

		// Builds connection cache from DataModel (avoids 2M map lookups per frame)
		void BuildConnectionCache();

		// Helper to map DataModel PortType to ImGui ConnectorType
		ImGuiNodesConnectorType MapPortTypeToConnectorType(GraphData::PortType portType);

		GraphView()
		{
			scale_ = 1.0f;
			state_ = ImGuiNodesState_Default;
			element_node_ = NULL;
			element_input_ = NULL;
			element_output_ = NULL;

			////////////////////////////////////////////////////////////////////////////////

            NodeViewDesc nd = {
				"TestTest", NodeType_Generic,
			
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

            NodeViewDesc nd2 = {
				"InputBox", NodeType_Generic,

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

            NodeViewDesc nd3 = {
				"OutputBox", NodeType_Generic,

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

		~GraphView()
		{
			for (auto& pair : nodeViewCache_) 
			{
				NodeView* node = pair.second;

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
