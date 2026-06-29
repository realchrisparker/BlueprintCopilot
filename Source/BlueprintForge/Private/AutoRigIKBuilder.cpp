// Copyright 2026 Parker Press. All Rights Reserved.

#include "AutoRigIKBuilder.h"
#include "ControlRigBlueprintLegacy.h"
#include "Animation/Skeleton.h"
#include "ReferenceSkeleton.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"

FVector FAutoRigIKBuilder::ComputePolePosition(
	const FTransform& UpperGlobal,
	const FTransform& MiddleGlobal,
	const FTransform& EndGlobal)
{
	const FVector A = UpperGlobal.GetLocation();
	const FVector B = MiddleGlobal.GetLocation();
	const FVector C = EndGlobal.GetLocation();

	// Project the elbow (B) onto the upper-to-end axis, then offset outward
	// by the perpendicular component — places the pole visually in front of the joint
	const FVector AC        = (C - A).GetSafeNormal();
	const FVector Projected = A + AC * FVector::DotProduct(B - A, AC);
	const FVector Perp      = (B - Projected).GetSafeNormal();

	return Projected + Perp * (FVector::Dist(A, C) * 0.5f);
}

void FAutoRigIKBuilder::Build(
	UControlRigBlueprint*            RigBlueprint,
	USkeleton*                       Skeleton,
	const TArray<FAutoRigLimbChain>& Chains)
{
	check(RigBlueprint);
	check(Skeleton);

	URigHierarchy*           Hierarchy  = RigBlueprint->Hierarchy;
	URigHierarchyController* Controller = Hierarchy->GetController(true);
	check(Controller);

	const FReferenceSkeleton& RefSkel    = Skeleton->GetReferenceSkeleton();
	const TArray<FTransform>& LocalPose  = RefSkel.GetRefBonePose();
	const int32               BoneCount  = RefSkel.GetRawBoneNum();

	// Build global-space ref pose by accumulating up the bone chain.
	// RefSkel guarantees parents always have a lower index than children.
	TArray<FTransform> GlobalPose;
	GlobalPose.SetNum(BoneCount);
	for (int32 i = 0; i < BoneCount; i++)
	{
		const int32 ParentIdx = RefSkel.GetParentIndex(i);
		GlobalPose[i] = (ParentIdx >= 0)
			? GlobalPose[ParentIdx] * LocalPose[i]
			: LocalPose[i];
	}

	// All IK controls are children of global_ctrl so they travel with the global transform
	const FRigElementKey GlobalCtrlKey(TEXT("global_ctrl"), ERigElementType::Control);

	const FLinearColor LeftColor  (0.f,  0.f,  1.f,  1.f);  // pure blue
	const FLinearColor RightColor (1.f,  0.4f, 0.f,  1.f);  // orange
	const FLinearColor CenterColor(1.f,  0.9f, 0.f,  1.f);  // yellow

	for (const FAutoRigLimbChain& Chain : Chains)
	{
		const int32 UpperIdx  = RefSkel.FindBoneIndex(Chain.UpperBone);
		const int32 MiddleIdx = RefSkel.FindBoneIndex(Chain.MiddleBone);
		const int32 EndIdx    = RefSkel.FindBoneIndex(Chain.EndBone);

		if (UpperIdx == INDEX_NONE || MiddleIdx == INDEX_NONE || EndIdx == INDEX_NONE)
		{
			UE_LOG(LogTemp, Warning, TEXT("AutoRig IK: Missing bones for chain [%s_%s]"),
				*Chain.PatternName, *Chain.Side);
			continue;
		}

		const FLinearColor ChainColor = (Chain.Side == TEXT("L")) ? LeftColor
		                              : (Chain.Side == TEXT("R")) ? RightColor
		                              : CenterColor;

		const FName IKCtrlName    = FName(FString::Printf(TEXT("IK_%s_%s"),   *Chain.PatternName, *Chain.Side));
		const FName PVCtrlName    = FName(FString::Printf(TEXT("PV_%s_%s"),   *Chain.PatternName, *Chain.Side));
		const FName BlendCtrlName = FName(FString::Printf(TEXT("IKFK_%s_%s"), *Chain.PatternName, *Chain.Side));

		// ----------------------------------------------------------------
		// IK Target — EulerTransform control, sits at end bone world pos
		// ----------------------------------------------------------------
		{
			FRigControlSettings S;
			S.ControlType   = ERigControlType::EulerTransform;
			S.AnimationType = ERigControlAnimationType::AnimationControl;
			S.DisplayName   = IKCtrlName;
			S.ShapeName     = TEXT("Box_Thick");
			S.ShapeColor    = ChainColor;

			// Position the control at the end bone's global location
			const FTransform OffsetXform(
				GlobalPose[EndIdx].GetRotation(),
				GlobalPose[EndIdx].GetLocation(),
				FVector::OneVector);

			Controller->AddControl(
				IKCtrlName, GlobalCtrlKey, S,
				FRigControlValue::Make(FEulerTransform::Identity),
				OffsetXform,
				FTransform(FQuat::Identity, FVector::ZeroVector, FVector(3.f, 3.f, 3.f)),
				false);
		}

		// ----------------------------------------------------------------
		// Pole Vector — Position control at the computed pole location
		// ----------------------------------------------------------------
		{
			FRigControlSettings S;
			S.ControlType   = ERigControlType::Position;
			S.AnimationType = ERigControlAnimationType::AnimationControl;
			S.DisplayName   = PVCtrlName;
			S.ShapeName     = TEXT("Sphere_Thick");
			S.ShapeColor    = ChainColor;

			const FVector PolePos = ComputePolePosition(
				GlobalPose[UpperIdx], GlobalPose[MiddleIdx], GlobalPose[EndIdx]);

			Controller->AddControl(
				PVCtrlName, GlobalCtrlKey, S,
				FRigControlValue::Make(FVector::ZeroVector),
				FTransform(FQuat::Identity, PolePos, FVector::OneVector),
				FTransform(FQuat::Identity, FVector::ZeroVector, FVector(2.f, 2.f, 2.f)),
				false);
		}

		// ----------------------------------------------------------------
		// IK/FK Blend — Float control [0=FK, 1=IK]
		// ----------------------------------------------------------------
		{
			FRigControlSettings S;
			S.ControlType   = ERigControlType::Float;
			S.AnimationType = ERigControlAnimationType::AnimationControl;
			S.DisplayName   = BlendCtrlName;
			S.ShapeName     = TEXT("Circle_Thin");
			S.ShapeColor    = ChainColor;
			S.MinimumValue  = FRigControlValue::Make(0.f);
			S.MaximumValue  = FRigControlValue::Make(1.f);

			Controller->AddControl(
				BlendCtrlName, GlobalCtrlKey, S,
				FRigControlValue::Make(1.f),  // default: full IK
				FTransform::Identity,
				FTransform::Identity,
				false);
		}
	}
}
