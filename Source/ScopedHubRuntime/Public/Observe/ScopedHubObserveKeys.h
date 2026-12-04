// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "ScopedHubDomain.h"
#include "ScopedHubGameInstanceSubsystem.h"
#include "ScopedHubSubsystem.h"
#include "ScopedHubTypes.h"
#include <type_traits>

namespace ScopedHubObserveKeysPrivate
{
	template<typename T>
	struct TIsUObjectPointer
	{
		static constexpr bool Value = std::is_pointer_v<T>
			&& std::is_base_of_v<UObject, std::remove_cv_t<std::remove_pointer_t<T>>>;
	};

	template<typename T>
	struct TScopedValueTraits
	{
		static FScopedChannelSchema MakeSchema(EScopedChannelCategory Category)
		{
			FScopedChannelSchema Schema;
			Schema.Category = Category;
			if constexpr (std::is_same_v<T, void>)
			{
				Schema.ValueKind = EScopedValueKind::Empty;
			}
			else if constexpr (std::is_same_v<T, bool>)
			{
				Schema.ValueKind = EScopedValueKind::Bool;
			}
			else if constexpr (std::is_same_v<T, int32>)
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
 * Compile-time strongly-typed key for a sticky State channel (Observe facility).
 * Optional THost (defaults to UObject) constrains the Host pointer type at compile time with zero runtime overhead.
 * Thin zero-overhead inline wrapper around UScopedHubSubsystem State APIs.
 */
template<typename TValue, typename THost = UObject>
struct TScopedStateKey
{
	static_assert(!std::is_same_v<TValue, void>, "TScopedStateKey cannot use void; use TScopedSignalKey<void> for payloadless signals.");

	using ValueType = TValue;
	using HostType = THost;
	using CallbackArgType = std::conditional_t<
		std::is_same_v<TValue, bool>
		|| std::is_same_v<TValue, int32>
		|| std::is_same_v<TValue, int64>
		|| std::is_same_v<TValue, double>
		|| std::is_same_v<TValue, float>
		|| std::is_same_v<TValue, FGameplayTag>
		|| ScopedHubObserveKeysPrivate::TIsUObjectPointer<TValue>::Value,
		TValue,
		const TValue&>;

	FGameplayTag Tag;

	TScopedStateKey() = default;
	explicit TScopedStateKey(FGameplayTag InTag)
		: Tag(InTag)
	{
	}

	bool IsValid() const { return Tag.IsValid(); }

	FScopedChannelSchema GetSchema() const
	{
		return ScopedHubObserveKeysPrivate::TScopedValueTraits<TValue>::MakeSchema(EScopedChannelCategory::State);
	}

	bool RegisterSchema(FScopedHubRef Hub) const
	{
		return Hub ? Hub->RegisterChannelSchema(Tag, GetSchema()) : false;
	}

	bool Set(FScopedHubRef Hub, THost* Host, CallbackArgType Value, UObject* Owner = nullptr) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedStateKey THost must derive from UObject.");
		if (!Hub)
		{
			return false;
		}
		if constexpr (std::is_same_v<TValue, bool>)
		{
			return Hub->SetStateBool(Host, Tag, Value, Owner);
		}
		else if constexpr (std::is_same_v<TValue, int32>)
		{
			return Hub->SetStateInt32(Host, Tag, Value, Owner);
		}
		else if constexpr (std::is_same_v<TValue, int64>)
		{
			return Hub->SetStateInt64(Host, Tag, Value, Owner);
		}
		else if constexpr (std::is_same_v<TValue, double>)
		{
			return Hub->SetStateDouble(Host, Tag, Value, Owner);
		}
		else if constexpr (std::is_same_v<TValue, float>)
		{
			return Hub->SetStateFloat(Host, Tag, Value, Owner);
		}
		else if constexpr (std::is_same_v<TValue, FGameplayTag>)
		{
			return Hub->SetStateTag(Host, Tag, Value, Owner);
		}
		else if constexpr (ScopedHubObserveKeysPrivate::TIsUObjectPointer<TValue>::Value)
		{
			return Hub->SetStateObject(Host, Tag, const_cast<UObject*>(static_cast<const UObject*>(Value)), Owner);
		}
		else
		{
			return Hub->SetStateStruct<TValue>(Host, Tag, Value, Owner);
		}
	}

	bool TryGet(FConstScopedHubRef Hub, THost* Host, TValue& OutValue) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedStateKey THost must derive from UObject.");
		if (!Hub)
		{
			return false;
		}
		if constexpr (std::is_same_v<TValue, bool>)
		{
			return Hub->TryGetStateBool(Host, Tag, OutValue);
		}
		else if constexpr (std::is_same_v<TValue, int32>)
		{
			return Hub->TryGetStateInt32(Host, Tag, OutValue);
		}
		else if constexpr (std::is_same_v<TValue, int64>)
		{
			return Hub->TryGetStateInt64(Host, Tag, OutValue);
		}
		else if constexpr (std::is_same_v<TValue, double>)
		{
			return Hub->TryGetStateDouble(Host, Tag, OutValue);
		}
		else if constexpr (std::is_same_v<TValue, float>)
		{
			return Hub->TryGetStateFloat(Host, Tag, OutValue);
		}
		else if constexpr (std::is_same_v<TValue, FGameplayTag>)
		{
			return Hub->TryGetStateTag(Host, Tag, OutValue);
		}
		else if constexpr (ScopedHubObserveKeysPrivate::TIsUObjectPointer<TValue>::Value)
		{
			using PointeeType = std::remove_pointer_t<TValue>;
			UObject* RawObj = nullptr;
			if (!Hub->TryGetStateObject(Host, Tag, RawObj))
			{
				return false;
			}
			OutValue = Cast<PointeeType>(RawObj);
			return true;
		}
		else
		{
			return Hub->TryGetStateStruct<TValue>(Host, Tag, OutValue);
		}
	}

	bool Has(FConstScopedHubRef Hub, THost* Host) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedStateKey THost must derive from UObject.");
		return Hub ? Hub->HasState(Host, Tag) : false;
	}

	bool Clear(FScopedHubRef Hub, THost* Host, UObject* Owner = nullptr) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedStateKey THost must derive from UObject.");
		return Hub ? Hub->ClearState(Host, Tag, Owner) : false;
	}

	FScopedHubHandle Subscribe(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<void(CallbackArgType)>&& OnValue,
		bool bReplayCurrent = true,
		TFunction<void()>&& OnCleared = nullptr) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedStateKey THost must derive from UObject.");
		if (!Hub)
		{
			return FScopedHubHandle();
		}
		if constexpr (std::is_same_v<TValue, bool>)
		{
			return Hub->SubscribeStateBool(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (std::is_same_v<TValue, int32>)
		{
			return Hub->SubscribeStateInt32(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (std::is_same_v<TValue, int64>)
		{
			return Hub->SubscribeStateInt64(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (std::is_same_v<TValue, double>)
		{
			return Hub->SubscribeStateDouble(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (std::is_same_v<TValue, float>)
		{
			return Hub->SubscribeStateFloat(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (std::is_same_v<TValue, FGameplayTag>)
		{
			return Hub->SubscribeStateTag(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
		else if constexpr (ScopedHubObserveKeysPrivate::TIsUObjectPointer<TValue>::Value)
		{
			if (!OnValue)
			{
				return FScopedHubHandle();
			}
			using PointeeType = std::remove_pointer_t<TValue>;
			return Hub->SubscribeStateObject(
				Host,
				Tag,
				Owner,
				[Callback = MoveTemp(OnValue)](UObject* RawObj)
				{
					Callback(Cast<PointeeType>(RawObj));
				},
				bReplayCurrent,
				MoveTemp(OnCleared));
		}
		else
		{
			return Hub->SubscribeStateStruct<TValue>(Host, Tag, Owner, MoveTemp(OnValue), bReplayCurrent, MoveTemp(OnCleared));
		}
	}
};

/**
 * Compile-time strongly-typed key for a transient Signal channel (Observe facility).
 * Defaults to void (payloadless signal). Optional THost (defaults to UObject) constrains the Host pointer type at compile time.
 */
template<typename TPayload = void, typename THost = UObject>
struct TScopedSignalKey
{
	using PayloadType = TPayload;
	using HostType = THost;
	using CallbackArgType = std::conditional_t<
		std::is_same_v<TPayload, bool>
		|| std::is_same_v<TPayload, int32>
		|| std::is_same_v<TPayload, int64>
		|| std::is_same_v<TPayload, double>
		|| std::is_same_v<TPayload, float>
		|| std::is_same_v<TPayload, FGameplayTag>
		|| ScopedHubObserveKeysPrivate::TIsUObjectPointer<TPayload>::Value,
		TPayload,
		const TPayload&>;

	FGameplayTag Tag;

	TScopedSignalKey() = default;
	explicit TScopedSignalKey(FGameplayTag InTag)
		: Tag(InTag)
	{
	}

	bool IsValid() const { return Tag.IsValid(); }

	FScopedChannelSchema GetSchema() const
	{
		return ScopedHubObserveKeysPrivate::TScopedValueTraits<TPayload>::MakeSchema(EScopedChannelCategory::Signal);
	}

	bool RegisterSchema(FScopedHubRef Hub) const
	{
		return Hub ? Hub->RegisterChannelSchema(Tag, GetSchema()) : false;
	}

	bool Emit(FScopedHubRef Hub, THost* Host, CallbackArgType Payload) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedSignalKey THost must derive from UObject.");
		if (!Hub)
		{
			return false;
		}
		if constexpr (std::is_same_v<TPayload, bool>)
		{
			return Hub->EmitSignalBool(Host, Tag, Payload);
		}
		else if constexpr (std::is_same_v<TPayload, int32>)
		{
			return Hub->EmitSignalInt32(Host, Tag, Payload);
		}
		else if constexpr (std::is_same_v<TPayload, int64>)
		{
			return Hub->EmitSignalInt64(Host, Tag, Payload);
		}
		else if constexpr (std::is_same_v<TPayload, double>)
		{
			return Hub->EmitSignalDouble(Host, Tag, Payload);
		}
		else if constexpr (std::is_same_v<TPayload, float>)
		{
			return Hub->EmitSignalFloat(Host, Tag, Payload);
		}
		else if constexpr (std::is_same_v<TPayload, FGameplayTag>)
		{
			return Hub->EmitSignalTag(Host, Tag, Payload);
		}
		else if constexpr (ScopedHubObserveKeysPrivate::TIsUObjectPointer<TPayload>::Value)
		{
			return Hub->EmitSignalObject(Host, Tag, const_cast<UObject*>(static_cast<const UObject*>(Payload)));
		}
		else
		{
			return Hub->EmitSignalStruct<TPayload>(Host, Tag, Payload);
		}
	}

	FScopedHubHandle Subscribe(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<void(CallbackArgType)>&& OnSignal,
		bool bOnce = false) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedSignalKey THost must derive from UObject.");
		if (!Hub)
		{
			return FScopedHubHandle();
		}
		if constexpr (std::is_same_v<TPayload, bool>)
		{
			return Hub->SubscribeSignalBool(Host, Tag, Owner, MoveTemp(OnSignal), bOnce);
		}
		else if constexpr (std::is_same_v<TPayload, int32>)
		{
			return Hub->SubscribeSignalInt32(Host, Tag, Owner, MoveTemp(OnSignal), bOnce);
		}
		else if constexpr (std::is_same_v<TPayload, int64>)
		{
			return Hub->SubscribeSignalInt64(Host, Tag, Owner, MoveTemp(OnSignal), bOnce);
		}
		else if constexpr (std::is_same_v<TPayload, double>)
		{
			return Hub->SubscribeSignalDouble(Host, Tag, Owner, MoveTemp(OnSignal), bOnce);
		}
		else if constexpr (std::is_same_v<TPayload, float>)
		{
			return Hub->SubscribeSignalFloat(Host, Tag, Owner, MoveTemp(OnSignal), bOnce);
		}
		else if constexpr (std::is_same_v<TPayload, FGameplayTag>)
		{
			return Hub->SubscribeSignalTag(Host, Tag, Owner, MoveTemp(OnSignal), bOnce);
		}
		else if constexpr (ScopedHubObserveKeysPrivate::TIsUObjectPointer<TPayload>::Value)
		{
			if (!OnSignal)
			{
				return FScopedHubHandle();
			}
			using PointeeType = std::remove_pointer_t<TPayload>;
			return Hub->SubscribeSignalObject(
				Host,
				Tag,
				Owner,
				[Callback = MoveTemp(OnSignal)](UObject* RawObj)
				{
					Callback(Cast<PointeeType>(RawObj));
				},
				bOnce);
		}
		else
		{
			return Hub->SubscribeSignalStruct<TPayload>(Host, Tag, Owner, MoveTemp(OnSignal), bOnce);
		}
	}

	FScopedHubHandle SubscribeOnce(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<void(CallbackArgType)>&& OnSignal) const
	{
		return Subscribe(Hub, Host, Owner, MoveTemp(OnSignal), /* bOnce = */ true);
	}
};

/** Specialization for payloadless (void) transient signals. */
template<typename THost>
struct TScopedSignalKey<void, THost>
{
	using PayloadType = void;
	using HostType = THost;

	FGameplayTag Tag;

	TScopedSignalKey() = default;
	explicit TScopedSignalKey(FGameplayTag InTag)
		: Tag(InTag)
	{
	}

	bool IsValid() const { return Tag.IsValid(); }

	FScopedChannelSchema GetSchema() const
	{
		return ScopedHubObserveKeysPrivate::TScopedValueTraits<void>::MakeSchema(EScopedChannelCategory::Signal);
	}

	bool RegisterSchema(FScopedHubRef Hub) const
	{
		return Hub ? Hub->RegisterChannelSchema(Tag, GetSchema()) : false;
	}

	bool Emit(FScopedHubRef Hub, THost* Host) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedSignalKey THost must derive from UObject.");
		return Hub ? Hub->EmitSignal(Host, Tag) : false;
	}

	FScopedHubHandle Subscribe(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<void()>&& OnSignal,
		bool bOnce = false) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedSignalKey THost must derive from UObject.");
		return Hub ? Hub->SubscribeSignal(Host, Tag, Owner, MoveTemp(OnSignal), bOnce) : FScopedHubHandle();
	}

	FScopedHubHandle SubscribeOnce(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<void()>&& OnSignal) const
	{
		return Subscribe(Hub, Host, Owner, MoveTemp(OnSignal), /* bOnce = */ true);
	}
};
