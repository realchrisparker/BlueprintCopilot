// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#pragma once

#include "CoreMinimal.h"

class UEdGraph;

/**
 * FBFGraphAutoLayout
 *
 * Auto-arranges the nodes of a Blueprint (K2) graph to reduce clutter, using a
 * layered (Sugiyama-style) layout:
 *   - exec flow runs left to right, one column per step
 *   - pure nodes sit one column left of the node that consumes them
 *   - node order inside each column is chosen to minimize wire crossings
 *   - nodes are aligned on their pins so exec wires come out straight
 *   - disconnected event chains are stacked vertically, isolated nodes are
 *     packed into rows underneath
 *
 * Arranges the selected nodes when two or more are selected (a selected comment
 * counts as its contents), otherwise the whole graph.  Comment boxes whose
 * contents all moved are refitted around them.  The operation is a single
 * undoable transaction.
 */
class FBFGraphAutoLayout
{
public:
	/** Maps the Auto Arrange command into every Blueprint editor's command list. */
	static void Register();
	static void Unregister();

	/** Adds the Blueprint editor toolbar button and node context menu entry. Call from a UToolMenus startup callback. */
	static void RegisterMenus();

	/** Arranges the selection in Graph's open graph editor, or the whole graph when fewer than two nodes are selected. */
	static void ArrangeGraph(UEdGraph* Graph);

	/** True for editable graphs using the K2 (Blueprint) schema. */
	static bool CanArrangeGraph(const UEdGraph* Graph);

private:
	static FDelegateHandle ExtenderHandle;
};
