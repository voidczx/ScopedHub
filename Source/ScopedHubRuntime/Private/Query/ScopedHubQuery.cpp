// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubDomain.h"
#include "ScopedHubModule.h"
#include "ScopedHubStorage.h"

namespace ScopedHubQueryPrivate
{
	static const TCHAR* ValueKindName(EScopedValueKind Kind)
	{
		switch (Kind)
		{
		case EScopedValueKind::Empty:           return TEXT("Void");
		case EScopedValueKind::Bool:            return TEXT("Bool");
		case EScopedValueKind::Int32:           return TEXT("Int32");
		case EScopedValueKind::Int64:           return TEXT("Int64");
		case EScopedValueKind::Double:          return TEXT("Double");
		case EScopedValueKind::GameplayTag:     return TEXT("GameplayTag");
		case EScopedValueKind::WeakObject:      return TEXT("WeakObject");
		case EScopedValueKind::InstancedStruct: return TEXT("InstancedStruct");
		default:                                return TEXT("Unknown");
		}
	}

	static FString FormatValueDescriptor(EScopedValueKind Kind, const TWeakObjectPtr<const UScriptStruct>& StructType)
	{
		if (Kind == EScopedValueKind::InstancedStruct)
		{
			const FString StructName = StructType.IsValid() ? StructType->GetName() : TEXT("None");
			return FString::Printf(TEXT("InstancedStruct(%s)"), *StructName);
		}
		return ValueKindName(Kind);
	}

	struct FQueryDispatchFrameGuard
	{
		FScopedHubDispatchContext& Context;

		FQueryDispatchFrameGuard(FScopedHubDispatchContext& InContext, FGameplayTag Channel, const TCHAR* Phase)
			: Context(InContext)
		{
			++Context.DispatchDepth;
			Context.ActiveDispatchStack.Add({ EScopedChannelCategory::Query, Channel, Phase });
		}

		~FQueryDispatchFrameGuard()
		{
			if (!Context.ActiveDispatchStack.IsEmpty())
			{
				Context.ActiveDispatchStack.Pop(EAllowShrinking::No);
			}
			--Context.DispatchDepth;
		}
	};
}

FString FScopedQuerySchema::ToDebugString() const
{
	return FString::Printf(TEXT("[Query | %s -> %s]"),
		*ScopedHubQueryPrivate::FormatValueDescriptor(RequestKind, RequestStructType),
		*ScopedHubQueryPrivate::FormatValueDescriptor(ResponseKind, ResponseStructType));
}

// ---- Query Schema Management ----

bool UScopedHubDomain::RegisterQuerySchema(FGameplayTag Channel, const FScopedQuerySchema& Schema)
{
	if (!Channel.IsValid())
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQuerySchema] Channel tag is invalid. Register the tag via GameplayTags before use."));
		return false;
	}
	if (!Schema.IsValid())
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQuerySchema] Invalid Query schema %s for channel '%s'."),
			*Schema.ToDebugString(), *Channel.ToString());
		return false;
	}

	if (const FScopedChannelSchema* ExistingSingle = Storage->ChannelSchemas.Find(Channel))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQuerySchema] Schema conflict on channel '%s': existing=%s, requested=%s."),
			*Channel.ToString(), *ExistingSingle->ToDebugString(), *Schema.ToDebugString());
		return false;
	}

	if (const FScopedQuerySchema* ExistingQuery = Storage->QuerySchemas.Find(Channel))
	{
		if (ExistingQuery->Matches(Schema))
		{
			return true;
		}
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQuerySchema] Schema conflict on channel '%s': existing=%s, requested=%s."),
			*Channel.ToString(), *ExistingQuery->ToDebugString(), *Schema.ToDebugString());
		return false;
	}

	Storage->QuerySchemas.Add(Channel, Schema);
	return true;
}

bool UScopedHubDomain::GetQuerySchema(FGameplayTag Channel, FScopedQuerySchema& OutSchema) const
{
	if (const FScopedQuerySchema* Found = Storage->QuerySchemas.Find(Channel))
	{
		OutSchema = *Found;
		return true;
	}
	return false;
}

bool UScopedHubDomain::EnsureOrValidateQuerySchema(FGameplayTag Channel, const FScopedQuerySchema& ExpectedSchema)
{
	return RegisterQuerySchema(Channel, ExpectedSchema);
}

bool UScopedHubDomain::ValidateQuerySchemaIfRegistered(FGameplayTag Channel, const FScopedQuerySchema& ExpectedSchema) const
{
	if (!Channel.IsValid())
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem] Query channel tag is invalid."));
		return false;
	}
	if (!ExpectedSchema.IsValid())
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem] Invalid Query schema %s for channel '%s'."),
			*ExpectedSchema.ToDebugString(), *Channel.ToString());
		return false;
	}
	if (const FScopedChannelSchema* ExistingSingle = Storage->ChannelSchemas.Find(Channel))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem] Schema mismatch on channel '%s': registered=%s, requested=%s."),
			*Channel.ToString(), *ExistingSingle->ToDebugString(), *ExpectedSchema.ToDebugString());
		return false;
	}
	if (const FScopedQuerySchema* ExistingQuery = Storage->QuerySchemas.Find(Channel))
	{
		if (!ExistingQuery->Matches(ExpectedSchema))
		{
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem] Schema mismatch on channel '%s': registered=%s, requested=%s."),
				*Channel.ToString(), *ExistingQuery->ToDebugString(), *ExpectedSchema.ToDebugString());
			return false;
		}
	}
	return true;
}

// ---- Query Facility: Synchronous 1-to-1 Query / Invoke ----

FScopedHubHandle UScopedHubDomain::RegisterQueryHandlerRaw(
	UObject* Host,
	FGameplayTag Channel,
	const FScopedQuerySchema& ExpectedSchema,
	UObject* Owner,
	TFunction<bool(const FScopedValueView& Request, FScopedValue& OutResponse)>&& Handler,
	FName Reason)
{
	if (IsDomainTearingDown())
	{
		return FScopedHubHandle();
	}
	if (!IsValid(Host))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Invalid Host for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!ValidateHostDomain(Host, TEXT("RegisterQueryHandlerRaw"), Channel))
	{
		return FScopedHubHandle();
	}
	if (!Handler)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Null Handler callback for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (Owner && !IsOwnerObjectAlive(Owner, /* bRequireRegisteredIfComponent = */ false))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Invalid or dying Owner for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}

	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Warning, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Host is being removed; registration rejected for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!EnsureOrValidateQuerySchema(Channel, ExpectedSchema))
	{
		return FScopedHubHandle();
	}

	FScopedHubHostBucket& Bucket = FindOrAddHostBucket(Host, HostKey);
	FScopedHubQuerySlot* Slot = &Bucket.QuerySlots.FindOrAdd(Channel);

	if (Slot->bHasHandler)
	{
		bool bExistingAlive = Slot->HandlerBox.IsValid() && !Slot->HandlerBox->bRevoked;
		if (bExistingAlive && Slot->bHasOwner)
		{
			const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Slot->OwnerKey);
			const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
			bExistingAlive = IsOwnerObjectAlive(Slot->WeakOwner.Get(), bRequireRegistered);
		}

		if (bExistingAlive)
		{
			const FString ExistingOwnerName = Slot->WeakOwner.IsValid() ? Slot->WeakOwner->GetName() : TEXT("None");
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Query channel '%s' on Host '%s' already has an active handler (Owner='%s', Reason='%s'). Exclusive 1-to-1 slot rejected duplicate registration."),
				*Channel.ToString(), *Host->GetName(), *ExistingOwnerName, *Slot->Reason.ToString());
			return FScopedHubHandle();
		}

		// Stale dead-owner handler found before sweep: clean it up defensively so a live provider can mount.
		UE_LOG(LogScopedHub, Warning, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Evicting stale dead-owner Query handler on channel '%s' (Host='%s') before registering new handler."),
			*Channel.ToString(), *Host->GetName());
		RevokeHandleInternal(Slot->HandleId, /* bRemoveFromOwnerIndex = */ true, /* bNotifyInfluenceChange = */ false);
		Slot = &FindOrAddHostBucket(Host, HostKey).QuerySlots.FindOrAdd(Channel);
	}

	const uint64 HandleId = AllocateScopedHubHandleId(Storage->DomainKind);
	const bool bHasOwner = (Owner != nullptr);
	const FObjectKey OwnerKey = bHasOwner ? FObjectKey(Owner) : FObjectKey();

	TSharedPtr<FScopedHubQueryHandlerBox> Box = MakeShared<FScopedHubQueryHandlerBox>();
	Box->Handler = MoveTemp(Handler);
	Box->bRevoked = false;

	Slot->bHasHandler = true;
	Slot->HandleId = HandleId;
	Slot->bHasOwner = bHasOwner;
	Slot->OwnerKey = OwnerKey;
	Slot->WeakOwner = Owner;
	Slot->Reason = Reason;
	Slot->HandlerBox = MoveTemp(Box);

	FScopedHubHandleRecord Record;
	Record.HandleId = HandleId;
	Record.HostKey = HostKey;
	Record.ChannelTag = Channel;
	Record.Category = EScopedChannelCategory::Query;
	Record.HandleKind = EScopedHubHandleKind::QueryHandler;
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

EScopedQueryStatus UScopedHubDomain::ExecuteQueryRaw(
	UObject* Host,
	FGameplayTag Channel,
	const FScopedValue& Request,
	EScopedValueKind ExpectedResponseKind,
	const UScriptStruct* ExpectedResponseStructType,
	FScopedValue& OutResponse)
{
	if (IsDomainTearingDown() || !IsValid(Host) || !Channel.IsValid())
	{
		return EScopedQueryStatus::Invalid;
	}
	if (!ValidateHostDomain(Host, TEXT("ExecuteQueryRaw"), Channel))
	{
		return EScopedQueryStatus::Invalid;
	}

	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		return EScopedQueryStatus::Invalid;
	}

	FScopedQuerySchema ExpectedSchema;
	ExpectedSchema.RequestKind = Request.Kind;
	ExpectedSchema.RequestStructType = Request.GetStructType();
	ExpectedSchema.ResponseKind = ExpectedResponseKind;
	ExpectedSchema.ResponseStructType = ExpectedResponseStructType;

	if (!ValidateQuerySchemaIfRegistered(Channel, ExpectedSchema))
	{
		return EScopedQueryStatus::Invalid;
	}

	// Zero-allocation miss fast path.
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	if (!Bucket)
	{
		return EScopedQueryStatus::NoHandler;
	}
	const FScopedHubQuerySlot* Slot = Bucket->QuerySlots.Find(Channel);
	if (!Slot || !Slot->bHasHandler || !Slot->HandlerBox.IsValid() || Slot->HandlerBox->bRevoked)
	{
		return EScopedQueryStatus::NoHandler;
	}
	if (Slot->bHasOwner)
	{
		const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Slot->OwnerKey);
		const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
		if (!IsOwnerObjectAlive(Slot->WeakOwner.Get(), bRequireRegistered))
		{
			return EScopedQueryStatus::NoHandler;
		}
	}

	if (CheckAndReportDispatchCycle(EScopedChannelCategory::Query, Channel, TEXT("Execute")))
	{
		return EScopedQueryStatus::CycleDetected;
	}

	TSharedPtr<FScopedHubQueryHandlerBox> HandlerBox = Slot->HandlerBox;
	if (!HandlerBox.IsValid() || HandlerBox->bRevoked || !HandlerBox->Handler)
	{
		return EScopedQueryStatus::NoHandler;
	}

	FScopedValue CandidateResponse;
	bool bHandled = false;
	{
		ScopedHubQueryPrivate::FQueryDispatchFrameGuard Guard(FScopedHubDispatchContext::Get(), Channel, TEXT("Execute"));
		bHandled = HandlerBox->Handler(FScopedValueView(Request), CandidateResponse);
	}

	if (!bHandled)
	{
		return EScopedQueryStatus::Declined;
	}

	if (ExpectedResponseKind == EScopedValueKind::Empty)
	{
		OutResponse.Reset();
		return EScopedQueryStatus::Handled;
	}

	if (CandidateResponse.Kind != ExpectedResponseKind
		|| (ExpectedResponseKind == EScopedValueKind::InstancedStruct && CandidateResponse.GetStructType() != ExpectedResponseStructType))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::ExecuteQueryRaw] Handler on channel '%s' returned mismatched response kind (expected=%s, actual=%s)."),
			*Channel.ToString(),
			*ScopedHubQueryPrivate::FormatValueDescriptor(ExpectedResponseKind, ExpectedResponseStructType),
			*ScopedHubQueryPrivate::FormatValueDescriptor(CandidateResponse.Kind, CandidateResponse.GetStructType()));
		return EScopedQueryStatus::Invalid;
	}

	OutResponse = MoveTemp(CandidateResponse);
	return EScopedQueryStatus::Handled;
}

bool UScopedHubDomain::TryGetQueryHandlerInfo(UObject* Host, FGameplayTag Channel, FScopedQueryHandlerInfo& OutInfo) const
{
	OutInfo = FScopedQueryHandlerInfo();
	if (IsDomainTearingDown() || !IsValid(Host) || !Channel.IsValid())
	{
		return false;
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		return false;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Query))
	{
		return false;
	}

	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	if (!Bucket)
	{
		return false;
	}
	const FScopedHubQuerySlot* Slot = Bucket->QuerySlots.Find(Channel);
	if (!Slot || !Slot->bHasHandler || !Slot->HandlerBox.IsValid() || Slot->HandlerBox->bRevoked)
	{
		return false;
	}
	if (Slot->bHasOwner)
	{
		const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Slot->OwnerKey);
		const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
		if (!IsOwnerObjectAlive(Slot->WeakOwner.Get(), bRequireRegistered))
		{
			return false;
		}
	}
	OutInfo.Handle = FScopedHubHandle(Slot->HandleId);
	OutInfo.Owner = Slot->WeakOwner;
	OutInfo.Reason = Slot->Reason;
	return true;
}
