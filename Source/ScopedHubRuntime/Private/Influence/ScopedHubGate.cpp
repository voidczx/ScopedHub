// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubDomain.h"
#include "ScopedHubModule.h"
#include "ScopedHubStorage.h"

// ---- Influence Facility: Gate ----

FScopedHubHandle UScopedHubDomain::AcquireGate(UObject* Host, FGameplayTag Channel, UObject* Owner, FName Reason)
{
	if (!IsValid(Host))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::AcquireGate] Invalid Host for gate '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!ValidateHostDomain(Host, TEXT("AcquireGate"), Channel))
	{
		return FScopedHubHandle();
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::AcquireGate] Host '%s' is currently being destroyed; refused gate lease on '%s'."),
			*Host->GetName(), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (Owner && !IsValid(Owner))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::AcquireGate] Invalid Owner for gate '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::Gate;
	ExpectedSchema.ValueKind = EScopedValueKind::Bool;
	if (!EnsureOrValidateSchema(Channel, ExpectedSchema))
	{
		return FScopedHubHandle();
	}

	const uint64 HandleId = AllocateScopedHubHandleId(Storage->DomainKind);
	const bool bHasOwner = (Owner != nullptr);
	const FObjectKey OwnerKey = bHasOwner ? FObjectKey(Owner) : FObjectKey();

	FScopedHubHostBucket& Bucket = FindOrAddHostBucket(Host, HostKey);
	FScopedHubGateSlot& Slot = Bucket.GateSlots.FindOrAdd(Channel);
	const bool bWasActive = Slot.IsActive();

	FScopedHubGateLeaseEntry Lease;
	Lease.HandleId = HandleId;
	Lease.bHasOwner = bHasOwner;
	Lease.OwnerKey = OwnerKey;
	Lease.WeakOwner = Owner;
	Lease.Reason = Reason;
	Slot.Leases.Add(Lease);

	FScopedHubHandleRecord Record;
	Record.HandleId = HandleId;
	Record.HostKey = HostKey;
	Record.ChannelTag = Channel;
	Record.Category = EScopedChannelCategory::Gate;
	Record.HandleKind = EScopedHubHandleKind::GateLease;
	Record.bHasOwner = bHasOwner;
	Record.OwnerKey = OwnerKey;
	Storage->ActiveHandles.Add(HandleId, Record);

	if (bHasOwner)
	{
		Storage->OwnerHandles.FindOrAdd(OwnerKey).Add(HandleId);
		TrackOwnerObject(Owner, OwnerKey);
	}

	// Edge-triggered idempotency: only dispatch on 0 -> 1 transition.
	if (!bWasActive)
	{
		const uint64 NewRev = ++Slot.Revision;
		DispatchGateChanged(HostKey, Channel, /* bIsActive = */ true, NewRev, TEXT("Acquired"));
	}

	return FScopedHubHandle(HandleId);
}

bool UScopedHubDomain::IsGateActive(UObject* Host, FGameplayTag Channel) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return false;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Gate))
	{
		return false;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubGateSlot* Slot = Bucket ? Bucket->GateSlots.Find(Channel) : nullptr;
	return Slot && Slot->IsActive();
}

int32 UScopedHubDomain::GetGateLeaseCount(UObject* Host, FGameplayTag Channel) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return 0;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Gate))
	{
		return 0;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubGateSlot* Slot = Bucket ? Bucket->GateSlots.Find(Channel) : nullptr;
	return Slot ? Slot->Leases.Num() : 0;
}

void UScopedHubDomain::GetGateLeases(UObject* Host, FGameplayTag Channel, TArray<FScopedGateLeaseInfo>& OutLeases) const
{
	OutLeases.Reset();
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Gate))
	{
		return;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubGateSlot* Slot = Bucket ? Bucket->GateSlots.Find(Channel) : nullptr;
	if (!Slot)
	{
		return;
	}
	OutLeases.Reserve(Slot->Leases.Num());
	for (const FScopedHubGateLeaseEntry& Lease : Slot->Leases)
	{
		FScopedGateLeaseInfo Info;
		Info.Handle = FScopedHubHandle(Lease.HandleId);
		Info.Owner = Lease.WeakOwner;
		Info.Reason = Lease.Reason;
		OutLeases.Add(Info);
	}
}

FScopedHubHandle UScopedHubDomain::SubscribeGate(
	UObject* Host,
	FGameplayTag Channel,
	UObject* Owner,
	TFunction<void(bool)>&& OnChanged,
	bool bReplayCurrent)
{
	if (!IsValid(Host))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeGate] Invalid Host for gate '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!ValidateHostDomain(Host, TEXT("SubscribeGate"), Channel))
	{
		return FScopedHubHandle();
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeGate] Host '%s' is currently being destroyed; refused subscription to gate '%s'."),
			*Host->GetName(), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (Owner && !IsValid(Owner))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeGate] Invalid Owner for gate '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!OnChanged)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeGate] Empty OnChanged callback for gate '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::Gate;
	ExpectedSchema.ValueKind = EScopedValueKind::Bool;
	if (!EnsureOrValidateSchema(Channel, ExpectedSchema))
	{
		return FScopedHubHandle();
	}

	const uint64 HandleId = AllocateScopedHubHandleId(Storage->DomainKind);
	const bool bHasOwner = (Owner != nullptr);
	const FObjectKey OwnerKey = bHasOwner ? FObjectKey(Owner) : FObjectKey();

	FScopedHubHostBucket& Bucket = FindOrAddHostBucket(Host, HostKey);
	FScopedHubGateSlot& Slot = Bucket.GateSlots.FindOrAdd(Channel);

	TSharedPtr<FScopedHubGateCallbackBox> CallbackBox = MakeShared<FScopedHubGateCallbackBox>();
	CallbackBox->OnChanged = MoveTemp(OnChanged);

	FScopedHubGateSubscriberEntry Entry;
	Entry.HandleId = HandleId;
	Entry.bHasOwner = bHasOwner;
	Entry.OwnerKey = OwnerKey;
	Entry.WeakOwner = Owner;
	Entry.Callback = CallbackBox;
	Slot.Subscribers.Add(Entry);

	FScopedHubHandleRecord Record;
	Record.HandleId = HandleId;
	Record.HostKey = HostKey;
	Record.ChannelTag = Channel;
	Record.Category = EScopedChannelCategory::Gate;
	Record.HandleKind = EScopedHubHandleKind::GateSubscriber;
	Record.bHasOwner = bHasOwner;
	Record.OwnerKey = OwnerKey;
	Storage->ActiveHandles.Add(HandleId, Record);

	if (bHasOwner)
	{
		Storage->OwnerHandles.FindOrAdd(OwnerKey).Add(HandleId);
		TrackOwnerObject(Owner, OwnerKey);
	}

	// Gate is a total 2-state boolean: bReplayCurrent = true always replays current active state (true or false).
	if (bReplayCurrent)
	{
		if (!CheckAndReportDispatchCycle(EScopedChannelCategory::Gate, Channel, TEXT("Replay")))
		{
			const bool bCurrentActive = Slot.IsActive();
			FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();
			DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::Gate, Channel, TEXT("Replay") });
			++DispatchCtx.DispatchDepth;
			CallbackBox->OnChanged(bCurrentActive);
			--DispatchCtx.DispatchDepth;
			DispatchCtx.ActiveDispatchStack.Pop();
			if (CallbackBox->bRevoked && DispatchCtx.DispatchDepth == 0)
			{
				CallbackBox->OnChanged = nullptr;
			}
		}
	}

	return FScopedHubHandle(HandleId);
}

// ---- Gate Internal Dispatch Helpers ----

bool UScopedHubDomain::DispatchGateChanged(FObjectKey HostKey, FGameplayTag Channel, bool bIsActive, uint64 ExpectedRevision, const TCHAR* Phase)
{
	if (CheckAndReportDispatchCycle(EScopedChannelCategory::Gate, Channel, Phase))
	{
		return false;
	}

	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubGateSlot* Slot = Bucket ? Bucket->GateSlots.Find(Channel) : nullptr;
	if (!Slot || Slot->Subscribers.IsEmpty())
	{
		return true;
	}
	if (Slot->Revision != ExpectedRevision)
	{
		return true;
	}

	TArray<FScopedHubGateSubscriberEntry> Snapshot = Slot->Subscribers;
	TArray<FObjectKey> StaleOwners;
	FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();

	DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::Gate, Channel, Phase });
	++DispatchCtx.DispatchDepth;
	for (const FScopedHubGateSubscriberEntry& Sub : Snapshot)
	{
		// Guard against stale outer dispatch if an earlier callback mutated this same (Host, Gate).
		const FScopedHubHostBucket* LiveBucket = Storage->HostBuckets.Find(HostKey);
		const FScopedHubGateSlot* LiveSlot = LiveBucket ? LiveBucket->GateSlots.Find(Channel) : nullptr;
		if (!LiveSlot || LiveSlot->Revision != ExpectedRevision)
		{
			break;
		}

		if (!Sub.Callback.IsValid() || Sub.Callback->bRevoked || !Sub.Callback->OnChanged)
		{
			continue;
		}
		if (Sub.bHasOwner)
		{
			const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Sub.OwnerKey);
			const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
			if (!IsOwnerObjectAlive(Sub.WeakOwner.Get(), bRequireRegistered))
			{
				StaleOwners.AddUnique(Sub.OwnerKey);
				continue;
			}
		}
		Sub.Callback->OnChanged(bIsActive);
	}
	--DispatchCtx.DispatchDepth;
	DispatchCtx.ActiveDispatchStack.Pop();

	if (DispatchCtx.DispatchDepth == 0)
	{
		for (const FScopedHubGateSubscriberEntry& Sub : Snapshot)
		{
			if (Sub.Callback.IsValid() && Sub.Callback->bRevoked)
			{
				Sub.Callback->OnChanged = nullptr;
			}
		}
	}

	for (const FObjectKey& StaleOwnerKey : StaleOwners)
	{
		RevokeByOwnerKey(StaleOwnerKey);
	}
	return true;
}

bool UScopedHubDomain::DispatchCollectedGateInactive(FGameplayTag Channel, const TArray<FScopedHubGateSubscriberEntry>& Subscribers, const TCHAR* Phase)
{
	if (Subscribers.IsEmpty())
	{
		return true;
	}
	if (CheckAndReportDispatchCycle(EScopedChannelCategory::Gate, Channel, Phase))
	{
		return false;
	}

	FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();
	DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::Gate, Channel, Phase });
	++DispatchCtx.DispatchDepth;
	for (const FScopedHubGateSubscriberEntry& Sub : Subscribers)
	{
		if (!Sub.Callback.IsValid() || !Sub.Callback->OnChanged)
		{
			continue;
		}
		if (Sub.bHasOwner)
		{
			const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Sub.OwnerKey);
			const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
			if (!IsOwnerObjectAlive(Sub.WeakOwner.Get(), bRequireRegistered))
			{
				continue;
			}
		}
		Sub.Callback->OnChanged(false);
	}
	--DispatchCtx.DispatchDepth;
	DispatchCtx.ActiveDispatchStack.Pop();
	return true;
}

int32 UScopedHubDomain::GetGateSubscriberCount(UObject* Host, FGameplayTag Channel) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return 0;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubGateSlot* Slot = Bucket ? Bucket->GateSlots.Find(Channel) : nullptr;
	return Slot ? Slot->Subscribers.Num() : 0;
}
