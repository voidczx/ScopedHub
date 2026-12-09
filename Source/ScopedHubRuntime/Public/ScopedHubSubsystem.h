// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Influence/ScopedHubInfluenceTypes.h"
#include "Query/ScopedHubQueryTypes.h"
#include "ScopedHubDomain.h"
#include "ScopedHubTypes.h"
#include "ScopedHubValue.h"
#include "Subsystems/WorldSubsystem.h"
#include "ScopedHubSubsystem.generated.h"

/**
 * Local-per-world cross-language scoped hub subsystem (Stage 1 base + Stage 2A Observe + Stage 2B Influence + Stage 2C Query).
 *
 * Architectural layout:
 * - Thin UWorldSubsystem coordinator owning a World-scoped UScopedHubDomain instance.
 * - GameInstance-scoped counterpart lives in UScopedHubGameInstanceSubsystem (owning a GameInstance-scoped UScopedHubDomain).
 * - All five facilities (State, Signal, Gate, Aggregator, Query), Schema validation, HostBuckets, Handle/Owner indexes,
 *   and cross-domain CycleGuard live in UScopedHubDomain.
 */
UCLASS()
class SCOPEDHUBRUNTIME_API UScopedHubSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxDispatchDepth = 16;
	static_assert(MaxDispatchDepth == UScopedHubDomain::MaxDispatchDepth, "UScopedHubSubsystem::MaxDispatchDepth must match UScopedHubDomain::MaxDispatchDepth.");

	UScopedHubSubsystem();
	virtual ~UScopedHubSubsystem() override;

	static UScopedHubSubsystem* Get(const UObject* WorldContextObject);

	//~ Begin USubsystem interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End USubsystem interface

	/** Returns the underlying World-scoped UScopedHubDomain instance. */
	UScopedHubDomain* GetDomain() const { return Domain; }

	// ---- Schema & Lifecycle Management ----

	bool RegisterChannelSchema(FGameplayTag Channel, const FScopedChannelSchema& Schema)
	{
		return Domain ? Domain->RegisterChannelSchema(Channel, Schema) : false;
	}

	bool GetChannelSchema(FGameplayTag Channel, FScopedChannelSchema& OutSchema) const
	{
		return Domain ? Domain->GetChannelSchema(Channel, OutSchema) : false;
	}

	bool RegisterQuerySchema(FGameplayTag Channel, const FScopedQuerySchema& Schema)
	{
		return Domain ? Domain->RegisterQuerySchema(Channel, Schema) : false;
	}

	bool GetQuerySchema(FGameplayTag Channel, FScopedQuerySchema& OutSchema) const
	{
		return Domain ? Domain->GetQuerySchema(Channel, OutSchema) : false;
	}

	void Revoke(FScopedHubHandle Handle)
	{
		if (Domain)
		{
			Domain->Revoke(Handle);
		}
	}

	bool IsHandleActive(FScopedHubHandle Handle) const
	{
		return Domain ? Domain->IsHandleActive(Handle) : false;
	}

	void RevokeByOwner(UObject* Owner)
	{
		if (Domain)
		{
			Domain->RevokeByOwner(Owner);
		}
	}

	void SweepInvalidComponentOwners()
	{
		if (Domain)
		{
			Domain->SweepInvalidComponentOwners();
		}
	}

	// ---- External Runtime Cold-Path Lifecycle Hooks (Language-Agnostic) ----

	int32 RegisterExternalLifecycleListener(
		TFunction<void(int32 /*HostToken*/, bool /*bNotifyCleared*/)>&& OnExternalHostRemoved,
		TFunction<void(int32 /*OwnerToken*/)>&& OnExternalOwnerRevoked,
		TFunction<void()>&& OnWorldDeinitializing)
	{
		return Domain
			? Domain->RegisterExternalLifecycleListener(MoveTemp(OnExternalHostRemoved), MoveTemp(OnExternalOwnerRevoked), MoveTemp(OnWorldDeinitializing))
			: 0;
	}

	void UnregisterExternalLifecycleListener(int32 ListenerId)
	{
		if (Domain)
		{
			Domain->UnregisterExternalLifecycleListener(ListenerId);
		}
	}

	bool TrackExternalHost(UObject* Host, int32 HostToken)
	{
		return Domain ? Domain->TrackExternalHost(Host, HostToken) : false;
	}

	void UntrackExternalHost(int32 HostToken)
	{
		if (Domain)
		{
			Domain->UntrackExternalHost(HostToken);
		}
	}

	bool TrackExternalOwner(UObject* Owner, int32 OwnerToken)
	{
		return Domain ? Domain->TrackExternalOwner(Owner, OwnerToken) : false;
	}

	void UntrackExternalOwner(int32 OwnerToken)
	{
		if (Domain)
		{
			Domain->UntrackExternalOwner(OwnerToken);
		}
	}

	// ---- Observe Facility: State (Pure-UE Raw ABI) ----

	bool SetStateValue(UObject* Host, FGameplayTag Channel, const FScopedValue& Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetStateValue(Host, Channel, Value, Owner) : false;
	}

	bool TryGetStateValue(UObject* Host, FGameplayTag Channel, FScopedValue& OutValue) const
	{
		return Domain ? Domain->TryGetStateValue(Host, Channel, OutValue) : false;
	}

	bool SetStateStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, const void* SrcMemory, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetStateStruct(Host, Channel, StructType, SrcMemory, Owner) : false;
	}

	bool TryGetStateStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, void* OutMemory) const
	{
		return Domain ? Domain->TryGetStateStruct(Host, Channel, StructType, OutMemory) : false;
	}

	bool HasState(UObject* Host, FGameplayTag Channel) const
	{
		return Domain ? Domain->HasState(Host, Channel) : false;
	}

	bool ClearState(UObject* Host, FGameplayTag Channel, UObject* Owner = nullptr)
	{
		return Domain ? Domain->ClearState(Host, Channel, Owner) : false;
	}

	FScopedHubHandle SubscribeStateRaw(
		UObject* Host,
		FGameplayTag Channel,
		EScopedValueKind ExpectedKind,
		const UScriptStruct* ExpectedStructType,
		UObject* Owner,
		bool bReplayCurrent,
		TFunction<void(const FScopedValueView&)>&& OnValue,
		TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain
			? Domain->SubscribeStateRaw(Host, Channel, ExpectedKind, ExpectedStructType, Owner, bReplayCurrent, MoveTemp(OnValue), MoveTemp(OnCleared))
			: FScopedHubHandle();
	}

	// ---- Observe Facility: Signal (Pure-UE Raw ABI) ----

	bool EmitSignalRaw(UObject* Host, FGameplayTag Channel, const FScopedValue& Payload = FScopedValue())
	{
		return Domain ? Domain->EmitSignalRaw(Host, Channel, Payload) : false;
	}

	bool EmitSignalStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, const void* SrcMemory)
	{
		return Domain ? Domain->EmitSignalStruct(Host, Channel, StructType, SrcMemory) : false;
	}

	FScopedHubHandle SubscribeSignalRaw(
		UObject* Host,
		FGameplayTag Channel,
		EScopedValueKind ExpectedKind,
		const UScriptStruct* ExpectedStructType,
		UObject* Owner,
		bool bOnce,
		TFunction<void(const FScopedValueView&)>&& OnSignal)
	{
		return Domain
			? Domain->SubscribeSignalRaw(Host, Channel, ExpectedKind, ExpectedStructType, Owner, bOnce, MoveTemp(OnSignal))
			: FScopedHubHandle();
	}

	// ---- Typed C++ Convenience Wrappers: State ----

	bool SetStateBool(UObject* Host, FGameplayTag Channel, bool Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetStateBool(Host, Channel, Value, Owner) : false;
	}
	bool TryGetStateBool(UObject* Host, FGameplayTag Channel, bool& OutValue) const
	{
		return Domain ? Domain->TryGetStateBool(Host, Channel, OutValue) : false;
	}

	bool SetStateInt32(UObject* Host, FGameplayTag Channel, int32 Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetStateInt32(Host, Channel, Value, Owner) : false;
	}
	bool TryGetStateInt32(UObject* Host, FGameplayTag Channel, int32& OutValue) const
	{
		return Domain ? Domain->TryGetStateInt32(Host, Channel, OutValue) : false;
	}

	bool SetStateInt64(UObject* Host, FGameplayTag Channel, int64 Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetStateInt64(Host, Channel, Value, Owner) : false;
	}
	bool TryGetStateInt64(UObject* Host, FGameplayTag Channel, int64& OutValue) const
	{
		return Domain ? Domain->TryGetStateInt64(Host, Channel, OutValue) : false;
	}

	bool SetStateDouble(UObject* Host, FGameplayTag Channel, double Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetStateDouble(Host, Channel, Value, Owner) : false;
	}
	bool TryGetStateDouble(UObject* Host, FGameplayTag Channel, double& OutValue) const
	{
		return Domain ? Domain->TryGetStateDouble(Host, Channel, OutValue) : false;
	}

	bool SetStateFloat(UObject* Host, FGameplayTag Channel, float Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetStateFloat(Host, Channel, Value, Owner) : false;
	}
	bool TryGetStateFloat(UObject* Host, FGameplayTag Channel, float& OutValue) const
	{
		return Domain ? Domain->TryGetStateFloat(Host, Channel, OutValue) : false;
	}

	bool SetStateTag(UObject* Host, FGameplayTag Channel, FGameplayTag Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetStateTag(Host, Channel, Value, Owner) : false;
	}
	bool TryGetStateTag(UObject* Host, FGameplayTag Channel, FGameplayTag& OutValue) const
	{
		return Domain ? Domain->TryGetStateTag(Host, Channel, OutValue) : false;
	}

	bool SetStateObject(UObject* Host, FGameplayTag Channel, UObject* Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetStateObject(Host, Channel, Value, Owner) : false;
	}
	bool TryGetStateObject(UObject* Host, FGameplayTag Channel, UObject*& OutValue) const
	{
		return Domain ? Domain->TryGetStateObject(Host, Channel, OutValue) : false;
	}

	template<typename TStruct>
	bool SetStateStruct(UObject* Host, FGameplayTag Channel, const TStruct& Data, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetStateStruct<TStruct>(Host, Channel, Data, Owner) : false;
	}

	template<typename TStruct>
	bool TryGetStateStruct(UObject* Host, FGameplayTag Channel, TStruct& OutData) const
	{
		return Domain ? Domain->TryGetStateStruct<TStruct>(Host, Channel, OutData) : false;
	}

	FScopedHubHandle SubscribeStateBool(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(bool)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeStateBool(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeStateInt32(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int32)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeStateInt32(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeStateInt64(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int64)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeStateInt64(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeStateDouble(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(double)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeStateDouble(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeStateFloat(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(float)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeStateFloat(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeStateTag(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(FGameplayTag)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeStateTag(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeStateObject(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(UObject*)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeStateObject(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}

	template<typename TStruct>
	FScopedHubHandle SubscribeStateStruct(
		UObject* Host,
		FGameplayTag Channel,
		UObject* Owner,
		TFunction<void(const TStruct&)>&& OnValue,
		bool bReplayCurrent = true,
		TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain
			? Domain->SubscribeStateStruct<TStruct>(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared))
			: FScopedHubHandle();
	}

	// ---- Typed C++ Convenience Wrappers: Signal ----

	bool EmitSignal(UObject* Host, FGameplayTag Channel)
	{
		return Domain ? Domain->EmitSignal(Host, Channel) : false;
	}
	bool EmitSignalBool(UObject* Host, FGameplayTag Channel, bool Payload)
	{
		return Domain ? Domain->EmitSignalBool(Host, Channel, Payload) : false;
	}
	bool EmitSignalInt32(UObject* Host, FGameplayTag Channel, int32 Payload)
	{
		return Domain ? Domain->EmitSignalInt32(Host, Channel, Payload) : false;
	}
	bool EmitSignalInt64(UObject* Host, FGameplayTag Channel, int64 Payload)
	{
		return Domain ? Domain->EmitSignalInt64(Host, Channel, Payload) : false;
	}
	bool EmitSignalDouble(UObject* Host, FGameplayTag Channel, double Payload)
	{
		return Domain ? Domain->EmitSignalDouble(Host, Channel, Payload) : false;
	}
	bool EmitSignalFloat(UObject* Host, FGameplayTag Channel, float Payload)
	{
		return Domain ? Domain->EmitSignalFloat(Host, Channel, Payload) : false;
	}
	bool EmitSignalTag(UObject* Host, FGameplayTag Channel, FGameplayTag Payload)
	{
		return Domain ? Domain->EmitSignalTag(Host, Channel, Payload) : false;
	}
	bool EmitSignalObject(UObject* Host, FGameplayTag Channel, UObject* Payload)
	{
		return Domain ? Domain->EmitSignalObject(Host, Channel, Payload) : false;
	}

	template<typename TStruct>
	bool EmitSignalStruct(UObject* Host, FGameplayTag Channel, const TStruct& Payload)
	{
		return Domain ? Domain->EmitSignalStruct<TStruct>(Host, Channel, Payload) : false;
	}

	FScopedHubHandle SubscribeSignal(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void()>&& OnSignal, bool bOnce = false)
	{
		return Domain ? Domain->SubscribeSignal(Host, Channel, Owner, MoveTemp(OnSignal), bOnce) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeSignalBool(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(bool)>&& OnSignal, bool bOnce = false)
	{
		return Domain ? Domain->SubscribeSignalBool(Host, Channel, Owner, MoveTemp(OnSignal), bOnce) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeSignalInt32(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int32)>&& OnSignal, bool bOnce = false)
	{
		return Domain ? Domain->SubscribeSignalInt32(Host, Channel, Owner, MoveTemp(OnSignal), bOnce) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeSignalInt64(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int64)>&& OnSignal, bool bOnce = false)
	{
		return Domain ? Domain->SubscribeSignalInt64(Host, Channel, Owner, MoveTemp(OnSignal), bOnce) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeSignalDouble(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(double)>&& OnSignal, bool bOnce = false)
	{
		return Domain ? Domain->SubscribeSignalDouble(Host, Channel, Owner, MoveTemp(OnSignal), bOnce) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeSignalFloat(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(float)>&& OnSignal, bool bOnce = false)
	{
		return Domain ? Domain->SubscribeSignalFloat(Host, Channel, Owner, MoveTemp(OnSignal), bOnce) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeSignalTag(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(FGameplayTag)>&& OnSignal, bool bOnce = false)
	{
		return Domain ? Domain->SubscribeSignalTag(Host, Channel, Owner, MoveTemp(OnSignal), bOnce) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeSignalObject(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(UObject*)>&& OnSignal, bool bOnce = false)
	{
		return Domain ? Domain->SubscribeSignalObject(Host, Channel, Owner, MoveTemp(OnSignal), bOnce) : FScopedHubHandle();
	}

	template<typename TStruct>
	FScopedHubHandle SubscribeSignalStruct(
		UObject* Host,
		FGameplayTag Channel,
		UObject* Owner,
		TFunction<void(const TStruct&)>&& OnSignal,
		bool bOnce = false)
	{
		return Domain ? Domain->SubscribeSignalStruct<TStruct>(Host, Channel, Owner, MoveTemp(OnSignal), bOnce) : FScopedHubHandle();
	}

	// ---- Influence Facility: Gate ----

	FScopedHubHandle AcquireGate(UObject* Host, FGameplayTag Channel, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return Domain ? Domain->AcquireGate(Host, Channel, Owner, Reason) : FScopedHubHandle();
	}

	bool IsGateActive(UObject* Host, FGameplayTag Channel) const
	{
		return Domain ? Domain->IsGateActive(Host, Channel) : false;
	}

	int32 GetGateLeaseCount(UObject* Host, FGameplayTag Channel) const
	{
		return Domain ? Domain->GetGateLeaseCount(Host, Channel) : 0;
	}

	void GetGateLeases(UObject* Host, FGameplayTag Channel, TArray<FScopedGateLeaseInfo>& OutLeases) const
	{
		if (Domain)
		{
			Domain->GetGateLeases(Host, Channel, OutLeases);
		}
		else
		{
			OutLeases.Reset();
		}
	}

	FScopedHubHandle SubscribeGate(
		UObject* Host,
		FGameplayTag Channel,
		UObject* Owner,
		TFunction<void(bool)>&& OnChanged,
		bool bReplayCurrent = true)
	{
		return Domain ? Domain->SubscribeGate(Host, Channel, Owner, MoveTemp(OnChanged), bReplayCurrent) : FScopedHubHandle();
	}

	// ---- Influence Facility: Aggregator (Pure-UE Raw ABI) ----

	bool SetAggregatorBaseValue(UObject* Host, FGameplayTag Channel, const FScopedValue& Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetAggregatorBaseValue(Host, Channel, Value, Owner) : false;
	}

	bool SetAggregatorBaseStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, const void* SrcMemory, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetAggregatorBaseStruct(Host, Channel, StructType, SrcMemory, Owner) : false;
	}

	bool ClearAggregatorBase(UObject* Host, FGameplayTag Channel, UObject* Owner = nullptr)
	{
		return Domain ? Domain->ClearAggregatorBase(Host, Channel, Owner) : false;
	}

	FScopedHubHandle AddAggregatorModifierValue(
		UObject* Host,
		FGameplayTag Channel,
		EScopedAggregatorOp Op,
		const FScopedValue& Magnitude,
		int32 Priority = 0,
		UObject* Owner = nullptr,
		FName Reason = NAME_None)
	{
		return Domain ? Domain->AddAggregatorModifierValue(Host, Channel, Op, Magnitude, Priority, Owner, Reason) : FScopedHubHandle();
	}

	FScopedHubHandle AddAggregatorModifierStruct(
		UObject* Host,
		FGameplayTag Channel,
		EScopedAggregatorOp Op,
		const UScriptStruct* StructType,
		const void* SrcMemory,
		int32 Priority = 0,
		UObject* Owner = nullptr,
		FName Reason = NAME_None)
	{
		return Domain ? Domain->AddAggregatorModifierStruct(Host, Channel, Op, StructType, SrcMemory, Priority, Owner, Reason) : FScopedHubHandle();
	}

	bool UpdateAggregatorModifierValue(FScopedHubHandle Handle, EScopedAggregatorOp Op, const FScopedValue& Magnitude, int32 Priority = 0)
	{
		return Domain ? Domain->UpdateAggregatorModifierValue(Handle, Op, Magnitude, Priority) : false;
	}

	bool UpdateAggregatorModifierStruct(FScopedHubHandle Handle, EScopedAggregatorOp Op, const UScriptStruct* StructType, const void* SrcMemory, int32 Priority = 0)
	{
		return Domain ? Domain->UpdateAggregatorModifierStruct(Handle, Op, StructType, SrcMemory, Priority) : false;
	}

	bool TryGetAggregatorValue(UObject* Host, FGameplayTag Channel, FScopedValue& OutValue) const
	{
		return Domain ? Domain->TryGetAggregatorValue(Host, Channel, OutValue) : false;
	}

	bool TryGetAggregatorStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, void* OutMemory) const
	{
		return Domain ? Domain->TryGetAggregatorStruct(Host, Channel, StructType, OutMemory) : false;
	}

	bool HasAggregatorValue(UObject* Host, FGameplayTag Channel) const
	{
		return Domain ? Domain->HasAggregatorValue(Host, Channel) : false;
	}

	bool HasAggregatorBase(UObject* Host, FGameplayTag Channel) const
	{
		return Domain ? Domain->HasAggregatorBase(Host, Channel) : false;
	}

	int32 GetAggregatorModifierCount(UObject* Host, FGameplayTag Channel) const
	{
		return Domain ? Domain->GetAggregatorModifierCount(Host, Channel) : 0;
	}

	void GetAggregatorModifiers(UObject* Host, FGameplayTag Channel, TArray<FScopedAggregatorModifierInfo>& OutModifiers) const
	{
		if (Domain)
		{
			Domain->GetAggregatorModifiers(Host, Channel, OutModifiers);
		}
		else
		{
			OutModifiers.Reset();
		}
	}

	FScopedHubHandle SubscribeAggregatorRaw(
		UObject* Host,
		FGameplayTag Channel,
		EScopedValueKind ExpectedKind,
		const UScriptStruct* ExpectedStructType,
		UObject* Owner,
		bool bReplayCurrent,
		TFunction<void(const FScopedValueView&)>&& OnValue,
		TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain
			? Domain->SubscribeAggregatorRaw(Host, Channel, ExpectedKind, ExpectedStructType, Owner, bReplayCurrent, MoveTemp(OnValue), MoveTemp(OnCleared))
			: FScopedHubHandle();
	}

	// ---- Typed C++ Convenience Wrappers: Aggregator ----

	bool SetAggregatorBaseInt32(UObject* Host, FGameplayTag Channel, int32 Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetAggregatorBaseInt32(Host, Channel, Value, Owner) : false;
	}
	bool SetAggregatorBaseInt64(UObject* Host, FGameplayTag Channel, int64 Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetAggregatorBaseInt64(Host, Channel, Value, Owner) : false;
	}
	bool SetAggregatorBaseDouble(UObject* Host, FGameplayTag Channel, double Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetAggregatorBaseDouble(Host, Channel, Value, Owner) : false;
	}
	bool SetAggregatorBaseFloat(UObject* Host, FGameplayTag Channel, float Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetAggregatorBaseFloat(Host, Channel, Value, Owner) : false;
	}
	bool SetAggregatorBaseTag(UObject* Host, FGameplayTag Channel, FGameplayTag Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetAggregatorBaseTag(Host, Channel, Value, Owner) : false;
	}
	bool SetAggregatorBaseObject(UObject* Host, FGameplayTag Channel, UObject* Value, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetAggregatorBaseObject(Host, Channel, Value, Owner) : false;
	}
	template<typename TStruct>
	bool SetAggregatorBaseStruct(UObject* Host, FGameplayTag Channel, const TStruct& Data, UObject* Owner = nullptr)
	{
		return Domain ? Domain->SetAggregatorBaseStruct<TStruct>(Host, Channel, Data, Owner) : false;
	}

	FScopedHubHandle AddAggregatorModifierInt32(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, int32 Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return Domain ? Domain->AddAggregatorModifierInt32(Host, Channel, Op, Magnitude, Priority, Owner, Reason) : FScopedHubHandle();
	}
	FScopedHubHandle AddAggregatorModifierInt64(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, int64 Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return Domain ? Domain->AddAggregatorModifierInt64(Host, Channel, Op, Magnitude, Priority, Owner, Reason) : FScopedHubHandle();
	}
	FScopedHubHandle AddAggregatorModifierDouble(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, double Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return Domain ? Domain->AddAggregatorModifierDouble(Host, Channel, Op, Magnitude, Priority, Owner, Reason) : FScopedHubHandle();
	}
	FScopedHubHandle AddAggregatorModifierFloat(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, float Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return Domain ? Domain->AddAggregatorModifierFloat(Host, Channel, Op, Magnitude, Priority, Owner, Reason) : FScopedHubHandle();
	}
	FScopedHubHandle AddAggregatorModifierTag(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, FGameplayTag Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return Domain ? Domain->AddAggregatorModifierTag(Host, Channel, Op, Magnitude, Priority, Owner, Reason) : FScopedHubHandle();
	}
	FScopedHubHandle AddAggregatorModifierObject(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, UObject* Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return Domain ? Domain->AddAggregatorModifierObject(Host, Channel, Op, Magnitude, Priority, Owner, Reason) : FScopedHubHandle();
	}
	template<typename TStruct>
	FScopedHubHandle AddAggregatorModifierStruct(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, const TStruct& Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return Domain ? Domain->AddAggregatorModifierStruct<TStruct>(Host, Channel, Op, Magnitude, Priority, Owner, Reason) : FScopedHubHandle();
	}

	bool UpdateAggregatorModifierInt32(FScopedHubHandle Handle, EScopedAggregatorOp Op, int32 Magnitude, int32 Priority = 0)
	{
		return Domain ? Domain->UpdateAggregatorModifierInt32(Handle, Op, Magnitude, Priority) : false;
	}
	bool UpdateAggregatorModifierInt64(FScopedHubHandle Handle, EScopedAggregatorOp Op, int64 Magnitude, int32 Priority = 0)
	{
		return Domain ? Domain->UpdateAggregatorModifierInt64(Handle, Op, Magnitude, Priority) : false;
	}
	bool UpdateAggregatorModifierDouble(FScopedHubHandle Handle, EScopedAggregatorOp Op, double Magnitude, int32 Priority = 0)
	{
		return Domain ? Domain->UpdateAggregatorModifierDouble(Handle, Op, Magnitude, Priority) : false;
	}
	bool UpdateAggregatorModifierFloat(FScopedHubHandle Handle, EScopedAggregatorOp Op, float Magnitude, int32 Priority = 0)
	{
		return Domain ? Domain->UpdateAggregatorModifierFloat(Handle, Op, Magnitude, Priority) : false;
	}
	bool UpdateAggregatorModifierTag(FScopedHubHandle Handle, EScopedAggregatorOp Op, FGameplayTag Magnitude, int32 Priority = 0)
	{
		return Domain ? Domain->UpdateAggregatorModifierTag(Handle, Op, Magnitude, Priority) : false;
	}
	bool UpdateAggregatorModifierObject(FScopedHubHandle Handle, EScopedAggregatorOp Op, UObject* Magnitude, int32 Priority = 0)
	{
		return Domain ? Domain->UpdateAggregatorModifierObject(Handle, Op, Magnitude, Priority) : false;
	}
	template<typename TStruct>
	bool UpdateAggregatorModifierStruct(FScopedHubHandle Handle, EScopedAggregatorOp Op, const TStruct& Magnitude, int32 Priority = 0)
	{
		return Domain ? Domain->UpdateAggregatorModifierStruct<TStruct>(Handle, Op, Magnitude, Priority) : false;
	}

	bool TryGetAggregatorInt32(UObject* Host, FGameplayTag Channel, int32& OutValue) const
	{
		return Domain ? Domain->TryGetAggregatorInt32(Host, Channel, OutValue) : false;
	}
	bool TryGetAggregatorInt64(UObject* Host, FGameplayTag Channel, int64& OutValue) const
	{
		return Domain ? Domain->TryGetAggregatorInt64(Host, Channel, OutValue) : false;
	}
	bool TryGetAggregatorDouble(UObject* Host, FGameplayTag Channel, double& OutValue) const
	{
		return Domain ? Domain->TryGetAggregatorDouble(Host, Channel, OutValue) : false;
	}
	bool TryGetAggregatorFloat(UObject* Host, FGameplayTag Channel, float& OutValue) const
	{
		return Domain ? Domain->TryGetAggregatorFloat(Host, Channel, OutValue) : false;
	}
	bool TryGetAggregatorTag(UObject* Host, FGameplayTag Channel, FGameplayTag& OutValue) const
	{
		return Domain ? Domain->TryGetAggregatorTag(Host, Channel, OutValue) : false;
	}
	bool TryGetAggregatorObject(UObject* Host, FGameplayTag Channel, UObject*& OutValue) const
	{
		return Domain ? Domain->TryGetAggregatorObject(Host, Channel, OutValue) : false;
	}
	template<typename TStruct>
	bool TryGetAggregatorStruct(UObject* Host, FGameplayTag Channel, TStruct& OutData) const
	{
		return Domain ? Domain->TryGetAggregatorStruct<TStruct>(Host, Channel, OutData) : false;
	}

	FScopedHubHandle SubscribeAggregatorInt32(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int32)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeAggregatorInt32(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeAggregatorInt64(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int64)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeAggregatorInt64(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeAggregatorDouble(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(double)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeAggregatorDouble(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeAggregatorFloat(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(float)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeAggregatorFloat(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeAggregatorTag(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(FGameplayTag)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeAggregatorTag(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}
	FScopedHubHandle SubscribeAggregatorObject(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(UObject*)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain ? Domain->SubscribeAggregatorObject(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared)) : FScopedHubHandle();
	}

	template<typename TStruct>
	FScopedHubHandle SubscribeAggregatorStruct(
		UObject* Host,
		FGameplayTag Channel,
		UObject* Owner,
		TFunction<void(const TStruct&)>&& OnValue,
		bool bReplayCurrent = true,
		TFunction<void()>&& OnCleared = nullptr)
	{
		return Domain
			? Domain->SubscribeAggregatorStruct<TStruct>(Host, Channel, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared))
			: FScopedHubHandle();
	}

	// ---- Query Facility: Synchronous Single-Winner Query / Invoke (Pure-UE Raw ABI) ----

	FScopedHubHandle RegisterQueryHandlerRaw(
		UObject* Host,
		FGameplayTag Channel,
		const FScopedQuerySchema& ExpectedSchema,
		UObject* Owner,
		TFunction<bool(const FScopedValueView& Request, FScopedValue& OutResponse)>&& Handler,
		FName Reason = NAME_None)
	{
		return Domain
			? Domain->RegisterQueryHandlerRaw(Host, Channel, ExpectedSchema, Owner, MoveTemp(Handler), Reason)
			: FScopedHubHandle();
	}

	FScopedHubHandle RegisterQueryHandlerRaw(
		UObject* Host,
		FGameplayTag Channel,
		const FScopedQuerySchema& ExpectedSchema,
		UObject* Owner,
		const FScopedQueryRouteMatcher& RouteMatcher,
		TFunction<bool(const FScopedValueView& Request, FScopedValue& OutResponse)>&& Handler,
		FName Reason = NAME_None)
	{
		return Domain
			? Domain->RegisterQueryHandlerRaw(Host, Channel, ExpectedSchema, Owner, RouteMatcher, MoveTemp(Handler), Reason)
			: FScopedHubHandle();
	}

	EScopedQueryStatus ExecuteQueryRaw(
		UObject* Host,
		FGameplayTag Channel,
		const FScopedValue& Request,
		EScopedValueKind ExpectedResponseKind,
		const UScriptStruct* ExpectedResponseStructType,
		FScopedValue& OutResponse)
	{
		return Domain
			? Domain->ExecuteQueryRaw(Host, Channel, Request, ExpectedResponseKind, ExpectedResponseStructType, OutResponse)
			: EScopedQueryStatus::Invalid;
	}

	EScopedQueryStatus ExecuteQueryRaw(
		UObject* Host,
		FGameplayTag Channel,
		const FScopedQuerySchema& ExpectedSchema,
		const FScopedValue& Request,
		FScopedValue& OutResponse)
	{
		return Domain
			? Domain->ExecuteQueryRaw(Host, Channel, ExpectedSchema, Request, OutResponse)
			: EScopedQueryStatus::Invalid;
	}

	// ---- Diagnostics (Tests & Tooling) ----

	bool TryGetQueryHandlerInfo(UObject* Host, FGameplayTag Channel, FScopedQueryHandlerInfo& OutInfo) const
	{
		return Domain ? Domain->TryGetQueryHandlerInfo(Host, Channel, OutInfo) : false;
	}

	int32 GetQueryHandlerCount(UObject* Host, FGameplayTag Channel) const
	{
		return Domain ? Domain->GetQueryHandlerCount(Host, Channel) : 0;
	}

	int32 GetActiveHostCount() const { return Domain ? Domain->GetActiveHostCount() : 0; }
	int32 GetActiveHandleCount() const { return Domain ? Domain->GetActiveHandleCount() : 0; }
	int32 GetTrackedComponentOwnerCount() const { return Domain ? Domain->GetTrackedComponentOwnerCount() : 0; }
	int32 GetRegisteredSchemaCount() const { return Domain ? Domain->GetRegisteredSchemaCount() : 0; }
	int32 GetStateSubscriberCount(UObject* Host, FGameplayTag Channel) const { return Domain ? Domain->GetStateSubscriberCount(Host, Channel) : 0; }
	int32 GetSignalSubscriberCount(UObject* Host, FGameplayTag Channel) const { return Domain ? Domain->GetSignalSubscriberCount(Host, Channel) : 0; }
	int32 GetGateSubscriberCount(UObject* Host, FGameplayTag Channel) const { return Domain ? Domain->GetGateSubscriberCount(Host, Channel) : 0; }
	int32 GetAggregatorSubscriberCount(UObject* Host, FGameplayTag Channel) const { return Domain ? Domain->GetAggregatorSubscriberCount(Host, Channel) : 0; }

#if WITH_DEV_AUTOMATION_TESTS
	void SetSuppressCycleEnsureForTests(bool bSuppress)
	{
		if (Domain)
		{
			Domain->SetSuppressCycleEnsureForTests(bSuppress);
		}
	}
#endif

private:
	UPROPERTY(Transient)
	TObjectPtr<UScopedHubDomain> Domain;
};
