// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubValue.h"
#include "ScopedHubModule.h"

namespace ScopedHubPrivate
{
	static const TCHAR* ValueKindToString(EScopedValueKind Kind)
	{
		switch (Kind)
		{
		case EScopedValueKind::Empty:           return TEXT("Empty");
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

	static const TCHAR* CategoryToString(EScopedChannelCategory Category)
	{
		switch (Category)
		{
		case EScopedChannelCategory::Unspecified: return TEXT("Unspecified");
		case EScopedChannelCategory::Signal:      return TEXT("Signal");
		case EScopedChannelCategory::State:       return TEXT("State");
		case EScopedChannelCategory::Aggregator:  return TEXT("Aggregator");
		case EScopedChannelCategory::Gate:        return TEXT("Gate");
		case EScopedChannelCategory::Query:       return TEXT("Query");
		default:                                  return TEXT("Unknown");
		}
	}
}

FString FScopedChannelSchema::ToDebugString() const
{
	if (ValueKind == EScopedValueKind::InstancedStruct)
	{
		const FString StructName = StructType.IsValid() ? StructType->GetName() : TEXT("None");
		return FString::Printf(TEXT("[%s | %s(%s)]"),
			ScopedHubPrivate::CategoryToString(Category),
			ScopedHubPrivate::ValueKindToString(ValueKind),
			*StructName);
	}
	return FString::Printf(TEXT("[%s | %s]"),
		ScopedHubPrivate::CategoryToString(Category),
		ScopedHubPrivate::ValueKindToString(ValueKind));
}

void FScopedValue::Reset()
{
	Kind = EScopedValueKind::Empty;
	Primitive.Int64Val = 0;
	TagVal = FGameplayTag();
	ObjectVal.Reset();
	StructVal.Reset();
}

FScopedValue FScopedValue::MakeBool(bool Value)
{
	FScopedValue Out;
	Out.Kind = EScopedValueKind::Bool;
	Out.Primitive.bBool = Value;
	return Out;
}

FScopedValue FScopedValue::MakeInt32(int32 Value)
{
	FScopedValue Out;
	Out.Kind = EScopedValueKind::Int32;
	Out.Primitive.Int32Val = Value;
	return Out;
}

FScopedValue FScopedValue::MakeInt64(int64 Value)
{
	FScopedValue Out;
	Out.Kind = EScopedValueKind::Int64;
	Out.Primitive.Int64Val = Value;
	return Out;
}

FScopedValue FScopedValue::MakeDouble(double Value)
{
	FScopedValue Out;
	Out.Kind = EScopedValueKind::Double;
	Out.Primitive.DoubleVal = Value;
	return Out;
}

FScopedValue FScopedValue::MakeTag(FGameplayTag Value)
{
	FScopedValue Out;
	Out.Kind = EScopedValueKind::GameplayTag;
	Out.TagVal = Value;
	return Out;
}

FScopedValue FScopedValue::MakeObject(UObject* Value)
{
	FScopedValue Out;
	Out.Kind = EScopedValueKind::WeakObject;
	Out.ObjectVal = Value;
	return Out;
}

FScopedValue FScopedValue::MakeStruct(const UScriptStruct* StructType, const void* SrcMemory)
{
	FScopedValue Out;
	if (!StructType || !SrcMemory)
	{
		UE_LOG(LogScopedHub, Error, TEXT("[FScopedValue::MakeStruct] Invalid StructType or SrcMemory."));
		return Out;
	}
	Out.Kind = EScopedValueKind::InstancedStruct;
	Out.StructVal.InitializeAs(StructType, StaticCast<const uint8*>(SrcMemory));
	return Out;
}

bool FScopedValue::TryGetBool(bool& OutValue) const
{
	if (Kind != EScopedValueKind::Bool)
	{
		return false;
	}
	OutValue = Primitive.bBool;
	return true;
}

bool FScopedValue::TryGetInt32(int32& OutValue) const
{
	if (Kind != EScopedValueKind::Int32)
	{
		return false;
	}
	OutValue = Primitive.Int32Val;
	return true;
}

bool FScopedValue::TryGetInt64(int64& OutValue) const
{
	if (Kind != EScopedValueKind::Int64)
	{
		return false;
	}
	OutValue = Primitive.Int64Val;
	return true;
}

bool FScopedValue::TryGetDouble(double& OutValue) const
{
	if (Kind != EScopedValueKind::Double)
	{
		return false;
	}
	OutValue = Primitive.DoubleVal;
	return true;
}

bool FScopedValue::TryGetFloat(float& OutValue) const
{
	if (Kind != EScopedValueKind::Double)
	{
		return false;
	}
	OutValue = static_cast<float>(Primitive.DoubleVal);
	return true;
}

bool FScopedValue::TryGetTag(FGameplayTag& OutValue) const
{
	if (Kind != EScopedValueKind::GameplayTag)
	{
		return false;
	}
	OutValue = TagVal;
	return true;
}

bool FScopedValue::TryGetObject(UObject*& OutValue) const
{
	if (Kind != EScopedValueKind::WeakObject)
	{
		return false;
	}
	UObject* Resolved = ObjectVal.Get();
	OutValue = IsValid(Resolved) ? Resolved : nullptr;
	return true;
}

bool FScopedValue::CopyStructTo(const UScriptStruct* ExpectedType, void* OutMemory) const
{
	if (Kind != EScopedValueKind::InstancedStruct || !StructVal.IsValid() || !ExpectedType || !OutMemory)
	{
		return false;
	}
	if (StructVal.GetScriptStruct() != ExpectedType)
	{
		return false;
	}
	ExpectedType->CopyScriptStruct(OutMemory, StructVal.GetMemory());
	return true;
}

const UScriptStruct* FScopedValue::GetStructType() const
{
	return (Kind == EScopedValueKind::InstancedStruct && StructVal.IsValid())
		? StructVal.GetScriptStruct()
		: nullptr;
}

const void* FScopedValue::GetStructMemory() const
{
	return (Kind == EScopedValueKind::InstancedStruct && StructVal.IsValid())
		? StructVal.GetMemory()
		: nullptr;
}

bool FScopedValue::Equals(const FScopedValue& Other) const
{
	if (Kind != Other.Kind)
	{
		return false;
	}
	switch (Kind)
	{
	case EScopedValueKind::Empty:
		return true;
	case EScopedValueKind::Bool:
		return Primitive.bBool == Other.Primitive.bBool;
	case EScopedValueKind::Int32:
		return Primitive.Int32Val == Other.Primitive.Int32Val;
	case EScopedValueKind::Int64:
		return Primitive.Int64Val == Other.Primitive.Int64Val;
	case EScopedValueKind::Double:
		return (FMath::IsNaN(Primitive.DoubleVal) && FMath::IsNaN(Other.Primitive.DoubleVal))
			|| (Primitive.DoubleVal == Other.Primitive.DoubleVal);
	case EScopedValueKind::GameplayTag:
		return TagVal == Other.TagVal;
	case EScopedValueKind::WeakObject:
	{
		UObject* Lhs = ObjectVal.Get();
		UObject* Rhs = Other.ObjectVal.Get();
		return (IsValid(Lhs) ? Lhs : nullptr) == (IsValid(Rhs) ? Rhs : nullptr);
	}
	case EScopedValueKind::InstancedStruct:
	{
		const UScriptStruct* LhsType = GetStructType();
		const UScriptStruct* RhsType = Other.GetStructType();
		if (LhsType != RhsType)
		{
			return false;
		}
		if (!LhsType)
		{
			return true;
		}
		return LhsType->CompareScriptStruct(StructVal.GetMemory(), Other.StructVal.GetMemory(), 0);
	}
	default:
		return false;
	}
}

void FScopedValue::AddReferencedObjects(FReferenceCollector& Collector)
{
	if (Kind == EScopedValueKind::InstancedStruct && StructVal.IsValid())
	{
		StructVal.AddStructReferencedObjects(Collector);
	}
}

bool FScopedValueView::AsBool() const
{
	return (ValuePtr && Kind == EScopedValueKind::Bool) ? ValuePtr->Primitive.bBool : false;
}

int32 FScopedValueView::AsInt32() const
{
	return (ValuePtr && Kind == EScopedValueKind::Int32) ? ValuePtr->Primitive.Int32Val : 0;
}

int64 FScopedValueView::AsInt64() const
{
	return (ValuePtr && Kind == EScopedValueKind::Int64) ? ValuePtr->Primitive.Int64Val : 0;
}

double FScopedValueView::AsDouble() const
{
	return (ValuePtr && Kind == EScopedValueKind::Double) ? ValuePtr->Primitive.DoubleVal : 0.0;
}

FGameplayTag FScopedValueView::AsTag() const
{
	return (ValuePtr && Kind == EScopedValueKind::GameplayTag) ? ValuePtr->TagVal : FGameplayTag();
}

UObject* FScopedValueView::AsObject() const
{
	if (!ValuePtr || Kind != EScopedValueKind::WeakObject)
	{
		return nullptr;
	}
	UObject* Resolved = ValuePtr->ObjectVal.Get();
	return ::IsValid(Resolved) ? Resolved : nullptr;
}

const UScriptStruct* FScopedValueView::GetStructType() const
{
	return ValuePtr ? ValuePtr->GetStructType() : nullptr;
}

const void* FScopedValueView::GetStructMemory() const
{
	return ValuePtr ? ValuePtr->GetStructMemory() : nullptr;
}
