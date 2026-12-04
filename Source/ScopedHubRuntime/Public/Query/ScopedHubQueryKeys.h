// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Query/ScopedHubQueryTypes.h"
#include "ScopedHubDomain.h"
#include "ScopedHubGameInstanceSubsystem.h"
#include "ScopedHubSubsystem.h"
#include "ScopedHubTypes.h"
#include <type_traits>

namespace ScopedHubQueryKeysPrivate
{
	template<typename T>
	struct TNonDeduced
	{
		using Type = T;
	};

	template<typename T>
	struct TIsUObjectPointer
	{
		static constexpr bool Value = std::is_pointer_v<T>
			&& std::is_base_of_v<UObject, std::remove_cv_t<std::remove_pointer_t<T>>>;
	};

	template<typename T>
	struct TQueryArgType
	{
		using Type = std::conditional_t<
			std::is_same_v<T, bool>
			|| std::is_same_v<T, int32>
			|| std::is_same_v<T, int64>
			|| std::is_same_v<T, double>
			|| std::is_same_v<T, float>
			|| std::is_same_v<T, FGameplayTag>
			|| TIsUObjectPointer<T>::Value,
			T,
			const T&>;
	};

	template<>
	struct TQueryArgType<void>
	{
		using Type = void;
	};

	template<typename T>
	struct TScopedQueryTypeTraits
	{
		static EScopedValueKind GetKind()
		{
			if constexpr (std::is_void_v<T>)
			{
				return EScopedValueKind::Empty;
			}
			else if constexpr (std::is_same_v<T, bool>)
			{
				return EScopedValueKind::Bool;
			}
			else if constexpr (std::is_same_v<T, int32>)
			{
				return EScopedValueKind::Int32;
			}
			else if constexpr (std::is_same_v<T, int64>)
			{
				return EScopedValueKind::Int64;
			}
			else if constexpr (std::is_same_v<T, double> || std::is_same_v<T, float>)
			{
				return EScopedValueKind::Double;
			}
			else if constexpr (std::is_same_v<T, FGameplayTag>)
			{
				return EScopedValueKind::GameplayTag;
			}
			else if constexpr (TIsUObjectPointer<T>::Value)
			{
				return EScopedValueKind::WeakObject;
			}
			else
			{
				return EScopedValueKind::InstancedStruct;
			}
		}

		static const UScriptStruct* GetStructType()
		{
			if constexpr (!std::is_void_v<T>
				&& !std::is_same_v<T, bool>
				&& !std::is_same_v<T, int32>
				&& !std::is_same_v<T, int64>
				&& !std::is_same_v<T, double>
				&& !std::is_same_v<T, float>
				&& !std::is_same_v<T, FGameplayTag>
				&& !TIsUObjectPointer<T>::Value)
			{
				return TBaseStructure<T>::Get();
			}
			else
			{
				return nullptr;
			}
		}

		template<typename U = T, std::enable_if_t<!std::is_void_v<U>, int> = 0>
		static FScopedValue Pack(typename TQueryArgType<U>::Type Value)
		{
			if constexpr (std::is_same_v<U, bool>)
			{
				return FScopedValue::MakeBool(Value);
			}
			else if constexpr (std::is_same_v<U, int32>)
			{
				return FScopedValue::MakeInt32(Value);
			}
			else if constexpr (std::is_same_v<U, int64>)
			{
				return FScopedValue::MakeInt64(Value);
			}
			else if constexpr (std::is_same_v<U, double>)
			{
				return FScopedValue::MakeDouble(Value);
			}
			else if constexpr (std::is_same_v<U, float>)
			{
				return FScopedValue::MakeFloat(Value);
			}
			else if constexpr (std::is_same_v<U, FGameplayTag>)
			{
				return FScopedValue::MakeTag(Value);
			}
			else if constexpr (TIsUObjectPointer<U>::Value)
			{
				return FScopedValue::MakeObject(const_cast<UObject*>(static_cast<const UObject*>(Value)));
			}
			else
			{
				return FScopedValue::MakeStruct<U>(Value);
			}
		}

		template<typename U = T, std::enable_if_t<!std::is_void_v<U>, int> = 0>
		static bool UnpackFromView(const FScopedValueView& View, U& OutValue)
		{
			if constexpr (std::is_same_v<U, bool>)
			{
				if (View.Kind != EScopedValueKind::Bool)
				{
					return false;
				}
				OutValue = View.AsBool();
				return true;
			}
			else if constexpr (std::is_same_v<U, int32>)
			{
				if (View.Kind != EScopedValueKind::Int32)
				{
					return false;
				}
				OutValue = View.AsInt32();
				return true;
			}
			else if constexpr (std::is_same_v<U, int64>)
			{
				if (View.Kind != EScopedValueKind::Int64)
				{
					return false;
				}
				OutValue = View.AsInt64();
				return true;
			}
			else if constexpr (std::is_same_v<U, double>)
			{
				if (View.Kind != EScopedValueKind::Double)
				{
					return false;
				}
				OutValue = View.AsDouble();
				return true;
			}
			else if constexpr (std::is_same_v<U, float>)
			{
				if (View.Kind != EScopedValueKind::Double)
				{
					return false;
				}
				OutValue = View.AsFloat();
				return true;
			}
			else if constexpr (std::is_same_v<U, FGameplayTag>)
			{
				if (View.Kind != EScopedValueKind::GameplayTag)
				{
					return false;
				}
				OutValue = View.AsTag();
				return true;
			}
			else if constexpr (TIsUObjectPointer<U>::Value)
			{
				if (View.Kind != EScopedValueKind::WeakObject)
				{
					return false;
				}
				UObject* RawObj = View.AsObject();
				using TargetClass = std::remove_cv_t<std::remove_pointer_t<U>>;
				OutValue = RawObj ? Cast<TargetClass>(RawObj) : nullptr;
				return true;
			}
			else
			{
				if (View.Kind != EScopedValueKind::InstancedStruct || View.GetStructType() != TBaseStructure<U>::Get())
				{
					return false;
				}
				if (const U* Ptr = static_cast<const U*>(View.GetStructMemory()))
				{
					OutValue = *Ptr;
					return true;
				}
				return false;
			}
		}

		template<typename U = T, std::enable_if_t<!std::is_void_v<U>, int> = 0>
		static bool UnpackFromValue(const FScopedValue& Value, U& OutValue)
		{
			if constexpr (std::is_same_v<U, bool>)
			{
				return Value.TryGetBool(OutValue);
			}
			else if constexpr (std::is_same_v<U, int32>)
			{
				return Value.TryGetInt32(OutValue);
			}
			else if constexpr (std::is_same_v<U, int64>)
			{
				return Value.TryGetInt64(OutValue);
			}
			else if constexpr (std::is_same_v<U, double>)
			{
				return Value.TryGetDouble(OutValue);
			}
			else if constexpr (std::is_same_v<U, float>)
			{
				return Value.TryGetFloat(OutValue);
			}
			else if constexpr (std::is_same_v<U, FGameplayTag>)
			{
				return Value.TryGetTag(OutValue);
			}
			else if constexpr (TIsUObjectPointer<U>::Value)
			{
				UObject* RawObj = nullptr;
				if (!Value.TryGetObject(RawObj))
				{
					return false;
				}
				using TargetClass = std::remove_cv_t<std::remove_pointer_t<U>>;
				OutValue = RawObj ? Cast<TargetClass>(RawObj) : nullptr;
				return true;
			}
			else
			{
				return Value.CopyStructTo(TBaseStructure<U>::Get(), &OutValue);
			}
		}
	};
}

/**
 * Compile-time strongly-typed key for a synchronous 1-to-1 Query / Invoke channel (Query facility).
 * Pure Tag + (TRequest -> TResponse) contract carrying zero business defaults.
 * Optional THost (defaults to UObject) constrains the Host pointer type at compile time with zero runtime overhead.
 *
 * Supported combinations:
 * - TScopedQueryKey<void, TResponse, THost>: parameterless Query returning TResponse
 * - TScopedQueryKey<TRequest, TResponse, THost>: parameterized Query returning TResponse
 * - TScopedQueryKey<void, void, THost>: parameterless synchronous Invoke (Handled / Declined / NoHandler)
 * - TScopedQueryKey<TRequest, void, THost>: parameterized synchronous Invoke (Handled / Declined / NoHandler)
 */
template<typename TRequest, typename TResponse, typename THost = UObject>
struct TScopedQueryKey
{
	using RequestType = TRequest;
	using ResponseType = TResponse;
	using HostType = THost;
	using RequestArgType = typename ScopedHubQueryKeysPrivate::TQueryArgType<TRequest>::Type;

	FGameplayTag Tag;

	TScopedQueryKey() = default;
	explicit TScopedQueryKey(FGameplayTag InTag)
		: Tag(InTag)
	{
	}

	bool IsValid() const { return Tag.IsValid(); }

	FScopedQuerySchema GetSchema() const
	{
		FScopedQuerySchema Schema;
		Schema.RequestKind = ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<TRequest>::GetKind();
		Schema.RequestStructType = ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<TRequest>::GetStructType();
		Schema.ResponseKind = ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<TResponse>::GetKind();
		Schema.ResponseStructType = ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<TResponse>::GetStructType();
		return Schema;
	}

	bool RegisterSchema(FScopedHubRef Hub) const
	{
		return Hub ? Hub->RegisterQuerySchema(Tag, GetSchema()) : false;
	}

	/** Diagnostic metadata lookup (intended for tests & tooling). */
	bool TryGetHandlerInfo(FConstScopedHubRef Hub, THost* Host, FScopedQueryHandlerInfo& OutInfo) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedQueryKey THost must derive from UObject.");
		return Hub ? Hub->TryGetQueryHandlerInfo(Host, Tag, OutInfo) : false;
	}

	// ---- Case 1: void -> void (Parameterless Invoke) ----

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<std::is_void_v<R> && std::is_void_v<V>, int> = 0>
	FScopedHubHandle RegisterHandler(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<bool()>&& Handler,
		FName Reason = NAME_None) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedQueryKey THost must derive from UObject.");
		if (!Hub || !Handler)
		{
			return FScopedHubHandle();
		}
		return Hub->RegisterQueryHandlerRaw(
			Host,
			Tag,
			GetSchema(),
			Owner,
			[Callback = MoveTemp(Handler)](const FScopedValueView&, FScopedValue& OutValue) -> bool
			{
				OutValue.Reset();
				return Callback();
			},
			Reason);
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<std::is_void_v<R> && std::is_void_v<V>, int> = 0>
	EScopedQueryStatus Execute(FScopedHubRef Hub, THost* Host) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedQueryKey THost must derive from UObject.");
		if (!Hub)
		{
			return EScopedQueryStatus::Invalid;
		}
		FScopedValue DummyOut;
		return Hub->ExecuteQueryRaw(Host, Tag, FScopedValue(), EScopedValueKind::Empty, nullptr, DummyOut);
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<std::is_void_v<R> && std::is_void_v<V>, int> = 0>
	bool TryQuery(FScopedHubRef Hub, THost* Host) const
	{
		return Execute(Hub, Host) == EScopedQueryStatus::Handled;
	}

	// ---- Case 2: void -> TResponse (Parameterless Query) ----

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<std::is_void_v<R> && !std::is_void_v<V>, int> = 0>
	FScopedHubHandle RegisterHandler(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<bool(typename ScopedHubQueryKeysPrivate::TNonDeduced<V>::Type&)>&& Handler,
		FName Reason = NAME_None) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedQueryKey THost must derive from UObject.");
		if (!Hub || !Handler)
		{
			return FScopedHubHandle();
		}
		return Hub->RegisterQueryHandlerRaw(
			Host,
			Tag,
			GetSchema(),
			Owner,
			[Callback = MoveTemp(Handler)](const FScopedValueView&, FScopedValue& OutValue) -> bool
			{
				V TypedOut{};
				if (!Callback(TypedOut))
				{
					return false;
				}
				OutValue = ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<V>::Pack(TypedOut);
				return true;
			},
			Reason);
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<std::is_void_v<R> && !std::is_void_v<V>, int> = 0>
	EScopedQueryStatus Execute(
		FScopedHubRef Hub,
		THost* Host,
		typename ScopedHubQueryKeysPrivate::TNonDeduced<V>::Type& OutResponse) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedQueryKey THost must derive from UObject.");
		if (!Hub)
		{
			return EScopedQueryStatus::Invalid;
		}
		FScopedValue RawOut;
		const EScopedQueryStatus Status = Hub->ExecuteQueryRaw(
			Host,
			Tag,
			FScopedValue(),
			ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<V>::GetKind(),
			ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<V>::GetStructType(),
			RawOut);
		if (Status == EScopedQueryStatus::Handled)
		{
			if (!ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<V>::UnpackFromValue(RawOut, OutResponse))
			{
				return EScopedQueryStatus::Invalid;
			}
		}
		return Status;
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<std::is_void_v<R> && !std::is_void_v<V>, int> = 0>
	bool TryQuery(
		FScopedHubRef Hub,
		THost* Host,
		typename ScopedHubQueryKeysPrivate::TNonDeduced<V>::Type& OutResponse) const
	{
		return Execute(Hub, Host, OutResponse) == EScopedQueryStatus::Handled;
	}

	// ---- Case 3: TRequest -> void (Parameterized Invoke) ----

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<!std::is_void_v<R> && std::is_void_v<V>, int> = 0>
	FScopedHubHandle RegisterHandler(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<bool(typename ScopedHubQueryKeysPrivate::TQueryArgType<R>::Type)>&& Handler,
		FName Reason = NAME_None) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedQueryKey THost must derive from UObject.");
		if (!Hub || !Handler)
		{
			return FScopedHubHandle();
		}
		return Hub->RegisterQueryHandlerRaw(
			Host,
			Tag,
			GetSchema(),
			Owner,
			[Callback = MoveTemp(Handler)](const FScopedValueView& View, FScopedValue& OutValue) -> bool
			{
				OutValue.Reset();
				if constexpr (!std::is_same_v<R, bool>
					&& !std::is_same_v<R, int32>
					&& !std::is_same_v<R, int64>
					&& !std::is_same_v<R, double>
					&& !std::is_same_v<R, float>
					&& !std::is_same_v<R, FGameplayTag>
					&& !ScopedHubQueryKeysPrivate::TIsUObjectPointer<R>::Value)
				{
					if (View.Kind != EScopedValueKind::InstancedStruct || View.GetStructType() != TBaseStructure<R>::Get())
					{
						return false;
					}
					const R* Ptr = static_cast<const R*>(View.GetStructMemory());
					return Ptr ? Callback(*Ptr) : false;
				}
				else
				{
					R TypedReq{};
					if (!ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<R>::UnpackFromView(View, TypedReq))
					{
						return false;
					}
					return Callback(TypedReq);
				}
			},
			Reason);
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<!std::is_void_v<R> && std::is_void_v<V>, int> = 0>
	EScopedQueryStatus Execute(
		FScopedHubRef Hub,
		THost* Host,
		typename ScopedHubQueryKeysPrivate::TQueryArgType<R>::Type Request) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedQueryKey THost must derive from UObject.");
		if (!Hub)
		{
			return EScopedQueryStatus::Invalid;
		}
		FScopedValue DummyOut;
		return Hub->ExecuteQueryRaw(
			Host,
			Tag,
			ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<R>::Pack(Request),
			EScopedValueKind::Empty,
			nullptr,
			DummyOut);
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<!std::is_void_v<R> && std::is_void_v<V>, int> = 0>
	bool TryQuery(
		FScopedHubRef Hub,
		THost* Host,
		typename ScopedHubQueryKeysPrivate::TQueryArgType<R>::Type Request) const
	{
		return Execute(Hub, Host, Request) == EScopedQueryStatus::Handled;
	}

	// ---- Case 4: TRequest -> TResponse (Parameterized Query) ----

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<!std::is_void_v<R> && !std::is_void_v<V>, int> = 0>
	FScopedHubHandle RegisterHandler(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		TFunction<bool(typename ScopedHubQueryKeysPrivate::TQueryArgType<R>::Type, typename ScopedHubQueryKeysPrivate::TNonDeduced<V>::Type&)>&& Handler,
		FName Reason = NAME_None) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedQueryKey THost must derive from UObject.");
		if (!Hub || !Handler)
		{
			return FScopedHubHandle();
		}
		return Hub->RegisterQueryHandlerRaw(
			Host,
			Tag,
			GetSchema(),
			Owner,
			[Callback = MoveTemp(Handler)](const FScopedValueView& View, FScopedValue& OutValue) -> bool
			{
				V TypedOut{};
				bool bHandled = false;
				if constexpr (!std::is_same_v<R, bool>
					&& !std::is_same_v<R, int32>
					&& !std::is_same_v<R, int64>
					&& !std::is_same_v<R, double>
					&& !std::is_same_v<R, float>
					&& !std::is_same_v<R, FGameplayTag>
					&& !ScopedHubQueryKeysPrivate::TIsUObjectPointer<R>::Value)
				{
					if (View.Kind != EScopedValueKind::InstancedStruct || View.GetStructType() != TBaseStructure<R>::Get())
					{
						return false;
					}
					const R* Ptr = static_cast<const R*>(View.GetStructMemory());
					if (!Ptr)
					{
						return false;
					}
					bHandled = Callback(*Ptr, TypedOut);
				}
				else
				{
					R TypedReq{};
					if (!ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<R>::UnpackFromView(View, TypedReq))
					{
						return false;
					}
					bHandled = Callback(TypedReq, TypedOut);
				}

				if (!bHandled)
				{
					return false;
				}
				OutValue = ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<V>::Pack(TypedOut);
				return true;
			},
			Reason);
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<!std::is_void_v<R> && !std::is_void_v<V>, int> = 0>
	EScopedQueryStatus Execute(
		FScopedHubRef Hub,
		THost* Host,
		typename ScopedHubQueryKeysPrivate::TQueryArgType<R>::Type Request,
		typename ScopedHubQueryKeysPrivate::TNonDeduced<V>::Type& OutResponse) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedQueryKey THost must derive from UObject.");
		if (!Hub)
		{
			return EScopedQueryStatus::Invalid;
		}
		FScopedValue RawOut;
		const EScopedQueryStatus Status = Hub->ExecuteQueryRaw(
			Host,
			Tag,
			ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<R>::Pack(Request),
			ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<V>::GetKind(),
			ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<V>::GetStructType(),
			RawOut);
		if (Status == EScopedQueryStatus::Handled)
		{
			if (!ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<V>::UnpackFromValue(RawOut, OutResponse))
			{
				return EScopedQueryStatus::Invalid;
			}
		}
		return Status;
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<!std::is_void_v<R> && !std::is_void_v<V>, int> = 0>
	bool TryQuery(
		FScopedHubRef Hub,
		THost* Host,
		typename ScopedHubQueryKeysPrivate::TQueryArgType<R>::Type Request,
		typename ScopedHubQueryKeysPrivate::TNonDeduced<V>::Type& OutResponse) const
	{
		return Execute(Hub, Host, Request, OutResponse) == EScopedQueryStatus::Handled;
	}
};
