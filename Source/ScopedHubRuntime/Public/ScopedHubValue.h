// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "ScopedHubTypes.h"
#include "StructUtils/InstancedStruct.h"

/**
 * Dual-track cross-language value container:
 * - Zero-heap-allocation inline storage for scalar primitives (Bool, Int32, Int64, Double, GameplayTag, WeakObject).
 * - FInstancedStruct storage for composite UScriptStruct payloads (tracked via AddReferencedObjects).
 */
struct SCOPEDHUBRUNTIME_API FScopedValue
{
	EScopedValueKind Kind = EScopedValueKind::Empty;

	union FPrimitiveStorage
	{
		bool bBool;
		int32 Int32Val;
		int64 Int64Val;
		double DoubleVal;

		FPrimitiveStorage()
			: Int64Val(0)
		{
		}
	} Primitive;

	FGameplayTag TagVal;
	TWeakObjectPtr<UObject> ObjectVal;
	FInstancedStruct StructVal;

	FScopedValue() = default;

	bool IsEmpty() const { return Kind == EScopedValueKind::Empty; }
	void Reset();

	static FScopedValue MakeBool(bool Value);
	static FScopedValue MakeInt32(int32 Value);
	static FScopedValue MakeInt64(int64 Value);
	static FScopedValue MakeDouble(double Value);
	static FScopedValue MakeFloat(float Value) { return MakeDouble(static_cast<double>(Value)); }
	static FScopedValue MakeTag(FGameplayTag Value);
	static FScopedValue MakeObject(UObject* Value);
	static FScopedValue MakeStruct(const UScriptStruct* StructType, const void* SrcMemory);

	template<typename TStruct>
	static FScopedValue MakeStruct(const TStruct& InStruct)
	{
		return MakeStruct(TBaseStructure<TStruct>::Get(), &InStruct);
	}

	bool TryGetBool(bool& OutValue) const;
	bool TryGetInt32(int32& OutValue) const;
	bool TryGetInt64(int64& OutValue) const;
	bool TryGetDouble(double& OutValue) const;
	bool TryGetFloat(float& OutValue) const;
	bool TryGetTag(FGameplayTag& OutValue) const;
	bool TryGetObject(UObject*& OutValue) const;
	bool CopyStructTo(const UScriptStruct* ExpectedType, void* OutMemory) const;

	const UScriptStruct* GetStructType() const;
	const void* GetStructMemory() const;

	bool Equals(const FScopedValue& Other) const;
	void AddReferencedObjects(FReferenceCollector& Collector);
};

/**
 * Non-owning zero-copy read view passed into callbacks for generic script/C++ adapters.
 * Valid only for the duration of the synchronous callback invocation.
 */
struct SCOPEDHUBRUNTIME_API FScopedValueView
{
	EScopedValueKind Kind = EScopedValueKind::Empty;
	const FScopedValue* ValuePtr = nullptr;

	FScopedValueView() = default;
	explicit FScopedValueView(const FScopedValue& InValue)
		: Kind(InValue.Kind)
		, ValuePtr(&InValue)
	{
	}

	bool IsValid() const { return ValuePtr != nullptr && Kind != EScopedValueKind::Empty; }
	bool IsEmpty() const { return Kind == EScopedValueKind::Empty; }
	bool AsBool() const;
	int32 AsInt32() const;
	int64 AsInt64() const;
	double AsDouble() const;
	float AsFloat() const { return static_cast<float>(AsDouble()); }
	FGameplayTag AsTag() const;
	UObject* AsObject() const;
	const UScriptStruct* GetStructType() const;
	const void* GetStructMemory() const;
};
