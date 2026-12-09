// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "ScopedHubTestTypes.generated.h"

UENUM()
enum class EScopedHubTestItemKind : uint8
{
	None = 0,
	Consumable = 1,
	Equipment = 2,
	Accessory = 3
};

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
struct FScopedHubTestRoutedRequest
{
	GENERATED_BODY()

	UPROPERTY()
	int32 ItemId = 0;

	UPROPERTY()
	int64 EntityUid = 0;

	UPROPERTY()
	EScopedHubTestItemKind ItemKind = EScopedHubTestItemKind::None;

	UPROPERTY()
	FGameplayTag CategoryTag;

	UPROPERTY()
	FName ContextLabel = NAME_None;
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
