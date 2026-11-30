// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#pragma once
#include "CoreMinimal.h"
#include "AutoRigChainDetector.h"

class UControlRigBlueprint;
class USkeleton;
class URigVMUnitNode;

class FAutoRigIKGraphBuilder
{
public:
	// LastFKNode: final SetTransform node from BuildFKGraph — IK execution chains from it
	static void Build(
		UControlRigBlueprint*            RigBlueprint,
		const TArray<FAutoRigLimbChain>& Chains,
		URigVMUnitNode*                  LastFKNode);
};
