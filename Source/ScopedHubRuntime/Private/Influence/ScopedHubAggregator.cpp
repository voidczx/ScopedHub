// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubDomain.h"
#include "ScopedHubModule.h"
#include "ScopedHubStorage.h"

namespace ScopedHubAggregatorPrivate
{
	static int64 SaturatingAddInt64(int64 A, int64 B)
	{
		if (B > 0 && A > MAX_int64 - B)
		{
			return MAX_int64;
		}
		if (B < 0 && A < MIN_int64 - B)
		{
			return MIN_int64;
		}
		return A + B;
	}

	static int64 SaturatingMulInt64(int64 A, int64 B)
	{
		if (A == 0 || B == 0)
		{
			return 0;
		}
		const bool bNeg = (A < 0) != (B < 0);
		const uint64 UA = (A < 0) ? (static_cast<uint64>(-(A + 1)) + 1ULL) : static_cast<uint64>(A);
		const uint64 UB = (B < 0) ? (static_cast<uint64>(-(B + 1)) + 1ULL) : static_cast<uint64>(B);
		const uint64 Limit = bNeg ? (static_cast<uint64>(MAX_int64) + 1ULL) : static_cast<uint64>(MAX_int64);
		if (UA > Limit / UB)
		{
			return bNeg ? MIN_int64 : MAX_int64;
		}
		const uint64 Prod = UA * UB;
		if (bNeg)
		{
			return (Prod == Limit) ? MIN_int64 : -static_cast<int64>(Prod);
		}
		return static_cast<int64>(Prod);
	}

	static const FScopedHubAggregatorSlot* FindLiveAggregatorSlot(const FScopedHubStorage& Storage, UObject* Host, FGameplayTag Channel)
	{
		if (!IsValid(Host) || !Channel.IsValid())
		{
			return nullptr;
		}
		const FScopedHubHostBucket* Bucket = Storage.HostBuckets.Find(FObjectKey(Host));
		const FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
		return (Slot && Slot->bHasEffectiveValue) ? Slot : nullptr;
	}

	static bool ValidateAggregatorValue(const FScopedValue& Value, const TCHAR* Context, FGameplayTag Channel)
	{
		if (!ScopedHubInfluence::IsValidAggregatorKind(Value.Kind))
		{
			if (Value.Kind == EScopedValueKind::Bool)
			{
				UE_LOG(LogScopedHub, Error, TEXT("[%s] Bool is not supported on Aggregator channel '%s'. Use Gate for monotonic boolean locks or GameplayTag Aggregator for priority policy switches."),
					Context, *Channel.ToString());
			}
			else
			{
				UE_LOG(LogScopedHub, Error, TEXT("[%s] Unsupported or empty value kind for Aggregator channel '%s'."), Context, *Channel.ToString());
			}
			return false;
		}
		if (Value.Kind == EScopedValueKind::Double && FMath::IsNaN(Value.Primitive.DoubleVal))
		{
			UE_LOG(LogScopedHub, Error, TEXT("[%s] Rejected NaN double value on Aggregator channel '%s'."), Context, *Channel.ToString());
			return false;
		}
		return true;
	}
}

// ---- Deterministic Slot Evaluation ----

bool ScopedHubAggregatorInternal::EvaluateSlot(const FScopedHubAggregatorSlot& Slot, FScopedValue& OutEffectiveValue)
{
	// Step 1: Check Override modifiers first (highest Priority wins; tie-breaker: largest HandleId / last-in wins).
	const FScopedHubAggregatorModifierEntry* WinningOverride = nullptr;
	for (const FScopedHubAggregatorModifierEntry& Mod : Slot.Modifiers)
	{
		if (Mod.Op != EScopedAggregatorOp::Override)
		{
			continue;
		}
		if (!WinningOverride
			|| Mod.Priority > WinningOverride->Priority
			|| (Mod.Priority == WinningOverride->Priority && Mod.HandleId > WinningOverride->HandleId))
		{
			WinningOverride = &Mod;
		}
	}

	if (WinningOverride)
	{
		OutEffectiveValue = WinningOverride->Magnitude;
		return true;
	}

	// Step 2: Without an Override, a HostBase is required to produce an effective value.
	if (!Slot.bHasBase)
	{
		OutEffectiveValue.Reset();
		return false;
	}

	// Step 3: Non-numeric priority-stack channels simply return BaseValue when no Override is active.
	const EScopedValueKind Kind = Slot.BaseValue.Kind;
	if (!ScopedHubInfluence::IsNumericAggregatorKind(Kind))
	{
		OutEffectiveValue = Slot.BaseValue;
		return true;
	}

	// Step 4: Numeric deterministic pipeline: Base -> + Sum(Add) -> * Prod(Multiply) -> ClampMin -> ClampMax.
	if (Kind == EScopedValueKind::Double)
	{
		double Value = Slot.BaseValue.Primitive.DoubleVal;
		double AddSum = 0.0;
		double MulProd = 1.0;
		bool bHasClampMin = false;
		double MaxClampMin = 0.0;
		bool bHasClampMax = false;
		double MinClampMax = 0.0;

		for (const FScopedHubAggregatorModifierEntry& Mod : Slot.Modifiers)
		{
			const double Mag = Mod.Magnitude.Primitive.DoubleVal;
			switch (Mod.Op)
			{
			case EScopedAggregatorOp::Add:
				AddSum += Mag;
				break;
			case EScopedAggregatorOp::Multiply:
				MulProd *= Mag;
				break;
			case EScopedAggregatorOp::ClampMin:
				MaxClampMin = bHasClampMin ? FMath::Max(MaxClampMin, Mag) : Mag;
				bHasClampMin = true;
				break;
			case EScopedAggregatorOp::ClampMax:
				MinClampMax = bHasClampMax ? FMath::Min(MinClampMax, Mag) : Mag;
				bHasClampMax = true;
				break;
			default:
				break;
			}
		}

		Value = (Value + AddSum) * MulProd;
		if (bHasClampMin)
		{
			Value = FMath::Max(Value, MaxClampMin);
		}
		if (bHasClampMax)
		{
			Value = FMath::Min(Value, MinClampMax);
		}
		if (FMath::IsNaN(Value))
		{
			// Guard against degenerate 0 * Inf producing NaN.
			Value = 0.0;
		}

		OutEffectiveValue = FScopedValue::MakeDouble(Value);
		return true;
	}

	if (Kind == EScopedValueKind::Int32 || Kind == EScopedValueKind::Int64)
	{
		int64 Value = (Kind == EScopedValueKind::Int32)
			? static_cast<int64>(Slot.BaseValue.Primitive.Int32Val)
			: Slot.BaseValue.Primitive.Int64Val;
		int64 AddSum = 0;
		int64 MulProd = 1;
		bool bHasMul = false;
		bool bHasClampMin = false;
		int64 MaxClampMin = 0;
		bool bHasClampMax = false;
		int64 MinClampMax = 0;

		for (const FScopedHubAggregatorModifierEntry& Mod : Slot.Modifiers)
		{
			const int64 Mag = (Kind == EScopedValueKind::Int32)
				? static_cast<int64>(Mod.Magnitude.Primitive.Int32Val)
				: Mod.Magnitude.Primitive.Int64Val;
			switch (Mod.Op)
			{
			case EScopedAggregatorOp::Add:
				AddSum = ScopedHubAggregatorPrivate::SaturatingAddInt64(AddSum, Mag);
				break;
			case EScopedAggregatorOp::Multiply:
				MulProd = bHasMul ? ScopedHubAggregatorPrivate::SaturatingMulInt64(MulProd, Mag) : Mag;
				bHasMul = true;
				break;
			case EScopedAggregatorOp::ClampMin:
				MaxClampMin = bHasClampMin ? FMath::Max(MaxClampMin, Mag) : Mag;
				bHasClampMin = true;
				break;
			case EScopedAggregatorOp::ClampMax:
				MinClampMax = bHasClampMax ? FMath::Min(MinClampMax, Mag) : Mag;
				bHasClampMax = true;
				break;
			default:
				break;
			}
		}

		Value = ScopedHubAggregatorPrivate::SaturatingAddInt64(Value, AddSum);
		if (bHasMul)
		{
			Value = ScopedHubAggregatorPrivate::SaturatingMulInt64(Value, MulProd);
		}
		if (bHasClampMin)
		{
			Value = FMath::Max(Value, MaxClampMin);
		}
		if (bHasClampMax)
		{
			Value = FMath::Min(Value, MinClampMax);
		}

		if (Kind == EScopedValueKind::Int32)
		{
			const int32 Clamped = static_cast<int32>(FMath::Clamp<int64>(Value, static_cast<int64>(MIN_int32), static_cast<int64>(MAX_int32)));
			OutEffectiveValue = FScopedValue::MakeInt32(Clamped);
		}
		else
		{
			OutEffectiveValue = FScopedValue::MakeInt64(Value);
		}
		return true;
	}

	OutEffectiveValue.Reset();
	return false;
}

// ---- Influence Facility: Aggregator Raw ABI ----

bool UScopedHubDomain::SetAggregatorBaseValue(UObject* Host, FGameplayTag Channel, const FScopedValue& Value, UObject* Owner)
{
	if (!IsValid(Host))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SetAggregatorBaseValue] Invalid Host for channel '%s'."), *Channel.ToString());
		return false;
	}
	if (!ValidateHostDomain(Host, TEXT("SetAggregatorBaseValue"), Channel))
	{
		return false;
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SetAggregatorBaseValue] Host '%s' is currently being destroyed; refused base write on '%s'."),
			*Host->GetName(), *Channel.ToString());
		return false;
	}
	if (Owner && !IsValid(Owner))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SetAggregatorBaseValue] Invalid Owner for channel '%s'."), *Channel.ToString());
		return false;
	}
	if (!ScopedHubAggregatorPrivate::ValidateAggregatorValue(Value, TEXT("UScopedHubSubsystem::SetAggregatorBaseValue"), Channel))
	{
		return false;
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::Aggregator;
	ExpectedSchema.ValueKind = Value.Kind;
	ExpectedSchema.StructType = Value.GetStructType();
	if (!EnsureOrValidateSchema(Channel, ExpectedSchema))
	{
		return false;
	}

	FScopedHubHostBucket& Bucket = FindOrAddHostBucket(Host, HostKey);
	FScopedHubAggregatorSlot& Slot = Bucket.AggregatorSlots.FindOrAdd(Channel);

	const bool bNewHasOwner = (Owner != nullptr);
	const FObjectKey NewOwnerKey = bNewHasOwner ? FObjectKey(Owner) : FObjectKey();
	if (Slot.bHasBaseOwner && (!bNewHasOwner || Slot.BaseOwnerKey != NewOwnerKey))
	{
		UnregisterOwnerAggregatorBaseSlot(Slot.BaseOwnerKey, HostKey, Channel);
	}
	if (bNewHasOwner && (!Slot.bHasBaseOwner || Slot.BaseOwnerKey != NewOwnerKey))
	{
		Storage->OwnerAggregatorBases.FindOrAdd(NewOwnerKey).AddUnique(FScopedHubHostChannelPair(HostKey, Channel));
		TrackOwnerObject(Owner, NewOwnerKey);
	}
	Slot.bHasBaseOwner = bNewHasOwner;
	Slot.BaseOwnerKey = NewOwnerKey;
	Slot.WeakBaseOwner = Owner;

	const bool bHadEffective = Slot.bHasEffectiveValue;
	const FScopedValue PreviousEffective = Slot.EffectiveValue;

	if (Slot.bHasBase && Slot.BaseValue.Equals(Value))
	{
		return true;
	}

	Slot.bHasBase = true;
	Slot.BaseValue = Value;

	return RecomputeAndDispatchAggregatorSlot(HostKey, Channel, bHadEffective, PreviousEffective, TEXT("BaseSet"));
}

bool UScopedHubDomain::SetAggregatorBaseStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, const void* SrcMemory, UObject* Owner)
{
	if (!StructType || !SrcMemory)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SetAggregatorBaseStruct] Invalid StructType or SrcMemory for channel '%s'."), *Channel.ToString());
		return false;
	}
	return SetAggregatorBaseValue(Host, Channel, FScopedValue::MakeStruct(StructType, SrcMemory), Owner);
}

bool UScopedHubDomain::ClearAggregatorBase(UObject* Host, FGameplayTag Channel, UObject* Owner)
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return false;
	}
	if (!ValidateHostDomain(Host, TEXT("ClearAggregatorBase"), Channel))
	{
		return false;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Aggregator))
	{
		return false;
	}

	const FObjectKey HostKey(Host);
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	if (!Slot || !Slot->bHasBase)
	{
		return true;
	}

	if (Owner != nullptr && Slot->bHasBaseOwner && Slot->BaseOwnerKey != FObjectKey(Owner))
	{
		UE_LOG(LogScopedHub, Warning, TEXT("[UScopedHubSubsystem::ClearAggregatorBase] Refused base clear on '%s': caller owner '%s' does not match base owner."),
			*Channel.ToString(), *Owner->GetName());
		return false;
	}

	if (Slot->bHasBaseOwner)
	{
		UnregisterOwnerAggregatorBaseSlot(Slot->BaseOwnerKey, HostKey, Channel);
	}

	const bool bHadEffective = Slot->bHasEffectiveValue;
	const FScopedValue PreviousEffective = Slot->EffectiveValue;

	Slot->bHasBase = false;
	Slot->BaseValue.Reset();
	Slot->bHasBaseOwner = false;
	Slot->BaseOwnerKey = FObjectKey();
	Slot->WeakBaseOwner.Reset();

	const bool bDispatched = RecomputeAndDispatchAggregatorSlot(HostKey, Channel, bHadEffective, PreviousEffective, TEXT("BaseCleared"));
	PruneAggregatorSlotIfEmpty(HostKey, Channel);
	return bDispatched;
}

FScopedHubHandle UScopedHubDomain::AddAggregatorModifierValue(
	UObject* Host,
	FGameplayTag Channel,
	EScopedAggregatorOp Op,
	const FScopedValue& Magnitude,
	int32 Priority,
	UObject* Owner,
	FName Reason)
{
	if (!IsValid(Host))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::AddAggregatorModifierValue] Invalid Host for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!ValidateHostDomain(Host, TEXT("AddAggregatorModifierValue"), Channel))
	{
		return FScopedHubHandle();
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::AddAggregatorModifierValue] Host '%s' is currently being destroyed; refused modifier on '%s'."),
			*Host->GetName(), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (Owner && !IsValid(Owner))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::AddAggregatorModifierValue] Invalid Owner for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!ScopedHubAggregatorPrivate::ValidateAggregatorValue(Magnitude, TEXT("UScopedHubSubsystem::AddAggregatorModifierValue"), Channel))
	{
		return FScopedHubHandle();
	}
	if (!ScopedHubInfluence::IsOpAllowedForKind(Magnitude.Kind, Op))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::AddAggregatorModifierValue] Op %d is not allowed for non-numeric Aggregator channel '%s' (only Override is supported)."),
			static_cast<int32>(Op), *Channel.ToString());
		return FScopedHubHandle();
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::Aggregator;
	ExpectedSchema.ValueKind = Magnitude.Kind;
	ExpectedSchema.StructType = Magnitude.GetStructType();
	if (!EnsureOrValidateSchema(Channel, ExpectedSchema))
	{
		return FScopedHubHandle();
	}

	const uint64 HandleId = AllocateScopedHubHandleId(Storage->DomainKind);
	const bool bHasOwner = (Owner != nullptr);
	const FObjectKey OwnerKey = bHasOwner ? FObjectKey(Owner) : FObjectKey();

	FScopedHubHostBucket& Bucket = FindOrAddHostBucket(Host, HostKey);
	FScopedHubAggregatorSlot& Slot = Bucket.AggregatorSlots.FindOrAdd(Channel);

	const bool bHadEffective = Slot.bHasEffectiveValue;
	const FScopedValue PreviousEffective = Slot.EffectiveValue;

	FScopedHubAggregatorModifierEntry Entry;
	Entry.HandleId = HandleId;
	Entry.bHasOwner = bHasOwner;
	Entry.OwnerKey = OwnerKey;
	Entry.WeakOwner = Owner;
	Entry.Op = Op;
	Entry.Priority = Priority;
	Entry.Reason = Reason;
	Entry.Magnitude = Magnitude;
	Slot.Modifiers.Add(MoveTemp(Entry));

	FScopedHubHandleRecord Record;
	Record.HandleId = HandleId;
	Record.HostKey = HostKey;
	Record.ChannelTag = Channel;
	Record.Category = EScopedChannelCategory::Aggregator;
	Record.HandleKind = EScopedHubHandleKind::AggregatorModifier;
	Record.bHasOwner = bHasOwner;
	Record.OwnerKey = OwnerKey;
	Storage->ActiveHandles.Add(HandleId, Record);

	if (bHasOwner)
	{
		Storage->OwnerHandles.FindOrAdd(OwnerKey).Add(HandleId);
		TrackOwnerObject(Owner, OwnerKey);
	}

	RecomputeAndDispatchAggregatorSlot(HostKey, Channel, bHadEffective, PreviousEffective, TEXT("ModifierAdded"));
	return FScopedHubHandle(HandleId);
}

FScopedHubHandle UScopedHubDomain::AddAggregatorModifierStruct(
	UObject* Host,
	FGameplayTag Channel,
	EScopedAggregatorOp Op,
	const UScriptStruct* StructType,
	const void* SrcMemory,
	int32 Priority,
	UObject* Owner,
	FName Reason)
{
	if (!StructType || !SrcMemory)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::AddAggregatorModifierStruct] Invalid StructType or SrcMemory for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	return AddAggregatorModifierValue(Host, Channel, Op, FScopedValue::MakeStruct(StructType, SrcMemory), Priority, Owner, Reason);
}

bool UScopedHubDomain::UpdateAggregatorModifierValue(FScopedHubHandle Handle, EScopedAggregatorOp Op, const FScopedValue& Magnitude, int32 Priority)
{
	if (!Handle.IsValid())
	{
		UE_LOG(LogScopedHub, Warning, TEXT("[UScopedHubSubsystem::UpdateAggregatorModifierValue] Invalid handle."));
		return false;
	}
	const FScopedHubHandleRecord* Record = Storage->ActiveHandles.Find(Handle.GetId());
	if (!Record || Record->HandleKind != EScopedHubHandleKind::AggregatorModifier)
	{
		UE_LOG(LogScopedHub, Warning, TEXT("[UScopedHubSubsystem::UpdateAggregatorModifierValue] Handle %llu is not an active Aggregator modifier."), Handle.GetId());
		return false;
	}
	const FObjectKey HostKey = Record->HostKey;
	const FGameplayTag Channel = Record->ChannelTag;
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::UpdateAggregatorModifierValue] Host is currently being destroyed; refused modifier update on '%s'."), *Channel.ToString());
		return false;
	}
	if (!ScopedHubAggregatorPrivate::ValidateAggregatorValue(Magnitude, TEXT("UScopedHubSubsystem::UpdateAggregatorModifierValue"), Channel))
	{
		return false;
	}
	if (!ScopedHubInfluence::IsOpAllowedForKind(Magnitude.Kind, Op))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::UpdateAggregatorModifierValue] Op %d is not allowed for non-numeric Aggregator channel '%s'."),
			static_cast<int32>(Op), *Channel.ToString());
		return false;
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::Aggregator;
	ExpectedSchema.ValueKind = Magnitude.Kind;
	ExpectedSchema.StructType = Magnitude.GetStructType();
	if (!ValidateSchemaIfRegistered(Channel, ExpectedSchema))
	{
		return false;
	}

	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	if (!Slot)
	{
		return false;
	}

	FScopedHubAggregatorModifierEntry* TargetMod = nullptr;
	for (FScopedHubAggregatorModifierEntry& Mod : Slot->Modifiers)
	{
		if (Mod.HandleId == Handle.GetId())
		{
			TargetMod = &Mod;
			break;
		}
	}
	if (!TargetMod)
	{
		return false;
	}

	if (TargetMod->Op == Op && TargetMod->Priority == Priority && TargetMod->Magnitude.Equals(Magnitude))
	{
		return true;
	}

	const bool bHadEffective = Slot->bHasEffectiveValue;
	const FScopedValue PreviousEffective = Slot->EffectiveValue;

	TargetMod->Op = Op;
	TargetMod->Priority = Priority;
	TargetMod->Magnitude = Magnitude;

	return RecomputeAndDispatchAggregatorSlot(HostKey, Channel, bHadEffective, PreviousEffective, TEXT("ModifierUpdated"));
}

bool UScopedHubDomain::UpdateAggregatorModifierStruct(FScopedHubHandle Handle, EScopedAggregatorOp Op, const UScriptStruct* StructType, const void* SrcMemory, int32 Priority)
{
	if (!StructType || !SrcMemory)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::UpdateAggregatorModifierStruct] Invalid StructType or SrcMemory."));
		return false;
	}
	return UpdateAggregatorModifierValue(Handle, Op, FScopedValue::MakeStruct(StructType, SrcMemory), Priority);
}

bool UScopedHubDomain::TryGetAggregatorValue(UObject* Host, FGameplayTag Channel, FScopedValue& OutValue) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return false;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Aggregator))
	{
		return false;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	if (!Slot || !Slot->bHasEffectiveValue)
	{
		return false;
	}
	OutValue = Slot->EffectiveValue;
	return true;
}

bool UScopedHubDomain::TryGetAggregatorStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, void* OutMemory) const
{
	if (!StructType || !OutMemory)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::TryGetAggregatorStruct] Invalid StructType or OutMemory for channel '%s'."), *Channel.ToString());
		return false;
	}
	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::Aggregator;
	ExpectedSchema.ValueKind = EScopedValueKind::InstancedStruct;
	ExpectedSchema.StructType = StructType;
	if (!ValidateSchemaIfRegistered(Channel, ExpectedSchema))
	{
		return false;
	}
	const FScopedHubAggregatorSlot* Slot = ScopedHubAggregatorPrivate::FindLiveAggregatorSlot(*Storage, Host, Channel);
	return Slot && Slot->EffectiveValue.CopyStructTo(StructType, OutMemory);
}

bool UScopedHubDomain::HasAggregatorValue(UObject* Host, FGameplayTag Channel) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return false;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Aggregator))
	{
		return false;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	return Slot && Slot->bHasEffectiveValue;
}

bool UScopedHubDomain::HasAggregatorBase(UObject* Host, FGameplayTag Channel) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return false;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Aggregator))
	{
		return false;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	return Slot && Slot->bHasBase;
}

int32 UScopedHubDomain::GetAggregatorModifierCount(UObject* Host, FGameplayTag Channel) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return 0;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Aggregator))
	{
		return 0;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	return Slot ? Slot->Modifiers.Num() : 0;
}

void UScopedHubDomain::GetAggregatorModifiers(UObject* Host, FGameplayTag Channel, TArray<FScopedAggregatorModifierInfo>& OutModifiers) const
{
	OutModifiers.Reset();
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Aggregator))
	{
		return;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	if (!Slot)
	{
		return;
	}
	OutModifiers.Reserve(Slot->Modifiers.Num());
	for (const FScopedHubAggregatorModifierEntry& Mod : Slot->Modifiers)
	{
		FScopedAggregatorModifierInfo Info;
		Info.Handle = FScopedHubHandle(Mod.HandleId);
		Info.Owner = Mod.WeakOwner;
		Info.Op = Mod.Op;
		Info.Priority = Mod.Priority;
		Info.Reason = Mod.Reason;
		Info.Magnitude = Mod.Magnitude;
		OutModifiers.Add(MoveTemp(Info));
	}
}

FScopedHubHandle UScopedHubDomain::SubscribeAggregatorRaw(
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
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeAggregatorRaw] Invalid Host for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!ValidateHostDomain(Host, TEXT("SubscribeAggregatorRaw"), Channel))
	{
		return FScopedHubHandle();
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeAggregatorRaw] Host '%s' is currently being destroyed; refused subscription to channel '%s'."),
			*Host->GetName(), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (Owner && !IsValid(Owner))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeAggregatorRaw] Invalid Owner for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}
	if (!OnValue)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::SubscribeAggregatorRaw] Empty OnValue callback for channel '%s'."), *Channel.ToString());
		return FScopedHubHandle();
	}

	FScopedChannelSchema ExpectedSchema;
	ExpectedSchema.Category = EScopedChannelCategory::Aggregator;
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
	FScopedHubAggregatorSlot& Slot = Bucket.AggregatorSlots.FindOrAdd(Channel);

	TSharedPtr<FScopedHubAggregatorCallbackBox> CallbackBox = MakeShared<FScopedHubAggregatorCallbackBox>();
	CallbackBox->OnValue = MoveTemp(OnValue);
	CallbackBox->OnCleared = MoveTemp(OnCleared);

	FScopedHubAggregatorSubscriberEntry Entry;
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
	Record.Category = EScopedChannelCategory::Aggregator;
	Record.HandleKind = EScopedHubHandleKind::AggregatorSubscriber;
	Record.bHasOwner = bHasOwner;
	Record.OwnerKey = OwnerKey;
	Storage->ActiveHandles.Add(HandleId, Record);

	if (bHasOwner)
	{
		Storage->OwnerHandles.FindOrAdd(OwnerKey).Add(HandleId);
		TrackOwnerObject(Owner, OwnerKey);
	}

	if (bReplayCurrent && Slot.bHasEffectiveValue)
	{
		if (!CheckAndReportDispatchCycle(EScopedChannelCategory::Aggregator, Channel, TEXT("Replay")))
		{
			const FScopedValue ValueSnapshot = Slot.EffectiveValue;
			const FScopedValueView View(ValueSnapshot);
			FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();
			DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::Aggregator, Channel, TEXT("Replay") });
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

// ---- Aggregator Recompute & Dispatch Helpers ----

bool UScopedHubDomain::RecomputeAndDispatchAggregatorSlot(
	FObjectKey HostKey,
	FGameplayTag Channel,
	bool bHadPreviousEffective,
	const FScopedValue& PreviousEffective,
	const TCHAR* Phase)
{
	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	if (!Slot)
	{
		return true;
	}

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
		if (!bHadPreviousEffective || !PreviousEffective.Equals(NewEffective))
		{
			const uint64 NewRev = ++Slot->Revision;
			if (!IsDomainTearingDown())
			{
				return DispatchAggregatorValue(HostKey, Channel, NewEffective, NewRev, Phase);
			}
		}
	}
	else if (bHadPreviousEffective)
	{
		const uint64 NewRev = ++Slot->Revision;
		if (!IsDomainTearingDown())
		{
			return DispatchAggregatorCleared(HostKey, Channel, NewRev, Phase);
		}
	}

	return true;
}

bool UScopedHubDomain::DispatchAggregatorValue(FObjectKey HostKey, FGameplayTag Channel, const FScopedValue& Value, uint64 ExpectedRevision, const TCHAR* Phase)
{
	if (CheckAndReportDispatchCycle(EScopedChannelCategory::Aggregator, Channel, Phase))
	{
		return false;
	}

	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	if (!Slot || Slot->Subscribers.IsEmpty())
	{
		return true;
	}
	if (Slot->Revision != ExpectedRevision)
	{
		return true;
	}

	TArray<FScopedHubAggregatorSubscriberEntry> Snapshot = Slot->Subscribers;
	TArray<FObjectKey> StaleOwners;
	const FScopedValueView View(Value);
	FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();

	DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::Aggregator, Channel, Phase });
	++DispatchCtx.DispatchDepth;
	for (const FScopedHubAggregatorSubscriberEntry& Sub : Snapshot)
	{
		const FScopedHubHostBucket* LiveBucket = Storage->HostBuckets.Find(HostKey);
		const FScopedHubAggregatorSlot* LiveSlot = LiveBucket ? LiveBucket->AggregatorSlots.Find(Channel) : nullptr;
		if (!LiveSlot || LiveSlot->Revision != ExpectedRevision)
		{
			break;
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
		for (const FScopedHubAggregatorSubscriberEntry& Sub : Snapshot)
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

bool UScopedHubDomain::DispatchAggregatorCleared(FObjectKey HostKey, FGameplayTag Channel, uint64 ExpectedRevision, const TCHAR* Phase)
{
	if (CheckAndReportDispatchCycle(EScopedChannelCategory::Aggregator, Channel, Phase))
	{
		return false;
	}

	FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	if (!Slot || Slot->Subscribers.IsEmpty())
	{
		return true;
	}
	if (Slot->Revision != ExpectedRevision)
	{
		return true;
	}

	TArray<FScopedHubAggregatorSubscriberEntry> Snapshot = Slot->Subscribers;
	TArray<FObjectKey> StaleOwners;
	FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();

	DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::Aggregator, Channel, Phase });
	++DispatchCtx.DispatchDepth;
	for (const FScopedHubAggregatorSubscriberEntry& Sub : Snapshot)
	{
		const FScopedHubHostBucket* LiveBucket = Storage->HostBuckets.Find(HostKey);
		const FScopedHubAggregatorSlot* LiveSlot = LiveBucket ? LiveBucket->AggregatorSlots.Find(Channel) : nullptr;
		if (!LiveSlot || LiveSlot->Revision != ExpectedRevision)
		{
			break;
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
		for (const FScopedHubAggregatorSubscriberEntry& Sub : Snapshot)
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

bool UScopedHubDomain::DispatchCollectedAggregatorCleared(FGameplayTag Channel, const TArray<FScopedHubAggregatorSubscriberEntry>& Subscribers, const TCHAR* Phase)
{
	if (Subscribers.IsEmpty())
	{
		return true;
	}
	if (CheckAndReportDispatchCycle(EScopedChannelCategory::Aggregator, Channel, Phase))
	{
		return false;
	}

	FScopedHubDispatchContext& DispatchCtx = FScopedHubDispatchContext::Get();
	DispatchCtx.ActiveDispatchStack.Add({ EScopedChannelCategory::Aggregator, Channel, Phase });
	++DispatchCtx.DispatchDepth;
	for (const FScopedHubAggregatorSubscriberEntry& Sub : Subscribers)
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

// ---- Typed C++ Convenience Wrappers: Aggregator ----

bool UScopedHubDomain::TryGetAggregatorInt32(UObject* Host, FGameplayTag Channel, int32& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::Aggregator, EScopedValueKind::Int32, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubAggregatorSlot* Slot = ScopedHubAggregatorPrivate::FindLiveAggregatorSlot(*Storage, Host, Channel);
	return Slot && Slot->EffectiveValue.TryGetInt32(OutValue);
}

bool UScopedHubDomain::TryGetAggregatorInt64(UObject* Host, FGameplayTag Channel, int64& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::Aggregator, EScopedValueKind::Int64, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubAggregatorSlot* Slot = ScopedHubAggregatorPrivate::FindLiveAggregatorSlot(*Storage, Host, Channel);
	return Slot && Slot->EffectiveValue.TryGetInt64(OutValue);
}

bool UScopedHubDomain::TryGetAggregatorDouble(UObject* Host, FGameplayTag Channel, double& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::Aggregator, EScopedValueKind::Double, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubAggregatorSlot* Slot = ScopedHubAggregatorPrivate::FindLiveAggregatorSlot(*Storage, Host, Channel);
	return Slot && Slot->EffectiveValue.TryGetDouble(OutValue);
}

bool UScopedHubDomain::TryGetAggregatorFloat(UObject* Host, FGameplayTag Channel, float& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::Aggregator, EScopedValueKind::Double, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubAggregatorSlot* Slot = ScopedHubAggregatorPrivate::FindLiveAggregatorSlot(*Storage, Host, Channel);
	return Slot && Slot->EffectiveValue.TryGetFloat(OutValue);
}

bool UScopedHubDomain::TryGetAggregatorTag(UObject* Host, FGameplayTag Channel, FGameplayTag& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::Aggregator, EScopedValueKind::GameplayTag, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubAggregatorSlot* Slot = ScopedHubAggregatorPrivate::FindLiveAggregatorSlot(*Storage, Host, Channel);
	return Slot && Slot->EffectiveValue.TryGetTag(OutValue);
}

bool UScopedHubDomain::TryGetAggregatorObject(UObject* Host, FGameplayTag Channel, UObject*& OutValue) const
{
	FScopedChannelSchema Schema{ EScopedChannelCategory::Aggregator, EScopedValueKind::WeakObject, nullptr };
	if (!ValidateSchemaIfRegistered(Channel, Schema))
	{
		return false;
	}
	const FScopedHubAggregatorSlot* Slot = ScopedHubAggregatorPrivate::FindLiveAggregatorSlot(*Storage, Host, Channel);
	return Slot && Slot->EffectiveValue.TryGetObject(OutValue);
}

FScopedHubHandle UScopedHubDomain::SubscribeAggregatorInt32(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int32)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeAggregatorRaw(Host, Channel, EScopedValueKind::Int32, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsInt32()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeAggregatorInt64(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int64)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeAggregatorRaw(Host, Channel, EScopedValueKind::Int64, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsInt64()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeAggregatorDouble(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(double)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeAggregatorRaw(Host, Channel, EScopedValueKind::Double, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsDouble()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeAggregatorFloat(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(float)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeAggregatorRaw(Host, Channel, EScopedValueKind::Double, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsFloat()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeAggregatorTag(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(FGameplayTag)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeAggregatorRaw(Host, Channel, EScopedValueKind::GameplayTag, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsTag()); },
		MoveTemp(OnCleared));
}

FScopedHubHandle UScopedHubDomain::SubscribeAggregatorObject(
	UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(UObject*)>&& OnValue, bool bReplayCurrent, TFunction<void()>&& OnCleared)
{
	if (!OnValue)
	{
		return FScopedHubHandle();
	}
	return SubscribeAggregatorRaw(Host, Channel, EScopedValueKind::WeakObject, nullptr, Owner, bReplayCurrent,
		[Callback = MoveTemp(OnValue)](const FScopedValueView& View) { Callback(View.AsObject()); },
		MoveTemp(OnCleared));
}

int32 UScopedHubDomain::GetAggregatorSubscriberCount(UObject* Host, FGameplayTag Channel) const
{
	if (!IsValid(Host) || !Channel.IsValid())
	{
		return 0;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(FObjectKey(Host));
	const FScopedHubAggregatorSlot* Slot = Bucket ? Bucket->AggregatorSlots.Find(Channel) : nullptr;
	return Slot ? Slot->Subscribers.Num() : 0;
}
