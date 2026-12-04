// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "ScopedHubTypes.h"
#include "ScopedHubValue.h"
#include "ScopedHubQueryTypes.generated.h"

/**
 * Execution outcome of a synchronous 1-to-1 Query / Invoke call on (Host, Channel).
 */
UENUM(BlueprintType)
enum class EScopedQueryStatus : uint8
{
	/** Mounted handler accepted and completed the request (OutResponse populated when ResponseKind != Empty). */
	Handled = 0,
	/** No live handler is currently registered on (Host, Channel). */
	NoHandler,
	/** Mounted handler ran, but explicitly declined or could not produce a result for this request. */
	Declined,
	/** Invalid Host/Tag, schema conflict, world tearing down, host being removed, or invalid response produced by handler. */
	Invalid,
	/** Aborted because ActiveDispatchStack exceeded MaxDispatchDepth (cyclic re-entrancy). */
	CycleDetected
};

/**
 * Independent schema for Query channels (RequestKind -> ResponseKind), kept completely separate from
 * single-value FScopedChannelSchema so single-value facilities carry zero Query-specific fields.
 * Both RequestKind and ResponseKind may be EScopedValueKind::Empty (parameterless query / void Invoke).
 */
struct SCOPEDHUBRUNTIME_API FScopedQuerySchema
{
	EScopedValueKind RequestKind = EScopedValueKind::Empty;
	TWeakObjectPtr<const UScriptStruct> RequestStructType;
	EScopedValueKind ResponseKind = EScopedValueKind::Empty;
	TWeakObjectPtr<const UScriptStruct> ResponseStructType;

	bool IsValid() const
	{
		if (RequestKind == EScopedValueKind::InstancedStruct && !RequestStructType.IsValid())
		{
			return false;
		}
		if (ResponseKind == EScopedValueKind::InstancedStruct && !ResponseStructType.IsValid())
		{
			return false;
		}
		return true;
	}

	bool Matches(const FScopedQuerySchema& Other) const
	{
		if (RequestKind != Other.RequestKind || ResponseKind != Other.ResponseKind)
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
