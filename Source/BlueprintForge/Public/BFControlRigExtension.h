// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

#pragma once

#include "CoreMinimal.h"

/**
 * Adds "Auto Control Rig" to the Content Browser right-click menu of Skeleton assets.
 *
 * It is a plain menu entry (UToolMenus), not Asset Type Actions: registering Asset Type Actions for USkeleton takes over how
 * skeletons open, and they then open in the Details-only generic asset editor instead of Epic's Skeleton editor.
 */
class FBFControlRigExtension
{
public:
	static void Register();
	static void Unregister();

private:
	static void RegisterMenus();

	static FDelegateHandle StartupCallbackHandle;
};
