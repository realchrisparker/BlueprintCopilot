// Copyright 2026 Parker Press. All Rights Reserved.

#pragma once
#include "CoreMinimal.h"

struct FAutoRigLimbChain
{
	FName   UpperBone;
	FName   MiddleBone;
	FName   EndBone;
	FString Side;        // "L", "R", or ""
	FString PatternName; // "Arm", "Leg"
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
