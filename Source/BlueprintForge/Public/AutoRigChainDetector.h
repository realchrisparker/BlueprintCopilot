// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#pragma once
#include "CoreMinimal.h"

struct FAutoRigLimbChain
{
	FName   UpperBone;
	FName   MiddleBone;
	FName   EndBone;
	FString Side;        // "L", "R", or ""
	FString PatternName; // "Arm", "Leg"

	// Computed by FAutoRigIKBuilder::Build from the skeleton bind pose.
	float LengthA = 0.f;  // upper bone length (cm)
	float LengthB = 0.f;  // lower bone length (cm)
};

class USkeleton;

class FAutoRigChainDetector
{
public:
	static TArray<FAutoRigLimbChain> Detect(USkeleton* Skeleton);

private:
	static FString StripSideSuffix(const FString& BoneName, FString& OutSide);
	static bool    MatchesPattern(const FString& Name, const FString& Pattern);
};
