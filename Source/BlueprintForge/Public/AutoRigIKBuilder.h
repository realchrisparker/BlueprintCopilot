// Copyright 2026 Parker Press. All Rights Reserved.

#pragma once
#include "CoreMinimal.h"
#include "AutoRigChainDetector.h"

class UControlRigBlueprint;
class USkeleton;

class FAutoRigIKBuilder
{
public:
	static void Build(
		UControlRigBlueprint*            RigBlueprint,
		USkeleton*                       Skeleton,
		const TArray<FAutoRigLimbChain>& Chains);

private:
	static FVector ComputePolePosition(
		const FTransform& UpperGlobal,
		const FTransform& MiddleGlobal,
		const FTransform& EndGlobal);
};
