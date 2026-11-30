// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#include "AutoRigSettings.h"

namespace
{
	const FLinearColor CenterColor (1.f,  0.9f, 0.f,  1.f);   // yellow  — spine, head, pelvis
	const FLinearColor LeftColor   (0.f,  0.35f, 1.f, 1.f);   // blue    — left side
	const FLinearColor RightColor  (1.f,  0.15f, 0.f, 1.f);   // red     — right side
}

UAutoRigSettings::UAutoRigSettings()
{
	SectionName = TEXT("Auto Control Rig");

	using S = EAutoRigControlShape;

	// Shared shape transform for pelvis and all spine bones:
	// circle sits perpendicular to the spine axis, slightly elongated vertically.
	const FTransform SpinalTransform(
		FRotator(90.f, 0.f, 0.f).Quaternion(),
		FVector::ZeroVector,
		FVector(5.f, 5.f, 10.f));

	// -----------------------------------------------------------------------
	// COG
	// -----------------------------------------------------------------------
	BoneConfigs.Emplace(TEXT("pelvis"), S::OctagonThin, CenterColor, SpinalTransform);

	// -----------------------------------------------------------------------
	// Spine
	// -----------------------------------------------------------------------
	BoneConfigs.Emplace(TEXT("spine_01"), S::RoundedSquareThick, CenterColor, SpinalTransform);
	BoneConfigs.Emplace(TEXT("spine_02"), S::RoundedSquareThick, CenterColor, SpinalTransform);
	BoneConfigs.Emplace(TEXT("spine_03"), S::RoundedSquareThick, CenterColor, SpinalTransform);
	BoneConfigs.Emplace(TEXT("spine_04"), S::RoundedSquareThick, CenterColor, SpinalTransform);
	BoneConfigs.Emplace(TEXT("spine_05"), S::RoundedSquareThick, CenterColor, SpinalTransform);

	// -----------------------------------------------------------------------
	// Neck / Head
	// -----------------------------------------------------------------------
	const FTransform NeckTransform(
		FRotator(90.f, 0.f, 0.f).Quaternion(),
		FVector::ZeroVector,
		FVector(2.f, 2.f, 10.f));

	const FTransform HeadTransform(
		FRotator(90.f, 0.f, 0.f).Quaternion(),
		FVector(15.f, 0.f, 0.f),
		FVector(3.f, 3.f, 10.f));

	BoneConfigs.Emplace(TEXT("neck_01"), S::CircleThick, CenterColor, NeckTransform);
	BoneConfigs.Emplace(TEXT("neck_02"), S::CircleThick, CenterColor, NeckTransform);
	BoneConfigs.Emplace(TEXT("head"),    S::Arrow4Thick, CenterColor, HeadTransform);

	// -----------------------------------------------------------------------
	// Left arm
	// -----------------------------------------------------------------------
	const FLinearColor ArmLColor(0.f, 0.f, 1.f, 1.f);  // 0000FFFF

	const FTransform ArmLTransform(
		FRotator(-90.f, 0.f, 0.f).Quaternion(),
		FVector::ZeroVector,
		FVector(1.5f, 1.5f, 10.f));

	BoneConfigs.Emplace(TEXT("clavicle_l"),  S::CircleThick, ArmLColor, ArmLTransform);
	BoneConfigs.Emplace(TEXT("upperarm_l"),  S::CircleThick, ArmLColor, ArmLTransform);
	BoneConfigs.Emplace(TEXT("lowerarm_l"),  S::CircleThick, ArmLColor, ArmLTransform);
	BoneConfigs.Emplace(TEXT("hand_l"),      S::CircleThick, ArmLColor, ArmLTransform);

	// Left fingers
	BoneConfigs.Emplace(TEXT("thumb_01_l"),  S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("thumb_02_l"),  S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("thumb_03_l"),  S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("index_01_l"),  S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("index_02_l"),  S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("index_03_l"),  S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("middle_01_l"), S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("middle_02_l"), S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("middle_03_l"), S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("ring_01_l"),   S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("ring_02_l"),   S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("ring_03_l"),   S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("pinky_01_l"),  S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("pinky_02_l"),  S::Arrow, LeftColor);
	BoneConfigs.Emplace(TEXT("pinky_03_l"),  S::Arrow, LeftColor);

	// -----------------------------------------------------------------------
	// Right arm
	// -----------------------------------------------------------------------
	const FTransform ArmRTransform(
		FRotator(90.f, 0.f, 0.f).Quaternion(),
		FVector::ZeroVector,
		FVector(1.5f, 1.5f, 10.f));

	BoneConfigs.Emplace(TEXT("clavicle_r"),  S::CircleThick, RightColor, ArmRTransform);
	BoneConfigs.Emplace(TEXT("upperarm_r"),  S::CircleThick, RightColor, ArmRTransform);
	BoneConfigs.Emplace(TEXT("lowerarm_r"),  S::CircleThick, RightColor, ArmRTransform);
	BoneConfigs.Emplace(TEXT("hand_r"),      S::CircleThick, RightColor, ArmRTransform);

	// Right fingers
	BoneConfigs.Emplace(TEXT("thumb_01_r"),  S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("thumb_02_r"),  S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("thumb_03_r"),  S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("index_01_r"),  S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("index_02_r"),  S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("index_03_r"),  S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("middle_01_r"), S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("middle_02_r"), S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("middle_03_r"), S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("ring_01_r"),   S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("ring_02_r"),   S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("ring_03_r"),   S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("pinky_01_r"),  S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("pinky_02_r"),  S::Arrow, RightColor);
	BoneConfigs.Emplace(TEXT("pinky_03_r"),  S::Arrow, RightColor);

	// -----------------------------------------------------------------------
	// Left leg
	// -----------------------------------------------------------------------
	BoneConfigs.Emplace(TEXT("thigh_l"), S::CircleThick, LeftColor);
	BoneConfigs.Emplace(TEXT("calf_l"),  S::CircleThick, LeftColor);
	BoneConfigs.Emplace(TEXT("foot_l"),  S::Box,         LeftColor);
	BoneConfigs.Emplace(TEXT("ball_l"),  S::CircleThick, FLinearColor(0.f, 0.f, 1.f, 1.f),
		FTransform(FRotator(90.f, 0.f, 0.f).Quaternion(), FVector::ZeroVector, FVector(1.2f, 1.2f, 10.f)));

	// -----------------------------------------------------------------------
	// Right leg
	// -----------------------------------------------------------------------
	BoneConfigs.Emplace(TEXT("thigh_r"), S::CircleThick, RightColor);
	BoneConfigs.Emplace(TEXT("calf_r"),  S::CircleThick, RightColor);
	BoneConfigs.Emplace(TEXT("foot_r"),  S::Box,         RightColor);
	BoneConfigs.Emplace(TEXT("ball_r"),  S::CircleThick, RightColor,
		FTransform(FRotator(90.f, 0.f, 0.f).Quaternion(), FVector::ZeroVector, FVector(1.5f, 1.5f, 10.f)));
}
