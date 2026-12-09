// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubDomain.h"
#include "ScopedHubModule.h"
#include "ScopedHubStorage.h"
#include "UObject/UnrealType.h"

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

	static const TCHAR* DispatchModeName(EScopedQueryDispatchMode Mode)
	{
		switch (Mode)
		{
		case EScopedQueryDispatchMode::Exclusive:     return TEXT("Exclusive");
		case EScopedQueryDispatchMode::Routed:        return TEXT("Routed");
		case EScopedQueryDispatchMode::FallbackChain: return TEXT("FallbackChain");
		default:                                      return TEXT("Unknown");
		}
	}

	static const TCHAR* RouteKeyKindName(EScopedQueryRouteKeyKind Kind)
	{
		switch (Kind)
		{
		case EScopedQueryRouteKeyKind::None:        return TEXT("None");
		case EScopedQueryRouteKeyKind::Int32:       return TEXT("Int32");
		case EScopedQueryRouteKeyKind::Int64:       return TEXT("Int64");
		case EScopedQueryRouteKeyKind::GameplayTag: return TEXT("GameplayTag");
		default:                                    return TEXT("Unknown");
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

	static bool IsPropertyCompatibleWithRouteKeyKind(const FProperty* Prop, EScopedQueryRouteKeyKind RouteKeyKind)
	{
		if (!Prop || Prop->ArrayDim != 1)
		{
			return false;
		}
		switch (RouteKeyKind)
		{
		case EScopedQueryRouteKeyKind::Int32:
		{
			if (CastField<FIntProperty>(Prop)
				|| CastField<FInt8Property>(Prop)
				|| CastField<FInt16Property>(Prop)
				|| CastField<FByteProperty>(Prop)
				|| CastField<FUInt16Property>(Prop))
			{
				return true;
			}
			if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
			{
				const FNumericProperty* Underlying = EnumProp->GetUnderlyingProperty();
				return Underlying != nullptr
					&& (CastField<FIntProperty>(Underlying)
						|| CastField<FInt8Property>(Underlying)
						|| CastField<FInt16Property>(Underlying)
						|| CastField<FByteProperty>(Underlying)
						|| CastField<FUInt16Property>(Underlying));
			}
			return false;
		}
		case EScopedQueryRouteKeyKind::Int64:
		{
			if (CastField<FInt64Property>(Prop))
			{
				return true;
			}
			if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
			{
				const FNumericProperty* Underlying = EnumProp->GetUnderlyingProperty();
				return Underlying != nullptr && CastField<FInt64Property>(Underlying) != nullptr;
			}
			return false;
		}
		case EScopedQueryRouteKeyKind::GameplayTag:
		{
			const FStructProperty* StructProp = CastField<FStructProperty>(Prop);
			return StructProp != nullptr && StructProp->Struct == FGameplayTag::StaticStruct();
		}
		default:
			return false;
		}
	}

	static const FProperty* ResolveRouteKeyProperty(const FScopedQuerySchema& Schema)
	{
		if (Schema.RouteKeyKind == EScopedQueryRouteKeyKind::None || Schema.RouteKeyField.IsNone())
		{
			return nullptr;
		}
		if (Schema.RequestKind != EScopedValueKind::InstancedStruct || !Schema.RequestStructType.IsValid())
		{
			return nullptr;
		}
		const FProperty* Prop = Schema.RequestStructType->FindPropertyByName(Schema.RouteKeyField);
		return IsPropertyCompatibleWithRouteKeyKind(Prop, Schema.RouteKeyKind) ? Prop : nullptr;
	}

	struct FExtractedRouteKey
	{
		EScopedQueryRouteKeyKind Kind = EScopedQueryRouteKeyKind::None;
		int32 Int32Val = 0;
		int64 Int64Val = 0;
		FGameplayTag TagVal;
	};

	static bool ExtractRouteKeyFromProperty(
		const FProperty* Prop,
		const void* StructMemory,
		EScopedQueryRouteKeyKind RouteKeyKind,
		FExtractedRouteKey& OutKey)
	{
		if (!Prop || !StructMemory)
		{
			return false;
		}
		OutKey.Kind = RouteKeyKind;
		switch (RouteKeyKind)
		{
		case EScopedQueryRouteKeyKind::Int32:
		{
			if (const FIntProperty* IntProp = CastField<FIntProperty>(Prop))
			{
				OutKey.Int32Val = IntProp->GetPropertyValue_InContainer(StructMemory);
				return true;
			}
			if (const FInt8Property* Int8Prop = CastField<FInt8Property>(Prop))
			{
				OutKey.Int32Val = static_cast<int32>(Int8Prop->GetPropertyValue_InContainer(StructMemory));
				return true;
			}
			if (const FInt16Property* Int16Prop = CastField<FInt16Property>(Prop))
			{
				OutKey.Int32Val = static_cast<int32>(Int16Prop->GetPropertyValue_InContainer(StructMemory));
				return true;
			}
			if (const FByteProperty* ByteProp = CastField<FByteProperty>(Prop))
			{
				OutKey.Int32Val = static_cast<int32>(ByteProp->GetPropertyValue_InContainer(StructMemory));
				return true;
			}
			if (const FUInt16Property* UInt16Prop = CastField<FUInt16Property>(Prop))
			{
				OutKey.Int32Val = static_cast<int32>(UInt16Prop->GetPropertyValue_InContainer(StructMemory));
				return true;
			}
			if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
			{
				const FNumericProperty* Underlying = EnumProp->GetUnderlyingProperty();
				const void* ValuePtr = EnumProp->ContainerPtrToValuePtr<void>(StructMemory);
				if (!Underlying || !ValuePtr)
				{
					return false;
				}
				if (CastField<FByteProperty>(Underlying) || CastField<FUInt16Property>(Underlying))
				{
					OutKey.Int32Val = static_cast<int32>(Underlying->GetUnsignedIntPropertyValue(ValuePtr));
				}
				else
				{
					OutKey.Int32Val = static_cast<int32>(Underlying->GetSignedIntPropertyValue(ValuePtr));
				}
				return true;
			}
			return false;
		}
		case EScopedQueryRouteKeyKind::Int64:
		{
			if (const FInt64Property* Int64Prop = CastField<FInt64Property>(Prop))
			{
				OutKey.Int64Val = Int64Prop->GetPropertyValue_InContainer(StructMemory);
				return true;
			}
			if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
			{
				const FNumericProperty* Underlying = EnumProp->GetUnderlyingProperty();
				const void* ValuePtr = EnumProp->ContainerPtrToValuePtr<void>(StructMemory);
				if (!Underlying || !ValuePtr)
				{
					return false;
				}
				OutKey.Int64Val = Underlying->GetSignedIntPropertyValue(ValuePtr);
				return true;
			}
			return false;
		}
		case EScopedQueryRouteKeyKind::GameplayTag:
		{
			if (const FStructProperty* StructProp = CastField<FStructProperty>(Prop))
			{
				if (StructProp->Struct == FGameplayTag::StaticStruct())
				{
					OutKey.TagVal = *StructProp->ContainerPtrToValuePtr<FGameplayTag>(StructMemory);
					return true;
				}
			}
			return false;
		}
		default:
			return false;
		}
	}

	static bool ExtractRouteKeyFromRequest(
		const FScopedQuerySchema& Schema,
		const FProperty* CachedRouteProp,
		const FScopedValue& Request,
		FExtractedRouteKey& OutKey)
	{
		OutKey = FExtractedRouteKey();
		if (Schema.RouteKeyKind == EScopedQueryRouteKeyKind::None)
		{
			return true;
		}
		if (!Schema.RouteKeyField.IsNone())
		{
			if (Request.Kind != EScopedValueKind::InstancedStruct)
			{
				return false;
			}
			const FProperty* Prop = CachedRouteProp ? CachedRouteProp : ResolveRouteKeyProperty(Schema);
			return ExtractRouteKeyFromProperty(Prop, Request.GetStructMemory(), Schema.RouteKeyKind, OutKey);
		}

		OutKey.Kind = Schema.RouteKeyKind;
		switch (Schema.RouteKeyKind)
		{
		case EScopedQueryRouteKeyKind::Int32:
			return Request.TryGetInt32(OutKey.Int32Val);
		case EScopedQueryRouteKeyKind::Int64:
			return Request.TryGetInt64(OutKey.Int64Val);
		case EScopedQueryRouteKeyKind::GameplayTag:
			return Request.TryGetTag(OutKey.TagVal);
		default:
			return false;
		}
	}

	static uint32 ComputeGameplayTagDepth(FGameplayTag Tag)
	{
		if (!Tag.IsValid())
		{
			return 0;
		}
		const FString TagStr = Tag.GetTagName().ToString();
		uint32 Depth = 1;
		for (TCHAR Ch : TagStr)
		{
			if (Ch == TEXT('.'))
			{
				++Depth;
			}
		}
		return Depth;
	}

	template<typename TRange>
	static bool AreRangesConflicting(const TRange& A, const TRange& B)
	{
		if (A.Max < B.Min || B.Max < A.Min)
		{
			return false;
		}
		if (A.Min == B.Min && A.Max == B.Max)
		{
			return true;
		}
		const bool bAContainsB = (A.Min <= B.Min && B.Max <= A.Max);
		const bool bBContainsA = (B.Min <= A.Min && A.Max <= B.Max);
		return !(bAContainsB || bBContainsA);
	}

	static bool CompileAndValidateMatcher(
		const FScopedQuerySchema& Schema,
		const FScopedQueryRouteMatcher& Input,
		FScopedHubQueryCompiledMatcher& OutCompiled,
		FGameplayTag Channel)
	{
		OutCompiled = FScopedHubQueryCompiledMatcher();
		OutCompiled.Priority = Input.Priority;

		if (Schema.DispatchMode == EScopedQueryDispatchMode::Exclusive)
		{
			if (!Input.IsDefaultExclusive())
			{
				UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Exclusive Query channel '%s' rejects non-default route matcher or non-zero Priority."),
					*Channel.ToString());
				return false;
			}
			return true;
		}

		if (Schema.RouteKeyKind == EScopedQueryRouteKeyKind::None)
		{
			if (Input.HasAnyTypedClause())
			{
				UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Unkeyed FallbackChain Query channel '%s' rejects typed route matcher clauses."),
					*Channel.ToString());
				return false;
			}
			OutCompiled.bFallback = true;
			return true;
		}

		const bool bHasInt32 = !Input.ExactInt32s.IsEmpty() || !Input.Int32Ranges.IsEmpty();
		const bool bHasInt64 = !Input.ExactInt64s.IsEmpty() || !Input.Int64Ranges.IsEmpty();
		const bool bHasTag = !Input.ExactTags.IsEmpty() || !Input.TagPrefixes.IsEmpty();

		if ((Schema.RouteKeyKind != EScopedQueryRouteKeyKind::Int32 && bHasInt32)
			|| (Schema.RouteKeyKind != EScopedQueryRouteKeyKind::Int64 && bHasInt64)
			|| (Schema.RouteKeyKind != EScopedQueryRouteKeyKind::GameplayTag && bHasTag))
		{
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Route matcher clause kind mismatches schema RouteKeyKind='%s' on channel '%s'."),
				RouteKeyKindName(Schema.RouteKeyKind), *Channel.ToString());
			return false;
		}

		if (!Input.HasAnyClause())
		{
			if (Schema.DispatchMode == EScopedQueryDispatchMode::Routed)
			{
				UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' requires an explicit route matcher (Exact, Range, TagPrefix, or Fallback)."),
					*Channel.ToString());
				return false;
			}
			OutCompiled.bFallback = true;
			return true;
		}

		OutCompiled.bFallback = Input.bFallback;

		if (Schema.RouteKeyKind == EScopedQueryRouteKeyKind::Int32)
		{
			for (int32 Val : Input.ExactInt32s)
			{
				if (OutCompiled.ExactInt32s.Contains(Val))
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Duplicate ExactInt32(%d) in route matcher on channel '%s'."),
						Val, *Channel.ToString());
					return false;
				}
				OutCompiled.ExactInt32s.Add(Val);
			}
			for (const FScopedQueryInt32Range& Range : Input.Int32Ranges)
			{
				if (!Range.IsValid())
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Invalid Int32Range [%d, %d] (Min > Max) on channel '%s'."),
						Range.Min, Range.Max, *Channel.ToString());
					return false;
				}
				if (Range.Min == Range.Max && OutCompiled.ExactInt32s.Contains(Range.Min))
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Degenerate Int32Range [%d, %d] conflicts with ExactInt32(%d) on channel '%s'."),
						Range.Min, Range.Max, Range.Min, *Channel.ToString());
					return false;
				}
				for (const FScopedQueryInt32Range& Existing : OutCompiled.Int32Ranges)
				{
					if (AreRangesConflicting(Existing, Range))
					{
						UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Overlapping/identical Int32Range [%d, %d] and [%d, %d] within route matcher on channel '%s'."),
							Existing.Min, Existing.Max, Range.Min, Range.Max, *Channel.ToString());
						return false;
					}
				}
				OutCompiled.Int32Ranges.Add(Range);
			}
		}
		else if (Schema.RouteKeyKind == EScopedQueryRouteKeyKind::Int64)
		{
			for (int64 Val : Input.ExactInt64s)
			{
				if (OutCompiled.ExactInt64s.Contains(Val))
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Duplicate ExactInt64(%lld) in route matcher on channel '%s'."),
						static_cast<long long>(Val), *Channel.ToString());
					return false;
				}
				OutCompiled.ExactInt64s.Add(Val);
			}
			for (const FScopedQueryInt64Range& Range : Input.Int64Ranges)
			{
				if (!Range.IsValid())
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Invalid Int64Range [%lld, %lld] (Min > Max) on channel '%s'."),
						static_cast<long long>(Range.Min), static_cast<long long>(Range.Max), *Channel.ToString());
					return false;
				}
				if (Range.Min == Range.Max && OutCompiled.ExactInt64s.Contains(Range.Min))
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Degenerate Int64Range [%lld, %lld] conflicts with ExactInt64(%lld) on channel '%s'."),
						static_cast<long long>(Range.Min), static_cast<long long>(Range.Max), static_cast<long long>(Range.Min), *Channel.ToString());
					return false;
				}
				for (const FScopedQueryInt64Range& Existing : OutCompiled.Int64Ranges)
				{
					if (AreRangesConflicting(Existing, Range))
					{
						UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Overlapping/identical Int64Range [%lld, %lld] and [%lld, %lld] within route matcher on channel '%s'."),
							static_cast<long long>(Existing.Min), static_cast<long long>(Existing.Max),
							static_cast<long long>(Range.Min), static_cast<long long>(Range.Max),
							*Channel.ToString());
						return false;
					}
				}
				OutCompiled.Int64Ranges.Add(Range);
			}
		}
		else if (Schema.RouteKeyKind == EScopedQueryRouteKeyKind::GameplayTag)
		{
			for (const FGameplayTag& Tag : Input.ExactTags)
			{
				if (!Tag.IsValid())
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Invalid GameplayTag in ExactTags on channel '%s'."),
						*Channel.ToString());
					return false;
				}
				if (OutCompiled.ExactTags.Contains(Tag))
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Duplicate ExactTag('%s') in route matcher on channel '%s'."),
						*Tag.ToString(), *Channel.ToString());
					return false;
				}
				OutCompiled.ExactTags.Add(Tag);
			}
			for (const FGameplayTag& Prefix : Input.TagPrefixes)
			{
				if (!Prefix.IsValid())
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Invalid GameplayTag in TagPrefixes on channel '%s'."),
						*Channel.ToString());
					return false;
				}
				const bool bDup = OutCompiled.TagPrefixes.ContainsByPredicate(
					[&Prefix](const FScopedHubQueryTagPrefixEntry& Entry) { return Entry.Tag == Prefix; });
				if (bDup)
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Duplicate TagPrefix('%s') in route matcher on channel '%s'."),
						*Prefix.ToString(), *Channel.ToString());
					return false;
				}
				OutCompiled.TagPrefixes.Add({ Prefix, ComputeGameplayTagDepth(Prefix) });
			}
		}

		return true;
	}

	static bool CheckRoutedConflictBetweenMatchers(
		const FScopedHubQueryCompiledMatcher& Existing,
		const FScopedHubQueryCompiledMatcher& Incoming,
		FGameplayTag Channel,
		FName ExistingReason)
	{
		if (Existing.Priority != Incoming.Priority)
		{
			return false;
		}

		if (Existing.bFallback && Incoming.bFallback)
		{
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: duplicate Fallback handler (existing Reason='%s')."),
				*Channel.ToString(), Incoming.Priority, *ExistingReason.ToString());
			return true;
		}

		for (int32 Val : Incoming.ExactInt32s)
		{
			if (Existing.ExactInt32s.Contains(Val))
			{
				UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: duplicate ExactInt32(%d) (existing Reason='%s')."),
					*Channel.ToString(), Incoming.Priority, Val, *ExistingReason.ToString());
				return true;
			}
			for (const FScopedQueryInt32Range& ExistingRange : Existing.Int32Ranges)
			{
				if (ExistingRange.Min == ExistingRange.Max && ExistingRange.Min == Val)
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: ExactInt32(%d) collides with degenerate Int32Range [%d, %d] (existing Reason='%s')."),
						*Channel.ToString(), Incoming.Priority, Val, ExistingRange.Min, ExistingRange.Max, *ExistingReason.ToString());
					return true;
				}
			}
		}

		for (const FScopedQueryInt32Range& NewRange : Incoming.Int32Ranges)
		{
			if (NewRange.Min == NewRange.Max && Existing.ExactInt32s.Contains(NewRange.Min))
			{
				UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: degenerate Int32Range [%d, %d] collides with ExactInt32(%d) (existing Reason='%s')."),
					*Channel.ToString(), Incoming.Priority, NewRange.Min, NewRange.Max, NewRange.Min, *ExistingReason.ToString());
				return true;
			}
			for (const FScopedQueryInt32Range& ExistingRange : Existing.Int32Ranges)
			{
				if (AreRangesConflicting(ExistingRange, NewRange))
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: Int32Range [%d, %d] conflicts with existing [%d, %d] (existing Reason='%s')."),
						*Channel.ToString(), Incoming.Priority, NewRange.Min, NewRange.Max, ExistingRange.Min, ExistingRange.Max, *ExistingReason.ToString());
					return true;
				}
			}
		}

		for (int64 Val : Incoming.ExactInt64s)
		{
			if (Existing.ExactInt64s.Contains(Val))
			{
				UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: duplicate ExactInt64(%lld) (existing Reason='%s')."),
					*Channel.ToString(), Incoming.Priority, static_cast<long long>(Val), *ExistingReason.ToString());
				return true;
			}
			for (const FScopedQueryInt64Range& ExistingRange : Existing.Int64Ranges)
			{
				if (ExistingRange.Min == ExistingRange.Max && ExistingRange.Min == Val)
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: ExactInt64(%lld) collides with degenerate Int64Range [%lld, %lld] (existing Reason='%s')."),
						*Channel.ToString(), Incoming.Priority, static_cast<long long>(Val),
						static_cast<long long>(ExistingRange.Min), static_cast<long long>(ExistingRange.Max),
						*ExistingReason.ToString());
					return true;
				}
			}
		}

		for (const FScopedQueryInt64Range& NewRange : Incoming.Int64Ranges)
		{
			if (NewRange.Min == NewRange.Max && Existing.ExactInt64s.Contains(NewRange.Min))
			{
				UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: degenerate Int64Range [%lld, %lld] collides with ExactInt64(%lld) (existing Reason='%s')."),
					*Channel.ToString(), Incoming.Priority,
					static_cast<long long>(NewRange.Min), static_cast<long long>(NewRange.Max),
					static_cast<long long>(NewRange.Min), *ExistingReason.ToString());
				return true;
			}
			for (const FScopedQueryInt64Range& ExistingRange : Existing.Int64Ranges)
			{
				if (AreRangesConflicting(ExistingRange, NewRange))
				{
					UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: Int64Range [%lld, %lld] conflicts with existing [%lld, %lld] (existing Reason='%s')."),
						*Channel.ToString(), Incoming.Priority,
						static_cast<long long>(NewRange.Min), static_cast<long long>(NewRange.Max),
						static_cast<long long>(ExistingRange.Min), static_cast<long long>(ExistingRange.Max),
						*ExistingReason.ToString());
					return true;
				}
			}
		}

		for (const FGameplayTag& Tag : Incoming.ExactTags)
		{
			if (Existing.ExactTags.Contains(Tag))
			{
				UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: duplicate ExactTag('%s') (existing Reason='%s')."),
					*Channel.ToString(), Incoming.Priority, *Tag.ToString(), *ExistingReason.ToString());
				return true;
			}
		}

		for (const FScopedHubQueryTagPrefixEntry& NewPrefix : Incoming.TagPrefixes)
		{
			const bool bDup = Existing.TagPrefixes.ContainsByPredicate(
				[&NewPrefix](const FScopedHubQueryTagPrefixEntry& ExistingPrefix) { return ExistingPrefix.Tag == NewPrefix.Tag; });
			if (bDup)
			{
				UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Routed Query channel '%s' conflict at Priority=%d: duplicate TagPrefix('%s') (existing Reason='%s')."),
					*Channel.ToString(), Incoming.Priority, *NewPrefix.Tag.ToString(), *ExistingReason.ToString());
				return true;
			}
		}

		return false;
	}

	struct FScopedQueryMatchRank
	{
		bool bMatched = false;
		int32 Priority = 0;
		/** 3 = Exact, 2 = Range / TagPrefix, 1 = Fallback */
		uint8 Tier = 0;
		uint64 SubRank = 0;
		uint64 HandleId = 0;

		bool IsBetterThan(const FScopedQueryMatchRank& Other) const
		{
			if (Priority != Other.Priority)
			{
				return Priority > Other.Priority;
			}
			if (Tier != Other.Tier)
			{
				return Tier > Other.Tier;
			}
			if (SubRank != Other.SubRank)
			{
				return SubRank > Other.SubRank;
			}
			return HandleId > Other.HandleId;
		}
	};

	static FScopedQueryMatchRank EvaluateMatcherRank(
		const FScopedHubQueryCompiledMatcher& Matcher,
		uint64 HandleId,
		const FExtractedRouteKey& RouteKey)
	{
		FScopedQueryMatchRank Best;
		Best.Priority = Matcher.Priority;
		Best.HandleId = HandleId;

		auto TryPromote = [&Best](uint8 Tier, uint64 SubRank)
		{
			if (!Best.bMatched || Tier > Best.Tier || (Tier == Best.Tier && SubRank > Best.SubRank))
			{
				Best.bMatched = true;
				Best.Tier = Tier;
				Best.SubRank = SubRank;
			}
		};

		if (Matcher.bFallback)
		{
			TryPromote(1, 0);
		}

		switch (RouteKey.Kind)
		{
		case EScopedQueryRouteKeyKind::None:
			break;
		case EScopedQueryRouteKeyKind::Int32:
		{
			if (Matcher.ExactInt32s.Contains(RouteKey.Int32Val))
			{
				TryPromote(3, 0);
			}
			for (const FScopedQueryInt32Range& Range : Matcher.Int32Ranges)
			{
				if (Range.Contains(RouteKey.Int32Val))
				{
					TryPromote(2, MAX_uint64 - Range.GetSpan());
				}
			}
			break;
		}
		case EScopedQueryRouteKeyKind::Int64:
		{
			if (Matcher.ExactInt64s.Contains(RouteKey.Int64Val))
			{
				TryPromote(3, 0);
			}
			for (const FScopedQueryInt64Range& Range : Matcher.Int64Ranges)
			{
				if (Range.Contains(RouteKey.Int64Val))
				{
					TryPromote(2, MAX_uint64 - Range.GetSpan());
				}
			}
			break;
		}
		case EScopedQueryRouteKeyKind::GameplayTag:
		{
			if (RouteKey.TagVal.IsValid())
			{
				for (const FGameplayTag& ExactTag : Matcher.ExactTags)
				{
					if (RouteKey.TagVal.MatchesTagExact(ExactTag))
					{
						TryPromote(3, 0);
						break;
					}
				}
				for (const FScopedHubQueryTagPrefixEntry& PrefixEntry : Matcher.TagPrefixes)
				{
					if (RouteKey.TagVal.MatchesTag(PrefixEntry.Tag))
					{
						TryPromote(2, static_cast<uint64>(PrefixEntry.Depth));
					}
				}
			}
			break;
		}
		default:
			break;
		}

		return Best;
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

bool FScopedQuerySchema::IsValid() const
{
	if (RequestKind == EScopedValueKind::InstancedStruct && !RequestStructType.IsValid())
	{
		return false;
	}
	if (ResponseKind == EScopedValueKind::InstancedStruct && !ResponseStructType.IsValid())
	{
		return false;
	}

	if (DispatchMode == EScopedQueryDispatchMode::Exclusive)
	{
		return RouteKeyKind == EScopedQueryRouteKeyKind::None && RouteKeyField.IsNone();
	}

	if (DispatchMode == EScopedQueryDispatchMode::Routed && RouteKeyKind == EScopedQueryRouteKeyKind::None)
	{
		return false;
	}

	if (RouteKeyKind == EScopedQueryRouteKeyKind::None)
	{
		return RouteKeyField.IsNone();
	}

	if (!RouteKeyField.IsNone())
	{
		return ScopedHubQueryPrivate::ResolveRouteKeyProperty(*this) != nullptr;
	}

	switch (RouteKeyKind)
	{
	case EScopedQueryRouteKeyKind::Int32:
		return RequestKind == EScopedValueKind::Int32;
	case EScopedQueryRouteKeyKind::Int64:
		return RequestKind == EScopedValueKind::Int64;
	case EScopedQueryRouteKeyKind::GameplayTag:
		return RequestKind == EScopedValueKind::GameplayTag;
	default:
		return false;
	}
}

FString FScopedQuerySchema::ToDebugString() const
{
	if (DispatchMode == EScopedQueryDispatchMode::Exclusive)
	{
		return FString::Printf(TEXT("[Query | %s -> %s]"),
			*ScopedHubQueryPrivate::FormatValueDescriptor(RequestKind, RequestStructType),
			*ScopedHubQueryPrivate::FormatValueDescriptor(ResponseKind, ResponseStructType));
	}
	if (!RouteKeyField.IsNone())
	{
		return FString::Printf(TEXT("[Query | %s -> %s | %s(%s.%s)]"),
			*ScopedHubQueryPrivate::FormatValueDescriptor(RequestKind, RequestStructType),
			*ScopedHubQueryPrivate::FormatValueDescriptor(ResponseKind, ResponseStructType),
			ScopedHubQueryPrivate::DispatchModeName(DispatchMode),
			ScopedHubQueryPrivate::RouteKeyKindName(RouteKeyKind),
			*RouteKeyField.ToString());
	}
	return FString::Printf(TEXT("[Query | %s -> %s | %s(%s)]"),
		*ScopedHubQueryPrivate::FormatValueDescriptor(RequestKind, RequestStructType),
		*ScopedHubQueryPrivate::FormatValueDescriptor(ResponseKind, ResponseStructType),
		ScopedHubQueryPrivate::DispatchModeName(DispatchMode),
		ScopedHubQueryPrivate::RouteKeyKindName(RouteKeyKind));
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
	if (const FProperty* RouteProp = ScopedHubQueryPrivate::ResolveRouteKeyProperty(Schema))
	{
		Storage->QueryRouteKeyProperties.Add(Channel, RouteProp);
	}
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

// ---- Query Facility: Synchronous Single-Winner Query / Invoke ----

FScopedHubHandle UScopedHubDomain::RegisterQueryHandlerRaw(
	UObject* Host,
	FGameplayTag Channel,
	const FScopedQuerySchema& ExpectedSchema,
	UObject* Owner,
	TFunction<bool(const FScopedValueView& Request, FScopedValue& OutResponse)>&& Handler,
	FName Reason)
{
	return RegisterQueryHandlerRaw(
		Host,
		Channel,
		ExpectedSchema,
		Owner,
		FScopedQueryRouteMatcher(),
		MoveTemp(Handler),
		Reason);
}

FScopedHubHandle UScopedHubDomain::RegisterQueryHandlerRaw(
	UObject* Host,
	FGameplayTag Channel,
	const FScopedQuerySchema& ExpectedSchema,
	UObject* Owner,
	const FScopedQueryRouteMatcher& RouteMatcher,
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

	FScopedHubQueryCompiledMatcher CompiledMatcher;
	if (!ScopedHubQueryPrivate::CompileAndValidateMatcher(ExpectedSchema, RouteMatcher, CompiledMatcher, Channel))
	{
		return FScopedHubHandle();
	}

	FScopedHubHostBucket& Bucket = FindOrAddHostBucket(Host, HostKey);
	FScopedHubQuerySlot* Slot = &Bucket.QuerySlots.FindOrAdd(Channel);

	// Defensively evict stale dead-owner handlers before checking conflicts.
	TArray<uint64, TInlineAllocator<4>> StaleHandleIds;
	for (const FScopedHubQueryHandlerEntry& Entry : Slot->Handlers)
	{
		bool bAlive = Entry.HandlerBox.IsValid() && !Entry.HandlerBox->bRevoked;
		if (bAlive && Entry.bHasOwner)
		{
			const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Entry.OwnerKey);
			const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
			bAlive = IsOwnerObjectAlive(Entry.WeakOwner.Get(), bRequireRegistered);
		}
		if (!bAlive)
		{
			StaleHandleIds.Add(Entry.HandleId);
		}
	}
	if (!StaleHandleIds.IsEmpty())
	{
		UE_LOG(LogScopedHub, Warning, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Evicting stale dead-owner Query handler on channel '%s' (Host='%s') before registering new handler."),
			*Channel.ToString(), *Host->GetName());
		for (uint64 StaleHandleId : StaleHandleIds)
		{
			RevokeHandleInternal(StaleHandleId, /* bRemoveFromOwnerIndex = */ true, /* bNotifyInfluenceChange = */ false);
		}
		Slot = &FindOrAddHostBucket(Host, HostKey).QuerySlots.FindOrAdd(Channel);
	}

	if (ExpectedSchema.DispatchMode == EScopedQueryDispatchMode::Exclusive)
	{
		if (!Slot->Handlers.IsEmpty())
		{
			const FScopedHubQueryHandlerEntry& Existing = Slot->Handlers[0];
			const FString ExistingOwnerName = Existing.WeakOwner.IsValid() ? Existing.WeakOwner->GetName() : TEXT("None");
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::RegisterQueryHandlerRaw] Query channel '%s' on Host '%s' already has an active handler (Owner='%s', Reason='%s'). Exclusive 1-to-1 slot rejected duplicate registration."),
				*Channel.ToString(), *Host->GetName(), *ExistingOwnerName, *Existing.Reason.ToString());
			return FScopedHubHandle();
		}
	}
	else if (ExpectedSchema.DispatchMode == EScopedQueryDispatchMode::Routed)
	{
		for (const FScopedHubQueryHandlerEntry& Existing : Slot->Handlers)
		{
			if (ScopedHubQueryPrivate::CheckRoutedConflictBetweenMatchers(Existing.Matcher, CompiledMatcher, Channel, Existing.Reason))
			{
				return FScopedHubHandle();
			}
		}
	}

	const uint64 HandleId = AllocateScopedHubHandleId(Storage->DomainKind);
	const bool bHasOwner = (Owner != nullptr);
	const FObjectKey OwnerKey = bHasOwner ? FObjectKey(Owner) : FObjectKey();

	TSharedPtr<FScopedHubQueryHandlerBox> Box = MakeShared<FScopedHubQueryHandlerBox>();
	Box->Handler = MoveTemp(Handler);
	Box->bRevoked = false;

	FScopedHubQueryHandlerEntry& Entry = Slot->Handlers.AddDefaulted_GetRef();
	Entry.HandleId = HandleId;
	Entry.bHasOwner = bHasOwner;
	Entry.OwnerKey = OwnerKey;
	Entry.WeakOwner = Owner;
	Entry.Reason = Reason;
	Entry.Matcher = MoveTemp(CompiledMatcher);
	Entry.HandlerBox = MoveTemp(Box);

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
	FScopedQuerySchema ExpectedSchema;
	ExpectedSchema.RequestKind = Request.Kind;
	ExpectedSchema.RequestStructType = Request.GetStructType();
	ExpectedSchema.ResponseKind = ExpectedResponseKind;
	ExpectedSchema.ResponseStructType = ExpectedResponseStructType;
	ExpectedSchema.DispatchMode = EScopedQueryDispatchMode::Exclusive;
	ExpectedSchema.RouteKeyKind = EScopedQueryRouteKeyKind::None;
	ExpectedSchema.RouteKeyField = NAME_None;
	return ExecuteQueryRaw(Host, Channel, ExpectedSchema, Request, OutResponse);
}

EScopedQueryStatus UScopedHubDomain::ExecuteQueryRaw(
	UObject* Host,
	FGameplayTag Channel,
	const FScopedQuerySchema& ExpectedSchema,
	const FScopedValue& Request,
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

	if (Request.Kind != ExpectedSchema.RequestKind
		|| (ExpectedSchema.RequestKind == EScopedValueKind::InstancedStruct
			&& Request.GetStructType() != ExpectedSchema.RequestStructType.Get()))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::ExecuteQueryRaw] Request value kind mismatches expected schema %s on channel '%s'."),
			*ExpectedSchema.ToDebugString(), *Channel.ToString());
		return EScopedQueryStatus::Invalid;
	}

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
	if (!Slot || Slot->Handlers.IsEmpty())
	{
		return EScopedQueryStatus::NoHandler;
	}

	auto IsEntryLive = [this](const FScopedHubQueryHandlerEntry& Entry) -> bool
	{
		if (!Entry.HandlerBox.IsValid() || Entry.HandlerBox->bRevoked || !Entry.HandlerBox->Handler)
		{
			return false;
		}
		if (Entry.bHasOwner)
		{
			const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Entry.OwnerKey);
			const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
			if (!IsOwnerObjectAlive(Entry.WeakOwner.Get(), bRequireRegistered))
			{
				return false;
			}
		}
		return true;
	};

	auto ValidateAndAcceptResponse = [&Channel, &ExpectedSchema, &OutResponse](FScopedValue&& CandidateResponse) -> EScopedQueryStatus
	{
		if (ExpectedSchema.ResponseKind == EScopedValueKind::Empty)
		{
			OutResponse.Reset();
			return EScopedQueryStatus::Handled;
		}
		if (CandidateResponse.Kind != ExpectedSchema.ResponseKind
			|| (ExpectedSchema.ResponseKind == EScopedValueKind::InstancedStruct
				&& CandidateResponse.GetStructType() != ExpectedSchema.ResponseStructType.Get()))
		{
			UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::ExecuteQueryRaw] Handler on channel '%s' returned mismatched response kind (expected=%s, actual=%s)."),
				*Channel.ToString(),
				*ScopedHubQueryPrivate::FormatValueDescriptor(ExpectedSchema.ResponseKind, ExpectedSchema.ResponseStructType),
				*ScopedHubQueryPrivate::FormatValueDescriptor(CandidateResponse.Kind, CandidateResponse.GetStructType()));
			return EScopedQueryStatus::Invalid;
		}
		OutResponse = MoveTemp(CandidateResponse);
		return EScopedQueryStatus::Handled;
	};

	// Fast path: Exclusive 1-to-1 slot (zero extra heap allocations).
	if (ExpectedSchema.DispatchMode == EScopedQueryDispatchMode::Exclusive)
	{
		const FScopedHubQueryHandlerEntry& Entry = Slot->Handlers[0];
		if (!IsEntryLive(Entry))
		{
			return EScopedQueryStatus::NoHandler;
		}
		if (CheckAndReportDispatchCycle(EScopedChannelCategory::Query, Channel, TEXT("Execute")))
		{
			return EScopedQueryStatus::CycleDetected;
		}

		TSharedPtr<FScopedHubQueryHandlerBox> HandlerBox = Entry.HandlerBox;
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
		return ValidateAndAcceptResponse(MoveTemp(CandidateResponse));
	}

	// Extract route key once for Routed / keyed FallbackChain.
	ScopedHubQueryPrivate::FExtractedRouteKey RouteKey;
	const FProperty* CachedRouteProp = Storage->QueryRouteKeyProperties.FindRef(Channel);
	if (!ScopedHubQueryPrivate::ExtractRouteKeyFromRequest(ExpectedSchema, CachedRouteProp, Request, RouteKey))
	{
		UE_LOG(LogScopedHub, Error, TEXT("[UScopedHubSubsystem::ExecuteQueryRaw] Failed to extract route key for channel '%s' (%s)."),
			*Channel.ToString(), *ExpectedSchema.ToDebugString());
		return EScopedQueryStatus::Invalid;
	}

	// Routed mode: unique highest-priority smallest-scope winner; single call, no fallthrough on Declined.
	if (ExpectedSchema.DispatchMode == EScopedQueryDispatchMode::Routed)
	{
		const FScopedHubQueryHandlerEntry* BestEntry = nullptr;
		ScopedHubQueryPrivate::FScopedQueryMatchRank BestRank;
		for (const FScopedHubQueryHandlerEntry& Entry : Slot->Handlers)
		{
			if (!IsEntryLive(Entry))
			{
				continue;
			}
			const ScopedHubQueryPrivate::FScopedQueryMatchRank CandidateRank =
				ScopedHubQueryPrivate::EvaluateMatcherRank(Entry.Matcher, Entry.HandleId, RouteKey);
			if (!CandidateRank.bMatched)
			{
				continue;
			}
			if (!BestEntry || CandidateRank.IsBetterThan(BestRank))
			{
				BestEntry = &Entry;
				BestRank = CandidateRank;
			}
		}

		if (!BestEntry)
		{
			return EScopedQueryStatus::NoHandler;
		}
		if (CheckAndReportDispatchCycle(EScopedChannelCategory::Query, Channel, TEXT("Execute")))
		{
			return EScopedQueryStatus::CycleDetected;
		}

		TSharedPtr<FScopedHubQueryHandlerBox> HandlerBox = BestEntry->HandlerBox;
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
		return ValidateAndAcceptResponse(MoveTemp(CandidateResponse));
	}

	// FallbackChain mode: snapshot matching active candidates ordered by (Priority desc, Specificity desc, HandleId desc).
	struct FQueryCandidateSnapshot
	{
		ScopedHubQueryPrivate::FScopedQueryMatchRank Rank;
		bool bHasOwner = false;
		FObjectKey OwnerKey;
		TWeakObjectPtr<UObject> WeakOwner;
		TSharedPtr<FScopedHubQueryHandlerBox> HandlerBox;
	};

	TArray<FQueryCandidateSnapshot, TInlineAllocator<8>> Candidates;
	for (const FScopedHubQueryHandlerEntry& Entry : Slot->Handlers)
	{
		if (!IsEntryLive(Entry))
		{
			continue;
		}
		const ScopedHubQueryPrivate::FScopedQueryMatchRank CandidateRank =
			ScopedHubQueryPrivate::EvaluateMatcherRank(Entry.Matcher, Entry.HandleId, RouteKey);
		if (!CandidateRank.bMatched)
		{
			continue;
		}
		FQueryCandidateSnapshot& Snap = Candidates.AddDefaulted_GetRef();
		Snap.Rank = CandidateRank;
		Snap.bHasOwner = Entry.bHasOwner;
		Snap.OwnerKey = Entry.OwnerKey;
		Snap.WeakOwner = Entry.WeakOwner;
		Snap.HandlerBox = Entry.HandlerBox;
	}

	if (Candidates.IsEmpty())
	{
		return EScopedQueryStatus::NoHandler;
	}

	if (CheckAndReportDispatchCycle(EScopedChannelCategory::Query, Channel, TEXT("Execute")))
	{
		return EScopedQueryStatus::CycleDetected;
	}

	Candidates.Sort([](const FQueryCandidateSnapshot& A, const FQueryCandidateSnapshot& B)
	{
		return A.Rank.IsBetterThan(B.Rank);
	});

	bool bInvokedAny = false;
	for (const FQueryCandidateSnapshot& Candidate : Candidates)
	{
		if (!Candidate.HandlerBox.IsValid() || Candidate.HandlerBox->bRevoked || !Candidate.HandlerBox->Handler)
		{
			continue;
		}
		if (Candidate.bHasOwner)
		{
			const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Candidate.OwnerKey);
			const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
			if (!IsOwnerObjectAlive(Candidate.WeakOwner.Get(), bRequireRegistered))
			{
				continue;
			}
		}

		bInvokedAny = true;
		FScopedValue CandidateResponse;
		bool bHandled = false;
		{
			ScopedHubQueryPrivate::FQueryDispatchFrameGuard Guard(FScopedHubDispatchContext::Get(), Channel, TEXT("Execute"));
			bHandled = Candidate.HandlerBox->Handler(FScopedValueView(Request), CandidateResponse);
		}
		if (bHandled)
		{
			return ValidateAndAcceptResponse(MoveTemp(CandidateResponse));
		}
	}

	return bInvokedAny ? EScopedQueryStatus::Declined : EScopedQueryStatus::NoHandler;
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
	if (!Slot || Slot->Handlers.IsEmpty())
	{
		return false;
	}

	for (const FScopedHubQueryHandlerEntry& Entry : Slot->Handlers)
	{
		if (!Entry.HandlerBox.IsValid() || Entry.HandlerBox->bRevoked)
		{
			continue;
		}
		if (Entry.bHasOwner)
		{
			const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Entry.OwnerKey);
			const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
			if (!IsOwnerObjectAlive(Entry.WeakOwner.Get(), bRequireRegistered))
			{
				continue;
			}
		}
		OutInfo.Handle = FScopedHubHandle(Entry.HandleId);
		OutInfo.Owner = Entry.WeakOwner;
		OutInfo.Reason = Entry.Reason;
		return true;
	}
	return false;
}

int32 UScopedHubDomain::GetQueryHandlerCount(UObject* Host, FGameplayTag Channel) const
{
	if (IsDomainTearingDown() || !IsValid(Host) || !Channel.IsValid())
	{
		return 0;
	}
	const FObjectKey HostKey(Host);
	if (IsHostBeingRemoved(HostKey))
	{
		return 0;
	}
	if (!ValidateCategoryIfRegistered(Channel, EScopedChannelCategory::Query))
	{
		return 0;
	}
	const FScopedHubHostBucket* Bucket = Storage->HostBuckets.Find(HostKey);
	if (!Bucket)
	{
		return 0;
	}
	const FScopedHubQuerySlot* Slot = Bucket->QuerySlots.Find(Channel);
	if (!Slot || Slot->Handlers.IsEmpty())
	{
		return 0;
	}

	int32 LiveCount = 0;
	for (const FScopedHubQueryHandlerEntry& Entry : Slot->Handlers)
	{
		if (!Entry.HandlerBox.IsValid() || Entry.HandlerBox->bRevoked)
		{
			continue;
		}
		if (Entry.bHasOwner)
		{
			const FScopedHubTrackedComponentOwner* TrackedComp = Storage->TrackedComponentOwners.Find(Entry.OwnerKey);
			const bool bRequireRegistered = TrackedComp ? TrackedComp->bWasRegistered : false;
			if (!IsOwnerObjectAlive(Entry.WeakOwner.Get(), bRequireRegistered))
			{
				continue;
			}
		}
		++LiveCount;
	}
	return LiveCount;
}
