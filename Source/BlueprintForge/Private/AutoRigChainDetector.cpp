// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#include "AutoRigChainDetector.h"
#include "Animation/Skeleton.h"
#include "ReferenceSkeleton.h"

struct FLimbPattern
{
	FString Upper;
	FString Middle;
	FString End;
	FString Name;
};

// Ordered most-specific first to prevent ambiguous matches
static const FLimbPattern LimbPatterns[] =
{
	// Arms
	{ TEXT("upperarm"),  TEXT("lowerarm"),  TEXT("hand"),  TEXT("Arm") },
	{ TEXT("upper_arm"), TEXT("lower_arm"), TEXT("hand"),  TEXT("Arm") },
	{ TEXT("shoulder"),  TEXT("elbow"),     TEXT("wrist"), TEXT("Arm") },

	// Legs
	{ TEXT("thigh"),     TEXT("calf"),      TEXT("foot"),  TEXT("Leg") },
	{ TEXT("upper_leg"), TEXT("lower_leg"), TEXT("foot"),  TEXT("Leg") },
	{ TEXT("hip"),       TEXT("knee"),      TEXT("ankle"), TEXT("Leg") },
	{ TEXT("upperleg"),  TEXT("lowerleg"),  TEXT("foot"),  TEXT("Leg") },
};

FString FAutoRigChainDetector::StripSideSuffix(const FString& BoneName, FString& OutSide)
{
	// Longest suffixes first so "_Left" matches before "_L"
	static const TPair<FString, FString> Suffixes[] =
	{
		{ TEXT("_Left"),  TEXT("L") }, { TEXT("_Right"),  TEXT("R") },
		{ TEXT(".Left"),  TEXT("L") }, { TEXT(".Right"),  TEXT("R") },
		{ TEXT("_left"),  TEXT("L") }, { TEXT("_right"),  TEXT("R") },
		{ TEXT("_L"),     TEXT("L") }, { TEXT("_R"),      TEXT("R") },
		{ TEXT(".L"),     TEXT("L") }, { TEXT(".R"),      TEXT("R") },
		{ TEXT("_l"),     TEXT("L") }, { TEXT("_r"),      TEXT("R") },
	};

	for (const TPair<FString, FString>& Pair : Suffixes)
	{
		if (BoneName.EndsWith(Pair.Key, ESearchCase::CaseSensitive))
		{
			OutSide = Pair.Value;
			return BoneName.LeftChop(Pair.Key.Len());
		}
	}

	OutSide = TEXT("");
	return BoneName;
}

bool FAutoRigChainDetector::MatchesPattern(const FString& Name, const FString& Pattern)
{
	return Name.Contains(Pattern, ESearchCase::IgnoreCase);
}

TArray<FAutoRigLimbChain> FAutoRigChainDetector::Detect(USkeleton* Skeleton)
{
	check(Skeleton);

	TArray<FAutoRigLimbChain> Result;

	const FReferenceSkeleton& RefSkel    = Skeleton->GetReferenceSkeleton();
	const int32               BoneCount  = RefSkel.GetRawBoneNum();

	// Build stripped name table once
	struct FBoneEntry { FName ActualName; FString Side; FString Stripped; };
	TArray<FBoneEntry> Entries;
	Entries.Reserve(BoneCount);
	for (int32 i = 0; i < BoneCount; i++)
	{
		FBoneEntry E;
		E.ActualName = RefSkel.GetBoneName(i);
		E.Stripped   = StripSideSuffix(E.ActualName.ToString(), E.Side);
		Entries.Add(MoveTemp(E));
	}

	for (const FLimbPattern& Pattern : LimbPatterns)
	{
		TMap<FString, FName> UpperBySide, MiddleBySide, EndBySide;

		for (const FBoneEntry& E : Entries)
		{
			// First match wins — the skeleton lists primary bones before twist/helper
			// variants, so we stop at the first hit to avoid "upperarm_out" beating "upperarm".
			if (MatchesPattern(E.Stripped, Pattern.Upper) && !UpperBySide.Contains(E.Side))
				UpperBySide.Add(E.Side, E.ActualName);
			if (MatchesPattern(E.Stripped, Pattern.Middle) && !MiddleBySide.Contains(E.Side))
				MiddleBySide.Add(E.Side, E.ActualName);
			if (MatchesPattern(E.Stripped, Pattern.End) && !EndBySide.Contains(E.Side))
				EndBySide.Add(E.Side, E.ActualName);
		}

		for (const TPair<FString, FName>& Pair : UpperBySide)
		{
			const FString& Side = Pair.Key;
			if (!MiddleBySide.Contains(Side) || !EndBySide.Contains(Side))
				continue;

			// Skip if a chain with this pattern+side was already registered by an earlier pattern
			const bool bAlreadyAdded = Result.ContainsByPredicate([&](const FAutoRigLimbChain& C)
			{
				return C.PatternName == Pattern.Name && C.Side == Side;
			});
			if (bAlreadyAdded)
				continue;

			FAutoRigLimbChain Chain;
			Chain.UpperBone   = Pair.Value;
			Chain.MiddleBone  = MiddleBySide[Side];
			Chain.EndBone     = EndBySide[Side];
			Chain.Side        = Side;
			Chain.PatternName = Pattern.Name;
			Result.Add(Chain);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("AutoRig: Detected %d limb chains"), Result.Num());
	for (const FAutoRigLimbChain& C : Result)
	{
		UE_LOG(LogTemp, Log, TEXT("  [%s_%s]  %s -> %s -> %s"),
			*C.PatternName, *C.Side,
			*C.UpperBone.ToString(), *C.MiddleBone.ToString(), *C.EndBone.ToString());
	}

	return Result;
}
