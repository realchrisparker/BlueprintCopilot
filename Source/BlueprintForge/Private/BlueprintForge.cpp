// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#include "BlueprintForge.h"
#include "BlueprintForgeStyle.h"
#include "BlueprintForgeCommands.h"
#include "BFStaticMeshConsolidator.h"
#include "BFHISMConsolidator.h"
#include "BFControlRigExtension.h"
#include "BFGraphAutoLayout.h"
#include "Misc/MessageDialog.h"
#include "ToolMenus.h"

// Auto Control Rig (Skeleton right-click menu) is not finished: its IK distorts the character. It is left out of releases until it
// works; set this to 1 to show the menu entry while working on it.
#ifndef BF_WITH_AUTO_CONTROL_RIG
#define BF_WITH_AUTO_CONTROL_RIG 0
#endif

static const FName BlueprintForgeTabName("BlueprintForge");

#define LOCTEXT_NAMESPACE "FBlueprintForgeModule"

void FBlueprintForgeModule::StartupModule()
{
	// This code will execute after your module is loaded into memory; the exact timing is specified in the .uplugin file per-module

	FBlueprintForgeStyle::Initialize();
	FBlueprintForgeStyle::ReloadTextures();

	FBlueprintForgeCommands::Register();

	PluginCommands = MakeShareable(new FUICommandList);

	PluginCommands->MapAction(
		FBlueprintForgeCommands::Get().PluginAction,
		FExecuteAction::CreateStatic(&FBFStaticMeshConsolidator::Execute),
		FCanExecuteAction::CreateStatic(&FBFStaticMeshConsolidator::CanExecute));

	PluginCommands->MapAction(
		FBlueprintForgeCommands::Get().OptimizedPluginAction,
		FExecuteAction::CreateStatic(&FBFHISMConsolidator::Execute),
		FCanExecuteAction::CreateStatic(&FBFHISMConsolidator::CanExecute));

	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FBlueprintForgeModule::RegisterMenus));

#if BF_WITH_AUTO_CONTROL_RIG
	FBFControlRigExtension::Register();
#endif

	FBFGraphAutoLayout::Register();
}

void FBlueprintForgeModule::ShutdownModule()
{
	// This function may be called during shutdown to clean up your module.  For modules that support dynamic reloading,
	// we call this function before unloading the module.

	UToolMenus::UnRegisterStartupCallback(this);

	UToolMenus::UnregisterOwner(this);

	FBlueprintForgeStyle::Shutdown();

	FBlueprintForgeCommands::Unregister();

	FBFControlRigExtension::Unregister();

	FBFGraphAutoLayout::Unregister();
}

void FBlueprintForgeModule::RegisterMenus()
{
	// Owner will be used for cleanup in call to UToolMenus::UnregisterOwner
	FToolMenuOwnerScoped OwnerScoped(this);

	{
		UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools");
		{
			FToolMenuSection& Section = Menu->FindOrAddSection("BlueprintForge", LOCTEXT("BlueprintForgeSection", "Blueprint Forge"));
			Section.AddMenuEntryWithCommandList(FBlueprintForgeCommands::Get().PluginAction, PluginCommands);
			Section.AddMenuEntryWithCommandList(FBlueprintForgeCommands::Get().OptimizedPluginAction, PluginCommands);
		}
	}

	{
		UToolMenu* ContextMenu = UToolMenus::Get()->ExtendMenu("LevelEditor.ActorContextMenu");
		{
			FToolMenuSection& Section = ContextMenu->FindOrAddSection("BlueprintForge", LOCTEXT("BlueprintForgeSection", "Blueprint Forge"));
			Section.AddMenuEntryWithCommandList(FBlueprintForgeCommands::Get().PluginAction, PluginCommands);
			Section.AddMenuEntryWithCommandList(FBlueprintForgeCommands::Get().OptimizedPluginAction, PluginCommands);
		}
	}

	FBFGraphAutoLayout::RegisterMenus();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FBlueprintForgeModule, BlueprintForge)
