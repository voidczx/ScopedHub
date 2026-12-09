// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubDomain.h"
#include "ScopedHubGameInstanceSubsystem.h"
#include "ScopedHubModule.h"
#include "ScopedHubStorage.h"
#include "ScopedHubSubsystem.h"
#include "Components/ActorComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/ThreadSafeCounter64.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/UObjectGlobals.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace ScopedHubDomainPrivate
{
	static const TCHAR* CategoryName(EScopedChannelCategory Category)
	{
		switch (Category)
		{
		case EScopedChannelCategory::Signal:     return TEXT("Signal");
		case EScopedChannelCategory::State:      return TEXT("State");
		case EScopedChannelCategory::Aggregator: return TEXT("Aggregator");
		case EScopedChannelCategory::Gate:       return TEXT("Gate");
		case EScopedChannelCategory::Query:      return TEXT("Query");
		default:                                 return TEXT("Unknown");
		}
	}

	static FThreadSafeCounter64 GlobalHandleCounter(0);
}

FScopedHubDispatchContext& FScopedHubDispatchContext::Get()
{
	check(IsInGameThread());
	static FScopedHubDispatchContext Instance;
	return Instance;
}

uint64 AllocateScopedHubHandleId(EScopedHubDomainKind DomainKind)
{
	const uint64 Seq = static_cast<uint64>(ScopedHubDomainPrivate::GlobalHandleCounter.Increment()) & 0x7FFFFFFFFFFFFFFFULL;
	const uint64 NonZeroSeq = (Seq == 0) ? 1ULL : Seq;
	return (DomainKind == EScopedHubDomainKind::GameInstance)
		? (NonZeroSeq | (1ULL << 63))
		: NonZeroSeq;
}

UScopedHubDomain::UScopedHubDomain()
	: Storage(MakePimpl<FScopedHubStorage>())
{
}

UScopedHubDomain::~UScopedHubDomain() = default;

bool UScopedHubDomain::ResolveObjectOwnership(const UObject* Obj, UWorld*& OutWorld, UGameInstance*& OutGameInstance)
{
	OutWorld = nullptr;
	OutGameInstance = nullptr;
	if (!Obj)
	{
		return false;
	}

	// Step 1: World ownership takes precedence over GameInstance ownership.
	if (const UWorld* AsWorld = Cast<UWorld>(Obj))
	{
		OutWorld = const_cast<UWorld*>(AsWorld);
		OutGameInstance = OutWorld->GetGameInstance();
		return true;
	}
	if (const AActor* AsActor = Cast<AActor>(Obj))
	{
		OutWorld = AsActor->GetWorld();
		OutGameInstance = OutWorld ? OutWorld->GetGameInstance() : nullptr;
		return OutWorld != nullptr;
	}
	if (const UActorComponent* AsComp = Cast<UActorComponent>(Obj))
	{
		OutWorld = AsComp->GetWorld();
		OutGameInstance = OutWorld ? OutWorld->GetGameInstance() : nullptr;
		return OutWorld != nullptr;
	}
	if (const UWorldSubsystem* AsWorldSub = Cast<UWorldSubsystem>(Obj))
	{
		OutWorld = AsWorldSub->GetWorld();
		OutGameInstance = OutWorld ? OutWorld->GetGameInstance() : nullptr;
		return OutWorld != nullptr;
	}
	if (UWorld* OuterWorld = Obj->GetTypedOuter<UWorld>())
	{
		OutWorld = OuterWorld;
		OutGameInstance = OuterWorld->GetGameInstance();
		return true;
	}

	// Step 2: GameInstance ownership (must precede Obj->GetWorld() because UGameInstance::GetWorld() returns active world).
	if (const UGameInstance* AsGI = Cast<UGameInstance>(Obj))
	{
		OutGameInstance = const_cast<UGameInstance*>(AsGI);
		return true;
	}
	if (const UGameInstanceSubsystem* AsGISub = Cast<UGameInstanceSubsystem>(Obj))
	{
		OutGameInstance = AsGISub->GetGameInstance();
		return OutGameInstance != nullptr;
	}
	if (const ULocalPlayer* AsLocalPlayer = Cast<ULocalPlayer>(Obj))
	{
		OutGameInstance = AsLocalPlayer->GetGameInstance();
		return OutGameInstance != nullptr;
	}
	if (UGameInstance* OuterGI = Obj->GetTypedOuter<UGameInstance>())
	{
		OutGameInstance = OuterGI;
		return true;
	}

	// Step 3: Fallback for custom UObjects implementing GetWorld() without a UWorld Outer.
	if (UWorld* FallbackWorld = Obj->GetWorld())
	{
		OutWorld = FallbackWorld;
		OutGameInstance = FallbackWorld->GetGameInstance();
		return true;
	}

	return false;
}

UScopedHubDomain* UScopedHubDomain::Get(const UObject* HostOrContext)
{
	if (!HostOrContext)
	{
		return nullptr;
	}
	if (const UScopedHubDomain* AsDomain = Cast<UScopedHubDomain>(HostOrContext))
	{
		return const_cast<UScopedHubDomain*>(AsDomain);
	}
	if (const UScopedHubSubsystem* AsWorldHub = Cast<UScopedHubSubsystem>(HostOrContext))
	{
		return AsWorldHub->GetDomain();
	}
	if (const UScopedHubGameInstanceSubsystem* AsGIHub = Cast<UScopedHubGameInstanceSubsystem>(HostOrContext))
	{
		return AsGIHub->GetDomain();
	}

	UWorld* World = nullptr;
	UGameInstance* GameInstance = nullptr;
	if (!ResolveObjectOwnership(HostOrContext, World, GameInstance))
	{
		return nullptr;
	}

	if (World)
	{
		UScopedHubSubsystem* WorldHub = World->GetSubsystem<UScopedHubSubsystem>();
		return WorldHub ? WorldHub->GetDomain() : nullptr;
	}
	if (GameInstance)
	{
		UScopedHubGameInstanceSubsystem* GIHub = GameInstance->GetSubsystem<UScopedHubGameInstanceSubsystem>();
		return GIHub ? GIHub->GetDomain() : nullptr;
	}
	return nullptr;
}

UScopedHubDomain* UScopedHubDomain::GetForWorld(const UObject* WorldContextObject)
{
	if (!WorldContextObject)
	{
		return nullptr;
	}
	if (const UScopedHubDomain* AsDomain = Cast<UScopedHubDomain>(WorldContextObject))
	{
		return AsDomain->GetDomainKind() == EScopedHubDomainKind::World ? const_cast<UScopedHubDomain*>(AsDomain) : nullptr;
	}
	UScopedHubSubsystem* WorldHub = UScopedHubSubsystem::Get(WorldContextObject);
	return WorldHub ? WorldHub->GetDomain() : nullptr;
}

UScopedHubDomain* UScopedHubDomain::GetForGameInstance(const UObject* Context)
{
	if (!Context)
	{
		return nullptr;
	}
	if (const UScopedHubDomain* AsDomain = Cast<UScopedHubDomain>(Context))
	{
		return AsDomain->GetDomainKind() == EScopedHubDomainKind::GameInstance ? const_cast<UScopedHubDomain*>(AsDomain) : nullptr;
	}
	UScopedHubGameInstanceSubsystem* GIHub = UScopedHubGameInstanceSubsystem::Get(Context);
	return GIHub ? GIHub->GetDomain() : nullptr;
}

void UScopedHubDomain::InitializeDomain(EScopedHubDomainKind InKind, UWorld* InOwningWorld, UGameInstance* InOwningGameInstance)
{
	Storage->DomainKind = InKind;
	Storage->OwningWorld = InOwningWorld;
	Storage->OwningGameInstance = InOwningGameInstance;
	Storage->bIsDeinitializing = false;

	if (!PostGCHandle.IsValid())
	{
		PostGCHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddUObject(this, &UScopedHubDomain::HandlePostGarbageCollect);
	}
}

void UScopedHubDomain::ShutdownDomain()
{
	Storage->bIsDeinitializing = true;

	if (PostGCHandle.IsValid())
	{
		FCoreUObjectDelegates::GetPostGarbageCollect().Remove(PostGCHandle);
		PostGCHandle.Reset();
	}

	// Notify external runtime lifecycle listeners before clearing buckets/closures so they can
	// wipe their per-domain tables and release cross-domain world owners cleanly.
	TArray<FScopedHubExternalLifecycleListener> PendingDeinitListeners = MoveTemp(Storage->ExternalLifecycleListeners);
	Storage->ExternalLifecycleListeners.Empty();
	for (FScopedHubExternalLifecycleListener& Listener : PendingDeinitListeners)
	{
		if (Listener.OnDomainDeinitializing)
		{
			Listener.OnDomainDeinitializing();
		}
		Listener.OnHostRemoved = nullptr;
		Listener.OnOwnerRevoked = nullptr;
		Listener.OnDomainDeinitializing = nullptr;
	}
	PendingDeinitListeners.Empty();

	// Unbind tracked cross-domain Owner Actor delegates.
	for (TPair<FObjectKey, TWeakObjectPtr<AActor>>& ActorPair : Storage->TrackedOwnerActors)
	{
		if (AActor* Actor = ActorPair.Value.Get())
		{
			if (IsValid(Actor))
			{
				Actor->OnEndPlay.RemoveDynamic(this, &UScopedHubDomain::HandleOwnerActorEndPlay);
				Actor->OnDestroyed.RemoveDynamic(this, &UScopedHubDomain::HandleOwnerActorDestroyed);
			}
		}
	}

	// Unbind Actor delegates from any still-valid host actors and explicitly release all callback closures.
	for (TPair<FObjectKey, FScopedHubHostBucket>& BucketPair : Storage->HostBuckets)
	{
		FScopedHubHostBucket& Bucket = BucketPair.Value;
		if (Bucket.bBoundActorEndPlay)
		{
			if (AActor* Actor = Cast<AActor>(Bucket.HostObject.Get()))
			{
				if (IsValid(Actor))
				{
					Actor->OnEndPlay.RemoveDynamic(this, &UScopedHubDomain::HandleHostActorEndPlay);
					Actor->OnDestroyed.RemoveDynamic(this, &UScopedHubDomain::HandleHostActorDestroyed);
				}
			}
		}
		for (TPair<FGameplayTag, FScopedHubStateSlot>& SlotPair : Bucket.StateSlots)
		{
			for (FScopedHubStateSubscriberEntry& Sub : SlotPair.Value.Subscribers)
			{
				if (Sub.Callback.IsValid())
				{
					Sub.Callback->bRevoked = true;
					Sub.Callback->OnValue = nullptr;
					Sub.Callback->OnCleared = nullptr;
				}
			}
		}
		for (TPair<FGameplayTag, FScopedHubSignalSlot>& SlotPair : Bucket.SignalSlots)
		{
			for (FScopedHubSignalSubscriberEntry& Sub : SlotPair.Value.Subscribers)
			{
				if (Sub.Callback.IsValid())
				{
					Sub.Callback->bRevoked = true;
					Sub.Callback->OnSignal = nullptr;
				}
			}
		}
		for (TPair<FGameplayTag, FScopedHubGateSlot>& SlotPair : Bucket.GateSlots)
		{
			for (FScopedHubGateSubscriberEntry& Sub : SlotPair.Value.Subscribers)
			{
				if (Sub.Callback.IsValid())
				{
					Sub.Callback->bRevoked = true;
					Sub.Callback->OnChanged = nullptr;
				}
			}
		}
		for (TPair<FGameplayTag, FScopedHubAggregatorSlot>& SlotPair : Bucket.AggregatorSlots)
		{
			for (FScopedHubAggregatorSubscriberEntry& Sub : SlotPair.Value.Subscribers)
			{
				if (Sub.Callback.IsValid())
				{
					Sub.Callback->bRevoked = true;
					Sub.Callback->OnValue = nullptr;
					Sub.Callback->OnCleared = nullptr;
				}
			}
		}
		for (TPair<FGameplayTag, FScopedHubQuerySlot>& SlotPair : Bucket.QuerySlots)
		{
			for (FScopedHubQueryHandlerEntry& Entry : SlotPair.Value.Handlers)
			{
				if (Entry.HandlerBox.IsValid())
				{
					Entry.HandlerBox->bRevoked = true;
					Entry.HandlerBox->Handler = nullptr;
				}
			}
		}
	}

	Storage->HostBuckets.Empty();
	Storage->ActiveHandles.Empty();
	Storage->OwnerHandles.Empty();
	Storage->OwnerStateSlots.Empty();
	Storage->OwnerAggregatorBases.Empty();
	Storage->TrackedComponentOwners.Empty();
	Storage->TrackedWeakOwners.Empty();
	Storage->WorldTrackedOwners.Empty();
	Storage->OwnerToWorldKey.Empty();
	Storage->TrackedOwnerActors.Empty();
	Storage->TrackedOwnerActorDependents.Empty();
	Storage->OwnerToTrackedActorKey.Empty();
	Storage->ExternalHostTokenToKey.Empty();
	Storage->ExternalOwnerTokens.Empty();
	Storage->ExternalOwnerTokenToKey.Empty();
	Storage->RemovingHostKeys.Empty();
	Storage->ChannelSchemas.Empty();
	Storage->QuerySchemas.Empty();
	Storage->QueryRouteKeyProperties.Empty();
}

void UScopedHubDomain::HandleWorldDeinitializing(UWorld* DyingWorld)
{
	if (!DyingWorld || IsDomainTearingDown() || Storage->DomainKind != EScopedHubDomainKind::GameInstance)
	{
		return;
	}

	const FObjectKey WorldKey(DyingWorld);
	TSet<FObjectKey> DyingWorldOwners;
	if (!Storage->WorldTrackedOwners.RemoveAndCopyValue(WorldKey, DyingWorldOwners) || DyingWorldOwners.IsEmpty())
	{
		return;
	}

	TArray<FObjectKey> OwnerKeys;
	OwnerKeys.Reserve(DyingWorldOwners.Num());
	for (const FObjectKey& OwnerKey : DyingWorldOwners)
	{
		Storage->OwnerToWorldKey.Remove(OwnerKey);
		OwnerKeys.Add(OwnerKey);
	}

	RevokeOwnerKeysBatch(OwnerKeys);
}

EScopedHubDomainKind UScopedHubDomain::GetDomainKind() const
{
	return Storage->DomainKind;
}

UWorld* UScopedHubDomain::GetOwningWorld() const
{
	return Storage->OwningWorld.Get();
}

UGameInstance* UScopedHubDomain::GetOwningGameInstance() const
{
	if (UGameInstance* CachedGI = Storage->OwningGameInstance.Get())
	{
		return CachedGI;
	}
	if (Storage->DomainKind == EScopedHubDomainKind::World)
	{
		if (UWorld* World = Storage->OwningWorld.Get())
		{
			return World->GetGameInstance();
		}
	}
	return nullptr;
}

void UScopedHubDomain::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	if (UScopedHubDomain* This = Cast<UScopedHubDomain>(InThis))
	{
		if (This->Storage)
		{
			for (TPair<FObjectKey, FScopedHubHostBucket>& BucketPair : This->Storage->HostBuckets)
			{
				for (TPair<FGameplayTag, FScopedHubStateSlot>& SlotPair : BucketPair.Value.StateSlots)
				{
					if (SlotPair.Value.bHasValue)
					{
						SlotPair.Value.Value.AddReferencedObjects(Collector);
					}
				}
				for (TPair<FGameplayTag, FScopedHubAggregatorSlot>& SlotPair : BucketPair.Value.AggregatorSlots)
				{
					FScopedHubAggregatorSlot& Slot = SlotPair.Value;
					if (Slot.bHasBase)
					{
						Slot.BaseValue.AddReferencedObjects(Collector);
					}
					if (Slot.bHasEffectiveValue)
					{
						Slot.EffectiveValue.AddReferencedObjects(Collector);
					}
					for (FScopedHubAggregatorModifierEntry& Mod : Slot.Modifiers)
					{
						Mod.Magnitude.AddReferencedObjects(Collector);
					}
				}
			}
		}
	}
	Super::AddReferencedObjects(InThis, Collector);
}

// ---- Domain & Schema Validation ----

bool UScopedHubDomain::ValidateHostDomain(UObject* Host, const TCHAR* Caller, FGameplayTag Channel) const
{
	if (!IsValid(Host))
	{
		return false;
	}

	UWorld* HostWorld = nullptr;
	UGameInstance* HostGI = nullptr;
	const bool bClassified = ResolveObjectOwnership(Host, HostWorld, HostGI);
	if (!bClassified)
	{
		// Unclassified transient UObject Hosts (e.g., NewObject<>(GetTransientPackage()) in tests) remain allowed on either domain.
		return true;
	}

	if (Storage->DomainKind == EScopedHubDomainKind::World)
	{
		if (!HostWorld && HostGI)
		{
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::%s] Domain mismatch on channel '%s': GameInstance-scoped Host '%s' cannot be used on a World domain. Use UScopedHubGameInstanceSubsystem or UScopedHubDomain::Get(Host)."),
				Caller, *Channel.ToString(), *Host->GetName());
			return false;
		}
		if (HostWorld && Storage->OwningWorld.IsValid() && HostWorld != Storage->OwningWorld.Get())
		{
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::%s] Domain mismatch on channel '%s': Host '%s' belongs to a different UWorld than this World domain."),
				Caller, *Channel.ToString(), *Host->GetName());
			return false;
		}
		return true;
	}

	// GameInstance domain: reject World-scoped Hosts and Hosts from a foreign GameInstance.
	if (HostWorld)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::%s] Domain mismatch on channel '%s': World-scoped Host '%s' cannot be used on a GameInstance domain. Use UScopedHubSubsystem (World domain)."),
			Caller, *Channel.ToString(), *Host->GetName());
		return false;
	}
	if (HostGI && Storage->OwningGameInstance.IsValid() && HostGI != Storage->OwningGameInstance.Get())
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::%s] Domain mismatch on channel '%s': Host '%s' belongs to a different UGameInstance than this GameInstance domain."),
			Caller, *Channel.ToString(), *Host->GetName());
		return false;
	}
	return true;
}

bool UScopedHubDomain::RegisterChannelSchema(FGameplayTag Channel, const FScopedChannelSchema& Schema)
{
	if (!Channel.IsValid())
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterChannelSchema] Channel tag is invalid. Register the tag via GameplayTags (ini, DataTable, or native tag) before use."));
		return false;
	}
	if (!Schema.IsValid())
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterChannelSchema] Invalid schema %s for channel '%s'."), *Schema.ToDebugString(), *Channel.ToString());
		return false;
	}

	if (const FScopedQuerySchema* ExistingQuery = Storage->QuerySchemas.Find(Channel))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterChannelSchema] Schema conflict on channel '%s': existing=%s, requested=%s."),
			*Channel.ToString(), *ExistingQuery->ToDebugString(), *Schema.ToDebugString());
		return false;
	}

	if (const FScopedChannelSchema* Existing = Storage->ChannelSchemas.Find(Channel))
	{
		if (Existing->Matches(Schema))
		{
			return true;
		}
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterChannelSchema] Schema conflict on channel '%s': existing=%s, requested=%s."),
			*Channel.ToString(), *Existing->ToDebugString(), *Schema.ToDebugString());
		return false;
	}

	Storage->ChannelSchemas.Add(Channel, Schema);
	return true;
}

bool UScopedHubDomain::GetChannelSchema(FGameplayTag Channel, FScopedChannelSchema& OutSchema) const
{
	if (const FScopedChannelSchema* Found = Storage->ChannelSchemas.Find(Channel))
	{
		OutSchema = *Found;
		return true;
	}
	return false;
}

bool UScopedHubDomain::EnsureOrValidateSchema(FGameplayTag Channel, const FScopedChannelSchema& ExpectedSchema)
{
	return RegisterChannelSchema(Channel, ExpectedSchema);
}

bool UScopedHubDomain::ValidateSchemaIfRegistered(FGameplayTag Channel, const FScopedChannelSchema& ExpectedSchema) const
{
	if (!Channel.IsValid())
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem] Channel tag is invalid."));
		return false;
	}
	if (const FScopedQuerySchema* ExistingQuery = Storage->QuerySchemas.Find(Channel))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem] Schema mismatch on channel '%s': registered=%s, requested=%s."),
			*Channel.ToString(), *ExistingQuery->ToDebugString(), *ExpectedSchema.ToDebugString());
		return false;
	}
	if (const FScopedChannelSchema* Existing = Storage->ChannelSchemas.Find(Channel))
	{
		if (!Existing->Matches(ExpectedSchema))
		{
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem] Schema mismatch on channel '%s': registered=%s, requested=%s."),
				*Channel.ToString(), *Existing->ToDebugString(), *ExpectedSchema.ToDebugString());
			return false;
		}
	}
	return true;
}

bool UScopedHubDomain::ValidateCategoryIfRegistered(FGameplayTag Channel, EScopedChannelCategory ExpectedCategory) const
{
	if (!Channel.IsValid())
	{
		return false;
	}
	if (const FScopedQuerySchema* ExistingQuery = Storage->QuerySchemas.Find(Channel))
	{
		if (ExpectedCategory != EScopedChannelCategory::Query)
		{
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem] Category mismatch on channel '%s': registered=%s, expected=%s."),
				*Channel.ToString(), *ExistingQuery->ToDebugString(), ScopedHubDomainPrivate::CategoryName(ExpectedCategory));
			return false;
		}
		return true;
	}
	if (const FScopedChannelSchema* Existing = Storage->ChannelSchemas.Find(Channel))
	{
		if (Existing->Category != ExpectedCategory)
		{
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem] Category mismatch on channel '%s': registered=%s, expected=%s."),
				*Channel.ToString(), *Existing->ToDebugString(), ScopedHubDomainPrivate::CategoryName(ExpectedCategory));
			return false;
		}
	}
	return true;
}

// ---- Host Bucket & Lifecycle Management ----

bool UScopedHubDomain::IsHostBeingRemoved(FObjectKey HostKey) const
{
	return !Storage->RemovingHostKeys.IsEmpty() && Storage->RemovingHostKeys.Contains(HostKey);
}

bool UScopedHubDomain::IsDomainTearingDown() const
{
	if (Storage->bIsDeinitializing)
	{
		return true;
	}
	if (Storage->DomainKind == EScopedHubDomainKind::World)
	{
		const UWorld* World = Storage->OwningWorld.Get();
		return !World || World->bIsTearingDown;
	}
	const UGameInstance* GI = Storage->OwningGameInstance.Get();
	return !IsValid(GI);
}

FScopedHubHostBucket& UScopedHubDomain::FindOrAddHostBucket(UObject* Host, FObjectKey HostKey)
{
	if (FScopedHubHostBucket* Existing = Storage->HostBuckets.Find(HostKey))
	{
		return *Existing;
	}

	FScopedHubHostBucket& Bucket = Storage->HostBuckets.Add(HostKey);
	Bucket.HostObject = Host;
	if (AActor* Actor = Cast<AActor>(Host))
	{
		Actor->OnEndPlay.AddDynamic(this, &UScopedHubDomain::HandleHostActorEndPlay);
		Actor->OnDestroyed.AddDynamic(this, &UScopedHubDomain::HandleHostActorDestroyed);
		Bucket.bBoundActorEndPlay = true;
	}
	return Bucket;
}

void UScopedHubDomain::RemoveHostBucket(FObjectKey HostKey, bool bNotifyStateCleared)
{
	FScopedHubHostBucket Bucket;
	if (!Storage->HostBuckets.RemoveAndCopyValue(HostKey, Bucket))
	{
		return;
	}

	UObject* DyingHostObj = Bucket.HostObject.Get();
	if (Bucket.bBoundActorEndPlay)
	{
		if (AActor* Actor = Cast<AActor>(DyingHostObj))
		{
			if (IsValid(Actor))
			{
				Actor->OnEndPlay.RemoveDynamic(this, &UScopedHubDomain::HandleHostActorEndPlay);
				Actor->OnDestroyed.RemoveDynamic(this, &UScopedHubDomain::HandleHostActorDestroyed);
			}
		}
	}

	const bool bShouldNotifyCleared = bNotifyStateCleared && !IsDomainTearingDown();
	const FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();

	struct FPendingHostClearDispatch
	{
		FGameplayTag Channel;
		TArray<FScopedHubStateSubscriberEntry> Subscribers;
	};
	TArray<FPendingHostClearDispatch> PendingClearedDispatches;

	for (TPair<FGameplayTag, FScopedHubStateSlot>& SlotPair : Bucket.StateSlots)
	{
		FScopedHubStateSlot& Slot = SlotPair.Value;
		if (Slot.bHasValueOwner)
		{
			UnregisterOwnerStateSlot(Slot.ValueOwnerKey, HostKey, SlotPair.Key);
		}

		TArray<FScopedHubStateSubscriberEntry> NotifyList;
		for (FScopedHubStateSubscriberEntry& Sub : Slot.Subscribers)
		{
			bool bQueuedForHostClear = false;
			if (bShouldNotifyCleared && Slot.bHasValue && Sub.Callback.IsValid() && !Sub.Callback->bRevoked && Sub.Callback->OnCleared)
			{
				const bool bAttachedToHost = Sub.bHasOwner && IsSubscriberAttachedToHost(Sub.WeakOwner.Get(), Sub.OwnerKey, DyingHostObj, HostKey);
				bool bOwnerAlive = true;
				if (!bAttachedToHost && Sub.bHasOwner)
				{
					const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Sub.OwnerKey);
					const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
					bOwnerAlive = IsOwnerObjectAlive(Sub.WeakOwner.Get(), bRequireRegistered);
				}
				if (!bAttachedToHost && bOwnerAlive)
				{
					NotifyList.Add(Sub);
					bQueuedForHostClear = true;
				}
			}

			if (Sub.Callback.IsValid())
			{
				Sub.Callback->bRevoked = true;
				if (DispatchCtx.DispatchDepth == 0 && !bQueuedForHostClear)
				{
					Sub.Callback->OnValue = nullptr;
					Sub.Callback->OnCleared = nullptr;
				}
			}

			Storage->ActiveHandles.Remove(Sub.HandleId);
			if (Sub.bHasOwner)
			{
				if (TArray<uint64>* Handles = Storage->OwnerHandles.Find(Sub.OwnerKey))
				{
					Handles->RemoveSingleSwap(Sub.HandleId);
					if (Handles->IsEmpty())
					{
						Storage->OwnerHandles.Remove(Sub.OwnerKey);
						CleanupOwnerTrackingIfUnused(Sub.OwnerKey);
					}
				}
			}
		}

		if (!NotifyList.IsEmpty())
		{
			FPendingHostClearDispatch Dispatch;
			Dispatch.Channel = SlotPair.Key;
			Dispatch.Subscribers = MoveTemp(NotifyList);
			PendingClearedDispatches.Add(MoveTemp(Dispatch));
		}
	}

	for (TPair<FGameplayTag, FScopedHubSignalSlot>& SlotPair : Bucket.SignalSlots)
	{
		for (FScopedHubSignalSubscriberEntry& Sub : SlotPair.Value.Subscribers)
		{
			if (Sub.Callback.IsValid())
			{
				Sub.Callback->bRevoked = true;
				if (DispatchCtx.DispatchDepth == 0)
				{
					Sub.Callback->OnSignal = nullptr;
				}
			}
			Storage->ActiveHandles.Remove(Sub.HandleId);
			if (Sub.bHasOwner)
			{
				if (TArray<uint64>* Handles = Storage->OwnerHandles.Find(Sub.OwnerKey))
				{
					Handles->RemoveSingleSwap(Sub.HandleId);
					if (Handles->IsEmpty())
					{
						Storage->OwnerHandles.Remove(Sub.OwnerKey);
						CleanupOwnerTrackingIfUnused(Sub.OwnerKey);
					}
				}
			}
		}
	}

	struct FPendingHostGateInactiveDispatch
	{
		FGameplayTag Channel;
		TArray<FScopedHubGateSubscriberEntry> Subscribers;
	};
	TArray<FPendingHostGateInactiveDispatch> PendingGateInactiveDispatches;

	for (TPair<FGameplayTag, FScopedHubGateSlot>& SlotPair : Bucket.GateSlots)
	{
		FScopedHubGateSlot& Slot = SlotPair.Value;
		const bool bWasActive = Slot.IsActive();

		for (const FScopedHubGateLeaseEntry& Lease : Slot.Leases)
		{
			Storage->ActiveHandles.Remove(Lease.HandleId);
			if (Lease.bHasOwner)
			{
				if (TArray<uint64>* Handles = Storage->OwnerHandles.Find(Lease.OwnerKey))
				{
					Handles->RemoveSingleSwap(Lease.HandleId);
					if (Handles->IsEmpty())
					{
						Storage->OwnerHandles.Remove(Lease.OwnerKey);
						CleanupOwnerTrackingIfUnused(Lease.OwnerKey);
					}
				}
			}
		}

		TArray<FScopedHubGateSubscriberEntry> NotifyList;
		for (FScopedHubGateSubscriberEntry& Sub : Slot.Subscribers)
		{
			bool bQueuedForHostInactive = false;
			if (bShouldNotifyCleared && bWasActive && Sub.Callback.IsValid() && !Sub.Callback->bRevoked && Sub.Callback->OnChanged)
			{
				const bool bAttachedToHost = Sub.bHasOwner && IsSubscriberAttachedToHost(Sub.WeakOwner.Get(), Sub.OwnerKey, DyingHostObj, HostKey);
				bool bOwnerAlive = true;
				if (!bAttachedToHost && Sub.bHasOwner)
				{
					const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Sub.OwnerKey);
					const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
					bOwnerAlive = IsOwnerObjectAlive(Sub.WeakOwner.Get(), bRequireRegistered);
				}
				if (!bAttachedToHost && bOwnerAlive)
				{
					NotifyList.Add(Sub);
					bQueuedForHostInactive = true;
				}
			}

			if (Sub.Callback.IsValid())
			{
				Sub.Callback->bRevoked = true;
				if (DispatchCtx.DispatchDepth == 0 && !bQueuedForHostInactive)
				{
					Sub.Callback->OnChanged = nullptr;
				}
			}

			Storage->ActiveHandles.Remove(Sub.HandleId);
			if (Sub.bHasOwner)
			{
				if (TArray<uint64>* Handles = Storage->OwnerHandles.Find(Sub.OwnerKey))
				{
					Handles->RemoveSingleSwap(Sub.HandleId);
					if (Handles->IsEmpty())
					{
						Storage->OwnerHandles.Remove(Sub.OwnerKey);
						CleanupOwnerTrackingIfUnused(Sub.OwnerKey);
					}
				}
			}
		}

		if (!NotifyList.IsEmpty())
		{
			FPendingHostGateInactiveDispatch Dispatch;
			Dispatch.Channel = SlotPair.Key;
			Dispatch.Subscribers = MoveTemp(NotifyList);
			PendingGateInactiveDispatches.Add(MoveTemp(Dispatch));
		}
	}

	struct FPendingHostAggClearDispatch
	{
		FGameplayTag Channel;
		TArray<FScopedHubAggregatorSubscriberEntry> Subscribers;
	};
	TArray<FPendingHostAggClearDispatch> PendingAggClearedDispatches;

	for (TPair<FGameplayTag, FScopedHubAggregatorSlot>& SlotPair : Bucket.AggregatorSlots)
	{
		FScopedHubAggregatorSlot& Slot = SlotPair.Value;
		if (Slot.bHasBaseOwner)
		{
			UnregisterOwnerAggregatorBaseSlot(Slot.BaseOwnerKey, HostKey, SlotPair.Key);
		}

		for (const FScopedHubAggregatorModifierEntry& Mod : Slot.Modifiers)
		{
			Storage->ActiveHandles.Remove(Mod.HandleId);
			if (Mod.bHasOwner)
			{
				if (TArray<uint64>* Handles = Storage->OwnerHandles.Find(Mod.OwnerKey))
				{
					Handles->RemoveSingleSwap(Mod.HandleId);
					if (Handles->IsEmpty())
					{
						Storage->OwnerHandles.Remove(Mod.OwnerKey);
						CleanupOwnerTrackingIfUnused(Mod.OwnerKey);
					}
				}
			}
		}

		TArray<FScopedHubAggregatorSubscriberEntry> NotifyList;
		for (FScopedHubAggregatorSubscriberEntry& Sub : Slot.Subscribers)
		{
			bool bQueuedForHostClear = false;
			if (bShouldNotifyCleared && Slot.bHasEffectiveValue && Sub.Callback.IsValid() && !Sub.Callback->bRevoked && Sub.Callback->OnCleared)
			{
				const bool bAttachedToHost = Sub.bHasOwner && IsSubscriberAttachedToHost(Sub.WeakOwner.Get(), Sub.OwnerKey, DyingHostObj, HostKey);
				bool bOwnerAlive = true;
				if (!bAttachedToHost && Sub.bHasOwner)
				{
					const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Sub.OwnerKey);
					const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
					bOwnerAlive = IsOwnerObjectAlive(Sub.WeakOwner.Get(), bRequireRegistered);
				}
				if (!bAttachedToHost && bOwnerAlive)
				{
					NotifyList.Add(Sub);
					bQueuedForHostClear = true;
				}
			}

			if (Sub.Callback.IsValid())
			{
				Sub.Callback->bRevoked = true;
				if (DispatchCtx.DispatchDepth == 0 && !bQueuedForHostClear)
				{
					Sub.Callback->OnValue = nullptr;
					Sub.Callback->OnCleared = nullptr;
				}
			}

			Storage->ActiveHandles.Remove(Sub.HandleId);
			if (Sub.bHasOwner)
			{
				if (TArray<uint64>* Handles = Storage->OwnerHandles.Find(Sub.OwnerKey))
				{
					Handles->RemoveSingleSwap(Sub.HandleId);
					if (Handles->IsEmpty())
					{
						Storage->OwnerHandles.Remove(Sub.OwnerKey);
						CleanupOwnerTrackingIfUnused(Sub.OwnerKey);
					}
				}
			}
		}

		if (!NotifyList.IsEmpty())
		{
			FPendingHostAggClearDispatch Dispatch;
			Dispatch.Channel = SlotPair.Key;
			Dispatch.Subscribers = MoveTemp(NotifyList);
			PendingAggClearedDispatches.Add(MoveTemp(Dispatch));
		}
	}

	for (TPair<FGameplayTag, FScopedHubQuerySlot>& SlotPair : Bucket.QuerySlots)
	{
		FScopedHubQuerySlot& Slot = SlotPair.Value;
		for (FScopedHubQueryHandlerEntry& Entry : Slot.Handlers)
		{
			if (Entry.HandlerBox.IsValid())
			{
				Entry.HandlerBox->bRevoked = true;
				if (DispatchCtx.DispatchDepth == 0)
				{
					Entry.HandlerBox->Handler = nullptr;
				}
			}
			Storage->ActiveHandles.Remove(Entry.HandleId);
			if (Entry.bHasOwner)
			{
				if (TArray<uint64>* Handles = Storage->OwnerHandles.Find(Entry.OwnerKey))
				{
					Handles->RemoveSingleSwap(Entry.HandleId);
					if (Handles->IsEmpty())
					{
						Storage->OwnerHandles.Remove(Entry.OwnerKey);
						CleanupOwnerTrackingIfUnused(Entry.OwnerKey);
					}
				}
			}
		}
	}

	const int32 ExternalHostToken = Bucket.ExternalHostToken;
	if (ExternalHostToken != 0)
	{
		Storage->ExternalHostTokenToKey.Remove(ExternalHostToken);
	}

	if (!PendingClearedDispatches.IsEmpty()
		|| !PendingGateInactiveDispatches.IsEmpty()
		|| !PendingAggClearedDispatches.IsEmpty()
		|| ExternalHostToken != 0)
	{
		Storage->RemovingHostKeys.Add(HostKey);
		for (const FPendingHostClearDispatch& Dispatch : PendingClearedDispatches)
		{
			DispatchCollectedStateCleared(Dispatch.Channel, Dispatch.Subscribers, TEXT("HostCleared"));
		}
		for (const FPendingHostGateInactiveDispatch& Dispatch : PendingGateInactiveDispatches)
		{
			DispatchCollectedGateInactive(Dispatch.Channel, Dispatch.Subscribers, TEXT("HostCleared"));
		}
		for (const FPendingHostAggClearDispatch& Dispatch : PendingAggClearedDispatches)
		{
			DispatchCollectedAggregatorCleared(Dispatch.Channel, Dispatch.Subscribers, TEXT("HostCleared"));
		}
		if (ExternalHostToken != 0 && !Storage->ExternalLifecycleListeners.IsEmpty())
		{
			TArray<TFunction<void(int32, bool)>> ExternalHostCallbacks;
			ExternalHostCallbacks.Reserve(Storage->ExternalLifecycleListeners.Num());
			for (const FScopedHubExternalLifecycleListener& Listener : Storage->ExternalLifecycleListeners)
			{
				if (Listener.OnHostRemoved)
				{
					ExternalHostCallbacks.Add(Listener.OnHostRemoved);
				}
			}
			for (const TFunction<void(int32, bool)>& Callback : ExternalHostCallbacks)
			{
				Callback(ExternalHostToken, bShouldNotifyCleared);
			}
		}
		Storage->RemovingHostKeys.Remove(HostKey);

		if (FScopedHubDispatchContext::Get().DispatchDepth == 0)
		{
			for (FPendingHostClearDispatch& Dispatch : PendingClearedDispatches)
			{
				for (FScopedHubStateSubscriberEntry& Sub : Dispatch.Subscribers)
				{
					if (Sub.Callback.IsValid())
					{
						Sub.Callback->OnValue = nullptr;
						Sub.Callback->OnCleared = nullptr;
					}
				}
			}
			for (FPendingHostGateInactiveDispatch& Dispatch : PendingGateInactiveDispatches)
			{
				for (FScopedHubGateSubscriberEntry& Sub : Dispatch.Subscribers)
				{
					if (Sub.Callback.IsValid())
					{
						Sub.Callback->OnChanged = nullptr;
					}
				}
			}
			for (FPendingHostAggClearDispatch& Dispatch : PendingAggClearedDispatches)
			{
				for (FScopedHubAggregatorSubscriberEntry& Sub : Dispatch.Subscribers)
				{
					if (Sub.Callback.IsValid())
					{
						Sub.Callback->OnValue = nullptr;
						Sub.Callback->OnCleared = nullptr;
					}
				}
			}
		}
	}
}

void UScopedHubDomain::PruneStateSlotIfEmpty(FObjectKey HostKey, FGameplayTag Channel)
{
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	if (!Bucket)
	{
		return;
	}
	if (const FScopedHubStateSlot* Slot = Bucket->StateSlots.Find(Channel))
	{
		if (Slot->IsEmpty())
		{
			Bucket->StateSlots.Remove(Channel);
		}
	}
	if (Bucket->IsEmpty())
	{
		RemoveHostBucket(HostKey, /* bNotifyStateCleared = */ false);
	}
}

void UScopedHubDomain::PruneSignalSlotIfEmpty(FObjectKey HostKey, FGameplayTag Channel)
{
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	if (!Bucket)
	{
		return;
	}
	if (const FScopedHubSignalSlot* Slot = Bucket->SignalSlots.Find(Channel))
	{
		if (Slot->IsEmpty())
		{
			Bucket->SignalSlots.Remove(Channel);
		}
	}
	if (Bucket->IsEmpty())
	{
		RemoveHostBucket(HostKey, /* bNotifyStateCleared = */ false);
	}
}

void UScopedHubDomain::PruneGateSlotIfEmpty(FObjectKey HostKey, FGameplayTag Channel)
{
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	if (!Bucket)
	{
		return;
	}
	if (const FScopedHubGateSlot* Slot = Bucket->GateSlots.Find(Channel))
	{
		if (Slot->IsEmpty())
		{
			Bucket->GateSlots.Remove(Channel);
		}
	}
	if (Bucket->IsEmpty())
	{
		RemoveHostBucket(HostKey, /* bNotifyStateCleared = */ false);
	}
}

void UScopedHubDomain::PruneAggregatorSlotIfEmpty(FObjectKey HostKey, FGameplayTag Channel)
{
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	if (!Bucket)
	{
		return;
	}
	if (const FScopedHubAggregatorSlot* Slot = Bucket->AggregatorSlots.Find(Channel))
	{
		if (Slot->IsEmpty())
		{
			Bucket->AggregatorSlots.Remove(Channel);
		}
	}
	if (Bucket->IsEmpty())
	{
		RemoveHostBucket(HostKey, /* bNotifyStateCleared = */ false);
	}
}

void UScopedHubDomain::PruneQuerySlotIfEmpty(FObjectKey HostKey, FGameplayTag Channel)
{
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	if (!Bucket)
	{
		return;
	}
	if (const FScopedHubQuerySlot* Slot = Bucket->QuerySlots.Find(Channel))
	{
		if (Slot->IsEmpty())
		{
			Bucket->QuerySlots.Remove(Channel);
		}
	}
	if (Bucket->IsEmpty())
	{
		RemoveHostBucket(HostKey, /* bNotifyStateCleared = */ false);
	}
}

void UScopedHubDomain::TrackOwnerObject(UObject* Owner, FObjectKey OwnerKey)
{
	if (!Owner)
	{
		return;
	}
	UActorComponent* Component = Cast<UActorComponent>(Owner);
	AActor* TrackedActor = Cast<AActor>(Owner);
	if (Component)
	{
		if (!Storage->TrackedComponentOwners.Contains(OwnerKey))
		{
			FScopedHubTrackedComponentOwner Tracked;
			Tracked.OwnerKey = OwnerKey;
			Tracked.Component = Component;
			Tracked.bWasRegistered = Component->IsRegistered();
			Storage->TrackedComponentOwners.Add(OwnerKey, Tracked);
		}
		TrackedActor = Component->GetOwner();
	}
	else if (!TrackedActor)
	{
		if (!Storage->TrackedWeakOwners.Contains(OwnerKey))
		{
			Storage->TrackedWeakOwners.Add(OwnerKey, Owner);
		}
	}

	if (TrackedActor && IsValid(TrackedActor))
	{
		const FObjectKey ActorKey(TrackedActor);
		if (!Storage->TrackedOwnerActors.Contains(ActorKey))
		{
			TrackedActor->OnEndPlay.AddDynamic(this, &UScopedHubDomain::HandleOwnerActorEndPlay);
			TrackedActor->OnDestroyed.AddDynamic(this, &UScopedHubDomain::HandleOwnerActorDestroyed);
			Storage->TrackedOwnerActors.Add(ActorKey, TrackedActor);
		}
		Storage->TrackedOwnerActorDependents.FindOrAdd(ActorKey).Add(OwnerKey);
		Storage->OwnerToTrackedActorKey.Add(OwnerKey, ActorKey);
	}

	if (Storage->DomainKind == EScopedHubDomainKind::GameInstance)
	{
		UWorld* OwnerWorld = nullptr;
		UGameInstance* OwnerGI = nullptr;
		if (ResolveObjectOwnership(Owner, OwnerWorld, OwnerGI) && OwnerWorld)
		{
			const FObjectKey WorldKey(OwnerWorld);
			Storage->WorldTrackedOwners.FindOrAdd(WorldKey).Add(OwnerKey);
			Storage->OwnerToWorldKey.Add(OwnerKey, WorldKey);
		}
	}
}

void UScopedHubDomain::CleanupOwnerTrackingIfUnused(FObjectKey OwnerKey)
{
	if (Storage->OwnerHandles.Contains(OwnerKey)
		|| Storage->OwnerStateSlots.Contains(OwnerKey)
		|| Storage->OwnerAggregatorBases.Contains(OwnerKey)
		|| Storage->ExternalOwnerTokens.Contains(OwnerKey))
	{
		return;
	}

	Storage->TrackedComponentOwners.Remove(OwnerKey);
	Storage->TrackedWeakOwners.Remove(OwnerKey);

	FObjectKey WorldKey;
	if (Storage->OwnerToWorldKey.RemoveAndCopyValue(OwnerKey, WorldKey))
	{
		if (TSet<FObjectKey>* WorldOwners = Storage->WorldTrackedOwners.Find(WorldKey))
		{
			WorldOwners->Remove(OwnerKey);
			if (WorldOwners->IsEmpty())
			{
				Storage->WorldTrackedOwners.Remove(WorldKey);
			}
		}
	}

	FObjectKey ActorKey;
	if (Storage->OwnerToTrackedActorKey.RemoveAndCopyValue(OwnerKey, ActorKey))
	{
		if (TSet<FObjectKey>* Dependents = Storage->TrackedOwnerActorDependents.Find(ActorKey))
		{
			Dependents->Remove(OwnerKey);
			if (Dependents->IsEmpty())
			{
				Storage->TrackedOwnerActorDependents.Remove(ActorKey);
				TWeakObjectPtr<AActor> WeakActor;
				if (Storage->TrackedOwnerActors.RemoveAndCopyValue(ActorKey, WeakActor))
				{
					if (AActor* Actor = WeakActor.Get())
					{
						if (IsValid(Actor))
						{
							Actor->OnEndPlay.RemoveDynamic(this, &UScopedHubDomain::HandleOwnerActorEndPlay);
							Actor->OnDestroyed.RemoveDynamic(this, &UScopedHubDomain::HandleOwnerActorDestroyed);
						}
					}
				}
			}
		}
	}
}

void UScopedHubDomain::UnregisterOwnerStateSlot(FObjectKey OwnerKey, FObjectKey HostKey, FGameplayTag Channel)
{
	if (TArray<FScopedHubHostChannelPair>* Slots = Storage->OwnerStateSlots.Find(OwnerKey))
	{
		const FScopedHubHostChannelPair Target(HostKey, Channel);
		Slots->RemoveSingleSwap(Target);
		if (Slots->IsEmpty())
		{
			Storage->OwnerStateSlots.Remove(OwnerKey);
			CleanupOwnerTrackingIfUnused(OwnerKey);
		}
	}
}

void UScopedHubDomain::UnregisterOwnerAggregatorBaseSlot(FObjectKey OwnerKey, FObjectKey HostKey, FGameplayTag Channel)
{
	if (TArray<FScopedHubHostChannelPair>* Slots = Storage->OwnerAggregatorBases.Find(OwnerKey))
	{
		const FScopedHubHostChannelPair Target(HostKey, Channel);
		Slots->RemoveSingleSwap(Target);
		if (Slots->IsEmpty())
		{
			Storage->OwnerAggregatorBases.Remove(OwnerKey);
			CleanupOwnerTrackingIfUnused(OwnerKey);
		}
	}
}

void UScopedHubDomain::HandleHostActorEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason)
{
	if (!Actor)
	{
		return;
	}
	const bool bNotifyCleared = !IsDomainTearingDown()
		&& (EndPlayReason == EEndPlayReason::Destroyed || EndPlayReason == EEndPlayReason::RemovedFromWorld);
	RemoveHostBucket(FObjectKey(Actor), bNotifyCleared);
}

void UScopedHubDomain::HandleHostActorDestroyed(AActor* DestroyedActor)
{
	if (!DestroyedActor)
	{
		return;
	}
	RemoveHostBucket(FObjectKey(DestroyedActor), !IsDomainTearingDown());
}

void UScopedHubDomain::HandleOwnerActorEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason)
{
	if (!Actor || IsDomainTearingDown())
	{
		return;
	}

	// During full World teardown (OpenLevel / PIE stop / Quit), defer to HandleWorldDeinitializing so all
	// World Owners are revoked in a single atomic 3-phase batch (preventing callbacks to sibling dying World subscribers).
	const UWorld* ActorWorld = Actor->GetWorld();
	const bool bWorldTearingDown = (ActorWorld && ActorWorld->bIsTearingDown)
		|| (EndPlayReason != EEndPlayReason::Destroyed && EndPlayReason != EEndPlayReason::RemovedFromWorld);
	if (bWorldTearingDown)
	{
		return;
	}

	const FObjectKey ActorKey(Actor);
	if (const TSet<FObjectKey>* Dependents = Storage->TrackedOwnerActorDependents.Find(ActorKey))
	{
		TArray<FObjectKey> OwnerKeys = Dependents->Array();
		RevokeOwnerKeysBatch(OwnerKeys);
	}
}

void UScopedHubDomain::HandleOwnerActorDestroyed(AActor* DestroyedActor)
{
	if (!DestroyedActor || IsDomainTearingDown())
	{
		return;
	}

	const UWorld* ActorWorld = DestroyedActor->GetWorld();
	if (ActorWorld && ActorWorld->bIsTearingDown)
	{
		return;
	}

	const FObjectKey ActorKey(DestroyedActor);
	if (const TSet<FObjectKey>* Dependents = Storage->TrackedOwnerActorDependents.Find(ActorKey))
	{
		TArray<FObjectKey> OwnerKeys = Dependents->Array();
		RevokeOwnerKeysBatch(OwnerKeys);
	}
}

void UScopedHubDomain::HandlePostGarbageCollect()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ScopedHubDomain_PostGC);
	SweepInvalidComponentOwnersLocalOnly();
}

void UScopedHubDomain::Revoke(FScopedHubHandle Handle)
{
	if (!Handle.IsValid())
	{
		return;
	}
	RevokeHandleInternal(Handle.GetId(), /* bRemoveFromOwnerIndex = */ true, /* bNotifyInfluenceChange = */ true);
}

bool UScopedHubDomain::IsHandleActive(FScopedHubHandle Handle) const
{
	return Storage && Handle.IsValid() && Storage->ActiveHandles.Contains(Handle.GetId());
}

void UScopedHubDomain::RevokeHandleInternal(uint64 HandleId, bool bRemoveFromOwnerIndex, bool bNotifyInfluenceChange)
{
	FScopedHubHandleRecord Record;
	if (!Storage->ActiveHandles.RemoveAndCopyValue(HandleId, Record))
	{
		return;
	}

	if (bRemoveFromOwnerIndex && Record.bHasOwner)
	{
		if (TArray<uint64>* Handles = Storage->OwnerHandles.Find(Record.OwnerKey))
		{
			Handles->RemoveSingleSwap(HandleId);
			if (Handles->IsEmpty())
			{
				Storage->OwnerHandles.Remove(Record.OwnerKey);
				CleanupOwnerTrackingIfUnused(Record.OwnerKey);
			}
		}
	}

	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(Record.HostKey);
	if (!Bucket)
	{
		return;
	}

	const int32 DispatchDepth = FScopedHubDispatchContext::Get().DispatchDepth;

	switch (Record.HandleKind)
	{
	case EScopedHubHandleKind::StateSubscriber:
	{
		if (FScopedHubStateSlot* Slot = Bucket->StateSlots.Find(Record.ChannelTag))
		{
			for (int32 Index = Slot->Subscribers.Num() - 1; Index >= 0; --Index)
			{
				if (Slot->Subscribers[Index].HandleId == HandleId)
				{
					if (Slot->Subscribers[Index].Callback.IsValid())
					{
						Slot->Subscribers[Index].Callback->bRevoked = true;
						if (DispatchDepth == 0)
						{
							Slot->Subscribers[Index].Callback->OnValue = nullptr;
							Slot->Subscribers[Index].Callback->OnCleared = nullptr;
						}
					}
					Slot->Subscribers.RemoveAt(Index);
					break;
				}
			}
			PruneStateSlotIfEmpty(Record.HostKey, Record.ChannelTag);
		}
		break;
	}
	case EScopedHubHandleKind::SignalSubscriber:
	{
		if (FScopedHubSignalSlot* Slot = Bucket->SignalSlots.Find(Record.ChannelTag))
		{
			for (int32 Index = Slot->Subscribers.Num() - 1; Index >= 0; --Index)
			{
				if (Slot->Subscribers[Index].HandleId == HandleId)
				{
					if (Slot->Subscribers[Index].Callback.IsValid())
					{
						Slot->Subscribers[Index].Callback->bRevoked = true;
						if (DispatchDepth == 0)
						{
							Slot->Subscribers[Index].Callback->OnSignal = nullptr;
						}
					}
					Slot->Subscribers.RemoveAt(Index);
					break;
				}
			}
			PruneSignalSlotIfEmpty(Record.HostKey, Record.ChannelTag);
		}
		break;
	}
	case EScopedHubHandleKind::GateSubscriber:
	{
		if (FScopedHubGateSlot* Slot = Bucket->GateSlots.Find(Record.ChannelTag))
		{
			for (int32 Index = Slot->Subscribers.Num() - 1; Index >= 0; --Index)
			{
				if (Slot->Subscribers[Index].HandleId == HandleId)
				{
					if (Slot->Subscribers[Index].Callback.IsValid())
					{
						Slot->Subscribers[Index].Callback->bRevoked = true;
						if (DispatchDepth == 0)
						{
							Slot->Subscribers[Index].Callback->OnChanged = nullptr;
						}
					}
					Slot->Subscribers.RemoveAt(Index);
					break;
				}
			}
			PruneGateSlotIfEmpty(Record.HostKey, Record.ChannelTag);
		}
		break;
	}
	case EScopedHubHandleKind::GateLease:
	{
		if (FScopedHubGateSlot* Slot = Bucket->GateSlots.Find(Record.ChannelTag))
		{
			const bool bWasActive = Slot->IsActive();
			for (int32 Index = Slot->Leases.Num() - 1; Index >= 0; --Index)
			{
				if (Slot->Leases[Index].HandleId == HandleId)
				{
					Slot->Leases.RemoveAtSwap(Index);
					break;
				}
			}
			if (bNotifyInfluenceChange)
			{
				const bool bNowActive = Slot->IsActive();
				if (bWasActive != bNowActive)
				{
					const uint64 NewRev = ++Slot->Revision;
					if (!IsDomainTearingDown())
					{
						DispatchGateChanged(Record.HostKey, Record.ChannelTag, bNowActive, NewRev, TEXT("Released"));
					}
				}
				PruneGateSlotIfEmpty(Record.HostKey, Record.ChannelTag);
			}
		}
		break;
	}
	case EScopedHubHandleKind::AggregatorSubscriber:
	{
		if (FScopedHubAggregatorSlot* Slot = Bucket->AggregatorSlots.Find(Record.ChannelTag))
		{
			for (int32 Index = Slot->Subscribers.Num() - 1; Index >= 0; --Index)
			{
				if (Slot->Subscribers[Index].HandleId == HandleId)
				{
					if (Slot->Subscribers[Index].Callback.IsValid())
					{
						Slot->Subscribers[Index].Callback->bRevoked = true;
						if (DispatchDepth == 0)
						{
							Slot->Subscribers[Index].Callback->OnValue = nullptr;
							Slot->Subscribers[Index].Callback->OnCleared = nullptr;
						}
					}
					Slot->Subscribers.RemoveAt(Index);
					break;
				}
			}
			PruneAggregatorSlotIfEmpty(Record.HostKey, Record.ChannelTag);
		}
		break;
	}
	case EScopedHubHandleKind::AggregatorModifier:
	{
		if (FScopedHubAggregatorSlot* Slot = Bucket->AggregatorSlots.Find(Record.ChannelTag))
		{
			const bool bHadEffective = Slot->bHasEffectiveValue;
			const FScopedValue PreviousEffective = Slot->EffectiveValue;
			for (int32 Index = Slot->Modifiers.Num() - 1; Index >= 0; --Index)
			{
				if (Slot->Modifiers[Index].HandleId == HandleId)
				{
					Slot->Modifiers.RemoveAtSwap(Index);
					break;
				}
			}
			if (bNotifyInfluenceChange)
			{
				RecomputeAndDispatchAggregatorSlot(Record.HostKey, Record.ChannelTag, bHadEffective, PreviousEffective, TEXT("ModifierRevoked"));
				PruneAggregatorSlotIfEmpty(Record.HostKey, Record.ChannelTag);
			}
		}
		break;
	}
	case EScopedHubHandleKind::QueryHandler:
	{
		if (FScopedHubQuerySlot* Slot = Bucket->QuerySlots.Find(Record.ChannelTag))
		{
			const int32 FoundIdx = Slot->Handlers.IndexOfByPredicate(
				[HandleId](const FScopedHubQueryHandlerEntry& Entry) { return Entry.HandleId == HandleId; });
			if (FoundIdx != INDEX_NONE)
			{
				FScopedHubQueryHandlerEntry& Entry = Slot->Handlers[FoundIdx];
				if (Entry.HandlerBox.IsValid())
				{
					Entry.HandlerBox->bRevoked = true;
					if (DispatchDepth == 0)
					{
						Entry.HandlerBox->Handler = nullptr;
					}
				}
				Slot->Handlers.RemoveAtSwap(FoundIdx);
			}
			if (bNotifyInfluenceChange)
			{
				PruneQuerySlotIfEmpty(Record.HostKey, Record.ChannelTag);
			}
		}
		break;
	}
	default:
		break;
	}
}

void UScopedHubDomain::RevokeByOwner(UObject* Owner)
{
	if (!Owner)
	{
		return;
	}

	RevokeByOwnerLocalOnly(Owner);

	if (Storage->DomainKind == EScopedHubDomainKind::World)
	{
		if (UGameInstance* GI = GetOwningGameInstance())
		{
			if (UScopedHubGameInstanceSubsystem* GIHub = GI->GetSubsystem<UScopedHubGameInstanceSubsystem>())
			{
				if (UScopedHubDomain* GIDomain = GIHub->GetDomain())
				{
					GIDomain->RevokeByOwnerLocalOnly(Owner);
				}
			}
		}
	}
	else if (Storage->DomainKind == EScopedHubDomainKind::GameInstance)
	{
		if (UGameInstance* GI = GetOwningGameInstance())
		{
			if (UScopedHubGameInstanceSubsystem* GIHub = GI->GetSubsystem<UScopedHubGameInstanceSubsystem>())
			{
				GIHub->RevokeOwnerInRegisteredWorlds(Owner);
			}
		}
	}
}

void UScopedHubDomain::RevokeByOwnerLocalOnly(UObject* Owner)
{
	if (!Owner)
	{
		return;
	}
	RevokeByOwnerKey(FObjectKey(Owner));
}

void UScopedHubDomain::RevokeByOwnerKey(FObjectKey OwnerKey)
{
	TArray<FObjectKey> SingleKey;
	SingleKey.Add(OwnerKey);
	RevokeOwnerKeysBatch(SingleKey);
}

void UScopedHubDomain::RevokeOwnerKeysBatch(const TArray<FObjectKey>& OwnerKeys)
{
	if (OwnerKeys.IsEmpty())
	{
		return;
	}

	TSet<FObjectKey> UniqueOwnerKeys;
	UniqueOwnerKeys.Reserve(OwnerKeys.Num());
	for (const FObjectKey& Key : OwnerKeys)
	{
		if (Key != FObjectKey())
		{
			UniqueOwnerKeys.Add(Key);
		}
	}
	if (UniqueOwnerKeys.IsEmpty())
	{
		return;
	}

	// Phase 1: Partition owned handles across the ENTIRE batch and silently revoke ALL subscriptions first,
	// guaranteeing zero callbacks hit any dying owner (e.g., sibling World A subscribers on OpenLevel).
	TArray<uint64> SubscriptionHandles;
	TArray<uint64> ContributionHandles;
	for (const FObjectKey& OwnerKey : UniqueOwnerKeys)
	{
		TArray<uint64> AllOwnedHandles;
		if (Storage->OwnerHandles.RemoveAndCopyValue(OwnerKey, AllOwnedHandles))
		{
			for (uint64 HandleId : AllOwnedHandles)
			{
				if (const FScopedHubHandleRecord* Record = Storage->ActiveHandles.Find(HandleId))
				{
					if (Record->HandleKind == EScopedHubHandleKind::GateLease
						|| Record->HandleKind == EScopedHubHandleKind::AggregatorModifier
						|| Record->HandleKind == EScopedHubHandleKind::QueryHandler)
					{
						ContributionHandles.Add(HandleId);
					}
					else
					{
						SubscriptionHandles.Add(HandleId);
					}
				}
			}
		}
	}

	for (uint64 SubHandleId : SubscriptionHandles)
	{
		RevokeHandleInternal(SubHandleId, /* bRemoveFromOwnerIndex = */ false, /* bNotifyInfluenceChange = */ false);
	}

	// Phase 2A: Atomically clear all State slots owned by any OwnerKey in the batch.
	TArray<FScopedHubHostChannelPair> ClearedStateSlots;
	for (const FObjectKey& OwnerKey : UniqueOwnerKeys)
	{
		TArray<FScopedHubHostChannelPair> OwnedStateSlots;
		if (Storage->OwnerStateSlots.RemoveAndCopyValue(OwnerKey, OwnedStateSlots))
		{
			for (const FScopedHubHostChannelPair& Pair : OwnedStateSlots)
			{
				if (FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(Pair.Key))
				{
					if (FScopedHubStateSlot* Slot = Bucket->StateSlots.Find(Pair.Value))
					{
						if (Slot->bHasValueOwner && Slot->ValueOwnerKey == OwnerKey)
						{
							const bool bHadValue = Slot->bHasValue;
							Slot->bHasValue = false;
							Slot->Value.Reset();
							Slot->bHasValueOwner = false;
							Slot->ValueOwnerKey = FObjectKey();
							Slot->WeakValueOwner.Reset();
							if (bHadValue)
							{
								ClearedStateSlots.AddUnique(Pair);
							}
							else
							{
								PruneStateSlotIfEmpty(Pair.Key, Pair.Value);
							}
						}
					}
				}
			}
		}
	}

	// Phase 2B: Snapshot pre-batch states for affected Gate/Aggregator slots, then remove all contribution handles.
	struct FGatePreSnapshot
	{
		bool bWasActive = false;
	};
	TMap<FScopedHubHostChannelPair, FGatePreSnapshot> AffectedGateSlots;

	struct FAggPreSnapshot
	{
		bool bHadEffective = false;
		FScopedValue PreviousEffective;
	};
	TMap<FScopedHubHostChannelPair, FAggPreSnapshot> AffectedAggSlots;
	TArray<FScopedHubHostChannelPair> QueryPruneList;

	for (uint64 ContribHandleId : ContributionHandles)
	{
		if (const FScopedHubHandleRecord* Record = Storage->ActiveHandles.Find(ContribHandleId))
		{
			const FScopedHubHostChannelPair Pair(Record->HostKey, Record->ChannelTag);
			if (Record->HandleKind == EScopedHubHandleKind::GateLease)
			{
				if (!AffectedGateSlots.Contains(Pair))
				{
					if (const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(Pair.Key))
					{
						if (const FScopedHubGateSlot* Slot = Bucket->GateSlots.Find(Pair.Value))
						{
							AffectedGateSlots.Add(Pair, { Slot->IsActive() });
						}
					}
				}
			}
			else if (Record->HandleKind == EScopedHubHandleKind::AggregatorModifier)
			{
				if (!AffectedAggSlots.Contains(Pair))
				{
					if (const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(Pair.Key))
					{
						if (const FScopedHubAggregatorSlot* Slot = Bucket->AggregatorSlots.Find(Pair.Value))
						{
							AffectedAggSlots.Add(Pair, { Slot->bHasEffectiveValue, Slot->EffectiveValue });
						}
					}
				}
			}
			else if (Record->HandleKind == EScopedHubHandleKind::QueryHandler)
			{
				QueryPruneList.AddUnique(Pair);
			}
		}
		RevokeHandleInternal(ContribHandleId, /* bRemoveFromOwnerIndex = */ false, /* bNotifyInfluenceChange = */ false);
	}

	// Phase 2C: Clear owned Aggregator bases, external owner tokens, and cross-domain owner tracking indexes.
	TArray<int32> ExternalOwnerTokensToNotify;
	for (const FObjectKey& OwnerKey : UniqueOwnerKeys)
	{
		TArray<FScopedHubHostChannelPair> OwnedAggBases;
		if (Storage->OwnerAggregatorBases.RemoveAndCopyValue(OwnerKey, OwnedAggBases))
		{
			for (const FScopedHubHostChannelPair& Pair : OwnedAggBases)
			{
				if (FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(Pair.Key))
				{
					if (FScopedHubAggregatorSlot* Slot = Bucket->AggregatorSlots.Find(Pair.Value))
					{
						if (Slot->bHasBaseOwner && Slot->BaseOwnerKey == OwnerKey)
						{
							if (!AffectedAggSlots.Contains(Pair))
							{
								AffectedAggSlots.Add(Pair, { Slot->bHasEffectiveValue, Slot->EffectiveValue });
							}
							Slot->bHasBase = false;
							Slot->BaseValue.Reset();
							Slot->bHasBaseOwner = false;
							Slot->BaseOwnerKey = FObjectKey();
							Slot->WeakBaseOwner.Reset();
						}
					}
				}
			}
		}

		int32 ExternalOwnerToken = 0;
		if (Storage->ExternalOwnerTokens.RemoveAndCopyValue(OwnerKey, ExternalOwnerToken))
		{
			Storage->ExternalOwnerTokenToKey.Remove(ExternalOwnerToken);
			if (ExternalOwnerToken != 0)
			{
				ExternalOwnerTokensToNotify.Add(ExternalOwnerToken);
			}
		}

		CleanupOwnerTrackingIfUnused(OwnerKey);
	}

	// Phase 2D: Synchronously commit Gate revisions and Aggregator effective values for all affected slots
	// before invoking any external callback, so listeners reading sibling channels observe a 100% consistent state.
	struct FGateDispatchPending
	{
		FScopedHubHostChannelPair Pair;
		bool bNowActive = false;
		uint64 Revision = 0;
	};
	TArray<FGateDispatchPending> GateDispatches;
	TArray<FScopedHubHostChannelPair> GatePruneList;

	for (const TPair<FScopedHubHostChannelPair, FGatePreSnapshot>& Entry : AffectedGateSlots)
	{
		const FScopedHubHostChannelPair& Pair = Entry.Key;
		GatePruneList.Add(Pair);
		if (FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(Pair.Key))
		{
			if (FScopedHubGateSlot* Slot = Bucket->GateSlots.Find(Pair.Value))
			{
				const bool bNowActive = Slot->IsActive();
				if (Entry.Value.bWasActive != bNowActive)
				{
					const uint64 NewRev = ++Slot->Revision;
					GateDispatches.Add({ Pair, bNowActive, NewRev });
				}
			}
		}
	}

	enum class EAggDeltaKind : uint8 { None, Value, Cleared };
	struct FAggDispatchPending
	{
		FScopedHubHostChannelPair Pair;
		EAggDeltaKind Delta = EAggDeltaKind::None;
		FScopedValue NewValue;
		uint64 Revision = 0;
	};
	TArray<FAggDispatchPending> AggDispatches;
	TArray<FScopedHubHostChannelPair> AggPruneList;

	for (const TPair<FScopedHubHostChannelPair, FAggPreSnapshot>& Entry : AffectedAggSlots)
	{
		const FScopedHubHostChannelPair& Pair = Entry.Key;
		AggPruneList.Add(Pair);
		if (FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(Pair.Key))
		{
			if (FScopedHubAggregatorSlot* Slot = Bucket->AggregatorSlots.Find(Pair.Value))
			{
				FScopedValue NewEffective;
				const bool bNowEffective = ScopedHubAggregatorInternal::EvaluateSlot(*Slot, NewEffective);
				Slot->bHasEffectiveValue = bNowEffective;
				if (bNowEffective)
				{
					Slot->EffectiveValue = NewEffective;
				}
				else
				{
					Slot->EffectiveValue.Reset();
				}

				if (bNowEffective)
				{
					if (!Entry.Value.bHadEffective || !Entry.Value.PreviousEffective.Equals(NewEffective))
					{
						const uint64 NewRev = ++Slot->Revision;
						AggDispatches.Add({ Pair, EAggDeltaKind::Value, NewEffective, NewRev });
					}
				}
				else if (Entry.Value.bHadEffective)
				{
					const uint64 NewRev = ++Slot->Revision;
					AggDispatches.Add({ Pair, EAggDeltaKind::Cleared, FScopedValue(), NewRev });
				}
			}
		}
	}

	// Phase 3: Dispatch each affected channel at most ONCE, then prune empty slots.
	const bool bCanNotify = !IsDomainTearingDown();

	if (!ExternalOwnerTokensToNotify.IsEmpty() && !Storage->ExternalLifecycleListeners.IsEmpty())
	{
		TArray<TFunction<void(int32)>> ExternalOwnerCallbacks;
		ExternalOwnerCallbacks.Reserve(Storage->ExternalLifecycleListeners.Num());
		for (const FScopedHubExternalLifecycleListener& Listener : Storage->ExternalLifecycleListeners)
		{
			if (Listener.OnOwnerRevoked)
			{
				ExternalOwnerCallbacks.Add(Listener.OnOwnerRevoked);
			}
		}
		for (int32 ExternalOwnerToken : ExternalOwnerTokensToNotify)
		{
			for (const TFunction<void(int32)>& Callback : ExternalOwnerCallbacks)
			{
				Callback(ExternalOwnerToken);
			}
		}
	}

	for (const FScopedHubHostChannelPair& Pair : ClearedStateSlots)
	{
		if (bCanNotify)
		{
			DispatchStateCleared(Pair.Key, Pair.Value, TEXT("OwnerRevoked"));
		}
		PruneStateSlotIfEmpty(Pair.Key, Pair.Value);
	}

	for (const FGateDispatchPending& Pending : GateDispatches)
	{
		if (bCanNotify)
		{
			DispatchGateChanged(Pending.Pair.Key, Pending.Pair.Value, Pending.bNowActive, Pending.Revision, TEXT("OwnerRevoked"));
		}
	}
	for (const FScopedHubHostChannelPair& Pair : GatePruneList)
	{
		PruneGateSlotIfEmpty(Pair.Key, Pair.Value);
	}

	for (const FAggDispatchPending& Pending : AggDispatches)
	{
		if (bCanNotify)
		{
			if (Pending.Delta == EAggDeltaKind::Value)
			{
				DispatchAggregatorValue(Pending.Pair.Key, Pending.Pair.Value, Pending.NewValue, Pending.Revision, TEXT("OwnerRevoked"));
			}
			else if (Pending.Delta == EAggDeltaKind::Cleared)
			{
				DispatchAggregatorCleared(Pending.Pair.Key, Pending.Pair.Value, Pending.Revision, TEXT("OwnerRevoked"));
			}
		}
	}
	for (const FScopedHubHostChannelPair& Pair : AggPruneList)
	{
		PruneAggregatorSlotIfEmpty(Pair.Key, Pair.Value);
	}
	for (const FScopedHubHostChannelPair& Pair : QueryPruneList)
	{
		PruneQuerySlotIfEmpty(Pair.Key, Pair.Value);
	}
}

void UScopedHubDomain::SweepInvalidComponentOwners()
{
	SweepInvalidComponentOwnersLocalOnly();

	if (Storage->DomainKind == EScopedHubDomainKind::World)
	{
		if (UGameInstance* GI = GetOwningGameInstance())
		{
			if (UScopedHubGameInstanceSubsystem* GIHub = GI->GetSubsystem<UScopedHubGameInstanceSubsystem>())
			{
				if (UScopedHubDomain* GIDomain = GIHub->GetDomain())
				{
					GIDomain->SweepInvalidComponentOwnersLocalOnly();
				}
			}
		}
	}
}

void UScopedHubDomain::SweepInvalidComponentOwnersLocalOnly()
{
	TArray<FObjectKey> InvalidOwnerKeys;
	for (const TPair<FObjectKey, FScopedHubTrackedComponentOwner>& Pair : Storage->TrackedComponentOwners)
	{
		UActorComponent* Comp = Pair.Value.Component.Get();
		if (!IsValid(Comp) || Comp->IsBeingDestroyed() || (Pair.Value.bWasRegistered && !Comp->IsRegistered()))
		{
			InvalidOwnerKeys.AddUnique(Pair.Key);
		}
	}

	for (const TPair<FObjectKey, TWeakObjectPtr<AActor>>& ActorPair : Storage->TrackedOwnerActors)
	{
		AActor* Actor = ActorPair.Value.Get();
		if (!IsValid(Actor) || Actor->IsActorBeingDestroyed())
		{
			if (const TSet<FObjectKey>* Dependents = Storage->TrackedOwnerActorDependents.Find(ActorPair.Key))
			{
				for (const FObjectKey& DepKey : *Dependents)
				{
					InvalidOwnerKeys.AddUnique(DepKey);
				}
			}
		}
	}

	for (const TPair<FObjectKey, TWeakObjectPtr<UObject>>& WeakOwnerPair : Storage->TrackedWeakOwners)
	{
		UObject* WeakObj = WeakOwnerPair.Value.Get();
		if (!IsValid(WeakObj))
		{
			InvalidOwnerKeys.AddUnique(WeakOwnerPair.Key);
		}
	}

	if (!InvalidOwnerKeys.IsEmpty())
	{
		RevokeOwnerKeysBatch(InvalidOwnerKeys);
	}

	TArray<FObjectKey> InvalidHostKeys;
	for (const TPair<FObjectKey, FScopedHubHostBucket>& Pair : Storage->HostBuckets)
	{
		UObject* HostObj = Pair.Value.HostObject.Get();
		if (!IsValid(HostObj))
		{
			InvalidHostKeys.Add(Pair.Key);
		}
	}

	const bool bNotifyCleared = !IsDomainTearingDown();
	for (const FObjectKey& InvalidHostKey : InvalidHostKeys)
	{
		RemoveHostBucket(InvalidHostKey, bNotifyCleared);
	}
}

// ---- External Runtime Cold-Path Lifecycle Hooks ----

int32 UScopedHubDomain::RegisterExternalLifecycleListener(
	TFunction<void(int32, bool)>&& OnExternalHostRemoved,
	TFunction<void(int32)>&& OnExternalOwnerRevoked,
	TFunction<void()>&& OnDomainDeinitializing)
{
	if (IsDomainTearingDown())
	{
		return 0;
	}
	const int32 ListenerId = Storage->NextExternalListenerId++;
	FScopedHubExternalLifecycleListener Entry;
	Entry.ListenerId = ListenerId;
	Entry.OnHostRemoved = MoveTemp(OnExternalHostRemoved);
	Entry.OnOwnerRevoked = MoveTemp(OnExternalOwnerRevoked);
	Entry.OnDomainDeinitializing = MoveTemp(OnDomainDeinitializing);
	Storage->ExternalLifecycleListeners.Add(MoveTemp(Entry));
	return ListenerId;
}

void UScopedHubDomain::UnregisterExternalLifecycleListener(int32 ListenerId)
{
	if (ListenerId == 0)
	{
		return;
	}
	for (int32 Index = Storage->ExternalLifecycleListeners.Num() - 1; Index >= 0; --Index)
	{
		if (Storage->ExternalLifecycleListeners[Index].ListenerId == ListenerId)
		{
			Storage->ExternalLifecycleListeners.RemoveAtSwap(Index);
			break;
		}
	}
}

bool UScopedHubDomain::TrackExternalHost(UObject* Host, int32 HostToken)
{
	if (IsDomainTearingDown() || !IsValid(Host) || HostToken == 0)
	{
		return false;
	}
	if (!ValidateHostDomain(Host, TEXT("TrackExternalHost"), FGameplayTag()))
	{
		return false;
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		return false;
	}
	FScopedHubHostBucket& Bucket = FindOrAddHostBucket(Host, HostKey);
	if (Bucket.ExternalHostToken != 0 && Bucket.ExternalHostToken != HostToken)
	{
		Storage->ExternalHostTokenToKey.Remove(Bucket.ExternalHostToken);
	}
	Bucket.ExternalHostToken = HostToken;
	Storage->ExternalHostTokenToKey.Add(HostToken, HostKey);
	return true;
}

void UScopedHubDomain::UntrackExternalHost(int32 HostToken)
{
	if (HostToken == 0)
	{
		return;
	}
	FObjectKey HostKey;
	if (!Storage->ExternalHostTokenToKey.RemoveAndCopyValue(HostToken, HostKey))
	{
		return;
	}
	if (FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey))
	{
		if (Bucket->ExternalHostToken == HostToken)
		{
			Bucket->ExternalHostToken = 0;
			if (Bucket->IsEmpty())
			{
				RemoveHostBucket(HostKey, /* bNotifyStateCleared = */ false);
			}
		}
	}
}

bool UScopedHubDomain::TrackExternalOwner(UObject* Owner, int32 OwnerToken)
{
	if (IsDomainTearingDown() || !Owner || OwnerToken == 0)
	{
		return false;
	}
	if (!IsOwnerObjectAlive(Owner, /* bRequireRegisteredIfComponent = */ false))
	{
		return false;
	}
	const FObjectKey OwnerKey(Owner);
	if (const int32* ExistingToken = Storage->ExternalOwnerTokens.Find(OwnerKey))
	{
		if (*ExistingToken != OwnerToken)
		{
			Storage->ExternalOwnerTokenToKey.Remove(*ExistingToken);
		}
	}
	Storage->ExternalOwnerTokens.Add(OwnerKey, OwnerToken);
	Storage->ExternalOwnerTokenToKey.Add(OwnerToken, OwnerKey);
	TrackOwnerObject(Owner, OwnerKey);
	return true;
}

void UScopedHubDomain::UntrackExternalOwner(int32 OwnerToken)
{
	if (OwnerToken == 0)
	{
		return;
	}
	FObjectKey OwnerKey;
	if (!Storage->ExternalOwnerTokenToKey.RemoveAndCopyValue(OwnerToken, OwnerKey))
	{
		return;
	}
	if (const int32* CurrentToken = Storage->ExternalOwnerTokens.Find(OwnerKey))
	{
		if (*CurrentToken == OwnerToken)
		{
			Storage->ExternalOwnerTokens.Remove(OwnerKey);
			CleanupOwnerTrackingIfUnused(OwnerKey);
		}
	}
}

bool UScopedHubDomain::IsOwnerObjectAlive(UObject* Owner, bool bRequireRegisteredIfComponent)
{
	if (!IsValid(Owner))
	{
		return false;
	}
	if (const AActor* Actor = Cast<AActor>(Owner))
	{
		if (Actor->IsActorBeingDestroyed())
		{
			return false;
		}
	}
	if (const UActorComponent* Comp = Cast<UActorComponent>(Owner))
	{
		if (Comp->IsBeingDestroyed())
		{
			return false;
		}
		if (bRequireRegisteredIfComponent && !Comp->IsRegistered())
		{
			return false;
		}
	}
	return true;
}

bool UScopedHubDomain::IsSubscriberAttachedToHost(UObject* SubscriberOwner, FObjectKey SubscriberOwnerKey, UObject* DyingHostObj, FObjectKey DyingHostKey)
{
	if (SubscriberOwnerKey == DyingHostKey)
	{
		return true;
	}
	if (DyingHostObj && SubscriberOwner)
	{
		if (const UActorComponent* Comp = Cast<UActorComponent>(SubscriberOwner))
		{
			if (Comp->GetOwner() == DyingHostObj)
			{
				return true;
			}
		}
	}
	return false;
}

// ---- Cross-Channel & Cross-Domain Cycle Detection ----

FString UScopedHubDomain::FormatDispatchStack(EScopedChannelCategory IncomingCategory, FGameplayTag IncomingChannel, const TCHAR* IncomingPhase) const
{
	const FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();
	FString Result;
	for (const FScopedHubDispatchFrame& Frame : DispatchCtx.ActiveDispatchStack)
	{
		if (!Result.IsEmpty())
		{
			Result += TEXT(" -> ");
		}
		Result += FString::Printf(TEXT("%s[%s](%s)"),
			ScopedHubDomainPrivate::CategoryName(Frame.Category),
			*Frame.Channel.ToString(),
			Frame.Phase ? Frame.Phase : TEXT(""));
	}
	if (!Result.IsEmpty())
	{
		Result += TEXT(" -> ");
	}
	Result += FString::Printf(TEXT("%s[%s](%s)"),
		ScopedHubDomainPrivate::CategoryName(IncomingCategory),
		*IncomingChannel.ToString(),
		IncomingPhase ? IncomingPhase : TEXT(""));
	return Result;
}

bool UScopedHubDomain::CheckAndReportDispatchCycle(EScopedChannelCategory Category, FGameplayTag Channel, const TCHAR* Phase) const
{
	const FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();
	if (DispatchCtx.DispatchDepth < MaxDispatchDepth)
	{
		return false;
	}

	const FString Chain = FormatDispatchStack(Category, Channel, Phase);
	UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem] MaxDispatchDepth (%d) exceeded — cyclic dispatch aborted! Chain: %s"),
		MaxDispatchDepth, *Chain);
#if WITH_DEV_AUTOMATION_TESTS
	if (!Storage->bSuppressCycleEnsureForTests)
	{
		ensureMsgf(false, TEXT("[UScopedHubSubsystem] Cyclic dispatch detected (MaxDispatchDepth=%d): %s"), MaxDispatchDepth, *Chain);
	}
#else
	ensureMsgf(false, TEXT("[UScopedHubSubsystem] Cyclic dispatch detected (MaxDispatchDepth=%d): %s"), MaxDispatchDepth, *Chain);
#endif
	return true;
}

// ---- Diagnostics ----

int32 UScopedHubDomain::GetActiveHostCount() const
{
	return Storage->HostBuckets.Num();
}

int32 UScopedHubDomain::GetActiveHandleCount() const
{
	return Storage->ActiveHandles.Num();
}

int32 UScopedHubDomain::GetTrackedComponentOwnerCount() const
{
	return Storage->TrackedComponentOwners.Num();
}

int32 UScopedHubDomain::GetTrackedWorldOwnerCount() const
{
	return Storage->OwnerToWorldKey.Num();
}

int32 UScopedHubDomain::GetRegisteredSchemaCount() const
{
	return Storage->ChannelSchemas.Num() + Storage->QuerySchemas.Num();
}

#if WITH_DEV_AUTOMATION_TESTS
void UScopedHubDomain::SetSuppressCycleEnsureForTests(bool bSuppress)
{
	Storage->bSuppressCycleEnsureForTests = bSuppress;
}
#endif
