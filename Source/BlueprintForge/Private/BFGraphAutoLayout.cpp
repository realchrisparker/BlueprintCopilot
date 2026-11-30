// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#include "BFGraphAutoLayout.h"
#include "BlueprintForgeCommands.h"
#include "BlueprintForgeStyle.h"

#include "BlueprintEditorModule.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "GraphEditor.h"
#include "SGraphPanel.h"
#include "SGraphNode.h"
#include "SGraphPin.h"
#include "SNodePanel.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "ScopedTransaction.h"
#include "ToolMenus.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "FBFGraphAutoLayout"

FDelegateHandle FBFGraphAutoLayout::ExtenderHandle;

namespace BFAutoLayout
{
	// Spacing, in graph units
	constexpr float ColumnGap      = 80.f;
	constexpr float RowGap         = 32.f;
	constexpr float ComponentGap   = 96.f;
	constexpr float CommentPadding = 32.f;
	constexpr float MinPackWidth   = 1200.f;

	// Fallback metrics for nodes whose widget hasn't been laid out yet
	constexpr float EstHeaderHeight = 32.f;
	constexpr float EstPinRowHeight = 24.f;
	constexpr float EstCharWidth    = 7.f;

	// Exec links dominate both column ordering and vertical alignment
	constexpr float ExecWeight = 10.f;
	constexpr float DataWeight = 1.f;

	constexpr int32 OrderingSweeps  = 12;
	constexpr int32 PlacementSweeps = 10;

	struct FPinInfo
	{
		float Y = 0.f;      // pin centre, relative to the node's top edge
		float Order = 0.f;  // rank among the node's visible pins on the same side, in [0, 1)
	};

	struct FNode
	{
		UEdGraphNode* GraphNode = nullptr;
		FVector2f Size = FVector2f::ZeroVector;
		bool bHasExec = false;
		int32 DfsIndex = INDEX_NONE;
		int32 Layer = 0;
		TArray<int32> OutEdges;
		TArray<int32> InEdges;
		FVector2f Position = FVector2f::ZeroVector;
	};

	struct FEdge
	{
		int32 From = INDEX_NONE;
		int32 To = INDEX_NONE;
		FPinInfo FromPin;
		FPinInfo ToPin;
		float Weight = DataWeight;
		bool bBackEdge = false;   // closes an exec loop; ignored for layering
	};

	struct FLayoutGraph
	{
		TArray<FNode> Nodes;
		TArray<FEdge> Edges;
		TMap<const UEdGraphNode*, int32> NodeIndex;
	};

	/** A real node, or a dummy that carries a long edge through an intermediate column. */
	struct FItem
	{
		int32 Node = INDEX_NONE;   // INDEX_NONE for a dummy
		int32 Layer = 0;
		float Height = 0.f;
		float Order = 0.f;
		float Y = 0.f;
		TArray<int32> InLinks;     // links arriving from Layer - 1
		TArray<int32> OutLinks;    // links leaving to Layer + 1
	};

	/** One segment of an edge between adjacent columns. */
	struct FLink
	{
		int32 Left = INDEX_NONE;
		int32 Right = INDEX_NONE;
		float Weight = DataWeight;
		FPinInfo LeftPin;
		FPinInfo RightPin;
	};

	static void Notify(const FText& Message, SNotificationItem::ECompletionState State)
	{
		FNotificationInfo Info(Message);
		Info.ExpireDuration = 4.f;
		if (TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
		{
			Item->SetCompletionState(State);
		}
	}

	static bool IsExecPin(const UEdGraphPin* Pin)
	{
		return Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec;
	}

	// ---- Measuring ---------------------------------------------------------

	static FVector2f EstimateNodeSize(const UEdGraphNode* Node)
	{
		int32 NumInputs = 0;
		int32 NumOutputs = 0;
		int32 LongestInput = 0;
		int32 LongestOutput = 0;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin->bHidden)
			{
				continue;
			}
			const int32 NameLength = Pin->GetDisplayName().ToString().Len();
			if (Pin->Direction == EGPD_Input)
			{
				++NumInputs;
				LongestInput = FMath::Max(LongestInput, NameLength);
			}
			else
			{
				++NumOutputs;
				LongestOutput = FMath::Max(LongestOutput, NameLength);
			}
		}

		int32 LongestTitleLine = 0;
		TArray<FString> TitleLines;
		Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString().ParseIntoArrayLines(TitleLines);
		for (const FString& Line : TitleLines)
		{
			LongestTitleLine = FMath::Max(LongestTitleLine, Line.Len());
		}

		const float Width = FMath::Max3(
			LongestTitleLine * EstCharWidth + 48.f,
			(LongestInput + LongestOutput) * EstCharWidth + 80.f,
			96.f);
		const float Height = EstHeaderHeight + FMath::Max(NumInputs, NumOutputs) * EstPinRowHeight + 8.f;
		return FVector2f(Width, Height);
	}

	static FVector2f GetNodeSize(const SGraphEditor* GraphEditor, UEdGraphNode* Node)
	{
		if (GraphEditor)
		{
			FSlateRect Rect;
			if (GraphEditor->GetBoundsForNode(Node, Rect, 0.f))
			{
				const FVector2f Size = Rect.GetSize();
				if (Size.X > 1.f && Size.Y > 1.f)
				{
					return Size;
				}
			}
		}
		return EstimateNodeSize(Node);
	}

	/** Pin centres come from the pin widgets when available so exec wires line up exactly. */
	static void MeasurePins(const SGraphPanel* Panel, UEdGraphNode* Node, float NodeHeight, TMap<const UEdGraphPin*, FPinInfo>& OutPinInfos)
	{
		TSharedPtr<SGraphNode> NodeWidget = Panel ? Panel->GetNodeWidgetFromGuid(Node->NodeGuid) : nullptr;

		for (EEdGraphPinDirection Direction : { EGPD_Input, EGPD_Output })
		{
			TArray<UEdGraphPin*> VisiblePins;
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin->Direction == Direction && !Pin->bHidden)
				{
					VisiblePins.Add(Pin);
				}
			}

			for (int32 Index = 0; Index < VisiblePins.Num(); ++Index)
			{
				UEdGraphPin* Pin = VisiblePins[Index];

				FPinInfo Info;
				Info.Order = static_cast<float>(Index) / VisiblePins.Num();
				Info.Y = FMath::Min(EstHeaderHeight + (Index + 0.5f) * EstPinRowHeight, NodeHeight);

				if (NodeWidget.IsValid())
				{
					if (TSharedPtr<SGraphPin> PinWidget = NodeWidget->FindWidgetForPin(Pin))
					{
						// The cached offset is only refreshed while the pin is on screen; reject obviously stale values
						const FVector2f Offset = PinWidget->GetNodeOffset();
						const FVector2f PinSize = PinWidget->GetDesiredSize();
						const float PinY = Offset.Y + PinSize.Y * 0.5f;
						if (PinY > 0.f && PinY < NodeHeight)
						{
							Info.Y = PinY;
						}
					}
				}

				OutPinInfos.Add(Pin, Info);
			}
		}
	}

	static void BuildLayoutGraph(const TArray<UEdGraphNode*>& GraphNodes, const SGraphEditor* GraphEditor, FLayoutGraph& G)
	{
		const SGraphPanel* Panel = GraphEditor ? GraphEditor->GetGraphPanel() : nullptr;

		TMap<const UEdGraphPin*, FPinInfo> PinInfos;
		for (UEdGraphNode* GraphNode : GraphNodes)
		{
			FNode& Node = G.Nodes.AddDefaulted_GetRef();
			Node.GraphNode = GraphNode;
			Node.Size = GetNodeSize(GraphEditor, GraphNode);
			Node.bHasExec = GraphNode->Pins.ContainsByPredicate([](const UEdGraphPin* Pin) { return IsExecPin(Pin); });
			G.NodeIndex.Add(GraphNode, G.Nodes.Num() - 1);

			MeasurePins(Panel, GraphNode, Node.Size.Y, PinInfos);
		}

		for (int32 From = 0; From < G.Nodes.Num(); ++From)
		{
			for (const UEdGraphPin* Pin : G.Nodes[From].GraphNode->Pins)
			{
				if (Pin->Direction != EGPD_Output)
				{
					continue;
				}
				for (const UEdGraphPin* Linked : Pin->LinkedTo)
				{
					const int32* To = Linked ? G.NodeIndex.Find(Linked->GetOwningNode()) : nullptr;
					if (!To || *To == From)
					{
						continue;
					}

					FEdge& Edge = G.Edges.AddDefaulted_GetRef();
					Edge.From = From;
					Edge.To = *To;
					Edge.FromPin = PinInfos.FindRef(Pin);
					Edge.ToPin = PinInfos.FindRef(Linked);
					Edge.Weight = IsExecPin(Pin) ? ExecWeight : DataWeight;

					const int32 EdgeIndex = G.Edges.Num() - 1;
					G.Nodes[From].OutEdges.Add(EdgeIndex);
					G.Nodes[*To].InEdges.Add(EdgeIndex);
				}
			}
		}

		// Walk outputs top to bottom so Branch True / Sequence Then 0 come first
		for (FNode& Node : G.Nodes)
		{
			Node.OutEdges.StableSort([&G](int32 A, int32 B) { return G.Edges[A].FromPin.Order < G.Edges[B].FromPin.Order; });
		}
	}

	// ---- Layering ----------------------------------------------------------

	static bool IsAboveOrLeftOf(const UEdGraphNode* A, const UEdGraphNode* B)
	{
		return A->NodePosY != B->NodePosY ? A->NodePosY < B->NodePosY : A->NodePosX < B->NodePosX;
	}

	/** Depth-first from the sources (in their current on-screen order); edges back onto the stack close loops. */
	static void MarkBackEdges(FLayoutGraph& G)
	{
		TArray<int32> StartOrder;
		for (int32 Index = 0; Index < G.Nodes.Num(); ++Index)
		{
			StartOrder.Add(Index);
		}
		StartOrder.StableSort([&G](int32 A, int32 B)
		{
			const bool bSourceA = G.Nodes[A].InEdges.IsEmpty();
			const bool bSourceB = G.Nodes[B].InEdges.IsEmpty();
			if (bSourceA != bSourceB)
			{
				return bSourceA;
			}
			return IsAboveOrLeftOf(G.Nodes[A].GraphNode, G.Nodes[B].GraphNode);
		});

		enum class EVisit : uint8 { New, OnStack, Done };
		TArray<EVisit> State;
		State.Init(EVisit::New, G.Nodes.Num());

		int32 Counter = 0;
		TArray<TPair<int32, int32>> Stack;   // node, next out-edge to explore
		for (int32 Root : StartOrder)
		{
			if (State[Root] != EVisit::New)
			{
				continue;
			}
			State[Root] = EVisit::OnStack;
			G.Nodes[Root].DfsIndex = Counter++;
			Stack.Push({ Root, 0 });

			while (!Stack.IsEmpty())
			{
				const int32 Current = Stack.Last().Key;
				const int32 Cursor = Stack.Last().Value++;
				if (!G.Nodes[Current].OutEdges.IsValidIndex(Cursor))
				{
					State[Current] = EVisit::Done;
					Stack.Pop();
					continue;
				}

				FEdge& Edge = G.Edges[G.Nodes[Current].OutEdges[Cursor]];
				if (State[Edge.To] == EVisit::OnStack)
				{
					Edge.bBackEdge = true;
				}
				else if (State[Edge.To] == EVisit::New)
				{
					State[Edge.To] = EVisit::OnStack;
					G.Nodes[Edge.To].DfsIndex = Counter++;
					Stack.Push({ Edge.To, 0 });
				}
			}
		}
	}

	/** Longest-path layering, then pure nodes are pulled right to sit just before their first consumer. */
	static void AssignLayers(FLayoutGraph& G)
	{
		TArray<int32> InDegree;
		InDegree.Init(0, G.Nodes.Num());
		for (const FEdge& Edge : G.Edges)
		{
			if (!Edge.bBackEdge)
			{
				++InDegree[Edge.To];
			}
		}

		TArray<int32> TopoOrder;
		for (int32 Index = 0; Index < G.Nodes.Num(); ++Index)
		{
			if (InDegree[Index] == 0)
			{
				TopoOrder.Add(Index);
			}
		}
		for (int32 Head = 0; Head < TopoOrder.Num(); ++Head)
		{
			const FNode& Node = G.Nodes[TopoOrder[Head]];
			for (int32 EdgeIndex : Node.OutEdges)
			{
				const FEdge& Edge = G.Edges[EdgeIndex];
				if (Edge.bBackEdge)
				{
					continue;
				}
				G.Nodes[Edge.To].Layer = FMath::Max(G.Nodes[Edge.To].Layer, Node.Layer + 1);
				if (--InDegree[Edge.To] == 0)
				{
					TopoOrder.Add(Edge.To);
				}
			}
		}

		for (int32 Position = TopoOrder.Num() - 1; Position >= 0; --Position)
		{
			FNode& Node = G.Nodes[TopoOrder[Position]];
			if (Node.bHasExec)
			{
				continue;
			}
			int32 FirstConsumer = MAX_int32;
			for (int32 EdgeIndex : Node.OutEdges)
			{
				if (!G.Edges[EdgeIndex].bBackEdge)
				{
					FirstConsumer = FMath::Min(FirstConsumer, G.Nodes[G.Edges[EdgeIndex].To].Layer);
				}
			}
			if (FirstConsumer != MAX_int32)
			{
				Node.Layer = FirstConsumer - 1;
			}
		}
	}

	/** Weakly connected components, ordered by where they currently sit in the graph. */
	static TArray<TArray<int32>> FindComponents(const FLayoutGraph& G)
	{
		TArray<int32> ComponentOf;
		ComponentOf.Init(INDEX_NONE, G.Nodes.Num());

		TArray<TArray<int32>> Components;
		for (int32 Seed = 0; Seed < G.Nodes.Num(); ++Seed)
		{
			if (ComponentOf[Seed] != INDEX_NONE)
			{
				continue;
			}
			const int32 ComponentIndex = Components.Num();
			TArray<int32>& Component = Components.AddDefaulted_GetRef();
			ComponentOf[Seed] = ComponentIndex;
			Component.Add(Seed);
			for (int32 Head = 0; Head < Component.Num(); ++Head)
			{
				const FNode& Node = G.Nodes[Component[Head]];
				auto Visit = [&](int32 Other)
				{
					if (ComponentOf[Other] == INDEX_NONE)
					{
						ComponentOf[Other] = ComponentIndex;
						Component.Add(Other);
					}
				};
				for (int32 EdgeIndex : Node.OutEdges) { Visit(G.Edges[EdgeIndex].To); }
				for (int32 EdgeIndex : Node.InEdges)  { Visit(G.Edges[EdgeIndex].From); }
			}
		}

		auto TopLeftNode = [&G](const TArray<int32>& Component)
		{
			const UEdGraphNode* Best = G.Nodes[Component[0]].GraphNode;
			for (int32 Index : Component)
			{
				if (IsAboveOrLeftOf(G.Nodes[Index].GraphNode, Best))
				{
					Best = G.Nodes[Index].GraphNode;
				}
			}
			return Best;
		};
		Components.StableSort([&](const TArray<int32>& A, const TArray<int32>& B) { return IsAboveOrLeftOf(TopLeftNode(A), TopLeftNode(B)); });
		return Components;
	}

	// ---- Ordering within columns -------------------------------------------

	static float CountCrossings(const TArray<FItem>& Items, const TArray<FLink>& Links, const TArray<int32>& LeftColumn)
	{
		struct FSegment { float Left; float Right; float Weight; };
		TArray<FSegment> Segments;
		for (int32 ItemIndex : LeftColumn)
		{
			for (int32 LinkIndex : Items[ItemIndex].OutLinks)
			{
				const FLink& Link = Links[LinkIndex];
				Segments.Add({ Items[Link.Left].Order + Link.LeftPin.Order, Items[Link.Right].Order + Link.RightPin.Order, Link.Weight });
			}
		}

		float Crossings = 0.f;
		for (int32 A = 0; A < Segments.Num(); ++A)
		{
			for (int32 B = A + 1; B < Segments.Num(); ++B)
			{
				if ((Segments[A].Left - Segments[B].Left) * (Segments[A].Right - Segments[B].Right) < 0.f)
				{
					Crossings += Segments[A].Weight * Segments[B].Weight;
				}
			}
		}
		return Crossings;
	}

	/** Barycenter sweeps, alternating left-to-right and right-to-left; keeps the ordering with the fewest weighted crossings. */
	static void OrderColumns(TArray<FItem>& Items, const TArray<FLink>& Links, TArray<TArray<int32>>& Columns)
	{
		auto TotalCrossings = [&]()
		{
			float Total = 0.f;
			for (int32 Column = 0; Column + 1 < Columns.Num(); ++Column)
			{
				Total += CountCrossings(Items, Links, Columns[Column]);
			}
			return Total;
		};

		auto SortColumn = [&](TArray<int32>& Column, bool bFromLeft)
		{
			TArray<TPair<float, int32>> Keys;
			for (int32 ItemIndex : Column)
			{
				const FItem& Item = Items[ItemIndex];
				float WeightedSum = 0.f;
				float TotalWeight = 0.f;
				for (int32 LinkIndex : bFromLeft ? Item.InLinks : Item.OutLinks)
				{
					const FLink& Link = Links[LinkIndex];
					const float Neighbour = bFromLeft
						? Items[Link.Left].Order + Link.LeftPin.Order
						: Items[Link.Right].Order + Link.RightPin.Order;
					WeightedSum += Link.Weight * Neighbour;
					TotalWeight += Link.Weight;
				}
				Keys.Add({ TotalWeight > 0.f ? WeightedSum / TotalWeight : Item.Order, ItemIndex });
			}
			Keys.StableSort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
			for (int32 Position = 0; Position < Keys.Num(); ++Position)
			{
				Column[Position] = Keys[Position].Value;
				Items[Column[Position]].Order = static_cast<float>(Position);
			}
		};

		TArray<TArray<int32>> BestColumns = Columns;
		float BestCrossings = TotalCrossings();

		for (int32 Sweep = 0; Sweep < OrderingSweeps && BestCrossings > 0.f; ++Sweep)
		{
			if (Sweep % 2 == 0)
			{
				for (int32 Column = 1; Column < Columns.Num(); ++Column)
				{
					SortColumn(Columns[Column], true);
				}
			}
			else
			{
				for (int32 Column = Columns.Num() - 2; Column >= 0; --Column)
				{
					SortColumn(Columns[Column], false);
				}
			}

			const float Crossings = TotalCrossings();
			if (Crossings < BestCrossings)
			{
				BestCrossings = Crossings;
				BestColumns = Columns;
			}
		}

		Columns = MoveTemp(BestColumns);
		for (const TArray<int32>& Column : Columns)
		{
			for (int32 Position = 0; Position < Column.Num(); ++Position)
			{
				Items[Column[Position]].Order = static_cast<float>(Position);
			}
		}
	}

	// ---- Vertical placement ------------------------------------------------

	/**
	 * Places a column's items as close to their desired Y as possible while keeping
	 * their order and RowGap spacing: overlapping items merge into blocks that sit at
	 * the weighted mean of their members' targets.
	 */
	static void ResolveOverlaps(const TArray<int32>& Column, const TArray<float>& Desired, const TArray<float>& Weights, TArray<FItem>& Items)
	{
		struct FBlock { int32 First; int32 Last; float SumWeightedY; float SumWeight; float Height; float Y; };
		TArray<FBlock> Blocks;
		TArray<float> OffsetInBlock;
		OffsetInBlock.Init(0.f, Column.Num());

		for (int32 Index = 0; Index < Column.Num(); ++Index)
		{
			Blocks.Add({ Index, Index, Weights[Index] * Desired[Index], Weights[Index], Items[Column[Index]].Height, Desired[Index] });

			while (Blocks.Num() >= 2)
			{
				FBlock& Prev = Blocks[Blocks.Num() - 2];
				const FBlock& Cur = Blocks.Last();
				const float Shift = Prev.Height + RowGap;
				if (Prev.Y + Shift <= Cur.Y)
				{
					break;
				}
				for (int32 Member = Cur.First; Member <= Cur.Last; ++Member)
				{
					OffsetInBlock[Member] += Shift;
				}
				Prev.SumWeightedY += Cur.SumWeightedY - Cur.SumWeight * Shift;
				Prev.SumWeight += Cur.SumWeight;
				Prev.Height = Shift + Cur.Height;
				Prev.Last = Cur.Last;
				Prev.Y = Prev.SumWeightedY / Prev.SumWeight;
				Blocks.Pop();
			}
		}

		for (const FBlock& Block : Blocks)
		{
			for (int32 Member = Block.First; Member <= Block.Last; ++Member)
			{
				Items[Column[Member]].Y = Block.Y + OffsetInBlock[Member];
			}
		}
	}

	/** Each item is pulled toward the Y that straightens its links (pin to pin), exec links weighted heaviest. */
	static void PlaceColumns(TArray<FItem>& Items, const TArray<FLink>& Links, const TArray<TArray<int32>>& Columns)
	{
		for (const TArray<int32>& Column : Columns)
		{
			float Y = 0.f;
			for (int32 ItemIndex : Column)
			{
				Items[ItemIndex].Y = Y;
				Y += Items[ItemIndex].Height + RowGap;
			}
		}

		for (int32 Sweep = 0; Sweep < PlacementSweeps; ++Sweep)
		{
			for (int32 Step = 0; Step < Columns.Num(); ++Step)
			{
				const TArray<int32>& Column = Columns[Sweep % 2 == 0 ? Step : Columns.Num() - 1 - Step];

				TArray<float> Desired;
				TArray<float> Weights;
				for (int32 ItemIndex : Column)
				{
					const FItem& Item = Items[ItemIndex];
					float WeightedSum = 0.f;
					float TotalWeight = 0.f;
					for (int32 LinkIndex : Item.InLinks)
					{
						const FLink& Link = Links[LinkIndex];
						WeightedSum += Link.Weight * (Items[Link.Left].Y + Link.LeftPin.Y - Link.RightPin.Y);
						TotalWeight += Link.Weight;
					}
					for (int32 LinkIndex : Item.OutLinks)
					{
						const FLink& Link = Links[LinkIndex];
						WeightedSum += Link.Weight * (Items[Link.Right].Y + Link.RightPin.Y - Link.LeftPin.Y);
						TotalWeight += Link.Weight;
					}

					// Unlinked items hold their place but give way easily
					Desired.Add(TotalWeight > 0.f ? WeightedSum / TotalWeight : Item.Y);
					Weights.Add(TotalWeight > 0.f ? TotalWeight : 0.01f);
				}

				ResolveOverlaps(Column, Desired, Weights, Items);
			}
		}
	}

	// ---- Component layout --------------------------------------------------

	/** Lays out one connected component; writes node positions relative to its top-left and returns its size. */
	static FVector2f LayoutComponent(FLayoutGraph& G, const TArray<int32>& Component)
	{
		int32 MinLayer = MAX_int32;
		int32 MaxLayer = MIN_int32;
		for (int32 NodeIndex : Component)
		{
			MinLayer = FMath::Min(MinLayer, G.Nodes[NodeIndex].Layer);
			MaxLayer = FMath::Max(MaxLayer, G.Nodes[NodeIndex].Layer);
		}
		const int32 NumLayers = MaxLayer - MinLayer + 1;

		// Real items, then dummies for every edge spanning more than one column
		TArray<FItem> Items;
		TArray<FLink> Links;
		TMap<int32, int32> ItemOfNode;
		for (int32 NodeIndex : Component)
		{
			FNode& Node = G.Nodes[NodeIndex];
			Node.Layer -= MinLayer;

			FItem& Item = Items.AddDefaulted_GetRef();
			Item.Node = NodeIndex;
			Item.Layer = Node.Layer;
			Item.Height = Node.Size.Y;
			Item.Order = static_cast<float>(Node.DfsIndex);
			ItemOfNode.Add(NodeIndex, Items.Num() - 1);
		}

		auto AddLink = [&](int32 Left, int32 Right, float Weight, const FPinInfo& LeftPin, const FPinInfo& RightPin)
		{
			Links.Add({ Left, Right, Weight, LeftPin, RightPin });
			Items[Left].OutLinks.Add(Links.Num() - 1);
			Items[Right].InLinks.Add(Links.Num() - 1);
		};

		for (int32 NodeIndex : Component)
		{
			for (int32 EdgeIndex : G.Nodes[NodeIndex].OutEdges)
			{
				const FEdge& Edge = G.Edges[EdgeIndex];
				if (Edge.bBackEdge)
				{
					continue;
				}

				int32 Previous = ItemOfNode[Edge.From];
				FPinInfo PreviousPin = Edge.FromPin;
				for (int32 Layer = G.Nodes[Edge.From].Layer + 1; Layer < G.Nodes[Edge.To].Layer; ++Layer)
				{
					FItem& Dummy = Items.AddDefaulted_GetRef();
					Dummy.Layer = Layer;
					Dummy.Order = G.Nodes[Edge.From].DfsIndex + 0.5f;
					const int32 DummyIndex = Items.Num() - 1;

					AddLink(Previous, DummyIndex, Edge.Weight, PreviousPin, FPinInfo());
					Previous = DummyIndex;
					PreviousPin = FPinInfo();
				}
				AddLink(Previous, ItemOfNode[Edge.To], Edge.Weight, PreviousPin, Edge.ToPin);
			}
		}

		// Initial order follows the depth-first walk, which already respects output pin order
		TArray<TArray<int32>> Columns;
		Columns.SetNum(NumLayers);
		for (int32 ItemIndex = 0; ItemIndex < Items.Num(); ++ItemIndex)
		{
			Columns[Items[ItemIndex].Layer].Add(ItemIndex);
		}
		for (TArray<int32>& Column : Columns)
		{
			Column.StableSort([&Items](int32 A, int32 B) { return Items[A].Order < Items[B].Order; });
			for (int32 Position = 0; Position < Column.Num(); ++Position)
			{
				Items[Column[Position]].Order = static_cast<float>(Position);
			}
		}

		OrderColumns(Items, Links, Columns);
		PlaceColumns(Items, Links, Columns);

		// Columns are as wide as their widest node; exec nodes sit on the column's left edge,
		// pure nodes on its right edge so they hug the node they feed
		TArray<float> ColumnWidth;
		ColumnWidth.Init(0.f, NumLayers);
		for (int32 NodeIndex : Component)
		{
			ColumnWidth[G.Nodes[NodeIndex].Layer] = FMath::Max(ColumnWidth[G.Nodes[NodeIndex].Layer], G.Nodes[NodeIndex].Size.X);
		}
		TArray<float> ColumnX;
		ColumnX.Init(0.f, NumLayers);
		for (int32 Layer = 1; Layer < NumLayers; ++Layer)
		{
			ColumnX[Layer] = ColumnX[Layer - 1] + ColumnWidth[Layer - 1] + ColumnGap;
		}

		float MinY = MAX_flt;
		float MaxY = -MAX_flt;
		for (const FItem& Item : Items)
		{
			if (Item.Node != INDEX_NONE)
			{
				MinY = FMath::Min(MinY, Item.Y);
				MaxY = FMath::Max(MaxY, Item.Y + Item.Height);
			}
		}

		for (const FItem& Item : Items)
		{
			if (Item.Node == INDEX_NONE)
			{
				continue;
			}
			FNode& Node = G.Nodes[Item.Node];
			Node.Position.X = Node.bHasExec ? ColumnX[Node.Layer] : ColumnX[Node.Layer] + ColumnWidth[Node.Layer] - Node.Size.X;
			Node.Position.Y = Item.Y - MinY;
		}

		return FVector2f(ColumnX.Last() + ColumnWidth.Last(), MaxY - MinY);
	}

	/** Stacks connected components top to bottom, then packs isolated nodes into rows underneath. */
	static void LayoutAll(FLayoutGraph& G)
	{
		FVector2f Origin(MAX_flt, MAX_flt);
		for (const FNode& Node : G.Nodes)
		{
			Origin.X = FMath::Min(Origin.X, static_cast<float>(Node.GraphNode->NodePosX));
			Origin.Y = FMath::Min(Origin.Y, static_cast<float>(Node.GraphNode->NodePosY));
		}

		MarkBackEdges(G);
		AssignLayers(G);

		float CursorY = Origin.Y;
		float WidestComponent = 0.f;
		TArray<int32> Isolated;
		for (const TArray<int32>& Component : FindComponents(G))
		{
			if (Component.Num() == 1)
			{
				Isolated.Add(Component[0]);
				continue;
			}

			const FVector2f Size = LayoutComponent(G, Component);
			for (int32 NodeIndex : Component)
			{
				G.Nodes[NodeIndex].Position += FVector2f(Origin.X, CursorY);
			}
			CursorY += Size.Y + ComponentGap;
			WidestComponent = FMath::Max(WidestComponent, Size.X);
		}

		const float PackWidth = FMath::Max(WidestComponent, MinPackWidth);
		float CursorX = Origin.X;
		float RowHeight = 0.f;
		for (int32 NodeIndex : Isolated)
		{
			FNode& Node = G.Nodes[NodeIndex];
			if (CursorX > Origin.X && CursorX + Node.Size.X > Origin.X + PackWidth)
			{
				CursorX = Origin.X;
				CursorY += RowHeight + RowGap;
				RowHeight = 0.f;
			}
			Node.Position = FVector2f(CursorX, CursorY);
			CursorX += Node.Size.X + ColumnGap;
			RowHeight = FMath::Max(RowHeight, Node.Size.Y);
		}
	}

	// ---- Editor glue -------------------------------------------------------

	static UEdGraph* GetFocusedGraph(const UBlueprint* Blueprint)
	{
		if (!Blueprint)
		{
			return nullptr;
		}
		TSharedPtr<IBlueprintEditor> BlueprintEditor = FKismetEditorUtilities::GetIBlueprintEditorForObject(Blueprint, false);
		return BlueprintEditor.IsValid() ? BlueprintEditor->GetFocusedGraph() : nullptr;
	}

	/** Called for every Blueprint editor as it opens; binds the command (and its shortcut) to that editor's command list. */
	static TSharedRef<FExtender> MapBlueprintEditorCommands(const TSharedRef<FUICommandList> CommandList, const TArray<UObject*> EditingObjects)
	{
		const TSharedPtr<FUICommandInfo>& Command = FBlueprintForgeCommands::Get().AutoArrangeNodes;
		UBlueprint* Blueprint = EditingObjects.Num() > 0 ? Cast<UBlueprint>(EditingObjects[0]) : nullptr;
		if (Blueprint && !CommandList->IsActionMapped(Command))
		{
			TWeakObjectPtr<UBlueprint> WeakBlueprint(Blueprint);
			CommandList->MapAction(
				Command,
				FExecuteAction::CreateLambda([WeakBlueprint]() { FBFGraphAutoLayout::ArrangeGraph(GetFocusedGraph(WeakBlueprint.Get())); }),
				FCanExecuteAction::CreateLambda([WeakBlueprint]() { return FBFGraphAutoLayout::CanArrangeGraph(GetFocusedGraph(WeakBlueprint.Get())); }));
		}
		return MakeShared<FExtender>();
	}
}

void FBFGraphAutoLayout::Register()
{
	FBlueprintEditorModule& BlueprintEditorModule = FModuleManager::LoadModuleChecked<FBlueprintEditorModule>("Kismet");
	FAssetEditorExtender Extender = FAssetEditorExtender::CreateStatic(&BFAutoLayout::MapBlueprintEditorCommands);
	ExtenderHandle = Extender.GetHandle();
	BlueprintEditorModule.GetMenuExtensibilityManager()->GetExtenderDelegates().Add(Extender);
}

void FBFGraphAutoLayout::Unregister()
{
	if (FBlueprintEditorModule* BlueprintEditorModule = FModuleManager::GetModulePtr<FBlueprintEditorModule>("Kismet"))
	{
		BlueprintEditorModule->GetMenuExtensibilityManager()->GetExtenderDelegates().RemoveAll(
			[](const FAssetEditorExtender& Delegate) { return Delegate.GetHandle() == ExtenderHandle; });
	}
	ExtenderHandle.Reset();
}

void FBFGraphAutoLayout::RegisterMenus()
{
	{
		UToolMenu* Toolbar = UToolMenus::Get()->ExtendMenu("AssetEditor.BlueprintEditor.ToolBar");
		FToolMenuSection& Section = Toolbar->FindOrAddSection("BlueprintForge");
		Section.AddEntry(FToolMenuEntry::InitToolBarButton(FBlueprintForgeCommands::Get().AutoArrangeNodes));
	}

	{
		// Every node context menu chains back to UEdGraphSchema's menu, so extend that and filter to K2 graphs
		UToolMenu* NodeMenu = UToolMenus::Get()->ExtendMenu(UEdGraphSchema::GetContextMenuName(UEdGraphSchema::StaticClass()));
		FToolMenuSection& Section = NodeMenu->FindOrAddSection("BlueprintForge", LOCTEXT("BlueprintForgeSection", "Blueprint Forge"));
		Section.AddDynamicEntry("AutoArrangeNodes", FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
		{
			const UGraphNodeContextMenuContext* Context = InSection.FindContext<UGraphNodeContextMenuContext>();
			if (!Context || !Context->Node || !CanArrangeGraph(Context->Graph))
			{
				return;
			}

			TWeakObjectPtr<UEdGraph> WeakGraph(const_cast<UEdGraph*>(ToRawPtr(Context->Graph)));
			InSection.AddMenuEntry(
				"AutoArrangeNodes",
				LOCTEXT("AutoArrangeMenuLabel", "Auto Arrange Nodes"),
				LOCTEXT("AutoArrangeMenuTooltip", "Arranges the selected nodes (or the whole graph when fewer than two are selected) to reduce clutter"),
				FSlateIcon(FBlueprintForgeStyle::GetStyleSetName(), "BlueprintForge.AutoArrangeNodes"),
				FUIAction(FExecuteAction::CreateLambda([WeakGraph]() { ArrangeGraph(WeakGraph.Get()); })));
		}));
	}
}

bool FBFGraphAutoLayout::CanArrangeGraph(const UEdGraph* Graph)
{
	return Graph && Graph->bEditable && Graph->GetSchema() && Graph->GetSchema()->IsA<UEdGraphSchema_K2>();
}

void FBFGraphAutoLayout::ArrangeGraph(UEdGraph* Graph)
{
	using namespace BFAutoLayout;

	if (!CanArrangeGraph(Graph))
	{
		return;
	}

	const TSharedPtr<SGraphEditor> GraphEditor = SGraphEditor::FindGraphEditorForGraph(Graph);

	// ---- 1. Choose the nodes: the selection (a comment counts as its contents) or the whole graph

	TSet<UEdGraphNode*> Selected;
	if (GraphEditor.IsValid())
	{
		for (UObject* Object : GraphEditor->GetSelectedNodes())
		{
			if (UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Object))
			{
				for (UObject* Inner : Comment->GetNodesUnderComment())
				{
					UEdGraphNode* InnerNode = Cast<UEdGraphNode>(Inner);
					if (InnerNode && !InnerNode->IsA<UEdGraphNode_Comment>())
					{
						Selected.Add(InnerNode);
					}
				}
			}
			else if (UEdGraphNode* Node = Cast<UEdGraphNode>(Object))
			{
				Selected.Add(Node);
			}
		}
	}

	const bool bSelectionOnly = Selected.Num() >= 2;
	TArray<UEdGraphNode*> NodesToArrange;
	TArray<UEdGraphNode_Comment*> Comments;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node))
		{
			Comments.Add(Comment);
		}
		else if (Node && (!bSelectionOnly || Selected.Contains(Node)))
		{
			NodesToArrange.Add(Node);
		}
	}

	if (NodesToArrange.Num() < 2)
	{
		Notify(LOCTEXT("NothingToArrange", "Auto Arrange: nothing to arrange"), SNotificationItem::CS_None);
		return;
	}

	// ---- 2. Lay out

	FLayoutGraph G;
	BuildLayoutGraph(NodesToArrange, GraphEditor.Get(), G);
	LayoutAll(G);

	// ---- 3. Refit comments whose contents all moved, unless the new box would swallow other nodes

	struct FCommentFit { UEdGraphNode_Comment* Comment; FBox2f Box; };
	TArray<FCommentFit> CommentFits;
	int32 CommentsLeftInPlace = 0;
	for (UEdGraphNode_Comment* Comment : Comments)
	{
		TSet<int32> Members;
		bool bAllMembersMoved = true;
		for (UObject* Inner : Comment->GetNodesUnderComment())
		{
			UEdGraphNode* InnerNode = Cast<UEdGraphNode>(Inner);
			if (!InnerNode || InnerNode->IsA<UEdGraphNode_Comment>())
			{
				continue;
			}
			if (const int32* Index = G.NodeIndex.Find(InnerNode))
			{
				Members.Add(*Index);
			}
			else
			{
				bAllMembersMoved = false;
			}
		}
		if (Members.IsEmpty() || !bAllMembersMoved)
		{
			continue;
		}

		FBox2f Box(ForceInit);
		for (int32 Index : Members)
		{
			Box += G.Nodes[Index].Position;
			Box += G.Nodes[Index].Position + G.Nodes[Index].Size;
		}
		Box.Min -= FVector2f(CommentPadding, CommentPadding + Comment->GetFontSize() + 16.f);
		Box.Max += FVector2f(CommentPadding, CommentPadding);

		bool bOverlapsOtherNodes = false;
		for (int32 Index = 0; Index < G.Nodes.Num() && !bOverlapsOtherNodes; ++Index)
		{
			const FNode& Node = G.Nodes[Index];
			bOverlapsOtherNodes = !Members.Contains(Index) && Box.Intersect(FBox2f(Node.Position, Node.Position + Node.Size));
		}

		if (bOverlapsOtherNodes)
		{
			++CommentsLeftInPlace;
		}
		else
		{
			CommentFits.Add({ Comment, Box });
		}
	}

	// ---- 4. Apply as one undoable step

	{
		const FScopedTransaction Transaction(LOCTEXT("AutoArrangeNodes", "Auto Arrange Nodes"));
		const float SnapGrid = static_cast<float>(SNodePanel::GetSnapGridSize());

		// Only X is snapped: snapping Y independently would undo the pin alignment
		for (const FNode& Node : G.Nodes)
		{
			Node.GraphNode->Modify();
			Node.GraphNode->NodePosX = FMath::RoundToInt(FMath::GridSnap(Node.Position.X, SnapGrid));
			Node.GraphNode->NodePosY = FMath::RoundToInt(Node.Position.Y);
		}

		for (const FCommentFit& Fit : CommentFits)
		{
			Fit.Comment->Modify();
			Fit.Comment->NodePosX = FMath::RoundToInt(Fit.Box.Min.X);
			Fit.Comment->NodePosY = FMath::RoundToInt(Fit.Box.Min.Y);
			Fit.Comment->NodeWidth = FMath::RoundToInt(Fit.Box.GetSize().X);
			Fit.Comment->NodeHeight = FMath::RoundToInt(Fit.Box.GetSize().Y);
		}
	}

	Graph->NotifyGraphChanged();

	// ---- 5. Report

	FText Message = FText::Format(LOCTEXT("ArrangedNodes", "Auto Arrange: arranged {0} nodes"), FText::AsNumber(G.Nodes.Num()));
	if (CommentsLeftInPlace > 0)
	{
		Message = FText::Format(LOCTEXT("ArrangedNodesWithComments", "{0} ({1} comment box(es) left in place because their contents were split up)"),
			Message, FText::AsNumber(CommentsLeftInPlace));
	}
	Notify(Message, SNotificationItem::CS_Success);
}

#undef LOCTEXT_NAMESPACE
