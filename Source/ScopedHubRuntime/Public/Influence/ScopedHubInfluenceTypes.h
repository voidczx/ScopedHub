// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ScopedHubTypes.h"
#include "ScopedHubValue.h"
#include "ScopedHubInfluenceTypes.generated.h"

/**
 * Deterministic modifier operations for Aggregator channels.
 * Numeric channels (Double / Int32 / Int64) evaluate in order:
 *   Base -> + Sum(Add) -> * Prod(Multiply) -> ClampMin -> ClampMax -> Override (highest Priority, then latest HandleId).
 * Non-numeric priority-stack channels (GameplayTag / WeakObject / InstancedStruct) support Override only.
 */
UENUM(BlueprintType)
enum class EScopedAggregatorOp : uint8
{
	Add = 0,
	Multiply,
	ClampMin,
	ClampMax,
	Override
};

/** Diagnostic snapshot describing a single active lease on a Gate channel. */
struct SCOPEDHUBRUNTIME_API FScopedGateLeaseInfo
{
	FScopedHubHandle Handle;
	TWeakObjectPtr<UObject> Owner;
	FName Reason = NAME_None;
};

/** Diagnostic snapshot describing a single active modifier on an Aggregator channel. */
struct SCOPEDHUBRUNTIME_API FScopedAggregatorModifierInfo
{
	FScopedHubHandle Handle;
	TWeakObjectPtr<UObject> Owner;
	EScopedAggregatorOp Op = EScopedAggregatorOp::Add;
	int32 Priority = 0;
	FName Reason = NAME_None;
	FScopedValue Magnitude;
};

namespace ScopedHubInfluence
{
	inline bool IsNumericAggregatorKind(EScopedValueKind Kind)
	{
		return Kind == EScopedValueKind::Int32
			|| Kind == EScopedValueKind::Int64
			|| Kind == EScopedValueKind::Double;
	}

	inline bool IsValidAggregatorKind(EScopedValueKind Kind)
	{
		return Kind == EScopedValueKind::Int32
			|| Kind == EScopedValueKind::Int64
			|| Kind == EScopedValueKind::Double
			|| Kind == EScopedValueKind::GameplayTag
			|| Kind == EScopedValueKind::WeakObject
			|| Kind == EScopedValueKind::InstancedStruct;
	}

	inline bool IsOpAllowedForKind(EScopedValueKind Kind, EScopedAggregatorOp Op)
	{
		if (IsNumericAggregatorKind(Kind))
		{
			return true;
		}
		if (IsValidAggregatorKind(Kind))
		{
			return Op == EScopedAggregatorOp::Override;
		}
		return false;
	}
}
