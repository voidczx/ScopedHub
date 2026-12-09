// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "ScopedHubTypes.h"
#include "ScopedHubValue.h"
#include <type_traits>
#include "ScopedHubQueryTypes.generated.h"

/**
 * Execution outcome of a synchronous Query / Invoke call on (Host, Channel).
 */
UENUM(BlueprintType)
enum class EScopedQueryStatus : uint8
{
	/** Mounted handler accepted and completed the request (OutResponse populated when ResponseKind != Empty). */
	Handled = 0,
	/** No live matching handler is currently registered on (Host, Channel). */
	NoHandler,
	/** Mounted handler(s) ran, but explicitly declined or could not produce a result for this request. */
	Declined,
	/** Invalid Host/Tag, schema conflict, invalid route key/matcher, world tearing down, host being removed, or invalid response produced by handler. */
	Invalid,
	/** Aborted because ActiveDispatchStack exceeded MaxDispatchDepth (cyclic re-entrancy). */
	CycleDetected
};

/**
 * Dispatch semantics of a Query / Invoke channel (part of FScopedQuerySchema; strictly aligned between C++ and TS).
 */
UENUM(BlueprintType)
enum class EScopedQueryDispatchMode : uint8
{
	/** Strictly 1-to-1 single handler per (Host, Channel). Duplicate registration rejected. (Default) */
	Exclusive = 0,
	/** Static-keyed multi-handler dispatch. Unique smallest-scope match within highest Priority wins; no fallthrough on Declined. */
	Routed,
	/** Priority-ordered chain of responsibility (optional route pre-filtering). First Handled wins & short-circuits; Declined falls through. */
	FallbackChain
};

/**
 * Built-in route key kind for multi-binding single-winner Query channels (strictly aligned between C++ and TS).
 */
UENUM(BlueprintType)
enum class EScopedQueryRouteKeyKind : uint8
{
	/** No static route key (valid for Exclusive or unkeyed FallbackChain). */
	None = 0,
	/** 32-bit signed integer or <= 32-bit enum. Supports Exact, Range [Min, Max], and Fallback. */
	Int32,
	/** 64-bit signed integer or 64-bit enum. Supports Exact, Range [Min, Max], and Fallback. */
	Int64,
	/** FGameplayTag. Supports Exact, TagPrefix (hierarchical subtree), and Fallback. */
	GameplayTag
};

/**
 * Matcher clause kind used for Query route registration diagnostics & cross-language parity.
 */
UENUM(BlueprintType)
enum class EScopedQueryRouteMatchKind : uint8
{
	Fallback = 0,
	ExactInt32,
	RangeInt32,
	ExactInt64,
	RangeInt64,
	ExactTag,
	TagPrefix
};

/** Closed inclusive int32 interval [Min, Max] for Query route matching. */
struct SCOPEDHUBRUNTIME_API FScopedQueryInt32Range
{
	int32 Min = 0;
	int32 Max = 0;

	FScopedQueryInt32Range() = default;
	FScopedQueryInt32Range(int32 InMin, int32 InMax)
		: Min(InMin)
		, Max(InMax)
	{
	}

	bool IsValid() const { return Min <= Max; }
	bool Contains(int32 Value) const { return Value >= Min && Value <= Max; }
	uint64 GetSpan() const { return static_cast<uint64>(static_cast<int64>(Max) - static_cast<int64>(Min)); }
	bool operator==(const FScopedQueryInt32Range& Other) const { return Min == Other.Min && Max == Other.Max; }
};

/** Closed inclusive int64 interval [Min, Max] for Query route matching. */
struct SCOPEDHUBRUNTIME_API FScopedQueryInt64Range
{
	int64 Min = 0;
	int64 Max = 0;

	FScopedQueryInt64Range() = default;
	FScopedQueryInt64Range(int64 InMin, int64 InMax)
		: Min(InMin)
		, Max(InMax)
	{
	}

	bool IsValid() const { return Min <= Max; }
	bool Contains(int64 Value) const { return Value >= Min && Value <= Max; }
	uint64 GetSpan() const { return static_cast<uint64>(Max) - static_cast<uint64>(Min); }
	bool operator==(const FScopedQueryInt64Range& Other) const { return Min == Other.Min && Max == Other.Max; }
};

/**
 * Route matching descriptor attached to a multi-binding Query handler registration.
 * A single registration (and its FScopedHubHandle) atomically owns all clauses in this matcher.
 * Precedence within a slot: Priority desc -> Specificity desc (Exact > narrower Range / deeper TagPrefix > Fallback) -> HandleId desc.
 */
struct SCOPEDHUBRUNTIME_API FScopedQueryRouteMatcher
{
	int32 Priority = 0;
	bool bFallback = false;
	TArray<int32> ExactInt32s;
	TArray<FScopedQueryInt32Range> Int32Ranges;
	TArray<int64> ExactInt64s;
	TArray<FScopedQueryInt64Range> Int64Ranges;
	TArray<FGameplayTag> ExactTags;
	TArray<FGameplayTag> TagPrefixes;

	bool HasAnyTypedClause() const
	{
		return !ExactInt32s.IsEmpty()
			|| !Int32Ranges.IsEmpty()
			|| !ExactInt64s.IsEmpty()
			|| !Int64Ranges.IsEmpty()
			|| !ExactTags.IsEmpty()
			|| !TagPrefixes.IsEmpty();
	}

	bool HasAnyClause() const
	{
		return bFallback || HasAnyTypedClause();
	}

	bool IsDefaultExclusive() const
	{
		return Priority == 0 && !HasAnyClause();
	}

	void Reset()
	{
		Priority = 0;
		bFallback = false;
		ExactInt32s.Reset();
		Int32Ranges.Reset();
		ExactInt64s.Reset();
		Int64Ranges.Reset();
		ExactTags.Reset();
		TagPrefixes.Reset();
	}

	static FScopedQueryRouteMatcher Fallback(int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.bFallback = true;
		return Out;
	}

	static FScopedQueryRouteMatcher ExactInt32(int32 Value, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.ExactInt32s.Add(Value);
		return Out;
	}

	static FScopedQueryRouteMatcher ExactInt32List(TArrayView<const int32> Values, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.ExactInt32s.Append(Values.GetData(), Values.Num());
		return Out;
	}

	template<typename TEnum, std::enable_if_t<std::is_enum_v<TEnum>, int> = 0>
	static FScopedQueryRouteMatcher ExactEnum(TEnum Value, int32 InPriority = 0)
	{
		if constexpr (sizeof(TEnum) <= sizeof(int32))
		{
			return ExactInt32(static_cast<int32>(Value), InPriority);
		}
		else
		{
			return ExactInt64(static_cast<int64>(Value), InPriority);
		}
	}

	static FScopedQueryRouteMatcher RangeInt32(int32 Min, int32 Max, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.Int32Ranges.Emplace(Min, Max);
		return Out;
	}

	static FScopedQueryRouteMatcher RangeInt32List(TArrayView<const FScopedQueryInt32Range> Ranges, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.Int32Ranges.Append(Ranges.GetData(), Ranges.Num());
		return Out;
	}

	static FScopedQueryRouteMatcher ExactInt64(int64 Value, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.ExactInt64s.Add(Value);
		return Out;
	}

	static FScopedQueryRouteMatcher ExactInt64List(TArrayView<const int64> Values, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.ExactInt64s.Append(Values.GetData(), Values.Num());
		return Out;
	}

	static FScopedQueryRouteMatcher RangeInt64(int64 Min, int64 Max, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.Int64Ranges.Emplace(Min, Max);
		return Out;
	}

	static FScopedQueryRouteMatcher RangeInt64List(TArrayView<const FScopedQueryInt64Range> Ranges, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.Int64Ranges.Append(Ranges.GetData(), Ranges.Num());
		return Out;
	}

	static FScopedQueryRouteMatcher ExactTag(FGameplayTag Tag, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.ExactTags.Add(Tag);
		return Out;
	}

	static FScopedQueryRouteMatcher ExactTagList(TArrayView<const FGameplayTag> Tags, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.ExactTags.Append(Tags.GetData(), Tags.Num());
		return Out;
	}

	static FScopedQueryRouteMatcher TagPrefix(FGameplayTag PrefixTag, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.TagPrefixes.Add(PrefixTag);
		return Out;
	}

	static FScopedQueryRouteMatcher TagPrefixList(TArrayView<const FGameplayTag> PrefixTags, int32 InPriority = 0)
	{
		FScopedQueryRouteMatcher Out;
		Out.Priority = InPriority;
		Out.TagPrefixes.Append(PrefixTags.GetData(), PrefixTags.Num());
		return Out;
	}
};

/**
 * Independent schema for Query channels (RequestKind -> ResponseKind + DispatchMode / RouteKey), kept completely
 * separate from single-value FScopedChannelSchema so single-value facilities carry zero Query-specific fields.
 * Both RequestKind and ResponseKind may be EScopedValueKind::Empty (parameterless query / void Invoke).
 */
struct SCOPEDHUBRUNTIME_API FScopedQuerySchema
{
	EScopedValueKind RequestKind = EScopedValueKind::Empty;
	TWeakObjectPtr<const UScriptStruct> RequestStructType;
	EScopedValueKind ResponseKind = EScopedValueKind::Empty;
	TWeakObjectPtr<const UScriptStruct> ResponseStructType;
	EScopedQueryDispatchMode DispatchMode = EScopedQueryDispatchMode::Exclusive;
	EScopedQueryRouteKeyKind RouteKeyKind = EScopedQueryRouteKeyKind::None;
	FName RouteKeyField = NAME_None;

	bool IsValid() const;

	bool Matches(const FScopedQuerySchema& Other) const
	{
		if (RequestKind != Other.RequestKind
			|| ResponseKind != Other.ResponseKind
			|| DispatchMode != Other.DispatchMode
			|| RouteKeyKind != Other.RouteKeyKind
			|| RouteKeyField != Other.RouteKeyField)
		{
			return false;
		}
		if (RequestKind == EScopedValueKind::InstancedStruct && RequestStructType.Get() != Other.RequestStructType.Get())
		{
			return false;
		}
		if (ResponseKind == EScopedValueKind::InstancedStruct && ResponseStructType.Get() != Other.ResponseStructType.Get())
		{
			return false;
		}
		return true;
	}

	FString ToDebugString() const;
};

/**
 * Pure-UE USTRUCT transient carrier wrapping FScopedQueryRouteMatcher for script boundary registration
 * (eliminates matcher-kind combinatorial method explosion across language bridges).
 */
USTRUCT(BlueprintType)
struct SCOPEDHUBRUNTIME_API FScopedHubQueryRouteBox
{
	GENERATED_BODY()

public:
	FScopedHubQueryRouteBox() = default;

	void Reset() { Matcher.Reset(); }
	void SetPriority(int32 InPriority) { Matcher.Priority = InPriority; }
	void SetFallback(bool bInFallback) { Matcher.bFallback = bInFallback; }
	void AddExactInt32(int32 Value) { Matcher.ExactInt32s.Add(Value); }
	void AddRangeInt32(int32 Min, int32 Max) { Matcher.Int32Ranges.Emplace(Min, Max); }
	void AddExactInt64(int64 Value) { Matcher.ExactInt64s.Add(Value); }
	void AddRangeInt64(int64 Min, int64 Max) { Matcher.Int64Ranges.Emplace(Min, Max); }
	void AddExactTag(FGameplayTag Tag) { Matcher.ExactTags.Add(Tag); }
	void AddTagPrefix(FGameplayTag Tag) { Matcher.TagPrefixes.Add(Tag); }

	const FScopedQueryRouteMatcher& GetMatcher() const { return Matcher; }

private:
	FScopedQueryRouteMatcher Matcher;
};

/**
 * Diagnostic snapshot describing the active Query handler mounted on a (Host, Channel) slot.
 */
struct SCOPEDHUBRUNTIME_API FScopedQueryHandlerInfo
{
	FScopedHubHandle Handle;
	TWeakObjectPtr<UObject> Owner;
	FName Reason = NAME_None;
};

/**
 * Pure-UE USTRUCT transient value carrier wrapping FScopedValue for dynamic / script boundary marshaling
 * (eliminates RequestKind x ResponseKind combinatorial method explosion across language bridges).
 * Intended for synchronous call-scoped packing/unpacking only, not long-lived GC-tracked storage.
 */
USTRUCT(BlueprintType)
struct SCOPEDHUBRUNTIME_API FScopedHubValueBox
{
	GENERATED_BODY()

public:
	FScopedHubValueBox() = default;

	void Reset() { Value.Reset(); }
	EScopedValueKind GetKind() const { return Value.Kind; }
	bool IsEmpty() const { return Value.IsEmpty(); }

	const FScopedValue& GetValue() const { return Value; }
	FScopedValue& GetMutableValue() { return Value; }
	void SetValue(const FScopedValue& InValue) { Value = InValue; }
	void SetValue(FScopedValue&& InValue) { Value = MoveTemp(InValue); }

	void SetBool(bool InValue) { Value = FScopedValue::MakeBool(InValue); }
	void SetInt32(int32 InValue) { Value = FScopedValue::MakeInt32(InValue); }
	void SetInt64(int64 InValue) { Value = FScopedValue::MakeInt64(InValue); }
	void SetDouble(double InValue) { Value = FScopedValue::MakeDouble(InValue); }
	void SetFloat(float InValue) { Value = FScopedValue::MakeFloat(InValue); }
	void SetTag(FGameplayTag InValue) { Value = FScopedValue::MakeTag(InValue); }
	void SetObject(UObject* InValue) { Value = FScopedValue::MakeObject(InValue); }
	void SetStruct(const UScriptStruct* StructType, const void* SrcMemory)
	{
		Value = FScopedValue::MakeStruct(StructType, SrcMemory);
	}

	bool TryGetBool(bool& OutValue) const { return Value.TryGetBool(OutValue); }
	bool TryGetInt32(int32& OutValue) const { return Value.TryGetInt32(OutValue); }
	bool TryGetInt64(int64& OutValue) const { return Value.TryGetInt64(OutValue); }
	bool TryGetDouble(double& OutValue) const { return Value.TryGetDouble(OutValue); }
	bool TryGetFloat(float& OutValue) const { return Value.TryGetFloat(OutValue); }
	bool TryGetTag(FGameplayTag& OutValue) const { return Value.TryGetTag(OutValue); }
	bool TryGetObject(UObject*& OutValue) const { return Value.TryGetObject(OutValue); }
	bool CopyStructTo(const UScriptStruct* ExpectedType, void* OutMemory) const
	{
		return Value.CopyStructTo(ExpectedType, OutMemory);
	}
	const UScriptStruct* GetStructType() const { return Value.GetStructType(); }
	const void* GetStructMemory() const { return Value.GetStructMemory(); }

private:
	FScopedValue Value;
};
