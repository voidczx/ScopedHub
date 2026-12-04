// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ScopedHubTestTypes.generated.h"

USTRUCT()
struct FScopedHubTestPayload
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Count = 0;

	UPROPERTY()
	FName Label = NAME_None;

	UPROPERTY()
	TObjectPtr<UObject> ReferencedObject = nullptr;
};

USTRUCT()
struct FScopedHubTestOtherPayload
{
	GENERATED_BODY()

	UPROPERTY()
	double Weight = 0.0;
};

UCLASS()
class UScopedHubTestObject : public UObject
{
	GENERATED_BODY()
};

UCLASS()
class UScopedHubTestComponent : public UActorComponent
{
	GENERATED_BODY()
};
