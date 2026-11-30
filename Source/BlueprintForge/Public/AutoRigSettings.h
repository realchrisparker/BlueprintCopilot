// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AutoRigBoneConfig.h"
#include "AutoRigSettings.generated.h"

UCLASS(Config=Game, defaultconfig, meta=(DisplayName="Auto Control Rig"))
class BLUEPRINTFORGE_API UAutoRigSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:

	UAutoRigSettings();

	static const UAutoRigSettings* Get() { return GetDefault<UAutoRigSettings>(); }

	// Bones in this list receive a control with the specified shape and color.
	// Bones not in the list are skipped unless bCreateControlsForUnmappedBones is enabled.
	// Supports exact names and wildcard patterns (e.g. "*_twist_*").
	UPROPERTY(Config, EditAnywhere, Category = "Auto Control Rig")
	TArray<FAutoRigBoneConfig> BoneConfigs;

	// When enabled, any bone not matched by BoneConfigs still receives a control
	// using the default shape and color. Useful for custom skeletons with unmapped bones.
	UPROPERTY(Config, EditAnywhere, Category = "Auto Control Rig")
	bool bCreateControlsForUnmappedBones = false;

	// Shape used for controls when bCreateControlsForUnmappedBones is true.
	UPROPERTY(Config, EditAnywhere, Category = "Auto Control Rig", meta=(EditCondition="bCreateControlsForUnmappedBones"))
	EAutoRigControlShape UnmappedBoneShape = EAutoRigControlShape::CircleThin;

	// Color used for controls when bCreateControlsForUnmappedBones is true.
	UPROPERTY(Config, EditAnywhere, Category = "Auto Control Rig", meta=(EditCondition="bCreateControlsForUnmappedBones"))
	FLinearColor UnmappedBoneColor = FLinearColor(0.5f, 0.5f, 0.5f, 1.f);

protected:

	virtual FName GetCategoryName() const override { return TEXT("Blueprint Forge"); }
};
