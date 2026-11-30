// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#include "AutoRigIKGraphBuilder.h"
#include "ControlRigBlueprintLegacy.h"

#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/RigVMNode.h"

#include "Units/Hierarchy/RigUnit_GetControlTransform.h"  // GetControlTransform, GetControlVector, GetControlFloat
#include "Units/Highlevel/Hierarchy/RigUnit_TwoBoneIKSimple.h" // FRigUnit_TwoBoneIKSimplePerItem

void FAutoRigIKGraphBuilder::Build(
	UControlRigBlueprint*            RigBlueprint,
	const TArray<FAutoRigLimbChain>& Chains,
	URigVMUnitNode*                  LastFKNode)
{
	check(RigBlueprint);

	URigVMGraph*      DefaultModel = RigBlueprint->GetDefaultModel();
	URigVMController* VMController = RigBlueprint->GetOrCreateController(DefaultModel);
	check(VMController);

	URigVMUnitNode* PrevExecNode = LastFKNode;

	// IK nodes start well to the right of the FK columns (FK uses X=200–900)
	const float ColGetters = 1200.f;
	const float ColSolver  = 1700.f;
	const float RowStep    = 420.f;

	for (int32 ChainIdx = 0; ChainIdx < Chains.Num(); ChainIdx++)
	{
		const FAutoRigLimbChain& Chain = Chains[ChainIdx];
		const float BaseY = static_cast<float>(ChainIdx) * RowStep;

		const FString IKCtrlName    = FString::Printf(TEXT("IK_%s_%s"),   *Chain.PatternName, *Chain.Side);
		const FString PVCtrlName    = FString::Printf(TEXT("PV_%s_%s"),   *Chain.PatternName, *Chain.Side);
		const FString BlendCtrlName = FString::Printf(TEXT("IKFK_%s_%s"), *Chain.PatternName, *Chain.Side);

		// ---- GetControlTransform: reads the IK target (EulerTransform control) ----
		// Pure node — no execute pin; outputs FTransform
		URigVMUnitNode* GetIKNode = VMController->AddUnitNode(
			FRigUnit_GetControlTransform::StaticStruct(), TEXT("Execute"),
			FVector2D(ColGetters, BaseY), FString(), false);

		if (GetIKNode)
		{
			VMController->SetPinDefaultValue(
				FString::Printf(TEXT("%s.Control"), *GetIKNode->GetName()),
				IKCtrlName, false, false, false);
			VMController->SetPinDefaultValue(
				FString::Printf(TEXT("%s.Space"), *GetIKNode->GetName()),
				TEXT("GlobalSpace"), false, false, false);
		}

		// ---- GetControlVector: reads the Pole Vector position control ----
		URigVMUnitNode* GetPVNode = VMController->AddUnitNode(
			FRigUnit_GetControlVector::StaticStruct(), TEXT("Execute"),
			FVector2D(ColGetters, BaseY + 110.f), FString(), false);

		if (GetPVNode)
		{
			VMController->SetPinDefaultValue(
				FString::Printf(TEXT("%s.Control"), *GetPVNode->GetName()),
				PVCtrlName, false, false, false);
			VMController->SetPinDefaultValue(
				FString::Printf(TEXT("%s.Space"), *GetPVNode->GetName()),
				TEXT("GlobalSpace"), false, false, false);
		}

		// ---- GetControlFloat: reads the IK/FK blend slider ----
		URigVMUnitNode* GetBlendNode = VMController->AddUnitNode(
			FRigUnit_GetControlFloat::StaticStruct(), TEXT("Execute"),
			FVector2D(ColGetters, BaseY + 220.f), FString(), false);

		if (GetBlendNode)
		{
			VMController->SetPinDefaultValue(
				FString::Printf(TEXT("%s.Control"), *GetBlendNode->GetName()),
				BlendCtrlName, false, false, false);
		}

		// ---- TwoBoneIKSimplePerItem: IK solver ----
		// Mutable node — needs execute pin chained from the last FK SetTransform
		URigVMUnitNode* IKNode = VMController->AddUnitNode(
			FRigUnit_TwoBoneIKSimplePerItem::StaticStruct(), TEXT("Execute"),
			FVector2D(ColSolver, BaseY), FString(), false);

		if (!IKNode)
			continue;

		// Bone assignments
		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.ItemA.Name"), *IKNode->GetName()),
			Chain.UpperBone.ToString(), false, false, false);
		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.ItemA.Type"), *IKNode->GetName()),
			TEXT("Bone"), false, false, false);

		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.ItemB.Name"), *IKNode->GetName()),
			Chain.MiddleBone.ToString(), false, false, false);
		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.ItemB.Type"), *IKNode->GetName()),
			TEXT("Bone"), false, false, false);

		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.EffectorItem.Name"), *IKNode->GetName()),
			Chain.EndBone.ToString(), false, false, false);
		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.EffectorItem.Type"), *IKNode->GetName()),
			TEXT("Bone"), false, false, false);

		// Pole vector mode: treat PoleVector pin as a world-space location
		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.PoleVectorKind"), *IKNode->GetName()),
			TEXT("Location"), false, false, false);

		// SecondaryAxisWeight = 0 prevents SolveBasicTwoBoneIK from applying a
		// secondary roll correction to both BoneA and BoneB. With the default
		// SecondaryAxis (0,1,0), that correction rotates the shoulder's local Y
		// toward the elbow-midpoint vector — a potentially large wrong rotation
		// when the Mannequin's shoulder Y does not naturally face that direction.
		// Disabling it leaves both bones with only the primary (bone-direction)
		// rotation, which is near-identity in the default A-pose.
		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.SecondaryAxisWeight"), *IKNode->GetName()),
			TEXT("0.000000"), false, false, false);

		// Explicit bone lengths from the bind pose — avoids the auto-compute path
		// in TwoBoneIKSimplePerItem that can produce wrong results when accumulated
		// bone scale ratios differ between the initial and current transforms.
		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.ItemALength"), *IKNode->GetName()),
			FString::Printf(TEXT("%f"), Chain.LengthA), false, false, false);
		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.ItemBLength"), *IKNode->GetName()),
			FString::Printf(TEXT("%f"), Chain.LengthB), false, false, false);

		// Propagate so the full limb (including finger roots) updates
		VMController->SetPinDefaultValue(
			FString::Printf(TEXT("%s.bPropagateToChildren"), *IKNode->GetName()),
			TEXT("True"), false, false, false);

		// Data connections
		if (GetIKNode)
		{
			VMController->AddLink(
				FString::Printf(TEXT("%s.Transform"), *GetIKNode->GetName()),
				FString::Printf(TEXT("%s.Effector"),  *IKNode->GetName()),
				false);
		}

		if (GetPVNode)
		{
			VMController->AddLink(
				FString::Printf(TEXT("%s.Vector"),     *GetPVNode->GetName()),
				FString::Printf(TEXT("%s.PoleVector"), *IKNode->GetName()),
				false);
		}

		if (GetBlendNode)
		{
			VMController->AddLink(
				FString::Printf(TEXT("%s.FloatValue"), *GetBlendNode->GetName()),
				FString::Printf(TEXT("%s.Weight"),     *IKNode->GetName()),
				false);
		}

		// Execution chain: runs after FK so IK overrides bone positions based on Weight
		if (PrevExecNode)
		{
			VMController->AddLink(
				FString::Printf(TEXT("%s.ExecutePin"), *PrevExecNode->GetName()),
				FString::Printf(TEXT("%s.ExecutePin"), *IKNode->GetName()),
				false);
		}

		PrevExecNode = IKNode;
	}
}
