// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Influence/ScopedHubInfluenceTypes.h"
#include "Query/ScopedHubQueryTypes.h"
#include "ScopedHubDomain.h"
#include "ScopedHubTypes.h"
#include "ScopedHubValue.h"
#include "UObject/ObjectKey.h"

class AActor;
class UActorComponent;
class UGameInstance;
class UWorld;

// ---- Observe Facility Internal Slot Structures ----

struct FScopedHubStateCallbackBox
{
	TFunction<void(const FScopedValueView&)> OnValue;
	TFunction<void()> OnCleared;
	bool bRevoked = false;
};

struct FScopedHubStateSubscriberEntry
{
	uint64 HandleId = 0;
	bool bHasOwner = false;
	FObjectKey OwnerKey;
	TWeakObjectPtr<UObject> WeakOwner;
	TSharedPtr<FScopedHubStateCallbackBox> Callback;
};

struct FScopedHubStateSlot
{
	bool bHasValue = false;
	FScopedValue Value;
	bool bHasValueOwner = false;
	FObjectKey ValueOwnerKey;
	TWeakObjectPtr<UObject> WeakValueOwner;
	TArray<FScopedHubStateSubscriberEntry> Subscribers;

	bool IsEmpty() const { return !bHasValue && Subscribers.IsEmpty(); }
};

struct FScopedHubSignalCallbackBox
{
	TFunction<void(const FScopedValueView&)> OnSignal;
	bool bRevoked = false;
};

struct FScopedHubSignalSubscriberEntry
{
	uint64 HandleId = 0;
	bool bHasOwner = false;
	bool bOnce = false;
	FObjectKey OwnerKey;
	TWeakObjectPtr<UObject> WeakOwner;
	TSharedPtr<FScopedHubSignalCallbackBox> Callback;
};

struct FScopedHubSignalSlot
{
	TArray<FScopedHubSignalSubscriberEntry> Subscribers;

	bool IsEmpty() const { return Subscribers.IsEmpty(); }
};

// ---- Influence Facility Internal Slot Structures ----

struct FScopedHubGateLeaseEntry
{
	uint64 HandleId = 0;
	bool bHasOwner = false;
	FObjectKey OwnerKey;
	TWeakObjectPtr<UObject> WeakOwner;
	FName Reason = NAME_None;
};

struct FScopedHubGateCallbackBox
{
	TFunction<void(bool)> OnChanged;
	bool bRevoked = false;
};

struct FScopedHubGateSubscriberEntry
{
	uint64 HandleId = 0;
	bool bHasOwner = false;
	FObjectKey OwnerKey;
	TWeakObjectPtr<UObject> WeakOwner;
	TSharedPtr<FScopedHubGateCallbackBox> Callback;
};

struct FScopedHubGateSlot
{
	TArray<FScopedHubGateLeaseEntry> Leases;
	TArray<FScopedHubGateSubscriberEntry> Subscribers;
	uint64 Revision = 0;

	bool IsActive() const { return !Leases.IsEmpty(); }
	bool IsEmpty() const { return Leases.IsEmpty() && Subscribers.IsEmpty(); }
};

struct FScopedHubAggregatorModifierEntry
{
	uint64 HandleId = 0;
	bool bHasOwner = false;
	FObjectKey OwnerKey;
	TWeakObjectPtr<UObject> WeakOwner;
	EScopedAggregatorOp Op = EScopedAggregatorOp::Add;
	int32 Priority = 0;
	FName Reason = NAME_None;
	FScopedValue Magnitude;
};

struct FScopedHubAggregatorCallbackBox
{
	TFunction<void(const FScopedValueView&)> OnValue;
	TFunction<void()> OnCleared;
	bool bRevoked = false;
};

struct FScopedHubAggregatorSubscriberEntry
{
	uint64 HandleId = 0;
	bool bHasOwner = false;
	FObjectKey OwnerKey;
	TWeakObjectPtr<UObject> WeakOwner;
	TSharedPtr<FScopedHubAggregatorCallbackBox> Callback;
};

struct FScopedHubAggregatorSlot
{
	bool bHasBase = false;
	FScopedValue BaseValue;
	bool bHasBaseOwner = false;
	FObjectKey BaseOwnerKey;
	TWeakObjectPtr<UObject> WeakBaseOwner;

	TArray<FScopedHubAggregatorModifierEntry> Modifiers;

	bool bHasEffectiveValue = false;
	FScopedValue EffectiveValue;

	TArray<FScopedHubAggregatorSubscriberEntry> Subscribers;
	uint64 Revision = 0;

	bool IsEmpty() const { return !bHasBase && Modifiers.IsEmpty() && Subscribers.IsEmpty(); }
};

// ---- Query Facility Internal Slot Structures ----

struct FScopedHubQueryTagPrefixEntry
{
	FGameplayTag Tag;
	uint32 Depth = 0;
};

struct FScopedHubQueryCompiledMatcher
{
	int32 Priority = 0;
	bool bFallback = false;
	TArray<int32> ExactInt32s;
	TArray<FScopedQueryInt32Range> Int32Ranges;
	TArray<int64> ExactInt64s;
	TArray<FScopedQueryInt64Range> Int64Ranges;
	TArray<FGameplayTag> ExactTags;
	TArray<FScopedHubQueryTagPrefixEntry> TagPrefixes;
};

struct FScopedHubQueryHandlerBox
{
	TFunction<bool(const FScopedValueView& Request, FScopedValue& OutResponse)> Handler;
	bool bRevoked = false;
};

struct FScopedHubQueryHandlerEntry
{
	uint64 HandleId = 0;
	bool bHasOwner = false;
	FObjectKey OwnerKey;
	TWeakObjectPtr<UObject> WeakOwner;
	FName Reason = NAME_None;
	FScopedHubQueryCompiledMatcher Matcher;
	TSharedPtr<FScopedHubQueryHandlerBox> HandlerBox;
};

struct FScopedHubQuerySlot
{
	TArray<FScopedHubQueryHandlerEntry, TInlineAllocator<1>> Handlers;

	bool IsEmpty() const { return Handlers.IsEmpty(); }
};

// ---- Unified Host Bucket & Shared Core Indexes ----

struct FScopedHubHostBucket
{
	TWeakObjectPtr<UObject> HostObject;
	bool bBoundActorEndPlay = false;
	int32 ExternalHostToken = 0;

	// Observe facility buckets
	TMap<FGameplayTag, FScopedHubStateSlot> StateSlots;
	TMap<FGameplayTag, FScopedHubSignalSlot> SignalSlots;

	// Influence facility buckets
	TMap<FGameplayTag, FScopedHubGateSlot> GateSlots;
	TMap<FGameplayTag, FScopedHubAggregatorSlot> AggregatorSlots;

	// Query facility buckets
	TMap<FGameplayTag, FScopedHubQuerySlot> QuerySlots;

	bool IsEmpty() const
	{
		return ExternalHostToken == 0
			&& StateSlots.IsEmpty()
			&& SignalSlots.IsEmpty()
			&& GateSlots.IsEmpty()
			&& AggregatorSlots.IsEmpty()
			&& QuerySlots.IsEmpty();
	}
};

enum class EScopedHubHandleKind : uint8
{
	StateSubscriber = 0,
	SignalSubscriber,
	GateLease,
	GateSubscriber,
	AggregatorModifier,
	AggregatorSubscriber,
	QueryHandler
};

struct FScopedHubHandleRecord
{
	uint64 HandleId = 0;
	FObjectKey HostKey;
	FGameplayTag ChannelTag;
	EScopedChannelCategory Category = EScopedChannelCategory::State;
	EScopedHubHandleKind HandleKind = EScopedHubHandleKind::StateSubscriber;
	bool bHasOwner = false;
	FObjectKey OwnerKey;
};

struct FScopedHubTrackedComponentOwner
{
	FObjectKey OwnerKey;
	TWeakObjectPtr<UActorComponent> Component;
	bool bWasRegistered = false;
};

struct FScopedHubDispatchFrame
{
	EScopedChannelCategory Category = EScopedChannelCategory::Unspecified;
	FGameplayTag Channel;
	const TCHAR* Phase = TEXT("");
};

/**
 * Game-thread dispatch context shared across all UScopedHubDomain instances (World and GameInstance),
 * ensuring cross-domain cyclic chains (e.g., GI State -> World Signal -> GI Query) are caught within MaxDispatchDepth.
 */
struct FScopedHubDispatchContext
{
	TArray<FScopedHubDispatchFrame, TInlineAllocator<UScopedHubDomain::MaxDispatchDepth>> ActiveDispatchStack;
	int32 DispatchDepth = 0;

	static FScopedHubDispatchContext& Get();
};

/** Allocates a process-unique monotonic handle ID (bit 63 set for GameInstance domain handles to prevent cross-domain collisions). */
uint64 AllocateScopedHubHandleId(EScopedHubDomainKind DomainKind);

struct FScopedHubExternalLifecycleListener
{
	int32 ListenerId = 0;
	TFunction<void(int32, bool)> OnHostRemoved;
	TFunction<void(int32)> OnOwnerRevoked;
	TFunction<void()> OnDomainDeinitializing;
};

using FScopedHubHostChannelPair = TPair<FObjectKey, FGameplayTag>;

/**
 * Private Pimpl backing store owned by UScopedHubDomain (World or GameInstance).
 * Keeps internal per-facility slot types completely out of public headers.
 */
struct FScopedHubStorage
{
	EScopedHubDomainKind DomainKind = EScopedHubDomainKind::World;
	TWeakObjectPtr<UWorld> OwningWorld;
	TWeakObjectPtr<UGameInstance> OwningGameInstance;

	TMap<FGameplayTag, FScopedChannelSchema> ChannelSchemas;
	TMap<FGameplayTag, FScopedQuerySchema> QuerySchemas;
	TMap<FGameplayTag, const FProperty*> QueryRouteKeyProperties;
	TMap<FObjectKey, FScopedHubHostBucket> HostBuckets;
	TMap<uint64, FScopedHubHandleRecord> ActiveHandles;
	TMap<FObjectKey, TArray<uint64>> OwnerHandles;
	TMap<FObjectKey, TArray<FScopedHubHostChannelPair>> OwnerStateSlots;
	TMap<FObjectKey, TArray<FScopedHubHostChannelPair>> OwnerAggregatorBases;
	TMap<FObjectKey, FScopedHubTrackedComponentOwner> TrackedComponentOwners;
	// Tracks non-Actor / non-Component plain UObject owners so PostGC / SweepInvalidComponentOwners
	// automatically reclaims their leases, modifiers, owned state, and query handlers after GC/MarkAsGarbage.
	TMap<FObjectKey, TWeakObjectPtr<UObject>> TrackedWeakOwners;

	// Owner lifecycle tracking:
	// - WorldTrackedOwners / OwnerToWorldKey (GI domain): enables atomic batched revocation on World Deinitialize.
	// - TrackedOwnerActors / TrackedOwnerActorDependents (World & GI domains): enables immediate mid-level cleanup
	//   on Actor EndPlay/Destroy for both cross-Host World owners and World->GI cross-lifetime owners.
	TMap<FObjectKey, TSet<FObjectKey>> WorldTrackedOwners;
	TMap<FObjectKey, FObjectKey> OwnerToWorldKey;
	TMap<FObjectKey, TWeakObjectPtr<AActor>> TrackedOwnerActors;
	TMap<FObjectKey, TSet<FObjectKey>> TrackedOwnerActorDependents;
	TMap<FObjectKey, FObjectKey> OwnerToTrackedActorKey;

	TMap<int32, FObjectKey> ExternalHostTokenToKey;
	TMap<FObjectKey, int32> ExternalOwnerTokens;
	TMap<int32, FObjectKey> ExternalOwnerTokenToKey;
	TArray<FScopedHubExternalLifecycleListener> ExternalLifecycleListeners;
	TSet<FObjectKey> RemovingHostKeys;

	int32 NextExternalListenerId = 1;
	bool bIsDeinitializing = false;
#if WITH_DEV_AUTOMATION_TESTS
	bool bSuppressCycleEnsureForTests = false;
#endif
};

namespace ScopedHubAggregatorInternal
{
	/** Pure deterministic evaluator implemented in Influence/ScopedHubAggregator.cpp. Returns true iff EffectiveValue is Present. */
	bool EvaluateSlot(const FScopedHubAggregatorSlot& Slot, FScopedValue& OutEffectiveValue);
}
