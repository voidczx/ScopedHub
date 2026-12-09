// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "GameplayTagContainer.h"
#include "Influence/ScopedHubInfluenceTypes.h"
#include "Query/ScopedHubQueryTypes.h"
#include "ScopedHubTypes.h"
#include "ScopedHubValue.h"
#include "Templates/PimplPtr.h"
#include "UObject/ObjectKey.h"
#include "ScopedHubDomain.generated.h"

class AActor;
class UActorComponent;
class UGameInstance;
class UWorld;
struct FScopedHubStorage;
struct FScopedHubStateSubscriberEntry;
struct FScopedHubGateSubscriberEntry;
struct FScopedHubAggregatorSubscriberEntry;

/**
 * Shared runtime domain backing both UScopedHubSubsystem (World scope) and UScopedHubGameInstanceSubsystem (GameInstance scope).
 *
 * Architectural layout:
 * - World domain: owned by UScopedHubSubsystem (UWorldSubsystem), accepts World-owned Hosts (UWorld, AActor, UActorComponent,
 *   UWorldSubsystem, UObject with UWorld Outer), rejects GameInstance-owned Hosts, silently wipes on World Deinitialize.
 * - GameInstance domain: owned by UScopedHubGameInstanceSubsystem (UGameInstanceSubsystem), accepts GameInstance-owned Hosts
 *   (UGameInstance, UGameInstanceSubsystem, ULocalPlayer, UObject with UGameInstance Outer), rejects World-owned Hosts,
 *   persists across OpenLevel/ClientTravel, and silently wipes on GameInstance Deinitialize (PIE stop / shutdown).
 * - Cross-lifetime safety: when a World-owned Owner registers subscriptions or contributions on a GameInstance Host,
 *   the GI domain tracks that World Owner and executes a batched 3-phase atomic revocation when its owning World tears down
 *   (silently removing dying World subscribers first, then notifying surviving GI subscribers of Gate 1->0 / Aggregator / State clears),
 *   as well as immediate cleanup on mid-level Actor EndPlay/Destroy or Component Sweep.
 */
UCLASS()
class SCOPEDHUBRUNTIME_API UScopedHubDomain : public UObject
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxDispatchDepth = 16;

	UScopedHubDomain();
	virtual ~UScopedHubDomain() override;

	/**
	 * Ownership-based automatic domain resolver:
	 * - World-owned objects (UWorld / AActor / UActorComponent / UWorldSubsystem / UWorld Outer) -> World domain
	 * - GameInstance-owned objects (UGameInstance / UGameInstanceSubsystem / ULocalPlayer / UGameInstance Outer) -> GameInstance domain
	 * - Other UObjects implementing GetWorld() -> World domain fallback
	 */
	static UScopedHubDomain* Get(const UObject* HostOrContext);

	/** Explicitly resolves the World-scoped domain for WorldContextObject (nullptr if no UWorld exists). */
	static UScopedHubDomain* GetForWorld(const UObject* WorldContextObject);

	/** Explicitly resolves the GameInstance-scoped domain for Context (works before any UWorld exists). */
	static UScopedHubDomain* GetForGameInstance(const UObject* Context);

	/** Classifies Obj by ownership chain (World ownership takes precedence over GameInstance). Returns true iff classified. */
	static bool ResolveObjectOwnership(const UObject* Obj, UWorld*& OutWorld, UGameInstance*& OutGameInstance);

	static void AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector);

	// ---- Lifecycle (Invoked by Owning Subsystem) ----

	void InitializeDomain(EScopedHubDomainKind InKind, UWorld* InOwningWorld, UGameInstance* InOwningGameInstance);
	void ShutdownDomain();

	/**
	 * Invoked on a GameInstance domain when a UWorld under the same UGameInstance deinitializes (e.g., OpenLevel).
	 * Performs a single batched 3-phase atomic revocation for all Owners belonging to DyingWorld:
	 * Phase 1 silently unsubscribes all DyingWorld subscribers, Phase 2 clears all DyingWorld contributions,
	 * Phase 3 notifies surviving GI subscribers once per affected channel.
	 */
	void HandleWorldDeinitializing(UWorld* DyingWorld);

	EScopedHubDomainKind GetDomainKind() const;
	UWorld* GetOwningWorld() const;
	UGameInstance* GetOwningGameInstance() const;

	// ---- Schema & Lifecycle Management ----

	bool RegisterChannelSchema(FGameplayTag Channel, const FScopedChannelSchema& Schema);
	bool GetChannelSchema(FGameplayTag Channel, FScopedChannelSchema& OutSchema) const;

	bool RegisterQuerySchema(FGameplayTag Channel, const FScopedQuerySchema& Schema);
	bool GetQuerySchema(FGameplayTag Channel, FScopedQuerySchema& OutSchema) const;

	/** Revokes a single registration handle (O(1), idempotent). Never clears State values or triggers OnCleared. */
	void Revoke(FScopedHubHandle Handle);

	/** Returns true iff Handle currently corresponds to a live, unrevoked registration in this domain (O(1)). */
	bool IsHandleActive(FScopedHubHandle Handle) const;

	/**
	 * Atomically revokes all handles and owned contributions associated with Owner in this domain,
	 * and cascades O(1) to the paired World/GameInstance domain so cross-domain Owner teardown is complete.
	 */
	void RevokeByOwner(UObject* Owner);

	/** Revokes Owner strictly within this domain without cross-domain cascade (used internally by paired domain cascade). */
	void RevokeByOwnerLocalOnly(UObject* Owner);

	/**
	 * Sweeps invalid/unregistered UActorComponent owners and expired non-Actor hosts in this domain.
	 * On a World domain, also cascades to the owning GameInstance domain so dynamically detached components
	 * holding GI leases are cleaned up automatically.
	 */
	void SweepInvalidComponentOwners();

	/** Sweeps invalid component owners and dead hosts strictly within this domain. */
	void SweepInvalidComponentOwnersLocalOnly();

	// ---- External Runtime Cold-Path Lifecycle Hooks (Language-Agnostic) ----

	int32 RegisterExternalLifecycleListener(
		TFunction<void(int32 /*HostToken*/, bool /*bNotifyCleared*/)>&& OnExternalHostRemoved,
		TFunction<void(int32 /*OwnerToken*/)>&& OnExternalOwnerRevoked,
		TFunction<void()>&& OnDomainDeinitializing);

	void UnregisterExternalLifecycleListener(int32 ListenerId);

	bool TrackExternalHost(UObject* Host, int32 HostToken);
	void UntrackExternalHost(int32 HostToken);

	bool TrackExternalOwner(UObject* Owner, int32 OwnerToken);
	void UntrackExternalOwner(int32 OwnerToken);

	// ---- Observe Facility: State (Pure-UE Raw ABI) ----

	bool SetStateValue(UObject* Host, FGameplayTag Channel, const FScopedValue& Value, UObject* Owner = nullptr);
	bool TryGetStateValue(UObject* Host, FGameplayTag Channel, FScopedValue& OutValue) const;

	bool SetStateStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, const void* SrcMemory, UObject* Owner = nullptr);
	bool TryGetStateStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, void* OutMemory) const;

	bool HasState(UObject* Host, FGameplayTag Channel) const;
	bool ClearState(UObject* Host, FGameplayTag Channel, UObject* Owner = nullptr);

	FScopedHubHandle SubscribeStateRaw(
		UObject* Host,
		FGameplayTag Channel,
		EScopedValueKind ExpectedKind,
		const UScriptStruct* ExpectedStructType,
		UObject* Owner,
		bool bReplayCurrent,
		TFunction<void(const FScopedValueView&)>&& OnValue,
		TFunction<void()>&& OnCleared = nullptr);

	// ---- Observe Facility: Signal (Pure-UE Raw ABI) ----

	bool EmitSignalRaw(UObject* Host, FGameplayTag Channel, const FScopedValue& Payload = FScopedValue());
	bool EmitSignalStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, const void* SrcMemory);

	FScopedHubHandle SubscribeSignalRaw(
		UObject* Host,
		FGameplayTag Channel,
		EScopedValueKind ExpectedKind,
		const UScriptStruct* ExpectedStructType,
		UObject* Owner,
		bool bOnce,
		TFunction<void(const FScopedValueView&)>&& OnSignal);

	// ---- Typed C++ Convenience Wrappers: State ----

	bool SetStateBool(UObject* Host, FGameplayTag Channel, bool Value, UObject* Owner = nullptr)
	{
		return SetStateValue(Host, Channel, FScopedValue::MakeBool(Value), Owner);
	}
	bool TryGetStateBool(UObject* Host, FGameplayTag Channel, bool& OutValue) const;

	bool SetStateInt32(UObject* Host, FGameplayTag Channel, int32 Value, UObject* Owner = nullptr)
	{
		return SetStateValue(Host, Channel, FScopedValue::MakeInt32(Value), Owner);
	}
	bool TryGetStateInt32(UObject* Host, FGameplayTag Channel, int32& OutValue) const;

	bool SetStateInt64(UObject* Host, FGameplayTag Channel, int64 Value, UObject* Owner = nullptr)
	{
		return SetStateValue(Host, Channel, FScopedValue::MakeInt64(Value), Owner);
	}
	bool TryGetStateInt64(UObject* Host, FGameplayTag Channel, int64& OutValue) const;

	bool SetStateDouble(UObject* Host, FGameplayTag Channel, double Value, UObject* Owner = nullptr)
	{
		return SetStateValue(Host, Channel, FScopedValue::MakeDouble(Value), Owner);
	}
	bool TryGetStateDouble(UObject* Host, FGameplayTag Channel, double& OutValue) const;

	bool SetStateFloat(UObject* Host, FGameplayTag Channel, float Value, UObject* Owner = nullptr)
	{
		return SetStateValue(Host, Channel, FScopedValue::MakeFloat(Value), Owner);
	}
	bool TryGetStateFloat(UObject* Host, FGameplayTag Channel, float& OutValue) const;

	bool SetStateTag(UObject* Host, FGameplayTag Channel, FGameplayTag Value, UObject* Owner = nullptr)
	{
		return SetStateValue(Host, Channel, FScopedValue::MakeTag(Value), Owner);
	}
	bool TryGetStateTag(UObject* Host, FGameplayTag Channel, FGameplayTag& OutValue) const;

	bool SetStateObject(UObject* Host, FGameplayTag Channel, UObject* Value, UObject* Owner = nullptr)
	{
		return SetStateValue(Host, Channel, FScopedValue::MakeObject(Value), Owner);
	}
	bool TryGetStateObject(UObject* Host, FGameplayTag Channel, UObject*& OutValue) const;

	template<typename TStruct>
	bool SetStateStruct(UObject* Host, FGameplayTag Channel, const TStruct& Data, UObject* Owner = nullptr)
	{
		return SetStateStruct(Host, Channel, TBaseStructure<TStruct>::Get(), &Data, Owner);
	}

	template<typename TStruct>
	bool TryGetStateStruct(UObject* Host, FGameplayTag Channel, TStruct& OutData) const
	{
		return TryGetStateStruct(Host, Channel, TBaseStructure<TStruct>::Get(), &OutData);
	}

	FScopedHubHandle SubscribeStateBool(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(bool)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeStateInt32(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int32)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeStateInt64(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int64)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeStateDouble(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(double)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeStateFloat(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(float)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeStateTag(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(FGameplayTag)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeStateObject(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(UObject*)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);

	template<typename TStruct>
	FScopedHubHandle SubscribeStateStruct(
		UObject* Host,
		FGameplayTag Channel,
		UObject* Owner,
		TFunction<void(const TStruct&)>&& OnValue,
		bool bReplayCurrent = true,
		TFunction<void()>&& OnCleared = nullptr)
	{
		if (!OnValue)
		{
			return FScopedHubHandle();
		}
		return SubscribeStateRaw(
			Host,
			Channel,
			EScopedValueKind::InstancedStruct,
			TBaseStructure<TStruct>::Get(),
			Owner,
			bReplayCurrent,
			[Callback = MoveTemp(OnValue)](const FScopedValueView& View)
			{
				if (const TStruct* Ptr = static_cast<const TStruct*>(View.GetStructMemory()))
				{
					Callback(*Ptr);
				}
			},
			MoveTemp(OnCleared));
	}

	// ---- Typed C++ Convenience Wrappers: Signal ----

	bool EmitSignal(UObject* Host, FGameplayTag Channel)
	{
		return EmitSignalRaw(Host, Channel, FScopedValue());
	}

	bool EmitSignalBool(UObject* Host, FGameplayTag Channel, bool Payload)
	{
		return EmitSignalRaw(Host, Channel, FScopedValue::MakeBool(Payload));
	}

	bool EmitSignalInt32(UObject* Host, FGameplayTag Channel, int32 Payload)
	{
		return EmitSignalRaw(Host, Channel, FScopedValue::MakeInt32(Payload));
	}

	bool EmitSignalInt64(UObject* Host, FGameplayTag Channel, int64 Payload)
	{
		return EmitSignalRaw(Host, Channel, FScopedValue::MakeInt64(Payload));
	}

	bool EmitSignalDouble(UObject* Host, FGameplayTag Channel, double Payload)
	{
		return EmitSignalRaw(Host, Channel, FScopedValue::MakeDouble(Payload));
	}

	bool EmitSignalFloat(UObject* Host, FGameplayTag Channel, float Payload)
	{
		return EmitSignalRaw(Host, Channel, FScopedValue::MakeFloat(Payload));
	}

	bool EmitSignalTag(UObject* Host, FGameplayTag Channel, FGameplayTag Payload)
	{
		return EmitSignalRaw(Host, Channel, FScopedValue::MakeTag(Payload));
	}

	bool EmitSignalObject(UObject* Host, FGameplayTag Channel, UObject* Payload)
	{
		return EmitSignalRaw(Host, Channel, FScopedValue::MakeObject(Payload));
	}

	template<typename TStruct>
	bool EmitSignalStruct(UObject* Host, FGameplayTag Channel, const TStruct& Payload)
	{
		return EmitSignalStruct(Host, Channel, TBaseStructure<TStruct>::Get(), &Payload);
	}

	FScopedHubHandle SubscribeSignal(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void()>&& OnSignal, bool bOnce = false);
	FScopedHubHandle SubscribeSignalBool(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(bool)>&& OnSignal, bool bOnce = false);
	FScopedHubHandle SubscribeSignalInt32(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int32)>&& OnSignal, bool bOnce = false);
	FScopedHubHandle SubscribeSignalInt64(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int64)>&& OnSignal, bool bOnce = false);
	FScopedHubHandle SubscribeSignalDouble(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(double)>&& OnSignal, bool bOnce = false);
	FScopedHubHandle SubscribeSignalFloat(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(float)>&& OnSignal, bool bOnce = false);
	FScopedHubHandle SubscribeSignalTag(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(FGameplayTag)>&& OnSignal, bool bOnce = false);
	FScopedHubHandle SubscribeSignalObject(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(UObject*)>&& OnSignal, bool bOnce = false);

	template<typename TStruct>
	FScopedHubHandle SubscribeSignalStruct(
		UObject* Host,
		FGameplayTag Channel,
		UObject* Owner,
		TFunction<void(const TStruct&)>&& OnSignal,
		bool bOnce = false)
	{
		if (!OnSignal)
		{
			return FScopedHubHandle();
		}
		return SubscribeSignalRaw(
			Host,
			Channel,
			EScopedValueKind::InstancedStruct,
			TBaseStructure<TStruct>::Get(),
			Owner,
			bOnce,
			[Callback = MoveTemp(OnSignal)](const FScopedValueView& View)
			{
				if (const TStruct* Ptr = static_cast<const TStruct*>(View.GetStructMemory()))
				{
					Callback(*Ptr);
				}
			});
	}

	// ---- Influence Facility: Gate ----

	FScopedHubHandle AcquireGate(UObject* Host, FGameplayTag Channel, UObject* Owner = nullptr, FName Reason = NAME_None);

	bool IsGateActive(UObject* Host, FGameplayTag Channel) const;
	int32 GetGateLeaseCount(UObject* Host, FGameplayTag Channel) const;
	void GetGateLeases(UObject* Host, FGameplayTag Channel, TArray<FScopedGateLeaseInfo>& OutLeases) const;

	FScopedHubHandle SubscribeGate(
		UObject* Host,
		FGameplayTag Channel,
		UObject* Owner,
		TFunction<void(bool)>&& OnChanged,
		bool bReplayCurrent = true);

	// ---- Influence Facility: Aggregator (Pure-UE Raw ABI) ----

	bool SetAggregatorBaseValue(UObject* Host, FGameplayTag Channel, const FScopedValue& Value, UObject* Owner = nullptr);
	bool SetAggregatorBaseStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, const void* SrcMemory, UObject* Owner = nullptr);
	bool ClearAggregatorBase(UObject* Host, FGameplayTag Channel, UObject* Owner = nullptr);

	FScopedHubHandle AddAggregatorModifierValue(
		UObject* Host,
		FGameplayTag Channel,
		EScopedAggregatorOp Op,
		const FScopedValue& Magnitude,
		int32 Priority = 0,
		UObject* Owner = nullptr,
		FName Reason = NAME_None);

	FScopedHubHandle AddAggregatorModifierStruct(
		UObject* Host,
		FGameplayTag Channel,
		EScopedAggregatorOp Op,
		const UScriptStruct* StructType,
		const void* SrcMemory,
		int32 Priority = 0,
		UObject* Owner = nullptr,
		FName Reason = NAME_None);

	bool UpdateAggregatorModifierValue(FScopedHubHandle Handle, EScopedAggregatorOp Op, const FScopedValue& Magnitude, int32 Priority = 0);
	bool UpdateAggregatorModifierStruct(FScopedHubHandle Handle, EScopedAggregatorOp Op, const UScriptStruct* StructType, const void* SrcMemory, int32 Priority = 0);

	bool TryGetAggregatorValue(UObject* Host, FGameplayTag Channel, FScopedValue& OutValue) const;
	bool TryGetAggregatorStruct(UObject* Host, FGameplayTag Channel, const UScriptStruct* StructType, void* OutMemory) const;
	bool HasAggregatorValue(UObject* Host, FGameplayTag Channel) const;
	bool HasAggregatorBase(UObject* Host, FGameplayTag Channel) const;
	int32 GetAggregatorModifierCount(UObject* Host, FGameplayTag Channel) const;
	void GetAggregatorModifiers(UObject* Host, FGameplayTag Channel, TArray<FScopedAggregatorModifierInfo>& OutModifiers) const;

	FScopedHubHandle SubscribeAggregatorRaw(
		UObject* Host,
		FGameplayTag Channel,
		EScopedValueKind ExpectedKind,
		const UScriptStruct* ExpectedStructType,
		UObject* Owner,
		bool bReplayCurrent,
		TFunction<void(const FScopedValueView&)>&& OnValue,
		TFunction<void()>&& OnCleared = nullptr);

	// ---- Typed C++ Convenience Wrappers: Aggregator ----

	bool SetAggregatorBaseInt32(UObject* Host, FGameplayTag Channel, int32 Value, UObject* Owner = nullptr)
	{
		return SetAggregatorBaseValue(Host, Channel, FScopedValue::MakeInt32(Value), Owner);
	}
	bool SetAggregatorBaseInt64(UObject* Host, FGameplayTag Channel, int64 Value, UObject* Owner = nullptr)
	{
		return SetAggregatorBaseValue(Host, Channel, FScopedValue::MakeInt64(Value), Owner);
	}
	bool SetAggregatorBaseDouble(UObject* Host, FGameplayTag Channel, double Value, UObject* Owner = nullptr)
	{
		return SetAggregatorBaseValue(Host, Channel, FScopedValue::MakeDouble(Value), Owner);
	}
	bool SetAggregatorBaseFloat(UObject* Host, FGameplayTag Channel, float Value, UObject* Owner = nullptr)
	{
		return SetAggregatorBaseValue(Host, Channel, FScopedValue::MakeFloat(Value), Owner);
	}
	bool SetAggregatorBaseTag(UObject* Host, FGameplayTag Channel, FGameplayTag Value, UObject* Owner = nullptr)
	{
		return SetAggregatorBaseValue(Host, Channel, FScopedValue::MakeTag(Value), Owner);
	}
	bool SetAggregatorBaseObject(UObject* Host, FGameplayTag Channel, UObject* Value, UObject* Owner = nullptr)
	{
		return SetAggregatorBaseValue(Host, Channel, FScopedValue::MakeObject(Value), Owner);
	}
	template<typename TStruct>
	bool SetAggregatorBaseStruct(UObject* Host, FGameplayTag Channel, const TStruct& Data, UObject* Owner = nullptr)
	{
		return SetAggregatorBaseStruct(Host, Channel, TBaseStructure<TStruct>::Get(), &Data, Owner);
	}

	FScopedHubHandle AddAggregatorModifierInt32(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, int32 Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return AddAggregatorModifierValue(Host, Channel, Op, FScopedValue::MakeInt32(Magnitude), Priority, Owner, Reason);
	}
	FScopedHubHandle AddAggregatorModifierInt64(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, int64 Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return AddAggregatorModifierValue(Host, Channel, Op, FScopedValue::MakeInt64(Magnitude), Priority, Owner, Reason);
	}
	FScopedHubHandle AddAggregatorModifierDouble(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, double Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return AddAggregatorModifierValue(Host, Channel, Op, FScopedValue::MakeDouble(Magnitude), Priority, Owner, Reason);
	}
	FScopedHubHandle AddAggregatorModifierFloat(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, float Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return AddAggregatorModifierValue(Host, Channel, Op, FScopedValue::MakeFloat(Magnitude), Priority, Owner, Reason);
	}
	FScopedHubHandle AddAggregatorModifierTag(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, FGameplayTag Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return AddAggregatorModifierValue(Host, Channel, Op, FScopedValue::MakeTag(Magnitude), Priority, Owner, Reason);
	}
	FScopedHubHandle AddAggregatorModifierObject(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, UObject* Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return AddAggregatorModifierValue(Host, Channel, Op, FScopedValue::MakeObject(Magnitude), Priority, Owner, Reason);
	}
	template<typename TStruct>
	FScopedHubHandle AddAggregatorModifierStruct(UObject* Host, FGameplayTag Channel, EScopedAggregatorOp Op, const TStruct& Magnitude, int32 Priority = 0, UObject* Owner = nullptr, FName Reason = NAME_None)
	{
		return AddAggregatorModifierStruct(Host, Channel, Op, TBaseStructure<TStruct>::Get(), &Magnitude, Priority, Owner, Reason);
	}

	bool UpdateAggregatorModifierInt32(FScopedHubHandle Handle, EScopedAggregatorOp Op, int32 Magnitude, int32 Priority = 0)
	{
		return UpdateAggregatorModifierValue(Handle, Op, FScopedValue::MakeInt32(Magnitude), Priority);
	}
	bool UpdateAggregatorModifierInt64(FScopedHubHandle Handle, EScopedAggregatorOp Op, int64 Magnitude, int32 Priority = 0)
	{
		return UpdateAggregatorModifierValue(Handle, Op, FScopedValue::MakeInt64(Magnitude), Priority);
	}
	bool UpdateAggregatorModifierDouble(FScopedHubHandle Handle, EScopedAggregatorOp Op, double Magnitude, int32 Priority = 0)
	{
		return UpdateAggregatorModifierValue(Handle, Op, FScopedValue::MakeDouble(Magnitude), Priority);
	}
	bool UpdateAggregatorModifierFloat(FScopedHubHandle Handle, EScopedAggregatorOp Op, float Magnitude, int32 Priority = 0)
	{
		return UpdateAggregatorModifierValue(Handle, Op, FScopedValue::MakeFloat(Magnitude), Priority);
	}
	bool UpdateAggregatorModifierTag(FScopedHubHandle Handle, EScopedAggregatorOp Op, FGameplayTag Magnitude, int32 Priority = 0)
	{
		return UpdateAggregatorModifierValue(Handle, Op, FScopedValue::MakeTag(Magnitude), Priority);
	}
	bool UpdateAggregatorModifierObject(FScopedHubHandle Handle, EScopedAggregatorOp Op, UObject* Magnitude, int32 Priority = 0)
	{
		return UpdateAggregatorModifierValue(Handle, Op, FScopedValue::MakeObject(Magnitude), Priority);
	}
	template<typename TStruct>
	bool UpdateAggregatorModifierStruct(FScopedHubHandle Handle, EScopedAggregatorOp Op, const TStruct& Magnitude, int32 Priority = 0)
	{
		return UpdateAggregatorModifierStruct(Handle, Op, TBaseStructure<TStruct>::Get(), &Magnitude, Priority);
	}

	bool TryGetAggregatorInt32(UObject* Host, FGameplayTag Channel, int32& OutValue) const;
	bool TryGetAggregatorInt64(UObject* Host, FGameplayTag Channel, int64& OutValue) const;
	bool TryGetAggregatorDouble(UObject* Host, FGameplayTag Channel, double& OutValue) const;
	bool TryGetAggregatorFloat(UObject* Host, FGameplayTag Channel, float& OutValue) const;
	bool TryGetAggregatorTag(UObject* Host, FGameplayTag Channel, FGameplayTag& OutValue) const;
	bool TryGetAggregatorObject(UObject* Host, FGameplayTag Channel, UObject*& OutValue) const;
	template<typename TStruct>
	bool TryGetAggregatorStruct(UObject* Host, FGameplayTag Channel, TStruct& OutData) const
	{
		return TryGetAggregatorStruct(Host, Channel, TBaseStructure<TStruct>::Get(), &OutData);
	}

	FScopedHubHandle SubscribeAggregatorInt32(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int32)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeAggregatorInt64(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(int64)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeAggregatorDouble(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(double)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeAggregatorFloat(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(float)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeAggregatorTag(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(FGameplayTag)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);
	FScopedHubHandle SubscribeAggregatorObject(UObject* Host, FGameplayTag Channel, UObject* Owner, TFunction<void(UObject*)>&& OnValue, bool bReplayCurrent = true, TFunction<void()>&& OnCleared = nullptr);

	template<typename TStruct>
	FScopedHubHandle SubscribeAggregatorStruct(
		UObject* Host,
		FGameplayTag Channel,
		UObject* Owner,
		TFunction<void(const TStruct&)>&& OnValue,
		bool bReplayCurrent = true,
		TFunction<void()>&& OnCleared = nullptr)
	{
		if (!OnValue)
		{
			return FScopedHubHandle();
		}
		return SubscribeAggregatorRaw(
			Host,
			Channel,
			EScopedValueKind::InstancedStruct,
			TBaseStructure<TStruct>::Get(),
			Owner,
			bReplayCurrent,
			[Callback = MoveTemp(OnValue)](const FScopedValueView& View)
			{
				if (const TStruct* Ptr = static_cast<const TStruct*>(View.GetStructMemory()))
				{
					Callback(*Ptr);
				}
			},
			MoveTemp(OnCleared));
	}

	// ---- Query Facility: Synchronous Single-Winner Query / Invoke (Pure-UE Raw ABI) ----

	FScopedHubHandle RegisterQueryHandlerRaw(
		UObject* Host,
		FGameplayTag Channel,
		const FScopedQuerySchema& ExpectedSchema,
		UObject* Owner,
		TFunction<bool(const FScopedValueView& Request, FScopedValue& OutResponse)>&& Handler,
		FName Reason = NAME_None);

	FScopedHubHandle RegisterQueryHandlerRaw(
		UObject* Host,
		FGameplayTag Channel,
		const FScopedQuerySchema& ExpectedSchema,
		UObject* Owner,
		const FScopedQueryRouteMatcher& RouteMatcher,
		TFunction<bool(const FScopedValueView& Request, FScopedValue& OutResponse)>&& Handler,
		FName Reason = NAME_None);

	EScopedQueryStatus ExecuteQueryRaw(
		UObject* Host,
		FGameplayTag Channel,
		const FScopedValue& Request,
		EScopedValueKind ExpectedResponseKind,
		const UScriptStruct* ExpectedResponseStructType,
		FScopedValue& OutResponse);

	EScopedQueryStatus ExecuteQueryRaw(
		UObject* Host,
		FGameplayTag Channel,
		const FScopedQuerySchema& ExpectedSchema,
		const FScopedValue& Request,
		FScopedValue& OutResponse);

	// ---- Diagnostics (Tests & Tooling) ----

	bool TryGetQueryHandlerInfo(UObject* Host, FGameplayTag Channel, FScopedQueryHandlerInfo& OutInfo) const;
	int32 GetQueryHandlerCount(UObject* Host, FGameplayTag Channel) const;

	int32 GetActiveHostCount() const;
	int32 GetActiveHandleCount() const;
	int32 GetTrackedComponentOwnerCount() const;
	int32 GetTrackedWorldOwnerCount() const;
	int32 GetRegisteredSchemaCount() const;
	int32 GetStateSubscriberCount(UObject* Host, FGameplayTag Channel) const;
	int32 GetSignalSubscriberCount(UObject* Host, FGameplayTag Channel) const;
	int32 GetGateSubscriberCount(UObject* Host, FGameplayTag Channel) const;
	int32 GetAggregatorSubscriberCount(UObject* Host, FGameplayTag Channel) const;

#if WITH_DEV_AUTOMATION_TESTS
	void SetSuppressCycleEnsureForTests(bool bSuppress);
#endif

private:
	UFUNCTION()
	void HandleHostActorEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason);

	UFUNCTION()
	void HandleHostActorDestroyed(AActor* DestroyedActor);

	UFUNCTION()
	void HandleOwnerActorEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason);

	UFUNCTION()
	void HandleOwnerActorDestroyed(AActor* DestroyedActor);

	void HandlePostGarbageCollect();

	bool ValidateHostDomain(UObject* Host, const TCHAR* Caller, FGameplayTag Channel) const;
	bool EnsureOrValidateSchema(FGameplayTag Channel, const FScopedChannelSchema& ExpectedSchema);
	bool ValidateSchemaIfRegistered(FGameplayTag Channel, const FScopedChannelSchema& ExpectedSchema) const;
	bool ValidateCategoryIfRegistered(FGameplayTag Channel, EScopedChannelCategory ExpectedCategory) const;
	bool EnsureOrValidateQuerySchema(FGameplayTag Channel, const FScopedQuerySchema& ExpectedSchema);
	bool ValidateQuerySchemaIfRegistered(FGameplayTag Channel, const FScopedQuerySchema& ExpectedSchema) const;

	bool IsHostBeingRemoved(FObjectKey HostKey) const;
	bool IsDomainTearingDown() const;

	struct FScopedHubHostBucket& FindOrAddHostBucket(UObject* Host, FObjectKey HostKey);
	void RemoveHostBucket(FObjectKey HostKey, bool bNotifyStateCleared);
	void PruneStateSlotIfEmpty(FObjectKey HostKey, FGameplayTag Channel);
	void PruneSignalSlotIfEmpty(FObjectKey HostKey, FGameplayTag Channel);
	void PruneGateSlotIfEmpty(FObjectKey HostKey, FGameplayTag Channel);
	void PruneAggregatorSlotIfEmpty(FObjectKey HostKey, FGameplayTag Channel);
	void PruneQuerySlotIfEmpty(FObjectKey HostKey, FGameplayTag Channel);

	void TrackOwnerObject(UObject* Owner, FObjectKey OwnerKey);
	void CleanupOwnerTrackingIfUnused(FObjectKey OwnerKey);
	void UnregisterOwnerStateSlot(FObjectKey OwnerKey, FObjectKey HostKey, FGameplayTag Channel);
	void UnregisterOwnerAggregatorBaseSlot(FObjectKey OwnerKey, FObjectKey HostKey, FGameplayTag Channel);
	void RevokeByOwnerKey(FObjectKey OwnerKey);
	void RevokeOwnerKeysBatch(const TArray<FObjectKey>& OwnerKeys);
	void RevokeHandleInternal(uint64 HandleId, bool bRemoveFromOwnerIndex, bool bNotifyInfluenceChange);

	bool CheckAndReportDispatchCycle(EScopedChannelCategory Category, FGameplayTag Channel, const TCHAR* Phase) const;
	FString FormatDispatchStack(EScopedChannelCategory IncomingCategory, FGameplayTag IncomingChannel, const TCHAR* IncomingPhase) const;

	// Per-facility internal dispatch helpers implemented in Observe/ & Influence/
	bool DispatchStateValue(FObjectKey HostKey, FGameplayTag Channel, const FScopedValue& Value);
	bool DispatchStateCleared(FObjectKey HostKey, FGameplayTag Channel, const TCHAR* Phase);
	bool DispatchCollectedStateCleared(FGameplayTag Channel, const TArray<FScopedHubStateSubscriberEntry>& Subscribers, const TCHAR* Phase);
	bool DispatchSignalSubscribers(FObjectKey HostKey, FGameplayTag Channel, const FScopedValue& Payload);

	bool DispatchGateChanged(FObjectKey HostKey, FGameplayTag Channel, bool bIsActive, uint64 ExpectedRevision, const TCHAR* Phase);
	bool DispatchCollectedGateInactive(FGameplayTag Channel, const TArray<FScopedHubGateSubscriberEntry>& Subscribers, const TCHAR* Phase);

	bool RecomputeAndDispatchAggregatorSlot(FObjectKey HostKey, FGameplayTag Channel, bool bHadPreviousEffective, const FScopedValue& PreviousEffective, const TCHAR* Phase);
	bool DispatchAggregatorValue(FObjectKey HostKey, FGameplayTag Channel, const FScopedValue& Value, uint64 ExpectedRevision, const TCHAR* Phase);
	bool DispatchAggregatorCleared(FObjectKey HostKey, FGameplayTag Channel, uint64 ExpectedRevision, const TCHAR* Phase);
	bool DispatchCollectedAggregatorCleared(FGameplayTag Channel, const TArray<FScopedHubAggregatorSubscriberEntry>& Subscribers, const TCHAR* Phase);

	static bool IsOwnerObjectAlive(UObject* Owner, bool bRequireRegisteredIfComponent);
	static bool IsSubscriberAttachedToHost(UObject* SubscriberOwner, FObjectKey SubscriberOwnerKey, UObject* DyingHostObj, FObjectKey DyingHostKey);

	TPimplPtr<FScopedHubStorage> Storage;
	FDelegateHandle PostGCHandle;
};
