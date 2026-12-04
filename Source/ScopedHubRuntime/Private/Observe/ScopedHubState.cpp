// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubDomain.h"
#include "ScopedHubModule.h"
#include "ScopedHubStorage.h"

namespace ScopedHubStatePrivate
{
	static const FScopedHubStateSlot* FindLiveStateSlot(const FScopedHubStorage& Storage, UObject* Host, FGameplayTag Channel)
	{
		if (!IsValid(Host) || !Channel.IsValid())
		{
			return nullptr;
		}
		const FScopedHubHostBucket* Bucket = Storage.HostBuckets.Find(FObjectKey(Host));
		const FScopedHubStateSlot* Slot = Bucket ? Bucket->StateSlots.Find(Channel) : nullptr;
		return (Slot && Slot->bHasValue) ? Slot : nullptr;
	}
}

// ---- Observe Facility: State Raw ABI ----

bool UScopedHubDomain::SetStateValue(UObject* Host, FGameplayTag Channel, const FScopedValue& Value, UObject* Owner)
{
	if (!IsValid(Host))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SetStateValue] Invalid Host for channel '%s'."), *Channel.ToString());
		return false;
	}
	if (!ValidateHostDomain(Host, TEXT("SetStateValue"), Channel))
	{
		return false;
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SetStateValue] Host '%s' is currently being destroyed; refused write to state channel '%s'."),
			*Host->GetName(), *Channel.ToString());
		return false;
	}
	if (Owner && !IsValid(Owner))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SetStateValue] Invalid Owner for channel '%s'."), *Channel.ToString());
		return false;
	}
	if (Value.IsEmpty())
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SetStateValue] Cannot write empty FScopedValue to state channel '%s'. Use ClearState instead."), *Channel.ToString());
		return false;
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::State;
	ExpectedSchema.ValueKind = Value.Kind;
	ExpectedSchema.StructType = Value.GetStructType();
	if (!EnsureOrValidateSchema(Channel, ExpectedSchema))
	{
		return false;
	}

	FScopedHubHostBucket& Bucket = FindOrAddHostBucket(Host, HostKey);
	FScopedHubStateSlot& Slot = Bucket.StateSlots.FindOrAdd(Channel);

	// Update value ownership index even if value is unchanged.
	const bool bNewHasOwner = (Owner != nullptr);
	const FObjectKey NewOwnerKey = bNewHasOwner ? FObjectKey(Owner) : FObjectKey();
	if (Slot.bHasValueOwner && (!bNewHasOwner || Slot.ValueOwnerKey != NewOwnerKey))
	{
		UnregisterOwnerStateSlot(Slot.ValueOwnerKey, HostKey, Channel);
	}
	if (bNewHasOwner && (!Slot.bHasValueOwner || Slot.ValueOwnerKey != NewOwnerKey))
	{
		Storage->OwnerStateSlots.FindOrAdd(NewOwnerKey).AddUnique(FScopedHubHostChannelPair(HostKey, Channel));
		TrackOwnerObject(Owner, NewOwnerKey);
	}
	Slot.bHasValueOwner = bNewHasOwner;
	Slot.ValueOwnerKey = NewOwnerKey;
	Slot.WeakValueOwner = Owner;

	// Idempotency check: avoid redundant cross-language callbacks when value has not changed.
	if (Slot.bHasValue && Slot.Value.Equals(Value))
	{
		return true;
	}

	Slot.bHasValue = true;
	Slot.Value = Value;

	return DispatchStateValue(HostKey, Channel, Value);
}

bool UScopedHubDomain::TryGetStateValue(UObject* Host, FGameplayTag Channel, FScopedValue& OutValue) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return false;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::State))
	{
		return false;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	if (!Bucket)
	{
		return false;
	}
	const FScopedHubStateSlot* Slot = Bucket->StateSlots.Find(Channel);
	if (!Slot || !Slot->bHasValue)
	{
		return false;
	}
	OutValue = Slot->Value;
	return true;
}

bool UScopedHubDomain::SetStateStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, const void* SrcMemory, UObject* Owner)
{
	if (!StructType || !SrcMemory)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SetStateStruct] Invalid StructType or SrcMemory for channel '%s'."), *Channel.ToString());
		return false;
	}
	return SetStateValue(Host, Channel, FScopedValue::MakeStruct(StructType, SrcMemory), Owner);
}

bool UScopedHubDomain::TryGetStateStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, void* OutMemory) const
{
	if (!StructType || !OutMemory)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::TryGetStateStruct] Invalid StructType or OutMemory for channel '%s'."), *Channel.ToString());
		return false;
	}
	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::State;
	ExpectedSchema.ValueKind = EScopedValueKind::InstancedStruct;
	ExpectedSchema.StructType = StructType;
	if (!ValidateSchemaIfRegistered(Channel, ExpectedSchema))
	{
		return false;
	}
	if (!IsValid(Host))
	{
		return false;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubStateSlot* Slot = Bucket ? Bucket->StateSlots.Find(Channel) : nullptr;
	if (!Slot || !Slot->bHasValue)
	{
		return false;
	}
	return Slot->Value.CopyStructTo(StructType, OutMemory);
}

bool UScopedHubDomain::HasState(UObject* Host, FGameplayTag Channel) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return false;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::State))
	{
		return false;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubStateSlot* Slot = Bucket ? Bucket->StateSlots.Find(Channel) : nullptr;
	return Slot != nullptr && Slot->bHasValue;
}

bool UScopedHubDomain::ClearState(UObject* Host, FGameplayTag Channel, UObject* Owner)
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return false;
	}
	if (!ValidateHostDomain(Host, TEXT("ClearState"), Channel))
	{
		return false;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::State))
	{
		return false;
	}
	const FObjectKey HostKey(Host);
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubStateSlot* Slot = Bucket ? Bucket->StateSlots.Find(Channel) : nullptr;
	if (!Slot || !Slot->bHasValue)
	{
		return false;
	}
	if (Owner && Slot->bHasValueOwner && Slot->ValueOwnerKey != FObjectKey(Owner))
	{
		UE_LOG(LogScopedHub, Warning, TEXT("[UScopedHubSubsystem::ClearState] State channel '%s' on '%s' is owned by another object; ignored clear request from '%s'."),
			*Channel.ToString(), *Host->GetName(), *Owner->GetName());
		return false;
	}

	if (Slot->bHasValueOwner)
	{
		UnregisterOwnerStateSlot(Slot->ValueOwnerKey, HostKey, Channel);
	}
	Slot->bHasValue = false;
	Slot->Value.Reset();
	Slot->bHasValueOwner = false;
	Slot->ValueOwnerKey = FObjectKey();
	Slot->WeakValueOwner.Reset();

	DispatchStateCleared(HostKey, Channel, TEXT("Cleared"));
	PruneStateSlotIfEmpty(HostKey, Channel);
	return true;
}

FScopedHubHandle UScopedHubDomain::SubscribeStateRaw(
	UObject* Host,
	FGameplayTag Channel,
	EScopedValueKind ExpectedKind,
	const UScriptStruct* ExpectedStructType,
	UObject* Owner,
	bool bReplayCurrent,
	TFunction<void(const FScopedValueView&)>&& OnValue,
	TFunction<void()>&& OnCleared)
{
	if (!IsValid(Host))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeStateRaw] Invalid Host for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!ValidateHostDomain(Host, TEXT("SubscribeStateRaw"), Channel))
	{
		return FScopedHubHandle();
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeStateRaw] Host '%s' is currently being destroyed; refused subscription to state channel '%s'."),
			*Host->GetName(), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (Owner && !IsValid(Owner))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeStateRaw] Invalid Owner for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!OnValue)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeStateRaw] Empty OnValue callback for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::State;
	ExpectedSchema.ValueKind = ExpectedKind;
	ExpectedSchema.StructType = ExpectedStructType;
	if (!EnsureOrValidateSchema(Channel, ExpectedSchema))
	{
		return FScopedHubHandle();
	}

	const uint64 HandleId = AllocateScopedHubHandleId(Storage->DomainKind);
	const bool bHasOwner = (Owner != nullptr);
	const FObjectKey OwnerKey = bHasOwner ? FObjectKey(Owner) : FObjectKey();

	FScopedHubHostBucket& Bucket = FindOrAddHostBucket(Host, HostKey);
	FScopedHubStateSlot& Slot = Bucket.StateSlots.FindOrAdd(Channel);

	TSharedPtr<FScopedHubStateCallbackBox> CallbackBox = MakeShared<FScopedHubStateCallbackBox>();
	CallbackBox->OnValue = MoveTemp(OnValue);
	CallbackBox->OnCleared = MoveTemp(OnCleared);

	FScopedHubStateSubscriberEntry Entry;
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
	Record.Category = EScopedChannelCategory::State;
	Record.HandleKind = EScopedHubHandleKind::StateSubscriber;
	Record.bHasOwner = bHasOwner;
	Record.OwnerKey = OwnerKey;
	Storage->ActiveHandles.Add(HandleId, Record);

	if (bHasOwner)
	{
		Storage->OwnerHandles.FindOrAdd(OwnerKey).Add(HandleId);
		TrackOwnerObject(Owner, OwnerKey);
	}

	if (bReplayCurrent && Slot.bHasValue)
	{
		if (!CheckAndReportDispatchCycle(EScopedChannelCategory::State, Channel, TEXT("Replay")))
		{
			const FScopedValue ValueSnapshot = Slot.Value;
			const FScopedValueView View(ValueSnapshot);
			FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();
			DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::State, Channel, TEXT("Replay") });
			++DispatchCtx.DispatchDepth;
			CallbackBox->OnValue(View);
			--DispatchCtx.DispatchDepth;
			DispatchCtx.ActiveDispatchStack.Pop();
			if (CallbackBox->bRevoked && DispatchCtx.DispatchDepth == 0)
			{
				CallbackBox->OnValue = nullptr;
				CallbackBox->OnCleared = nullptr;
			}
		}
	}

	return FScopedHubHandle(HandleId);
}

// ---- State Dispatch Helpers ----

bool UScopedHubDomain::DispatchStateValue(FObjectKey HostKey, FGameplayTag Channel, const FScopedValue& Value)
{
	if (CheckAndReportDispatchCycle(EScopedChannelCategory::State, Channel, TEXT("OnValue")))
	{
		return false;
	}

	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubStateSlot* Slot = Bucket ? Bucket->StateSlots.Find(Channel) : nullptr;
	if (!Slot || Slot->Subscribers.IsEmpty())
	{
		return true;
	}

	const TArray<FScopedHubStateSubscriberEntry> Snapshot = Slot->Subscribers;
	const FScopedValue ValueSnapshot = Value;
	const FScopedValueView View(ValueSnapshot);

	TArray<FObjectKey> StaleOwners;
	FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();

	DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::State, Channel, TEXT("OnValue") });
	++DispatchCtx.DispatchDepth;
	for (const FScopedHubStateSubscriberEntry& Sub : Snapshot)
	{
		if (!Storage->ActiveHandles.Contains(Sub.HandleId))
		{
			continue;
		}
		if (!Sub.Callback.IsValid() || Sub.Callback->bRevoked || !Sub.Callback->OnValue)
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
		Sub.Callback->OnValue(View);
	}
	--DispatchCtx.DispatchDepth;
	DispatchCtx.ActiveDispatchStack.Pop();

	if (DispatchCtx.DispatchDepth == 0)
	{
		for (const FScopedHubStateSubscriberEntry& Sub : Snapshot)
		{
			if (Sub.Callback.IsValid() && Sub.Callback->bRevoked)
			{
				Sub.Callback->OnValue = nullptr;
				Sub.Callback->OnCleared = nullptr;
			}
		}
	}

	for (const FObjectKey& StaleOwnerKey : StaleOwners)
	{
		RevokeByOwnerKey(StaleOwnerKey);
	}
	return true;
}

bool UScopedHubDomain::DispatchStateCleared(FObjectKey HostKey, FGameplayTag Channel, const TCHAR* Phase)
{
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubStateSlot* Slot = Bucket ? Bucket->StateSlots.Find(Channel) : nullptr;
	if (!Slot || Slot->Subscribers.IsEmpty())
	{
		return true;
	}

	if (CheckAndReportDispatchCycle(EScopedChannelCategory::State, Channel, Phase))
	{
		return false;
	}

	const TArray<FScopedHubStateSubscriberEntry> Snapshot = Slot->Subscribers;
	TArray<FObjectKey> StaleOwners;
	FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();

	DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::State, Channel, Phase });
	++DispatchCtx.DispatchDepth;
	for (const FScopedHubStateSubscriberEntry& Sub : Snapshot)
	{
		if (!Storage->ActiveHandles.Contains(Sub.HandleId))
		{
			continue;
		}
		if (!Sub.Callback.IsValid() || Sub.Callback->bRevoked || !Sub.Callback->OnCleared)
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
		Sub.Callback->OnCleared();
	}
	--DispatchCtx.DispatchDepth;
	DispatchCtx.ActiveDispatchStack.Pop();

	if (DispatchCtx.DispatchDepth == 0)
	{
		for (const FScopedHubStateSubscriberEntry& Sub : Snapshot)
		{
			if (Sub.Callback.IsValid() && Sub.Callback->bRevoked)
			{
				Sub.Callback->OnValue = nullptr;
				Sub.Callback->OnCleared = nullptr;
			}
		}
	}

	for (const FObjectKey& StaleOwnerKey : StaleOwners)
	{
		RevokeByOwnerKey(StaleOwnerKey);
	}
	return true;
}

bool UScopedHubDomain::DispatchCollectedStateCleared(FGameplayTag Channel, const TArray<FScopedHubStateSubscriberEntry>& Subscribers, const TCHAR* Phase)
{
	if (Subscribers.IsEmpty())
	{
		return true;
	}
	if (CheckAndReportDispatchCycle(EScopedChannelCategory::State, Channel, Phase))
	{
		return false;
	}

	FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();
	DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::State, Channel, Phase });
	++DispatchCtx.DispatchDepth;
	for (const FScopedHubStateSubscriberEntry& Sub : Subscribers)
	{
		if (!Sub.Callback.IsValid() || !Sub.Callback->OnCleared)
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
		Sub.Callback->OnCleared();
	}
	--DispatchCtx.DispatchDepth;
	DispatchCtx.ActiveDispatchStack.Pop();
	return true;
}

// ---- Typed C++ Convenience Wrappers: State ----

bool UScopedHubDomain::TryGetStateBool(UObject* Host, FGameplayTag Channel, bool& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::State, EScopedValueKind::Bool, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubStateSlot* Slot = ScopedHubStatePrivate::FindLiveStateSlot(*Storage, Host, Channel);
	return Slot && Slot->Value.TryGetBool(OutValue);
}

bool UScopedHubDomain::TryGetStateInt32(UObject* Host, FGameplayTag Channel, int32& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::State, EScopedValueKind::Int32, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubStateSlot* Slot = ScopedHubStatePrivate::FindLiveStateSlot(*Storage, Host, Channel);
	return Slot && Slot->Value.TryGetInt32(OutValue);
}

bool UScopedHubDomain::TryGetStateInt64(UObject* Host, FGameplayTag Channel, int64& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::State, EScopedValueKind::Int64, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubStateSlot* Slot = ScopedHubStatePrivate::FindLiveStateSlot(*Storage, Host, Channel);
	return Slot && Slot->Value.TryGetInt64(OutValue);
}

bool UScopedHubDomain::TryGetStateDouble(UObject* Host, FGameplayTag Channel, double& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::State, EScopedValueKind::Double, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubStateSlot* Slot = ScopedHubStatePrivate::FindLiveStateSlot(*Storage, Host, Channel);
	return Slot && Slot->Value.TryGetDouble(OutValue);
}

bool UScopedHubDomain::TryGetStateFloat(UObject* Host, FGameplayTag Channel, float& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::State, EScopedValueKind::Double, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubStateSlot* Slot = ScopedHubStatePrivate::FindLiveStateSlot(*Storage, Host, Channel);
	return Slot && Slot->Value.TryGetFloat(OutValue);
}

bool UScopedHubDomain::TryGetStateTag(UObject* Host, FGameplayTag Channel, FGameplayTag& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::State, EScopedValueKind::GameplayTag, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubStateSlot* Slot = ScopedHubStatePrivate::FindLiveStateSlot(*Storage, Host, Channel);
	return Slot && Slot->Value.TryGetTag(OutValue);
}

bool UScopedHubDomain::TryGetStateObject(UObject* Host, FGameplayTag Channel, UObject*& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::State, EScopedValueKind::WeakObject, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubStateSlot* Slot = ScopedHubStatePrivate::FindLiveStateSlot(*Storage, Host, Channel);
	return Slot && Slot->Value.TryGetObject(OutValue);
}

FScopedHubHandle UScopedHubDomain::SubscribeStateBool(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(bool)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeStateRaw(Host, Channel, EScopedValueKind::Bool, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsBool()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeStateInt32(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int32)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeStateRaw(Host, Channel, EScopedValueKind::Int32, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsInt32()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeStateInt64(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int64)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeStateRaw(Host, Channel, EScopedValueKind::Int64, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsInt64()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeStateDouble(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(double)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeStateRaw(Host, Channel, EScopedValueKind::Double, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsDouble()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeStateFloat(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(float)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeStateRaw(Host, Channel, EScopedValueKind::Double, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsFloat()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeStateTag(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(FGameplayTag)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeStateRaw(Host, Channel, EScopedValueKind::GameplayTag, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsTag()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeStateObject(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(UObject*)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeStateRaw(Host, Channel, EScopedValueKind::WeakObject, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsObject()); },
		MoveTemp(OnCleared));
}

int32 UScopedHubDomain::GetStateSubscriberCount(UObject* Host, FGameplayTag Channel) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return 0;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubStateSlot* Slot = Bucket ? Bucket->StateSlots.Find(Channel) : nullptr;
	return Slot ? Slot->Subscribers.Num() : 0;
}
