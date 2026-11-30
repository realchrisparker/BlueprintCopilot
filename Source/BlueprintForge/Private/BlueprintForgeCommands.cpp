// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#include "BlueprintForgeCommands.h"

#define LOCTEXT_NAMESPACE "FBlueprintForgeModule"

void FBlueprintForgeCommands::RegisterCommands()
{
	UI_COMMAND(PluginAction, "Create Blueprint From Selected", "Consolidates selected Static Mesh Actors into a new Blueprint asset", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(OptimizedPluginAction, "Create Blueprint From Selected Optimized", "Consolidates selected Static Mesh Actors into a Blueprint, using HISM components for meshes used more than twice", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(AutoArrangeNodes, "Auto Arrange", "Arranges the selected nodes (or the whole graph when fewer than two are selected) to reduce clutter", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Shift, EKeys::Q));
}

#undef LOCTEXT_NAMESPACE
