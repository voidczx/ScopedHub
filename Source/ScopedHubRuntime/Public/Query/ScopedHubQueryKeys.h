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
	struct TIsScopedQueryScalarOrObject
	{
		static constexpr bool Value = std::is_void_v<T>
			|| std::is_same_v<T, bool>
			|| std::is_same_v<T, int32>
			|| std::is_same_v<T, int64>
			|| std::is_same_v<T, double>
			|| std::is_same_v<T, float>
			|| std::is_same_v<T, FGameplayTag>
			|| std::is_enum_v<T>
			|| TIsUObjectPointer<T>::Value;
	};

	template<typename T>
	struct TScopedQueryRouteKeyTraits
	{
		static constexpr EScopedQueryRouteKeyKind GetRouteKeyKind()
		{
			if constexpr (std::is_same_v<T, int32>)
			{
				return EScopedQueryRouteKeyKind::Int32;
			}
			else if constexpr (std::is_same_v<T, int64>)
			{
				return EScopedQueryRouteKeyKind::Int64;
			}
			else if constexpr (std::is_same_v<T, FGameplayTag>)
			{
				return EScopedQueryRouteKeyKind::GameplayTag;
			}
			else if constexpr (std::is_enum_v<T>)
			{
				return sizeof(T) <= sizeof(int32)
					? EScopedQueryRouteKeyKind::Int32
					: EScopedQueryRouteKeyKind::Int64;
			}
			else
			{
				return EScopedQueryRouteKeyKind::None;
			}
		}

		static constexpr bool IsRoutable = GetRouteKeyKind() != EScopedQueryRouteKeyKind::None;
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
			|| std::is_enum_v<T>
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
			else if constexpr (std::is_enum_v<T>)
			{
				return sizeof(T) <= sizeof(int32)
					? EScopedValueKind::Int32
					: EScopedValueKind::Int64;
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
			if constexpr (!TIsScopedQueryScalarOrObject<T>::Value)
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
			else if constexpr (std::is_enum_v<U>)
			{
				if constexpr (sizeof(U) <= sizeof(int32))
				{
					return FScopedValue::MakeInt32(static_cast<int32>(Value));
				}
				else
				{
					return FScopedValue::MakeInt64(static_cast<int64>(Value));
				}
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
			else if constexpr (std::is_enum_v<U>)
			{
				if constexpr (sizeof(U) <= sizeof(int32))
				{
					if (View.Kind != EScopedValueKind::Int32)
					{
						return false;
					}
					OutValue = static_cast<U>(View.AsInt32());
					return true;
				}
				else
				{
					if (View.Kind != EScopedValueKind::Int64)
					{
						return false;
					}
					OutValue = static_cast<U>(View.AsInt64());
					return true;
				}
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
			else if constexpr (std::is_enum_v<U>)
			{
				if constexpr (sizeof(U) <= sizeof(int32))
				{
					int32 Raw = 0;
					if (!Value.TryGetInt32(Raw))
					{
						return false;
					}
					OutValue = static_cast<U>(Raw);
					return true;
				}
				else
				{
					int64 Raw = 0;
					if (!Value.TryGetInt64(Raw))
					{
						return false;
					}
					OutValue = static_cast<U>(Raw);
					return true;
				}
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
 * Compile-time strongly-typed key for a synchronous single-winner Query / Invoke channel (Query facility).
 * Supports Exclusive (default 1-to-1), Routed (static-keyed narrowest-scope unique dispatch), and
 * FallbackChain (priority-ordered chain with Declined fallthrough and first-Handled short-circuit).
 * Optional THost (defaults to UObject) constrains the Host pointer type at compile time with zero runtime overhead.
 */
template<typename TRequest, typename TResponse, typename THost = UObject>
struct TScopedQueryKey
{
	using RequestType = TRequest;
	using ResponseType = TResponse;
	using HostType = THost;
	using RequestArgType = typename ScopedHubQueryKeysPrivate::TQueryArgType<TRequest>::Type;

	FGameplayTag Tag;
	EScopedQueryDispatchMode DispatchMode = EScopedQueryDispatchMode::Exclusive;
	EScopedQueryRouteKeyKind RouteKeyKind = EScopedQueryRouteKeyKind::None;
	FName RouteKeyField = NAME_None;

	TScopedQueryKey() = default;
	explicit TScopedQueryKey(FGameplayTag InTag)
		: Tag(InTag)
	{
	}

	TScopedQueryKey(
		FGameplayTag InTag,
		EScopedQueryDispatchMode InDispatchMode,
		EScopedQueryRouteKeyKind InRouteKeyKind = EScopedQueryRouteKeyKind::None,
		FName InRouteKeyField = NAME_None)
		: Tag(InTag)
		, DispatchMode(InDispatchMode)
		, RouteKeyKind(InRouteKeyKind)
		, RouteKeyField(InRouteKeyField)
	{
	}

	/** Creates a Routed key whose scalar TRequest (int32 / enum / int64 / FGameplayTag) acts directly as the route key. */
	static TScopedQueryKey MakeRouted(FGameplayTag InTag)
	{
		static_assert(
			ScopedHubQueryKeysPrivate::TScopedQueryRouteKeyTraits<TRequest>::IsRoutable,
			"TScopedQueryKey::MakeRouted requires scalar TRequest of type int32, enum, int64, or FGameplayTag. For USTRUCT requests, use MakeRoutedByField<TField>.");
		return TScopedQueryKey(
			InTag,
			EScopedQueryDispatchMode::Routed,
			ScopedHubQueryKeysPrivate::TScopedQueryRouteKeyTraits<TRequest>::GetRouteKeyKind(),
			NAME_None);
	}

	/** Creates a Routed key extracting route key UPROPERTY InFieldName (of type TField) from USTRUCT TRequest. */
	template<typename TField>
	static TScopedQueryKey MakeRoutedByField(FGameplayTag InTag, FName InFieldName)
	{
		static_assert(
			!ScopedHubQueryKeysPrivate::TIsScopedQueryScalarOrObject<TRequest>::Value,
			"TScopedQueryKey::MakeRoutedByField requires TRequest to be a UScriptStruct.");
		static_assert(
			ScopedHubQueryKeysPrivate::TScopedQueryRouteKeyTraits<TField>::IsRoutable,
			"TScopedQueryKey::MakeRoutedByField<TField> requires TField to be int32, enum, int64, or FGameplayTag.");
		return TScopedQueryKey(
			InTag,
			EScopedQueryDispatchMode::Routed,
			ScopedHubQueryKeysPrivate::TScopedQueryRouteKeyTraits<TField>::GetRouteKeyKind(),
			InFieldName);
	}

	/** Creates an unkeyed FallbackChain key (priority-ordered chain with Declined fallthrough). */
	static TScopedQueryKey MakeFallbackChain(FGameplayTag InTag)
	{
		return TScopedQueryKey(
			InTag,
			EScopedQueryDispatchMode::FallbackChain,
			EScopedQueryRouteKeyKind::None,
			NAME_None);
	}

	/** Creates a FallbackChain key with built-in scalar route pre-filtering on TRequest (int32 / enum / int64 / FGameplayTag). */
	static TScopedQueryKey MakeKeyedFallbackChain(FGameplayTag InTag)
	{
		static_assert(
			ScopedHubQueryKeysPrivate::TScopedQueryRouteKeyTraits<TRequest>::IsRoutable,
			"TScopedQueryKey::MakeKeyedFallbackChain requires scalar TRequest of type int32, enum, int64, or FGameplayTag.");
		return TScopedQueryKey(
			InTag,
			EScopedQueryDispatchMode::FallbackChain,
			ScopedHubQueryKeysPrivate::TScopedQueryRouteKeyTraits<TRequest>::GetRouteKeyKind(),
			NAME_None);
	}

	/** Creates a FallbackChain key extracting route key UPROPERTY InFieldName (of type TField) from USTRUCT TRequest. */
	template<typename TField>
	static TScopedQueryKey MakeKeyedFallbackChainByField(FGameplayTag InTag, FName InFieldName)
	{
		static_assert(
			!ScopedHubQueryKeysPrivate::TIsScopedQueryScalarOrObject<TRequest>::Value,
			"TScopedQueryKey::MakeKeyedFallbackChainByField requires TRequest to be a UScriptStruct.");
		static_assert(
			ScopedHubQueryKeysPrivate::TScopedQueryRouteKeyTraits<TField>::IsRoutable,
			"TScopedQueryKey::MakeKeyedFallbackChainByField<TField> requires TField to be int32, enum, int64, or FGameplayTag.");
		return TScopedQueryKey(
			InTag,
			EScopedQueryDispatchMode::FallbackChain,
			ScopedHubQueryKeysPrivate::TScopedQueryRouteKeyTraits<TField>::GetRouteKeyKind(),
			InFieldName);
	}

	bool IsValid() const { return Tag.IsValid(); }

	FScopedQuerySchema GetSchema() const
	{
		FScopedQuerySchema Schema;
		Schema.RequestKind = ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<TRequest>::GetKind();
		Schema.RequestStructType = ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<TRequest>::GetStructType();
		Schema.ResponseKind = ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<TResponse>::GetKind();
		Schema.ResponseStructType = ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<TResponse>::GetStructType();
		Schema.DispatchMode = DispatchMode;
		Schema.RouteKeyKind = RouteKeyKind;
		Schema.RouteKeyField = RouteKeyField;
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

	/** Diagnostic live handler count lookup (intended for tests & tooling). */
	int32 GetHandlerCount(FConstScopedHubRef Hub, THost* Host) const
	{
		static_assert(std::is_base_of_v<UObject, THost>, "TScopedQueryKey THost must derive from UObject.");
		return Hub ? Hub->GetQueryHandlerCount(Host, Tag) : 0;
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
		return RegisterHandler(Hub, Host, Owner, FScopedQueryRouteMatcher(), MoveTemp(Handler), Reason);
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<std::is_void_v<R> && std::is_void_v<V>, int> = 0>
	FScopedHubHandle RegisterHandler(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		const FScopedQueryRouteMatcher& RouteMatcher,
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
			RouteMatcher,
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
		return Hub->ExecuteQueryRaw(Host, Tag, GetSchema(), FScopedValue(), DummyOut);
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
		return RegisterHandler(Hub, Host, Owner, FScopedQueryRouteMatcher(), MoveTemp(Handler), Reason);
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<std::is_void_v<R> && !std::is_void_v<V>, int> = 0>
	FScopedHubHandle RegisterHandler(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		const FScopedQueryRouteMatcher& RouteMatcher,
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
			RouteMatcher,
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
			GetSchema(),
			FScopedValue(),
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
		return RegisterHandler(Hub, Host, Owner, FScopedQueryRouteMatcher(), MoveTemp(Handler), Reason);
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<!std::is_void_v<R> && std::is_void_v<V>, int> = 0>
	FScopedHubHandle RegisterHandler(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		const FScopedQueryRouteMatcher& RouteMatcher,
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
			RouteMatcher,
			[Callback = MoveTemp(Handler)](const FScopedValueView& View, FScopedValue& OutValue) -> bool
			{
				OutValue.Reset();
				if constexpr (!ScopedHubQueryKeysPrivate::TIsScopedQueryScalarOrObject<R>::Value)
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
			GetSchema(),
			ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<R>::Pack(Request),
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
		return RegisterHandler(Hub, Host, Owner, FScopedQueryRouteMatcher(), MoveTemp(Handler), Reason);
	}

	template<typename R = TRequest, typename V = TResponse, std::enable_if_t<!std::is_void_v<R> && !std::is_void_v<V>, int> = 0>
	FScopedHubHandle RegisterHandler(
		FScopedHubRef Hub,
		THost* Host,
		UObject* Owner,
		const FScopedQueryRouteMatcher& RouteMatcher,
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
			RouteMatcher,
			[Callback = MoveTemp(Handler)](const FScopedValueView& View, FScopedValue& OutValue) -> bool
			{
				V TypedOut{};
				bool bHandled = false;
				if constexpr (!ScopedHubQueryKeysPrivate::TIsScopedQueryScalarOrObject<R>::Value)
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
			GetSchema(),
			ScopedHubQueryKeysPrivate::TScopedQueryTypeTraits<R>::Pack(Request),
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
