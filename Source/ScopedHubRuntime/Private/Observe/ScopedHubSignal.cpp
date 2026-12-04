// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubDomain.h"
#include "ScopedHubModule.h"
#include "ScopedHubStorage.h"

// ---- Observe Facility: Signal Raw ABI ----

bool UScopedHubDomain::EmitSignalRaw(UObject* Host, FGameplayTag Channel, const FScopedValue& Payload)
{
	if (!IsValid(Host))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::EmitSignalRaw] Invalid Host for channel '%s'."), *Channel.ToString());
		return false;
	}
	if (!ValidateHostDomain(Host, TEXT("EmitSignalRaw"), Channel))
	{
		return false;
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::EmitSignalRaw] Host '%s' is currently being destroyed; refused signal '%s'."),
			*Host->GetName(), *Channel.ToString());
		return false;
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::Signal;
	ExpectedSchema.ValueKind = Payload.Kind;
	ExpectedSchema.StructType = Payload.GetStructType();
	if (!EnsureOrValidateSchema(Channel, ExpectedSchema))
	{
		return false;
	}

	// Zero-bucket / zero-allocation fast path when nobody is subscribed on this Host/Channel.
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubSignalSlot* Slot = Bucket ? Bucket->SignalSlots.Find(Channel) : nullptr;
	if (!Slot || Slot->Subscribers.IsEmpty())
	{
		return true;
	}

	return DispatchSignalSubscribers(HostKey, Channel, Payload);
}

bool UScopedHubDomain::EmitSignalStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, const void* SrcMemory)
{
	if (!IsValid(Host))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::EmitSignalStruct] Invalid Host for channel '%s'."), *Channel.ToString());
		return false;
	}
	if (!ValidateHostDomain(Host, TEXT("EmitSignalStruct"), Channel))
	{
		return false;
	}
	if (!StructType || !SrcMemory)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::EmitSignalStruct] Invalid StructType or SrcMemory for channel '%s'."), *Channel.ToString());
		return false;
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::EmitSignalStruct] Host '%s' is currently being destroyed; refused signal '%s'."),
			*Host->GetName(), *Channel.ToString());
		return false;
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::Signal;
	ExpectedSchema.ValueKind = EScopedValueKind::InstancedStruct;
	ExpectedSchema.StructType = StructType;
	if (!EnsureOrValidateSchema(Channel, ExpectedSchema))
	{
		return false;
	}

	// Zero-allocation fast path: skip FInstancedStruct allocation/copy entirely if there are no listeners.
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubSignalSlot* Slot = Bucket ? Bucket->SignalSlots.Find(Channel) : nullptr;
	if (!Slot || Slot->Subscribers.IsEmpty())
	{
		return true;
	}

	const FScopedValue Payload = FScopedValue::MakeStruct(StructType, SrcMemory);
	return DispatchSignalSubscribers(HostKey, Channel, Payload);
}

FScopedHubHandle UScopedHubDomain::SubscribeSignalRaw(
	UObject* Host,
	FGameplayTag Channel,
	EScopedValueKind ExpectedKind,
	const UScriptStruct* ExpectedStructType,
	UObject* Owner,
	bool bOnce,
	TFunction<void(const FScopedValueView&)>&& OnSignal)
{
	if (!IsValid(Host))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeSignalRaw] Invalid Host for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!ValidateHostDomain(Host, TEXT("SubscribeSignalRaw"), Channel))
	{
		return FScopedHubHandle();
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeSignalRaw] Host '%s' is currently being destroyed; refused subscription to signal channel '%s'."),
			*Host->GetName(), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (Owner && !IsValid(Owner))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeSignalRaw] Invalid Owner for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!OnSignal)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeSignalRaw] Empty OnSignal callback for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::Signal;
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
	FScopedHubSignalSlot& Slot = Bucket.SignalSlots.FindOrAdd(Channel);

	TSharedPtr<FScopedHubSignalCallbackBox> CallbackBox = MakeShared<FScopedHubSignalCallbackBox>();
	CallbackBox->OnSignal = MoveTemp(OnSignal);

	FScopedHubSignalSubscriberEntry Entry;
	Entry.HandleId = HandleId;
	Entry.bHasOwner = bHasOwner;
	Entry.bOnce = bOnce;
	Entry.OwnerKey = OwnerKey;
	Entry.WeakOwner = Owner;
	Entry.Callback = CallbackBox;
	Slot.Subscribers.Add(Entry);

	FScopedHubHandleRecord Record;
	Record.HandleId = HandleId;
	Record.HostKey = HostKey;
	Record.ChannelTag = Channel;
	Record.Category = EScopedChannelCategory::Signal;
	Record.HandleKind = EScopedHubHandleKind::SignalSubscriber;
	Record.bHasOwner = bHasOwner;
	Record.OwnerKey = OwnerKey;
	Storage->ActiveHandles.Add(HandleId, Record);

	if (bHasOwner)
	{
		Storage->OwnerHandles.FindOrAdd(OwnerKey).Add(HandleId);
		TrackOwnerObject(Owner, OwnerKey);
	}

	return FScopedHubHandle(HandleId);
}

// ---- Signal Dispatch Helper ----

bool UScopedHubDomain::DispatchSignalSubscribers(FObjectKey HostKey, FGameplayTag Channel, const FScopedValue& Payload)
{
	if (CheckAndReportDispatchCycle(EScopedChannelCategory::Signal, Channel, TEXT("Emit")))
	{
		return false;
	}

	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubSignalSlot* Slot = Bucket ? Bucket->SignalSlots.Find(Channel) : nullptr;
	if (!Slot || Slot->Subscribers.IsEmpty())
	{
		return true;
	}

	// Copy subscriber snapshot and payload snapshot so re-entrant Subscribe/SubscribeOnce/Revoke cannot invalidate iteration.
	const TArray<FScopedHubSignalSubscriberEntry> Snapshot = Slot->Subscribers;
	const FScopedValue PayloadSnapshot = Payload;
	const FScopedValueView View(PayloadSnapshot);

	TArray<FObjectKey> StaleOwners;
	FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();

	DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::Signal, Channel, TEXT("Emit") });
	++DispatchCtx.DispatchDepth;
	for (const FScopedHubSignalSubscriberEntry& Sub : Snapshot)
	{
		if (!Storage->ActiveHandles.Contains(Sub.HandleId))
		{
			continue;
		}
		if (!Sub.Callback.IsValid() || Sub.Callback->bRevoked || !Sub.Callback->OnSignal)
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

		if (Sub.bOnce)
		{
			// Revoke before invoking callback:
			// 1. Re-entrant EmitSignal on the same channel will never fire this Once handle twice.
			// 2. Re-arming SubscribeSignalOnce on the same channel inside OnSignal inserts into live Slot->Subscribers
			//    (not Snapshot), so it cleanly waits for the next EmitSignal.
			// 3. Because DispatchDepth > 0, Callback->OnSignal stays alive until outer dispatch completes.
			RevokeHandleInternal(Sub.HandleId, /* bRemoveFromOwnerIndex = */ true, /* bNotifyInfluenceChange = */ true);
		}

		Sub.Callback->OnSignal(View);
	}
	--DispatchCtx.DispatchDepth;
	DispatchCtx.ActiveDispatchStack.Pop();

	if (DispatchCtx.DispatchDepth == 0)
	{
		for (const FScopedHubSignalSubscriberEntry& Sub : Snapshot)
		{
			if (Sub.Callback.IsValid() && Sub.Callback->bRevoked)
			{
				Sub.Callback->OnSignal = nullptr;
			}
		}
	}

	for (const FObjectKey& StaleOwnerKey : StaleOwners)
	{
		RevokeByOwnerKey(StaleOwnerKey);
	}
	return true;
}

// ---- Typed C++ Convenience Wrappers: Signal ----

FScopedHubHandle UScopedHubDomain::SubscribeSignal(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void()>&& OnSignal, bool bOnce)
{
	if (!OnSignal)
	{
		return FScopedHubHandle();
	}
	return SubscribeSignalRaw(Host, Channel, EScopedValueKind::Empty, nullptr, Owner, bOnce,
		[Callback = MoveTemp(OnSignal)](const FScopedValueView&) { Callback(); });
}

FScopedHubHandle UScopedHubDomain::SubscribeSignalBool(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(bool)>&& OnSignal, bool bOnce)
{
	if (!OnSignal)
	{
		return FScopedHubHandle();
	}
	return SubscribeSignalRaw(Host, Channel, EScopedValueKind::Bool, nullptr, Owner, bOnce,
		[Callback = MoveTemp(OnSignal)](const FScopedValueView& View) { Callback(View.AsBool()); });
}

FScopedHubHandle UScopedHubDomain::SubscribeSignalInt32(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int32)>&& OnSignal, bool bOnce)
{
	if (!OnSignal)
	{
		return FScopedHubHandle();
	}
	return SubscribeSignalRaw(Host, Channel, EScopedValueKind::Int32, nullptr, Owner, bOnce,
		[Callback = MoveTemp(OnSignal)](const FScopedValueView& View) { Callback(View.AsInt32()); });
}

FScopedHubHandle UScopedHubDomain::SubscribeSignalInt64(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int64)>&& OnSignal, bool bOnce)
{
	if (!OnSignal)
	{
		return FScopedHubHandle();
	}
	return SubscribeSignalRaw(Host, Channel, EScopedValueKind::Int64, nullptr, Owner, bOnce,
		[Callback = MoveTemp(OnSignal)](const FScopedValueView& View) { Callback(View.AsInt64()); });
}

FScopedHubHandle UScopedHubDomain::SubscribeSignalDouble(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(double)>&& OnSignal, bool bOnce)
{
	if (!OnSignal)
	{
		return FScopedHubHandle();
	}
	return SubscribeSignalRaw(Host, Channel, EScopedValueKind::Double, nullptr, Owner, bOnce,
		[Callback = MoveTemp(OnSignal)](const FScopedValueView& View) { Callback(View.AsDouble()); });
}

FScopedHubHandle UScopedHubDomain::SubscribeSignalFloat(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(float)>&& OnSignal, bool bOnce)
{
	if (!OnSignal)
	{
		return FScopedHubHandle();
	}
	return SubscribeSignalRaw(Host, Channel, EScopedValueKind::Double, nullptr, Owner, bOnce,
		[Callback = MoveTemp(OnSignal)](const FScopedValueView& View) { Callback(View.AsFloat()); });
}

FScopedHubHandle UScopedHubDomain::SubscribeSignalTag(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(FGameplayTag)>&& OnSignal, bool bOnce)
{
	if (!OnSignal)
	{
		return FScopedHubHandle();
	}
	return SubscribeSignalRaw(Host, Channel, EScopedValueKind::GameplayTag, nullptr, Owner, bOnce,
		[Callback = MoveTemp(OnSignal)](const FScopedValueView& View) { Callback(View.AsTag()); });
}

FScopedHubHandle UScopedHubDomain::SubscribeSignalObject(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(UObject*)>&& OnSignal, bool bOnce)
{
	if (!OnSignal)
	{
		return FScopedHubHandle();
	}
	return SubscribeSignalRaw(Host, Channel, EScopedValueKind::WeakObject, nullptr, Owner, bOnce,
		[Callback = MoveTemp(OnSignal)](const FScopedValueView& View) { Callback(View.AsObject()); });
}

int32 UScopedHubDomain::GetSignalSubscriberCount(UObject* Host, FGameplayTag Channel) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return 0;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubSignalSlot* Slot = Bucket ? Bucket->SignalSlots.Find(Channel) : nullptr;
	return Slot ? Slot->Subscribers.Num() : 0;
}
