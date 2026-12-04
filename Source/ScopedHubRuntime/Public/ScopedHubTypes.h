// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "ScopedHubTypes.generated.h"

UENUM(BlueprintType)
enum class EScopedValueKind : uint8
{
	Empty = 0,
	Bool,
	Int32,
	Int64,
	Double,
	GameplayTag,
	WeakObject,
	InstancedStruct
};

UENUM(BlueprintType)
enum class EScopedChannelCategory : uint8
{
	Unspecified = 0,
	Signal,
	State,
	Aggregator,
	Gate,
	Query
};

/**
 * Lifetime scope of a UScopedHubDomain instance:
 * - World: owned by UScopedHubSubsystem (UWorldSubsystem), wiped silently on World Deinitialize.
 * - GameInstance: owned by UScopedHubGameInstanceSubsystem (UGameInstanceSubsystem), persists across OpenLevel/ClientTravel
 *   and is wiped silently on GameInstance Deinitialize (PIE stop / shutdown). World-owned Owners contributing to a GameInstance
 *   Host are atomically revoked with notifications to surviving GI subscribers whenever their owning World deinitializes.
 */
UENUM(BlueprintType)
enum class EScopedHubDomainKind : uint8
{
	World = 0,
	GameInstance
};

class UScopedHubDomain;
class UScopedHubSubsystem;
class UScopedHubGameInstanceSubsystem;

/**
 * Non-owning zero-cost domain reference accepted by C++ TScoped*Key helpers.
 * Implicitly constructs from UScopedHubDomain*, UScopedHubSubsystem*, or UScopedHubGameInstanceSubsystem*
 * while keeping every key method non-overloaded (preserving &Key::Method pointer-to-member expressions).
 */
struct SCOPEDHUBRUNTIME_API FScopedHubRef
{
	UScopedHubDomain* Domain = nullptr;

	FScopedHubRef() = default;
	FScopedHubRef(std::nullptr_t)
		: Domain(nullptr)
	{
	}
	FScopedHubRef(UScopedHubDomain* InDomain)
		: Domain(InDomain)
	{
	}
	FScopedHubRef(UScopedHubSubsystem* InWorldHub);
	FScopedHubRef(UScopedHubGameInstanceSubsystem* InGameInstanceHub);

	explicit operator bool() const { return Domain != nullptr; }
	UScopedHubDomain* operator->() const { return Domain; }
	UScopedHubDomain* Get() const { return Domain; }
};

/** Const counterpart to FScopedHubRef for read-only TScoped*Key queries. */
struct SCOPEDHUBRUNTIME_API FConstScopedHubRef
{
	const UScopedHubDomain* Domain = nullptr;

	FConstScopedHubRef() = default;
	FConstScopedHubRef(std::nullptr_t)
		: Domain(nullptr)
	{
	}
	FConstScopedHubRef(const UScopedHubDomain* InDomain)
		: Domain(InDomain)
	{
	}
	FConstScopedHubRef(const UScopedHubSubsystem* InWorldHub);
	FConstScopedHubRef(const UScopedHubGameInstanceSubsystem* InGameInstanceHub);
	FConstScopedHubRef(FScopedHubRef InMutable)
		: Domain(InMutable.Domain)
	{
	}

	explicit operator bool() const { return Domain != nullptr; }
	const UScopedHubDomain* operator->() const { return Domain; }
	const UScopedHubDomain* Get() const { return Domain; }
};

/**
 * Opaque monotonic handle identifying a single registration (subscription, modifier, query handler, etc.)
 * inside a UScopedHubSubsystem instance. Zero means invalid.
 */
USTRUCT(BlueprintType)
struct SCOPEDHUBRUNTIME_API FScopedHubHandle
{
	GENERATED_BODY()

	FScopedHubHandle() = default;
	explicit FScopedHubHandle(uint64 InId)
		: Id(InId)
	{
	}

	bool IsValid() const { return Id != 0; }
	uint64 GetId() const { return Id; }
	void Reset() { Id = 0; }

	bool operator==(const FScopedHubHandle& Other) const { return Id == Other.Id; }
	bool operator!=(const FScopedHubHandle& Other) const { return Id != Other.Id; }

	friend uint32 GetTypeHash(const FScopedHubHandle& Handle)
	{
		return GetTypeHash(Handle.Id);
	}

private:
	uint64 Id = 0;
};

/**
 * Per-channel schema locked on first explicit registration or first use within a world.
 * Prevents cross-language readers/writers from disagreeing on value kind, struct type, or channel category.
 */
struct SCOPEDHUBRUNTIME_API FScopedChannelSchema
{
	EScopedChannelCategory Category = EScopedChannelCategory::Unspecified;
	EScopedValueKind ValueKind = EScopedValueKind::Empty;
	TWeakObjectPtr<const UScriptStruct> StructType;

	bool IsValid() const
	{
		if (Category == EScopedChannelCategory::Unspecified || Category == EScopedChannelCategory::Query)
		{
			return false;
		}
		if (Category == EScopedChannelCategory::Gate)
		{
			return ValueKind == EScopedValueKind::Bool;
		}
		if (Category == EScopedChannelCategory::Aggregator)
		{
			if (ValueKind == EScopedValueKind::Empty || ValueKind == EScopedValueKind::Bool)
			{
				return false;
			}
		}
		if (ValueKind == EScopedValueKind::Empty)
		{
			return Category == EScopedChannelCategory::Signal;
		}
		if (ValueKind == EScopedValueKind::InstancedStruct)
		{
			return StructType.IsValid();
		}
		return true;
	}

	bool Matches(const FScopedChannelSchema& Other) const
	{
		if (Category != Other.Category || ValueKind != Other.ValueKind)
		{
			return false;
		}
		if (ValueKind == EScopedValueKind::InstancedStruct)
		{
			return StructType.Get() == Other.StructType.Get();
		}
		return true;
	}

	FString ToDebugString() const;
};
