// Copyright 2026 Parker Press. All Rights Reserved.

#pragma once

#include "AssetTypeActions_Base.h"

class USkeleton;

class FBFControlRigAssetTypeActions : public FAssetTypeActions_Base
{
public:
	virtual FText GetName() const override;
	virtual FColor GetTypeColor() const override;
	virtual UClass* GetSupportedClass() const override;
	virtual uint32 GetCategories() override;
	virtual bool HasActions(const TArray<UObject*>& InObjects) const override { return true; }
	virtual void GetActions(const TArray<UObject*>& InObjects, FToolMenuSection& Section) override;
};

class FBFControlRigExtension
{
public:
	static void Register();
	static void Unregister();

private:
	static TSharedPtr<FBFControlRigAssetTypeActions> AssetTypeActionsPtr;
};
