// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Influence/ScopedHubInfluenceTypes.h"
#include "ScopedHubDomain.h"
#include "ScopedHubGameInstanceSubsystem.h"
#include "ScopedHubSubsystem.h"
#include "ScopedHubTypes.h"
#include <type_traits>

namespace ScopedHubInfluenceKeysPrivate
{
	template<typename T>
	struct TIsUObjectPointer
	{
		static constexpr bool Value = std::is_pointer_v<T>
			&& std::is_base_of_v<UObject, std::remove_cv_t<std::remove_pointer_t<T>>>;
	};

	template<typename T>
	struct TIsNumericAggregatorType
	{
		static constexpr bool Value = std::is_same_v<T, int32>
			|| std::is_same_v<T, int64>
			|| std::is_same_v<T, double>
			|| std::is_same_v<T, float>;
	};

	template<typename T>
	struct TScopedAggregatorTraits
	{
		static FScopedChannelSchema MakeSchema()
		{
			FScopedChannelSchema Schema;
			Schema.Category = EScopedChannelCategory::Aggregator;
			if constexpr (std::is_same_v<T, int32>)
			{
				Schema.ValueKind = EScopedValueKind::Int32;
			}
			else if constexpr (std::is_same_v<T, int64>)
			{
				Schema.ValueKind = EScopedValueKind::Int64;
			}
			else if constexpr (std::is_same_v<T, double> || std::is_same_v<T, float>)
			{
				Schema.ValueKind = EScopedValueKind::Double;
			}
			else if constexpr (std::is_same_v<T, FGameplayTag>)
			{
				Schema.ValueKind = EScopedValueKind::GameplayTag;
			}
			else if constexpr (TIsUObjectPointer<T>::Value)
			{
				Schema.ValueKind = EScopedValueKind::WeakObject;
			}
			else
			{
				Schema.ValueKind = EScopedValueKind::InstancedStruct;
				Schema.StructType = TBaseStructure<T>::Get();
			}
			return Schema;
		}
	};
}

/**
 * Compile-time strongly-typed key for a monotonic ref-counted boolean Gate channel (Influence facility).
 * Pure Tag + Category contract carrying zero business state.
 * Optional THost (defaults to UObject) constrains the Host pointer type at compile time with zero runtime overhead.
 */
template<typename THost = UObject>
struct TScopedGateKey
{
	using HostType = THost;

	FGameplayTag Tag;

	TScopedGateKey() = default;
	explicit TScopedGateKey(FGameplayTag InTag)
		: Tag(InTag)
	{
	}

	bool IsValid() const { return Tag.IsValid(); }

	FScopedChannelSchema GetSchema() const
	{
		FScopedChannelSchema Schema;
		Schema.Category = EScopedChannelCategory::Gate;
		Schema.ValueKind = EScopedValueKind::Bool;
		return Schema;
	}

	bool RegisterSchema(FScopedHubRef Hub) const
	{
		return Hub ? Hub->RegisterChannelSchema(Tag, GetSchema()) : false;
	}

	FScopedHubHandle Acquire(FScopedHubRef Hub, THost* Host, UObject* Owner = nullptr, FName Reason = NAME_None) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedGateKey THost must derive from UObject.");
		return Hub ? Hub->AcquireGate(Host, Tag, Owner, Reason) : FScopedHubHandle();
	}

	bool IsActive(FConstScopedHubRef Hub, THost* Host) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedGateKey THost must derive from UObject.");
		return Hub ? Hub->IsGateActive(Host, Tag) : false;
	}

	int32 GetLeaseCount(FConstScopedHubRef Hub, THost* Host) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedGateKey THost must derive from UObject.");
		return Hub ? Hub->GetGateLeaseCount(Host, Tag) : 0;
	}

	void GetLeases(FConstScopedHubRef Hub, THost* Host, TArray<FScopedGateLeaseInfo>& OutLeases) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedGateKey THost must derive from UObject.");
		if (Hub)
		{
			Hub->GetGateLeases(Host, Tag, OutLeases);
		}
		else
		{
			OutLeases.Reset();
		}
	}

	FScopedHubHandle Subscribe(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<void(bool)>&& OnChanged,
		bool bReplayCurrent = true) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedGateKey THost must derive from UObject.");
		return Hub ? Hub->SubscribeGate(Host, Tag, Owner, MoveTemp(OnChanged), bReplayCurrent) : FScopedHubHandle();
	}
};

/**
 * Compile-time strongly-typed key for a multi-source Aggregator channel (Influence facility).
 * Pure Tag + Type contract carrying zero default business values.
 * Optional THost (defaults to UObject) constrains the Host pointer type at compile time with zero runtime overhead.
 *
 * Supported TValue types:
 * - Numeric (int32 / int64 / double / float): Add, Multiply, ClampMin, ClampMax, Override
 * - Priority override stack (FGameplayTag / UObject* derived / UStruct): Override only
 *
 * Bool is intentionally excluded to keep zero overlap with TScopedGateKey; use TScopedGateKey for
 * monotonic boolean gating, or TScopedAggregatorKey<FGameplayTag> for priority-overridable policy switches.
 */
template<typename TValue, typename THost = UObject>
struct TScopedAggregatorKey
{
	static_assert(!std::is_same_v<TValue, void>, "TScopedAggregatorKey cannot use void.");
	static_assert(!std::is_same_v<TValue, bool>, "TScopedAggregatorKey does not support bool; use TScopedGateKey for ref-counted boolean gating or TScopedAggregatorKey<FGameplayTag> for priority-overridable policies.");

	using ValueType = TValue;
	using HostType = THost;
	static constexpr bool bIsNumeric = ScopedHubInfluenceKeysPrivate::TIsNumericAggregatorType<TValue>::Value;

	using CallbackArgType = std::conditional_t<
		std::is_same_v<TValue, int32>
		|| std::is_same_v<TValue, int64>
		|| std::is_same_v<TValue, double>
		|| std::is_same_v<TValue, float>
		|| std::is_same_v<TValue, FGameplayTag>
		|| ScopedHubInfluenceKeysPrivate::TIsUObjectPointer<TValue>::Value,
		TValue,
		const TValue&>;

	FGameplayTag Tag;

	TScopedAggregatorKey() = default;
	explicit TScopedAggregatorKey(FGameplayTag InTag)
		: Tag(InTag)
	{
	}

	bool IsValid() const { return Tag.IsValid(); }

	FScopedChannelSchema GetSchema() const
	{
		return ScopedHubInfluenceKeysPrivate::TScopedAggregatorTraits<TValue>::MakeSchema();
	}

	bool RegisterSchema(FScopedHubRef Hub) const
	{
		return Hub ? Hub->RegisterChannelSchema(Tag, GetSchema()) : false;
	}

	bool SetBase(FScopedHubRef Hub, THost* Host, CallbackArgType Value, UObject* Owner = nullptr) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedAggregatorKey THost must derive from UObject.");
		if (!Hub)
		{
			return false;
		}
		if constexpr (std::is_same_v<TValue, int32>)
		{
			return Hub->SetAggregatorBaseInt32(Host, Tag, Value, Owner);
		}
		else if constexpr (std::is_same_v<TValue, int64>)
		{
			return Hub->SetAggregatorBaseInt64(Host, Tag, Value, Owner);
		}
		else if constexpr (std::is_same_v<TValue, double>)
		{
			return Hub->SetAggregatorBaseDouble(Host, Tag, Value, Owner);
		}
		else if constexpr (std::is_same_v<TValue, float>)
		{
			return Hub->SetAggregatorBaseFloat(Host, Tag, Value, Owner);
		}
		else if constexpr (std::is_same_v<TValue, FGameplayTag>)
		{
			return Hub->SetAggregatorBaseTag(Host, Tag, Value, Owner);
		}
		else if constexpr (ScopedHubInfluenceKeysPrivate::TIsUObjectPointer<TValue>::Value)
		{
			return Hub->SetAggregatorBaseObject(Host, Tag, const_cast<UObject*>(static_cast<const UObject*>(Value)), Owner);
		}
		else
		{
			return Hub->SetAggregatorBaseStruct<TValue>(Host, Tag, Value, Owner);
		}
	}

	bool ClearBase(FScopedHubRef Hub, THost* Host, UObject* Owner = nullptr) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedAggregatorKey THost must derive from UObject.");
		return Hub ? Hub->ClearAggregatorBase(Host, Tag, Owner) : false;
	}

	FScopedHubHandle AddModifier(
		FScopedHubRef Hub,
		THost* Host,
		EScopedAggregatorOp Op,
		CallbackArgType Magnitude,
		int32 Priority = 0,
		UObject* Owner = nullptr,
		FName Reason = NAME_None) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedAggregatorKey THost must derive from UObject.");
		if (!Hub)
		{
			return FScopedHubHandle();
		}
		if constexpr (std::is_same_v<TValue, int32>)
		{
			return Hub->AddAggregatorModifierInt32(Host, Tag, Op, Magnitude, Priority, Owner, Reason);
		}
		else if constexpr (std::is_same_v<TValue, int64>)
		{
			return Hub->AddAggregatorModifierInt64(Host, Tag, Op, Magnitude, Priority, Owner, Reason);
		}
		else if constexpr (std::is_same_v<TValue, double>)
		{
			return Hub->AddAggregatorModifierDouble(Host, Tag, Op, Magnitude, Priority, Owner, Reason);
		}
		else if constexpr (std::is_same_v<TValue, float>)
		{
			return Hub->AddAggregatorModifierFloat(Host, Tag, Op, Magnitude, Priority, Owner, Reason);
		}
		else if constexpr (std::is_same_v<TValue, FGameplayTag>)
		{
			return Hub->AddAggregatorModifierTag(Host, Tag, Op, Magnitude, Priority, Owner, Reason);
		}
		else if constexpr (ScopedHubInfluenceKeysPrivate::TIsUObjectPointer<TValue>::Value)
		{
			return Hub->AddAggregatorModifierObject(Host, Tag, Op, const_cast<UObject*>(static_cast<const UObject*>(Magnitude)), Priority, Owner, Reason);
		}
		else
		{
			return Hub->AddAggregatorModifierStruct<TValue>(Host, Tag, Op, Magnitude, Priority, Owner, Reason);
		}
	}

	FScopedHubHandle AddOverride(
		FScopedHubRef Hub,
		THost* Host,
		CallbackArgType Value,
		int32 Priority = 0,
		UObject* Owner = nullptr,
		FName Reason = NAME_None) const
	{
		return AddModifier(Hub, Host, EScopedAggregatorOp::Override, Value, Priority, Owner, Reason);
	}

	bool UpdateModifier(
		FScopedHubRef Hub,
		FScopedHubHandle Handle,
		EScopedAggregatorOp Op,
		CallbackArgType Magnitude,
		int32 Priority = 0) const
	{
		if (!Hub)
		{
			return false;
		}
		if constexpr (std::is_same_v<TValue, int32>)
		{
			return Hub->UpdateAggregatorModifierInt32(Handle, Op, Magnitude, Priority);
		}
		else if constexpr (std::is_same_v<TValue, int64>)
		{
			return Hub->UpdateAggregatorModifierInt64(Handle, Op, Magnitude, Priority);
		}
		else if constexpr (std::is_same_v<TValue, double>)
		{
			return Hub->UpdateAggregatorModifierDouble(Handle, Op, Magnitude, Priority);
		}
		else if constexpr (std::is_same_v<TValue, float>)
		{
			return Hub->UpdateAggregatorModifierFloat(Handle, Op, Magnitude, Priority);
		}
		else if constexpr (std::is_same_v<TValue, FGameplayTag>)
		{
			return Hub->UpdateAggregatorModifierTag(Handle, Op, Magnitude, Priority);
		}
		else if constexpr (ScopedHubInfluenceKeysPrivate::TIsUObjectPointer<TValue>::Value)
		{
			return Hub->UpdateAggregatorModifierObject(Handle, Op, const_cast<UObject*>(static_cast<const UObject*>(Magnitude)), Priority);
		}
		else
		{
			return Hub->UpdateAggregatorModifierStruct<TValue>(Handle, Op, Magnitude, Priority);
		}
	}

	bool UpdateOverride(
		FScopedHubRef Hub,
		FScopedHubHandle Handle,
		CallbackArgType Value,
		int32 Priority = 0) const
	{
		return UpdateModifier(Hub, Handle, EScopedAggregatorOp::Override, Value, Priority);
	}

	bool TryGet(FConstScopedHubRef Hub, THost* Host, TValue& OutValue) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedAggregatorKey THost must derive from UObject.");
		if (!Hub)
		{
			return false;
		}
		if constexpr (std::is_same_v<TValue, int32>)
		{
			return Hub->TryGetAggregatorInt32(Host, Tag, OutValue);
		}
		else if constexpr (std::is_same_v<TValue, int64>)
		{
			return Hub->TryGetAggregatorInt64(Host, Tag, OutValue);
		}
		else if constexpr (std::is_same_v<TValue, double>)
		{
			return Hub->TryGetAggregatorDouble(Host, Tag, OutValue);
		}
		else if constexpr (std::is_same_v<TValue, float>)
		{
			return Hub->TryGetAggregatorFloat(Host, Tag, OutValue);
		}
		else if constexpr (std::is_same_v<TValue, FGameplayTag>)
		{
			return Hub->TryGetAggregatorTag(Host, Tag, OutValue);
		}
		else if constexpr (ScopedHubInfluenceKeysPrivate::TIsUObjectPointer<TValue>::Value)
		{
			UObject* RawObj = nullptr;
			if (!Hub->TryGetAggregatorObject(Host, Tag, RawObj))
			{
				return false;
			}
			using TargetClass = std::remove_cv_t<std::remove_pointer_t<TValue>>;
			OutValue = RawObj ? Cast<TargetClass>(RawObj) : nullptr;
			return true;
		}
		else
		{
			return Hub->TryGetAggregatorStruct<TValue>(Host, Tag, OutValue);
		}
	}

	bool HasValue(FConstScopedHubRef Hub, THost* Host) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedAggregatorKey THost must derive from UObject.");
		return Hub ? Hub->HasAggregatorValue(Host, Tag) : false;
	}

	bool HasBase(FConstScopedHubRef Hub, THost* Host) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedAggregatorKey THost must derive from UObject.");
		return Hub ? Hub->HasAggregatorBase(Host, Tag) : false;
	}

	int32 GetModifierCount(FConstScopedHubRef Hub, THost* Host) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedAggregatorKey THost must derive from UObject.");
		return Hub ? Hub->GetAggregatorModifierCount(Host, Tag) : 0;
	}

	void GetModifiers(FConstScopedHubRef Hub, THost* Host, TArray<FScopedAggregatorModifierInfo>& OutModifiers) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedAggregatorKey THost must derive from UObject.");
		if (Hub)
		{
			Hub->GetAggregatorModifiers(Host, Tag, OutModifiers);
		}
		else
		{
			OutModifiers.Reset();
		}
	}

	FScopedHubHandle Subscribe(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<void(CallbackArgType)>&& OnValue,
		bool bReplayCurrent = true,
		TFunction<void()>&& OnCleared = nullptr) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedAggregatorKey THost must derive from UObject.");
		if (!Hub || !OnValue)
		{
			return FScopedHubHandle();
		}
		if constexpr (std::is_same_v<TValue, int32>)
		{
			return Hub->SubscribeAggregatorInt32(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (std::is_same_v<TValue, int64>)
		{
			return Hub->SubscribeAggregatorInt64(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (std::is_same_v<TValue, double>)
		{
			return Hub->SubscribeAggregatorDouble(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (std::is_same_v<TValue, float>)
		{
			return Hub->SubscribeAggregatorFloat(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (std::is_same_v<TValue, FGameplayTag>)
		{
			return Hub->SubscribeAggregatorTag(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (ScopedHubInfluenceKeysPrivate::TIsUObjectPointer<TValue>::Value)
		{
			using TargetClass = std::remove_cv_t<std::remove_pointer_t<TValue>>;
			return Hub->SubscribeAggregatorObject(
				Host,
				Tag,
				Owner,
				[Callback = MoveTemp(OnValue)](UObject* RawObj)
				{
					Callback(RawObj ? Cast<TargetClass>(RawObj) : nullptr);
				},
				bReplayCurrent,
				MoveTemp(OnCleared));
		}
		else
		{
			return Hub->SubscribeAggregatorStruct<TValue>(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
	}
};
