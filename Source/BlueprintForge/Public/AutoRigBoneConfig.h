// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#pragma once

#include "CoreMinimal.h"
#include "AutoRigBoneConfig.generated.h"

UENUM(BlueprintType)
enum class EAutoRigControlShape : uint8
{
	CircleThick  UMETA(DisplayName = "Circle Thick"),
	CircleThin   UMETA(DisplayName = "Circle Thin"),
	Box          UMETA(DisplayName = "Box"),
	Sphere       UMETA(DisplayName = "Sphere"),
	Arrow           UMETA(DisplayName = "Arrow"),
	ArrowSolid      UMETA(DisplayName = "Arrow Solid"),
	Arrow4Thick     UMETA(DisplayName = "Arrow4 Thick"),
	Diamond         UMETA(DisplayName = "Diamond"),
	OctagonThin     UMETA(DisplayName = "Octagon Thin"),
	RoundedSquareThick UMETA(DisplayName = "Rounded Square Thick"),
};

USTRUCT(BlueprintType)
struct FAutoRigBoneConfig
{
	GENERATED_BODY()

	// Exact bone name or wildcard pattern (e.g. "spine_*", "*_twist_*")
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto Control Rig")
	FString BoneNamePattern;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto Control Rig")
	EAutoRigControlShape ShapeType = EAutoRigControlShape::CircleThick;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto Control Rig")
	FLinearColor ShapeColor = FLinearColor::White;

	// Local-space offset/rotation/scale applied to the control shape mesh.
	// Use this to orient or resize the shape so it sits naturally on the bone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto Control Rig")
	FTransform ShapeTransform = FTransform::Identity;

	FAutoRigBoneConfig() {}

	FAutoRigBoneConfig(FString InPattern, EAutoRigControlShape InShape, FLinearColor InColor,
	                   FTransform InShapeTransform = FTransform::Identity)
		: BoneNamePattern(MoveTemp(InPattern))
		, ShapeType(InShape)
		, ShapeColor(InColor)
		, ShapeTransform(MoveTemp(InShapeTransform))
	{}
};
