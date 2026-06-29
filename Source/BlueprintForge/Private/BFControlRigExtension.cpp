// Copyright 2026 Parker Press. All Rights Reserved.

#include "BFControlRigExtension.h"
#include "BlueprintForgeStyle.h"
#include "AutoRigSettings.h"
#include "AutoRigBoneConfig.h"
#include "AutoRigChainDetector.h"
#include "AutoRigIKBuilder.h"
#include "AutoRigIKGraphBuilder.h"

#include "Animation/Skeleton.h"
#include "AssetTypeCategories.h"
#include "IAssetTools.h"
#include "AssetToolsModule.h"
#include "ControlRigBlueprintLegacy.h"
#include "ControlRigBlueprintFactory.h"
#include "Misc/PackageName.h"
#include "Misc/ScopedSlowTask.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UObject/SavePackage.h"

#include "ReferenceSkeleton.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"

#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/RigVMNode.h"
#include "Units/Hierarchy/RigUnit_GetTransform.h"
#include "Units/Hierarchy/RigUnit_SetTransform.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Units/Execution/RigUnit_PrepareForExecution.h"

#define LOCTEXT_NAMESPACE "FBFControlRigExtension"

TSharedPtr<FBFControlRigAssetTypeActions> FBFControlRigExtension::AssetTypeActionsPtr;

static FName ShapeTypeToFName(EAutoRigControlShape Shape)
{
	switch (Shape)
	{
		case EAutoRigControlShape::CircleThick: return TEXT("Circle_Thick");
		case EAutoRigControlShape::CircleThin:  return TEXT("Circle_Thin");
		case EAutoRigControlShape::Box:         return TEXT("Box_Thick");
		case EAutoRigControlShape::Arrow:       return TEXT("Arrow_Thick");
		case EAutoRigControlShape::ArrowSolid:  return TEXT("Arrow_Solid");
		case EAutoRigControlShape::Arrow4Thick: return TEXT("Arrow4_Thick");
		case EAutoRigControlShape::Diamond:            return TEXT("Diamond_Thick");
		case EAutoRigControlShape::OctagonThin:        return TEXT("Octagon_Thin");
		case EAutoRigControlShape::RoundedSquareThick: return TEXT("RoundedSquare_Thick");
		case EAutoRigControlShape::Sphere:      return TEXT("Sphere_Thick");
		default:                                return TEXT("Circle_Thick");
	}
}

static void BuildRigHierarchy(UControlRigBlueprint* RigBlueprint, USkeleton* Skeleton, FScopedSlowTask& Task)
{
	URigHierarchy*           Hierarchy  = RigBlueprint->Hierarchy;
	URigHierarchyController* Controller = Hierarchy->GetController(true);

	const FReferenceSkeleton& RefSkel   = Skeleton->GetReferenceSkeleton();
	const TArray<FTransform>& RefPose   = RefSkel.GetRefBonePose();
	const int32               BoneCount = RefSkel.GetRawBoneNum();

	// Bright yellow — used for global / root / body_offset controls
	const FLinearColor BaseCtrlColor(1.f, 0.9f, 0.f, 1.f);

	// ------------------------------------------------------------------
	// Pass 1: import all bones from the reference skeleton (local-space)
	// ------------------------------------------------------------------
	for (int32 i = 0; i < BoneCount; i++)
	{
		const FName BoneName  = RefSkel.GetBoneName(i);
		const int32 ParentIdx = RefSkel.GetParentIndex(i);

		Task.EnterProgressFrame(1.f, FText::Format(
			LOCTEXT("ImportBone", "Importing bone: {0}"),
			FText::FromName(BoneName)));

		const FRigElementKey ParentKey = (ParentIdx >= 0)
			? FRigElementKey(RefSkel.GetBoneName(ParentIdx), ERigElementType::Bone)
			: FRigElementKey();

		Controller->AddBone(BoneName, ParentKey, RefPose[i], false, ERigBoneType::Imported, false);
	}

	// ------------------------------------------------------------------
	// Base controls: global_ctrl → root_ctrl → body_offset_ctrl
	// These sit outside the bone hierarchy per UE best practice and
	// anchor the entire FK control tree.
	// ------------------------------------------------------------------
	Task.EnterProgressFrame(1.f, LOCTEXT("BaseControls", "Creating base controls..."));

	auto AddBaseControl = [&](const FName& Name, const FRigElementKey& ParentKey,
	                          FName ShapeName, const FTransform& ShapeTransform) -> FRigElementKey
	{
		FRigControlSettings S;
		S.ControlType   = ERigControlType::EulerTransform;
		S.DisplayName   = Name;
		S.AnimationType = ERigControlAnimationType::AnimationControl;
		S.ShapeName     = ShapeName;
		S.ShapeColor    = BaseCtrlColor;

		Controller->AddControl(Name, ParentKey, S,
			FRigControlValue::Make(FEulerTransform::Identity),
			FTransform::Identity, ShapeTransform, false);

		return FRigElementKey(Name, ERigElementType::Control);
	};

	const FRigElementKey GlobalCtrlKey = AddBaseControl(
		TEXT("global_ctrl"), FRigElementKey(), TEXT("Hexagon_Thin"),
		FTransform(FQuat::Identity, FVector::ZeroVector, FVector(15.f, 15.f, 15.f)));

	const FRigElementKey RootCtrlKey = AddBaseControl(
		TEXT("root_ctrl"), GlobalCtrlKey, TEXT("Arrow_Thin"),
		FTransform(FRotator(0.f, 0.f, -180.f).Quaternion(), FVector::ZeroVector, FVector(5.f, 5.f, 10.f)));

	const FRigElementKey BodyOffsetCtrlKey = AddBaseControl(
		TEXT("body_offset_ctrl"), RootCtrlKey, TEXT("Square_Thick"),
		FTransform(FQuat::Identity, FVector::ZeroVector, FVector(7.5f, 7.5f, 10.f)));

	// ------------------------------------------------------------------
	// Pass 2: FK controls for each configured bone
	//
	// Controls are parented to each other, mirroring the bone hierarchy
	// but remaining separate from it. Each control walks up the bone
	// ancestry to find its nearest control-parent, falling back to
	// body_offset_ctrl when no ancestor has a control.
	// ------------------------------------------------------------------
	const UAutoRigSettings* AutoRigSettings = UAutoRigSettings::Get();

	// Accumulate global-space ref pose (parent * local) so we can compute
	// each control's OffsetTransform relative to its parent CONTROL's bone,
	// not just its direct skeleton parent. Without this, controls whose
	// parent control skips ancestor bones (e.g. clavicle → body_offset_ctrl
	// over the entire spine) are placed at the local pose only, landing them
	// near the origin instead of their actual world position.
	TArray<FTransform> GlobalPose;
	GlobalPose.SetNum(BoneCount);
	for (int32 i = 0; i < BoneCount; i++)
	{
		const int32 ParentIdx = RefSkel.GetParentIndex(i);
		GlobalPose[i] = (ParentIdx >= 0)
			? GlobalPose[ParentIdx] * RefPose[i]
			: RefPose[i];
	}

	// bone index → the control key we created for that bone
	TMap<int32, FRigElementKey> BoneIndexToCtrlKey;

	for (int32 i = 0; i < BoneCount; i++)
	{
		const FName   BoneName    = RefSkel.GetBoneName(i);
		const FString BoneNameStr = BoneName.ToString();
		const FName   CtrlName    = FName(FString::Printf(TEXT("CTRL_%s"), *BoneNameStr));

		// Find first BoneConfig whose pattern matches this bone
		const FAutoRigBoneConfig* MatchedConfig = nullptr;
		for (const FAutoRigBoneConfig& Config : AutoRigSettings->BoneConfigs)
		{
			if (BoneNameStr.MatchesWildcard(Config.BoneNamePattern))
			{
				MatchedConfig = &Config;
				break;
			}
		}

		if (!MatchedConfig && !AutoRigSettings->bCreateControlsForUnmappedBones)
			continue;

		Task.EnterProgressFrame(1.f, FText::Format(
			LOCTEXT("AddCtrl", "Adding FK control: {0}"),
			FText::FromName(CtrlName)));

		const EAutoRigControlShape ShapeType = MatchedConfig
			? MatchedConfig->ShapeType : AutoRigSettings->UnmappedBoneShape;
		const FLinearColor ShapeColor = MatchedConfig
			? MatchedConfig->ShapeColor : AutoRigSettings->UnmappedBoneColor;
		const FTransform ShapeTransform = MatchedConfig
			? MatchedConfig->ShapeTransform : FTransform::Identity;

		FRigControlSettings ControlSettings;
		ControlSettings.ControlType   = ERigControlType::EulerTransform;
		ControlSettings.DisplayName   = CtrlName;
		ControlSettings.AnimationType = ERigControlAnimationType::AnimationControl;
		ControlSettings.ShapeName     = ShapeTypeToFName(ShapeType);
		ControlSettings.ShapeColor    = ShapeColor;

		// Walk up the bone ancestry to find the nearest ancestor that has
		// an FK control. Track its bone index so we can compute the correct
		// offset transform.
		FRigElementKey ParentCtrlKey      = BodyOffsetCtrlKey;
		int32          ParentCtrlBoneIdx  = INDEX_NONE; // INDEX_NONE = body_offset_ctrl (at identity)
		int32          AncestorIdx        = RefSkel.GetParentIndex(i);
		while (AncestorIdx >= 0)
		{
			if (BoneIndexToCtrlKey.Contains(AncestorIdx))
			{
				ParentCtrlKey     = BoneIndexToCtrlKey[AncestorIdx];
				ParentCtrlBoneIdx = AncestorIdx;
				break;
			}
			AncestorIdx = RefSkel.GetParentIndex(AncestorIdx);
		}

		// OffsetTransform = bone's world pose relative to the parent control's
		// bone world pose. When the parent control IS the direct skeleton parent
		// this equals LocalPose[i]. When ancestor bones are skipped this
		// correctly bridges the gap so the control lands at its world position.
		const FTransform ParentCtrlGlobalPose = (ParentCtrlBoneIdx != INDEX_NONE)
			? GlobalPose[ParentCtrlBoneIdx]
			: FTransform::Identity;
		const FTransform OffsetTransform = GlobalPose[i].GetRelativeTransform(ParentCtrlGlobalPose);

		Controller->AddControl(CtrlName, ParentCtrlKey, ControlSettings,
			FRigControlValue::Make(FEulerTransform::Identity),
			OffsetTransform, ShapeTransform, false);

		BoneIndexToCtrlKey.Add(i, FRigElementKey(CtrlName, ERigElementType::Control));
	}
}

static URigVMUnitNode* BuildFKGraph(UControlRigBlueprint* RigBlueprint, USkeleton* Skeleton, FScopedSlowTask& Task)
{
	URigVMGraph*      DefaultModel = RigBlueprint->GetDefaultModel();
	URigVMController* VMController = RigBlueprint->GetOrCreateController(DefaultModel);
	URigHierarchy*    Hierarchy    = RigBlueprint->Hierarchy;

	const FReferenceSkeleton& RefSkel   = Skeleton->GetReferenceSkeleton();
	const int32               BoneCount = RefSkel.GetRawBoneNum();

	const float ColGet  = 200.f;
	const float ColSet  = 700.f;
	const float RowStep = 175.f;

	// Forward Solve node — runs every frame during animation playback.
	// FK and IK both live here so controls drive bones on each evaluation.
	URigVMNode* EntryNode = VMController->AddUnitNode(
		FRigUnit_BeginExecution::StaticStruct(), TEXT("Execute"),
		FVector2D(-200.f, 0.f), FString(), false);

	URigVMUnitNode* PrevSetNode = nullptr;
	int32           NodeRow     = 0;

	for (int32 i = 0; i < BoneCount; i++)
	{
		const FName BoneName = RefSkel.GetBoneName(i);
		const FName CtrlName = FName(FString::Printf(TEXT("CTRL_%s"), *BoneName.ToString()));

		// Only wire nodes for bones whose FK control exists in the hierarchy
		if (!Hierarchy->Contains(FRigElementKey(CtrlName, ERigElementType::Control)))
			continue;

		Task.EnterProgressFrame(1.f, FText::Format(
			LOCTEXT("WireNode", "Wiring FK node: {0}"),
			FText::FromName(CtrlName)));

		const float NodeY = NodeRow * RowStep;
		NodeRow++;

		// GetTransform reads the FK control value (pure node → no execute pin)
		URigVMUnitNode* GetNode = VMController->AddUnitNode(
			FRigUnit_GetTransform::StaticStruct(), TEXT("Execute"),
			FVector2D(ColGet, NodeY), FString(), false);
		if (!GetNode) continue;

		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Item.Name"), *GetNode->GetName()), CtrlName.ToString(), false, false, false);
		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Item.Type"), *GetNode->GetName()), TEXT("Control"),    false, false, false);
		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Space"),     *GetNode->GetName()), TEXT("GlobalSpace"), false, false, false);

		// SetTransform drives the bone
		URigVMUnitNode* SetNode = VMController->AddUnitNode(
			FRigUnit_SetTransform::StaticStruct(), TEXT("Execute"),
			FVector2D(ColSet, NodeY), FString(), false);
		if (!SetNode) continue;

		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Item.Name"), *SetNode->GetName()), BoneName.ToString(), false, false, false);
		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Item.Type"), *SetNode->GetName()), TEXT("Bone"),        false, false, false);
		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Space"),     *SetNode->GetName()), TEXT("GlobalSpace"),  false, false, false);

		// GetTransform.Transform → SetTransform.Value
		VMController->AddLink(
			FString::Printf(TEXT("%s.Transform"), *GetNode->GetName()),
			FString::Printf(TEXT("%s.Value"),     *SetNode->GetName()),
			false);

		// Chain execution through SetTransform nodes
		if (PrevSetNode)
		{
			VMController->AddLink(
				FString::Printf(TEXT("%s.ExecutePin"), *PrevSetNode->GetName()),
				FString::Printf(TEXT("%s.ExecutePin"), *SetNode->GetName()),
				false);
		}
		else if (EntryNode)
		{
			VMController->AddLink(
				FString::Printf(TEXT("%s.ExecutePin"), *EntryNode->GetName()),
				FString::Printf(TEXT("%s.ExecutePin"), *SetNode->GetName()),
				false);
		}

		PrevSetNode = SetNode;
	}

	return PrevSetNode;
}

static void BuildConstructionGraph(
	UControlRigBlueprint*            RigBlueprint,
	const TArray<FAutoRigLimbChain>& Chains)
{
	UE_LOG(LogTemp, Log, TEXT("AutoRig Construction: Building construction event for %d chains"), Chains.Num());

	URigVMGraph*      DefaultModel = RigBlueprint->GetDefaultModel();
	URigVMController* VMController = RigBlueprint->GetOrCreateController(DefaultModel);
	URigHierarchy*    Hierarchy    = RigBlueprint->Hierarchy;

	// Construction Event — runs once when the rig initializes.
	// Snaps each IK target control to the FK end-effector's world position
	// so IK controls are already in the correct bind-pose location.
	URigVMUnitNode* ConstructionNode = VMController->AddUnitNode(
		FRigUnit_PrepareForExecution::StaticStruct(), TEXT("Execute"),
		FVector2D(-200.f, -1000.f), FString(), false);

	if (!ConstructionNode)
	{
		UE_LOG(LogTemp, Error, TEXT("AutoRig Construction: Failed to add PrepareForExecution node"));
		return;
	}
	UE_LOG(LogTemp, Log, TEXT("AutoRig Construction: PrepareForExecution node = '%s'"), *ConstructionNode->GetName());

	const float ColGet  = 200.f;
	const float ColSet  = 700.f;
	const float RowBase = -1000.f;
	const float RowStep = 175.f;

	URigVMUnitNode* PrevSetNode = nullptr;
	int32           RowIdx      = 0;

	for (const FAutoRigLimbChain& Chain : Chains)
	{
		const FName CtrlEndBone = FName(FString::Printf(TEXT("CTRL_%s"), *Chain.EndBone.ToString()));
		const FName IKCtrlName  = FName(FString::Printf(TEXT("IK_%s_%s"), *Chain.PatternName, *Chain.Side));

		const bool bFKExists = Hierarchy->Contains(FRigElementKey(CtrlEndBone, ERigElementType::Control));
		const bool bIKExists = Hierarchy->Contains(FRigElementKey(IKCtrlName,  ERigElementType::Control));

		UE_LOG(LogTemp, Log,
			TEXT("AutoRig Construction: Chain [%s_%s] — FK ctrl '%s' %s | IK ctrl '%s' %s"),
			*Chain.PatternName, *Chain.Side,
			*CtrlEndBone.ToString(), bFKExists ? TEXT("FOUND") : TEXT("MISSING"),
			*IKCtrlName.ToString(),  bIKExists ? TEXT("FOUND") : TEXT("MISSING"));

		if (!bFKExists || !bIKExists)
			continue;

		const float NodeY = RowBase + RowIdx * RowStep;
		RowIdx++;

		// GetTransform: FK end-effector control → global-space transform
		URigVMUnitNode* GetNode = VMController->AddUnitNode(
			FRigUnit_GetTransform::StaticStruct(), TEXT("Execute"),
			FVector2D(ColGet, NodeY), FString(), false);
		if (!GetNode)
		{
			UE_LOG(LogTemp, Error, TEXT("AutoRig Construction: Failed to add GetTransform for %s"), *CtrlEndBone.ToString());
			continue;
		}

		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Item.Name"), *GetNode->GetName()), CtrlEndBone.ToString(), false, false, false);
		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Item.Type"), *GetNode->GetName()), TEXT("Control"),        false, false, false);
		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Space"),     *GetNode->GetName()), TEXT("GlobalSpace"),    false, false, false);

		// SetTransform: write that transform into the IK target control
		URigVMUnitNode* SetNode = VMController->AddUnitNode(
			FRigUnit_SetTransform::StaticStruct(), TEXT("Execute"),
			FVector2D(ColSet, NodeY), FString(), false);
		if (!SetNode)
		{
			UE_LOG(LogTemp, Error, TEXT("AutoRig Construction: Failed to add SetTransform for %s"), *IKCtrlName.ToString());
			continue;
		}

		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Item.Name"), *SetNode->GetName()), IKCtrlName.ToString(), false, false, false);
		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Item.Type"), *SetNode->GetName()), TEXT("Control"),       false, false, false);
		VMController->SetPinDefaultValue(FString::Printf(TEXT("%s.Space"),     *SetNode->GetName()), TEXT("GlobalSpace"),   false, false, false);

		const bool bDataLink = VMController->AddLink(
			FString::Printf(TEXT("%s.Transform"), *GetNode->GetName()),
			FString::Printf(TEXT("%s.Value"),     *SetNode->GetName()),
			false);
		UE_LOG(LogTemp, Log, TEXT("AutoRig Construction: Data link (Transform→Value) %s"), bDataLink ? TEXT("OK") : TEXT("FAILED"));

		bool bExecLink = false;
		if (PrevSetNode)
		{
			bExecLink = VMController->AddLink(
				FString::Printf(TEXT("%s.ExecutePin"), *PrevSetNode->GetName()),
				FString::Printf(TEXT("%s.ExecutePin"), *SetNode->GetName()),
				false);
		}
		else
		{
			bExecLink = VMController->AddLink(
				FString::Printf(TEXT("%s.ExecutePin"), *ConstructionNode->GetName()),
				FString::Printf(TEXT("%s.ExecutePin"), *SetNode->GetName()),
				false);
		}
		UE_LOG(LogTemp, Log, TEXT("AutoRig Construction: Exec link %s"), bExecLink ? TEXT("OK") : TEXT("FAILED"));

		PrevSetNode = SetNode;
	}
}

static void ExecuteCreateControlRig(TArray<TWeakObjectPtr<USkeleton>> Skeletons)
{
	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");

	for (const TWeakObjectPtr<USkeleton>& WeakSkeleton : Skeletons)
	{
		USkeleton* Skeleton = WeakSkeleton.Get();
		if (!Skeleton) continue;

		const FReferenceSkeleton& RefSkel   = Skeleton->GetReferenceSkeleton();
		const int32               BoneCount = RefSkel.GetRawBoneNum();
		const UAutoRigSettings*   Settings  = UAutoRigSettings::Get();

		// Pre-count how many bones will receive FK controls so we can size
		// the progress bar accurately before any work begins.
		int32 ConfiguredCount = 0;
		if (Settings->bCreateControlsForUnmappedBones)
		{
			ConfiguredCount = BoneCount;
		}
		else
		{
			for (int32 i = 0; i < BoneCount; i++)
			{
				const FString BoneNameStr = RefSkel.GetBoneName(i).ToString();
				for (const FAutoRigBoneConfig& Config : Settings->BoneConfigs)
				{
					if (BoneNameStr.MatchesWildcard(Config.BoneNamePattern))
					{
						ConfiguredCount++;
						break;
					}
				}
			}
		}

		// Work unit budget:
		//   5              – create asset
		//   BoneCount      – import bones (BuildRigHierarchy Pass 1)
		//   1              – create base controls (global / root / body_offset)
		//   ConfiguredCount – create FK controls  (BuildRigHierarchy Pass 2)
		//   ConfiguredCount – wire FK graph nodes  (BuildFKGraph)
		//   15             – compile blueprint
		//   5              – save asset
		// Phase 2 adds: 2 (detect) + 3 (IK hierarchy) + 3 (IK graph) + 2 (construction) = 10
		const float TotalWork = 5.f + BoneCount + 1.f + ConfiguredCount + ConfiguredCount + 10.f + 15.f + 5.f;

		FScopedSlowTask Task(TotalWork, LOCTEXT("AutoRigMain", "Creating Control Rig..."));
		Task.MakeDialog(true);

		// ---- 1. Create the Control Rig Blueprint asset ----
		Task.EnterProgressFrame(5.f, LOCTEXT("CreatingAsset", "Creating Control Rig asset..."));

		const FString PackagePath = FPackageName::GetLongPackagePath(Skeleton->GetOutermost()->GetName());
		const FString AssetName   = FString::Printf(TEXT("CR_%s"), *Skeleton->GetName());

		UControlRigBlueprintFactory* Factory  = NewObject<UControlRigBlueprintFactory>();
		UObject*                     NewAsset = AssetToolsModule.Get().CreateAsset(
			AssetName, PackagePath, UControlRigBlueprint::StaticClass(), Factory);

		UControlRigBlueprint* RigBlueprint = Cast<UControlRigBlueprint>(NewAsset);
		if (!RigBlueprint)
		{
			UE_LOG(LogTemp, Error, TEXT("BlueprintForge: Failed to create Control Rig Blueprint for %s"), *Skeleton->GetName());
			continue;
		}

		if (USkeletalMesh* PreviewMesh = Skeleton->GetPreviewMesh())
		{
			RigBlueprint->SetPreviewMesh(PreviewMesh);
		}

		// ---- 2. Import skeleton bones + create FK controls ----
		// Consumes BoneCount + 1 + ConfiguredCount work units internally.
		BuildRigHierarchy(RigBlueprint, Skeleton, Task);

		// ---- 3. Wire the FK graph ----
		// Consumes ConfiguredCount work units internally.
		URigVMUnitNode* LastFKNode = BuildFKGraph(RigBlueprint, Skeleton, Task);

		// ---- 4. Phase 2: detect limb chains, add IK controls + graph ----
		Task.EnterProgressFrame(2.f, LOCTEXT("DetectChains", "Detecting limb chains..."));
		TArray<FAutoRigLimbChain> Chains = FAutoRigChainDetector::Detect(Skeleton);

		Task.EnterProgressFrame(3.f, LOCTEXT("BuildIKHierarchy", "Building IK controls..."));
		FAutoRigIKBuilder::Build(RigBlueprint, Skeleton, Chains);

		Task.EnterProgressFrame(3.f, LOCTEXT("BuildIKGraph", "Wiring IK graph..."));
		FAutoRigIKGraphBuilder::Build(RigBlueprint, Chains, LastFKNode);

		Task.EnterProgressFrame(2.f, LOCTEXT("BuildConstructionGraph", "Wiring construction event..."));
		BuildConstructionGraph(RigBlueprint, Chains);

		// ---- 5. Compile ----
		Task.EnterProgressFrame(15.f, LOCTEXT("Compiling", "Compiling blueprint..."));
		FKismetEditorUtilities::CompileBlueprint(RigBlueprint);

		// ---- 6. Save ----
		Task.EnterProgressFrame(5.f, LOCTEXT("Saving", "Saving asset..."));
		UPackage*     Package         = RigBlueprint->GetOutermost();
		const FString PackageFileName = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		UPackage::SavePackage(Package, RigBlueprint, *PackageFileName, SaveArgs);

		UE_LOG(LogTemp, Log, TEXT("BlueprintForge: Created Control Rig '%s'"), *RigBlueprint->GetName());
	}
}

FText FBFControlRigAssetTypeActions::GetName() const
{
	return LOCTEXT("AssetTypeName", "Skeleton");
}

FColor FBFControlRigAssetTypeActions::GetTypeColor() const
{
	return FColor(105, 181, 205);
}

UClass* FBFControlRigAssetTypeActions::GetSupportedClass() const
{
	return USkeleton::StaticClass();
}

uint32 FBFControlRigAssetTypeActions::GetCategories()
{
	return EAssetTypeCategories::Animation;
}

void FBFControlRigAssetTypeActions::GetActions(const TArray<UObject*>& InObjects, FToolMenuSection& Section)
{
	TArray<TWeakObjectPtr<USkeleton>> Skeletons = GetTypedWeakObjectPtrs<USkeleton>(InObjects);

	Section.AddMenuEntry(
		"BFCreateControlRig",
		LOCTEXT("CreateControlRig", "Auto Control Rig"),
		LOCTEXT("CreateControlRigTT", "Auto-generate a Control Rig Blueprint from this Skeleton"),
		FSlateIcon(FBlueprintForgeStyle::GetStyleSetName(), "BlueprintForge.PluginAction"),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteCreateControlRig, Skeletons))
	);
}

void FBFControlRigExtension::Register()
{
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	AssetTypeActionsPtr = MakeShared<FBFControlRigAssetTypeActions>();
	AssetTools.RegisterAssetTypeActions(AssetTypeActionsPtr.ToSharedRef());
}

void FBFControlRigExtension::Unregister()
{
	if (AssetTypeActionsPtr.IsValid())
	{
		if (FAssetToolsModule* Module = FModuleManager::GetModulePtr<FAssetToolsModule>("AssetTools"))
		{
			Module->Get().UnregisterAssetTypeActions(AssetTypeActionsPtr.ToSharedRef());
		}
		AssetTypeActionsPtr.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
