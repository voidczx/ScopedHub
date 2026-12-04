// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "Influence/ScopedHubInfluenceKeys.h"
#include "Observe/ScopedHubObserveKeys.h"
#include "ScopedHubSubsystem.h"
#include "Tests/ScopedHubTestCommon.h"
#include "Tests/ScopedHubTestTypes.h"

#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "UObject/UObjectGlobals.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace ScopedHubInfluenceTestsPrivate
{
	using FTestWorldGuard = ScopedHubTestCommon::FTestWorldGuard;

	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_GateMove, "ScopedHub.InfluenceTest.GateMove");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_GateHostDestroy, "ScopedHub.InfluenceTest.GateHostDestroy");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AggDouble, "ScopedHub.InfluenceTest.AggDouble");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AggInt32, "ScopedHub.InfluenceTest.AggInt32");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AggInt64, "ScopedHub.InfluenceTest.AggInt64");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AggMountOrder, "ScopedHub.InfluenceTest.AggMountOrder");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AggPureOverride, "ScopedHub.InfluenceTest.AggPureOverride");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AggTag, "ScopedHub.InfluenceTest.AggTag");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AggObject, "ScopedHub.InfluenceTest.AggObject");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AggStruct, "ScopedHub.InfluenceTest.AggStruct");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AggBoolRejected, "ScopedHub.InfluenceTest.AggBoolRejected");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AtomicState, "ScopedHub.InfluenceTest.AtomicState");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AtomicGate, "ScopedHub.InfluenceTest.AtomicGate");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_AtomicAgg, "ScopedHub.InfluenceTest.AtomicAgg");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_CycleGate, "ScopedHub.InfluenceTest.CycleGate");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_CycleAgg, "ScopedHub.InfluenceTest.CycleAgg");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_CycleState, "ScopedHub.InfluenceTest.CycleState");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_CycleSig, "ScopedHub.InfluenceTest.CycleSig");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_RevGate, "ScopedHub.InfluenceTest.RevGate");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_RevAgg, "ScopedHub.InfluenceTest.RevAgg");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_ValCamDefault, "ScopedHub.InfluenceTest.ValCamDefault");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_ValCamADS, "ScopedHub.InfluenceTest.ValCamADS");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Inf_ValCamCinematic, "ScopedHub.InfluenceTest.ValCamCinematic");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2BGateRefCountReasonAndHostDestroyTest,
	"ScopedHub.Stage2B.GateRefCountReasonAndHostDestroy",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2BGateRefCountReasonAndHostDestroyTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubInfluenceTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	const int32 BaselineHosts = Hub->GetActiveHostCount();

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* ExternalOwner = Guard.World->SpawnActor<AActor>();
	AActor* SourceA = Guard.World->SpawnActor<AActor>();
	AActor* SourceB = Guard.World->SpawnActor<AActor>();

	// 1. Cold read: false, 0 leases, 0 host buckets allocated.
	TestFalse(TEXT("Cold IsGateActive == false"), Hub->IsGateActive(Host, Tag_Inf_GateMove));
	TestEqual(TEXT("Cold LeaseCount == 0"), Hub->GetGateLeaseCount(Host, Tag_Inf_GateMove), 0);
	TestEqual(TEXT("Cold read allocates zero HostBuckets"), Hub->GetActiveHostCount(), BaselineHosts);

	// 2. SubscribeGate replay semantics: bReplayCurrent=true always replays current bool (even false).
	TArray<bool> ReplayLog;
	FScopedHubHandle SubReplay = Hub->SubscribeGate(Host, Tag_Inf_GateMove, ExternalOwner, [&](bool bActive)
	{
		ReplayLog.Add(bActive);
	}, /* bReplayCurrent = */ true);
	TestEqual(TEXT("Replay=true replays initial false"), ReplayLog.Num(), 1);
	TestFalse(TEXT("Replayed value is false"), ReplayLog[0]);

	TArray<bool> EdgeOnlyLog;
	FScopedHubHandle SubEdge = Hub->SubscribeGate(Host, Tag_Inf_GateMove, ExternalOwner, [&](bool bActive)
	{
		EdgeOnlyLog.Add(bActive);
	}, /* bReplayCurrent = */ false);
	TestEqual(TEXT("Replay=false does not fire on subscribe"), EdgeOnlyLog.Num(), 0);

	// 3. Ref-counted leases: 0->1 fires true; 1->2->3 and 3->2->1 are idempotent; 1->0 fires false.
	FScopedHubHandle LeaseA1 = Hub->AcquireGate(Host, Tag_Inf_GateMove, SourceA, FName(TEXT("Stun")));
	FScopedHubHandle LeaseA2 = Hub->AcquireGate(Host, Tag_Inf_GateMove, SourceA, FName(TEXT("Root")));
	FScopedHubHandle LeaseB1 = Hub->AcquireGate(Host, Tag_Inf_GateMove, SourceB, FName(TEXT("Cutscene")));

	TestTrue(TEXT("Gate active after 3 leases"), Hub->IsGateActive(Host, Tag_Inf_GateMove));
	TestEqual(TEXT("LeaseCount == 3"), Hub->GetGateLeaseCount(Host, Tag_Inf_GateMove), 3);
	TestEqual(TEXT("ReplayLog fired once for 0->1"), ReplayLog.Num(), 2);
	TestTrue(TEXT("ReplayLog[1] == true"), ReplayLog[1]);
	TestEqual(TEXT("EdgeOnlyLog fired once for 0->1"), EdgeOnlyLog.Num(), 1);
	TestTrue(TEXT("EdgeOnlyLog[0] == true"), EdgeOnlyLog[0]);

	// 4. Reason diagnostics.
	TArray<FScopedGateLeaseInfo> Leases;
	Hub->GetGateLeases(Host, Tag_Inf_GateMove, Leases);
	TestEqual(TEXT("GetGateLeases returns 3 entries"), Leases.Num(), 3);
	bool bFoundStun = false;
	bool bFoundCutscene = false;
	for (const FScopedGateLeaseInfo& Info : Leases)
	{
		if (Info.Reason == FName(TEXT("Stun")) && Info.Owner.Get() == SourceA) { bFoundStun = true; }
		if (Info.Reason == FName(TEXT("Cutscene")) && Info.Owner.Get() == SourceB) { bFoundCutscene = true; }
	}
	TestTrue(TEXT("Found Stun reason owned by SourceA"), bFoundStun);
	TestTrue(TEXT("Found Cutscene reason owned by SourceB"), bFoundCutscene);

	// Release LeaseA1 (3->2) and RevokeByOwner(SourceA) (2->1): still active, no false callback yet.
	Hub->Revoke(LeaseA1);
	TestEqual(TEXT("LeaseCount == 2"), Hub->GetGateLeaseCount(Host, Tag_Inf_GateMove), 2);
	Hub->RevokeByOwner(SourceA);
	TestEqual(TEXT("LeaseCount == 1 after RevokeByOwner(SourceA)"), Hub->GetGateLeaseCount(Host, Tag_Inf_GateMove), 1);
	TestTrue(TEXT("Still active due to SourceB"), Hub->IsGateActive(Host, Tag_Inf_GateMove));
	TestEqual(TEXT("No false callback while SourceB holds lock"), EdgeOnlyLog.Num(), 1);

	// Release last lease LeaseB1 (1->0): fires false.
	Hub->Revoke(LeaseB1);
	TestFalse(TEXT("Inactive after last lease revoked"), Hub->IsGateActive(Host, Tag_Inf_GateMove));
	TestEqual(TEXT("EdgeOnlyLog received false"), EdgeOnlyLog.Num(), 2);
	TestFalse(TEXT("EdgeOnlyLog[1] == false"), EdgeOnlyLog[1]);

	Hub->Revoke(SubReplay);
	Hub->Revoke(SubEdge);
	TestEqual(TEXT("HostBucket pruned after all leases and subscribers removed"), Hub->GetActiveHostCount(), BaselineHosts);

	// 5. Non-teardown HostDestroy (Option B consistency): external live subscriber gets false; attached comp skipped; re-entrant Acquire refused.
	AActor* DyingHost = Guard.World->SpawnActor<AActor>();
	UScopedHubTestComponent* AttachedComp = NewObject<UScopedHubTestComponent>(DyingHost);
	AttachedComp->RegisterComponent();

	int32 ExternalFalseCount = 0;
	int32 AttachedCallbackCount = 0;
	bool bReentrantAcquireSucceeded = true;

	Hub->AcquireGate(DyingHost, Tag_Inf_GateHostDestroy, SourceB, FName(TEXT("LockBeforeDestroy")));
	Hub->SubscribeGate(DyingHost, Tag_Inf_GateHostDestroy, ExternalOwner, [&](bool bActive)
	{
		if (!bActive)
		{
			++ExternalFalseCount;
			AddExpectedError(TEXT("currently being destroyed"), EAutomationExpectedErrorFlags::Contains, 1);
			const FScopedHubHandle BadLease = Hub->AcquireGate(DyingHost, Tag_Inf_GateHostDestroy, SourceA, FName(TEXT("Reentrant")));
			bReentrantAcquireSucceeded = BadLease.IsValid();
		}
	}, /* bReplayCurrent = */ false);
	Hub->SubscribeGate(DyingHost, Tag_Inf_GateHostDestroy, AttachedComp, [&](bool)
	{
		++AttachedCallbackCount;
	}, /* bReplayCurrent = */ false);

	DyingHost->Destroy();
	TestEqual(TEXT("External subscriber received false on HostDestroy"), ExternalFalseCount, 1);
	TestEqual(TEXT("Attached component subscriber skipped on HostDestroy"), AttachedCallbackCount, 0);
	TestFalse(TEXT("Re-entrant AcquireGate onto dying Host refused"), bReentrantAcquireSucceeded);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2BAggregatorNumericPipelineAndSafetyTest,
	"ScopedHub.Stage2B.AggregatorNumericPipelineAndSafety",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2BAggregatorNumericPipelineAndSafetyTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubInfluenceTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();

	// 1. Double pipeline: Base(100) + Add(20) + Add(30) = 150 -> * 2.0 * 0.5 = 150 -> * 2.0 = 300.
	TestTrue(TEXT("Set Double Base 100"), Hub->SetAggregatorBaseDouble(Host, Tag_Inf_AggDouble, 100.0));
	FScopedHubHandle Add1 = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggDouble, EScopedAggregatorOp::Add, 20.0);
	FScopedHubHandle Mul1 = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggDouble, EScopedAggregatorOp::Multiply, 2.0);
	FScopedHubHandle Add2 = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggDouble, EScopedAggregatorOp::Add, 30.0);

	double OutDouble = 0.0;
	TestTrue(TEXT("TryGet Double"), Hub->TryGetAggregatorDouble(Host, Tag_Inf_AggDouble, OutDouble));
	TestEqual(TEXT("(100 + 20 + 30) * 2.0 == 300.0 (registration order independent)"), OutDouble, 300.0);

	// 2. ClampMin / ClampMax order & conflict resolution (ClampMax safety ceiling wins when ClampMin > ClampMax).
	FScopedHubHandle ClampMax200 = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggDouble, EScopedAggregatorOp::ClampMax, 200.0);
	Hub->TryGetAggregatorDouble(Host, Tag_Inf_AggDouble, OutDouble);
	TestEqual(TEXT("Clamped down to 200"), OutDouble, 200.0);

	FScopedHubHandle ClampMin250 = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggDouble, EScopedAggregatorOp::ClampMin, 250.0);
	Hub->TryGetAggregatorDouble(Host, Tag_Inf_AggDouble, OutDouble);
	TestEqual(TEXT("ClampMin(250) vs ClampMax(200) -> ClampMax(200) wins"), OutDouble, 200.0);

	// 3. Override trumps Add/Multiply/Clamp; highest Priority wins; equal Priority -> latest HandleId wins.
	FScopedHubHandle OvLow = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggDouble, EScopedAggregatorOp::Override, 10.0, /* Priority = */ 5);
	Hub->TryGetAggregatorDouble(Host, Tag_Inf_AggDouble, OutDouble);
	TestEqual(TEXT("Override(10, P5) trumps ClampMax(200)"), OutDouble, 10.0);

	FScopedHubHandle OvHigh1 = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggDouble, EScopedAggregatorOp::Override, 50.0, /* Priority = */ 10);
	FScopedHubHandle OvHigh2 = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggDouble, EScopedAggregatorOp::Override, 75.0, /* Priority = */ 10);
	Hub->TryGetAggregatorDouble(Host, Tag_Inf_AggDouble, OutDouble);
	TestEqual(TEXT("Equal priority P10 tie-breaker: latest HandleId (75) wins"), OutDouble, 75.0);

	Hub->Revoke(OvHigh2);
	Hub->TryGetAggregatorDouble(Host, Tag_Inf_AggDouble, OutDouble);
	TestEqual(TEXT("Fallback to OvHigh1 (50)"), OutDouble, 50.0);

	Hub->Revoke(OvHigh1);
	Hub->Revoke(OvLow);
	Hub->Revoke(ClampMin250);
	Hub->Revoke(ClampMax200);
	Hub->Revoke(Add1);
	Hub->Revoke(Add2);
	Hub->Revoke(Mul1);
	Hub->TryGetAggregatorDouble(Host, Tag_Inf_AggDouble, OutDouble);
	TestEqual(TEXT("Back to Base (100.0)"), OutDouble, 100.0);

	// 4. NaN rejection.
	AddExpectedError(TEXT("Rejected NaN"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("SetBase rejects NaN"), Hub->SetAggregatorBaseDouble(Host, Tag_Inf_AggDouble, std::numeric_limits<double>::quiet_NaN()));
	TestFalse(TEXT("AddModifier rejects NaN"), Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggDouble, EScopedAggregatorOp::Add, std::numeric_limits<double>::quiet_NaN()).IsValid());

	// 5. Int32 & Int64 saturation safety.
	Hub->SetAggregatorBaseInt32(Host, Tag_Inf_AggInt32, MAX_int32 - 10);
	Hub->AddAggregatorModifierInt32(Host, Tag_Inf_AggInt32, EScopedAggregatorOp::Add, 1000);
	int32 OutInt32 = 0;
	TestTrue(TEXT("TryGet Int32"), Hub->TryGetAggregatorInt32(Host, Tag_Inf_AggInt32, OutInt32));
	TestEqual(TEXT("Int32 saturates at MAX_int32"), OutInt32, MAX_int32);

	Hub->SetAggregatorBaseInt64(Host, Tag_Inf_AggInt64, MAX_int64 / 2);
	Hub->AddAggregatorModifierInt64(Host, Tag_Inf_AggInt64, EScopedAggregatorOp::Multiply, 4);
	int64 OutInt64 = 0;
	TestTrue(TEXT("TryGet Int64"), Hub->TryGetAggregatorInt64(Host, Tag_Inf_AggInt64, OutInt64));
	TestEqual(TEXT("Int64 saturates at MAX_int64"), OutInt64, MAX_int64);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2BAggregatorMountOrderHostBaseAndOnClearedTest,
	"ScopedHub.Stage2B.AggregatorMountOrderHostBaseAndOnCleared",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2BAggregatorMountOrderHostBaseAndOnClearedTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubInfluenceTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* BuffOwner = Guard.World->SpawnActor<AActor>();
	AActor* HealthOwner = Guard.World->SpawnActor<AActor>();
	AActor* ListenerOwner = Guard.World->SpawnActor<AActor>();

	// 1. Buff mounts BEFORE Base exists: modifiers queue safely, Absent until Base arrives.
	FScopedHubHandle AddMod = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggMountOrder, EScopedAggregatorOp::Add, 20.0, 0, BuffOwner);
	FScopedHubHandle MulMod = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AggMountOrder, EScopedAggregatorOp::Multiply, 2.0, 0, BuffOwner);
	TestFalse(TEXT("Absent before Base is set"), Hub->HasAggregatorValue(Host, Tag_Inf_AggMountOrder));
	TestEqual(TEXT("2 queued modifiers"), Hub->GetAggregatorModifierCount(Host, Tag_Inf_AggMountOrder), 2);

	TArray<double> ReceivedValues;
	int32 ClearedCount = 0;
	Hub->SubscribeAggregatorDouble(
		Host, Tag_Inf_AggMountOrder, ListenerOwner,
		[&](double Val) { ReceivedValues.Add(Val); },
		/* bReplayCurrent = */ true,
		[&]() { ++ClearedCount; });
	TestEqual(TEXT("Replay=true stays silent while Absent"), ReceivedValues.Num(), 0);

	// 2. HealthComp mounts later and sets Base=100 -> immediately computes (100+20)*2 = 240!
	TestTrue(TEXT("Set Base 100"), Hub->SetAggregatorBaseDouble(Host, Tag_Inf_AggMountOrder, 100.0, HealthOwner));
	TestTrue(TEXT("Present after Base set"), Hub->HasAggregatorValue(Host, Tag_Inf_AggMountOrder));
	TestEqual(TEXT("Received 1 value"), ReceivedValues.Num(), 1);
	TestEqual(TEXT("Effective value == 240.0"), ReceivedValues[0], 240.0);

	// 3. ClearAggregatorBase ownership guard + Present -> Absent triggers OnCleared (modifiers remain queued).
	TestFalse(TEXT("ClearBase with wrong owner rejected"), Hub->ClearAggregatorBase(Host, Tag_Inf_AggMountOrder, BuffOwner));
	TestTrue(TEXT("Still present after rejected clear"), Hub->HasAggregatorValue(Host, Tag_Inf_AggMountOrder));

	TestTrue(TEXT("ClearBase with matching owner succeeds"), Hub->ClearAggregatorBase(Host, Tag_Inf_AggMountOrder, HealthOwner));
	TestFalse(TEXT("Absent after ClearBase"), Hub->HasAggregatorValue(Host, Tag_Inf_AggMountOrder));
	TestEqual(TEXT("OnCleared fired once"), ClearedCount, 1);
	TestEqual(TEXT("Modifiers still queued waiting for next Base"), Hub->GetAggregatorModifierCount(Host, Tag_Inf_AggMountOrder), 2);

	// Re-setting Base re-applies queued modifiers immediately.
	Hub->SetAggregatorBaseDouble(Host, Tag_Inf_AggMountOrder, 50.0, HealthOwner);
	TestEqual(TEXT("Re-applied (50+20)*2 == 140"), ReceivedValues.Last(), 140.0);

	Hub->Revoke(AddMod);
	Hub->Revoke(MulMod);

	// 4. Pure Override without Base: Present immediately, HasAggregatorBase stays false until SetBase, OnCleared on revoke.
	int32 PureCleared = 0;
	FGameplayTag LastTag;
	Hub->SubscribeAggregatorTag(
		Host, Tag_Inf_AggPureOverride, ListenerOwner,
		[&](FGameplayTag Tag) { LastTag = Tag; },
		true,
		[&]() { ++PureCleared; });

	FScopedHubHandle Ov = Hub->AddAggregatorModifierTag(Host, Tag_Inf_AggPureOverride, EScopedAggregatorOp::Override, Tag_Inf_ValCamADS, 10, BuffOwner);
	TestTrue(TEXT("Pure Override is Present without Base"), Hub->HasAggregatorValue(Host, Tag_Inf_AggPureOverride));
	TestFalse(TEXT("HasAggregatorBase distinguishes Override-only from real Base"), Hub->HasAggregatorBase(Host, Tag_Inf_AggPureOverride));
	TestEqual(TEXT("Received ADS tag"), LastTag, Tag_Inf_ValCamADS.GetTag());

	TestTrue(TEXT("Setting Base under active Override sets HasAggregatorBase without overwriting winning Override"),
		Hub->SetAggregatorBaseTag(Host, Tag_Inf_AggPureOverride, Tag_Inf_ValCamDefault, HealthOwner));
	TestTrue(TEXT("HasAggregatorBase true after SetBase"), Hub->HasAggregatorBase(Host, Tag_Inf_AggPureOverride));
	TestEqual(TEXT("Winning Override still active after SetBase"), LastTag, Tag_Inf_ValCamADS.GetTag());

	TestTrue(TEXT("ClearBase restores Override-only state"), Hub->ClearAggregatorBase(Host, Tag_Inf_AggPureOverride, HealthOwner));
	TestFalse(TEXT("HasAggregatorBase false after ClearBase"), Hub->HasAggregatorBase(Host, Tag_Inf_AggPureOverride));
	TestTrue(TEXT("HasAggregatorValue still true while Override active"), Hub->HasAggregatorValue(Host, Tag_Inf_AggPureOverride));

	Hub->Revoke(Ov);
	TestFalse(TEXT("Absent after Override revoked"), Hub->HasAggregatorValue(Host, Tag_Inf_AggPureOverride));
	TestEqual(TEXT("OnCleared fired for pure Override revoke"), PureCleared, 1);

	// 5. Non-teardown HostDestroy fires OnCleared to live external subscriber and skips attached component.
	AActor* DyingHost = Guard.World->SpawnActor<AActor>();
	UScopedHubTestComponent* AttachedComp = NewObject<UScopedHubTestComponent>(DyingHost);
	AttachedComp->RegisterComponent();

	int32 ExternalDestroyCleared = 0;
	int32 AttachedDestroyCleared = 0;
	Hub->SetAggregatorBaseDouble(DyingHost, Tag_Inf_AggMountOrder, 10.0, HealthOwner);
	Hub->SubscribeAggregatorDouble(DyingHost, Tag_Inf_AggMountOrder, ListenerOwner, [](double) {}, false, [&]() { ++ExternalDestroyCleared; });
	Hub->SubscribeAggregatorDouble(DyingHost, Tag_Inf_AggMountOrder, AttachedComp, [](double) {}, false, [&]() { ++AttachedDestroyCleared; });

	DyingHost->Destroy();
	TestEqual(TEXT("External subscriber received OnCleared on HostDestroy"), ExternalDestroyCleared, 1);
	TestEqual(TEXT("Attached subscriber skipped on HostDestroy"), AttachedDestroyCleared, 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2BAggregatorPriorityOverrideNonNumericAndGCTest,
	"ScopedHub.Stage2B.AggregatorPriorityOverrideNonNumericAndGC",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2BAggregatorPriorityOverrideNonNumericAndGCTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubInfluenceTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* TargetA = Guard.World->SpawnActor<AActor>();
	AActor* TargetB = Guard.World->SpawnActor<AActor>();

	// 1. Bool explicitly rejected on Aggregator.
	AddExpectedError(TEXT("Invalid schema"), EAutomationExpectedErrorFlags::Contains, 1);
	FScopedChannelSchema BadBoolSchema{ EScopedChannelCategory::Aggregator, EScopedValueKind::Bool, nullptr };
	TestFalse(TEXT("RegisterChannelSchema rejects Bool Aggregator"), Hub->RegisterChannelSchema(Tag_Inf_AggBoolRejected, BadBoolSchema));

	AddExpectedError(TEXT("Bool is not supported"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("SetAggregatorBaseValue rejects Bool"), Hub->SetAggregatorBaseValue(Host, Tag_Inf_AggBoolRejected, FScopedValue::MakeBool(true)));
	TestFalse(TEXT("AddAggregatorModifierValue rejects Bool"), Hub->AddAggregatorModifierValue(Host, Tag_Inf_AggBoolRejected, EScopedAggregatorOp::Override, FScopedValue::MakeBool(true)).IsValid());

	// 2. GameplayTag priority stack + non-Override Op rejection.
	Hub->SetAggregatorBaseTag(Host, Tag_Inf_AggTag, Tag_Inf_ValCamDefault);
	AddExpectedError(TEXT("only Override is supported"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Add Op rejected on Tag Aggregator"), Hub->AddAggregatorModifierTag(Host, Tag_Inf_AggTag, EScopedAggregatorOp::Add, Tag_Inf_ValCamADS).IsValid());

	FScopedHubHandle AdsHandle = Hub->AddAggregatorModifierTag(Host, Tag_Inf_AggTag, EScopedAggregatorOp::Override, Tag_Inf_ValCamADS, 10);
	FScopedHubHandle CineHandle = Hub->AddAggregatorModifierTag(Host, Tag_Inf_AggTag, EScopedAggregatorOp::Override, Tag_Inf_ValCamCinematic, 100);
	FGameplayTag OutTag;
	TestTrue(TEXT("TryGet Tag"), Hub->TryGetAggregatorTag(Host, Tag_Inf_AggTag, OutTag));
	TestEqual(TEXT("Cinematic (P100) wins"), OutTag, Tag_Inf_ValCamCinematic.GetTag());

	Hub->Revoke(CineHandle);
	Hub->TryGetAggregatorTag(Host, Tag_Inf_AggTag, OutTag);
	TestEqual(TEXT("Fallback to ADS (P10)"), OutTag, Tag_Inf_ValCamADS.GetTag());

	Hub->Revoke(AdsHandle);
	Hub->TryGetAggregatorTag(Host, Tag_Inf_AggTag, OutTag);
	TestEqual(TEXT("Fallback to Base Default"), OutTag, Tag_Inf_ValCamDefault.GetTag());

	// 3. WeakObject priority override.
	Hub->SetAggregatorBaseObject(Host, Tag_Inf_AggObject, TargetA);
	FScopedHubHandle ObjOv = Hub->AddAggregatorModifierObject(Host, Tag_Inf_AggObject, EScopedAggregatorOp::Override, TargetB, 20);
	UObject* OutObj = nullptr;
	TestTrue(TEXT("TryGet Object"), Hub->TryGetAggregatorObject(Host, Tag_Inf_AggObject, OutObj));
	TestEqual(TEXT("TargetB wins"), OutObj, static_cast<UObject*>(TargetB));
	Hub->Revoke(ObjOv);
	Hub->TryGetAggregatorObject(Host, Tag_Inf_AggObject, OutObj);
	TestEqual(TEXT("Fallback to TargetA"), OutObj, static_cast<UObject*>(TargetA));

	// 4. UStruct priority override + GC safety on strong UObject* field inside UStruct.
	UScopedHubTestObject* TransientRef = NewObject<UScopedHubTestObject>(GetTransientPackage());
	TWeakObjectPtr<UScopedHubTestObject> WeakRef(TransientRef);

	FScopedHubTestPayload StructMod;
	StructMod.Count = 42;
	StructMod.Label = FName(TEXT("CameraProfile"));
	StructMod.ReferencedObject = TransientRef;
	FScopedHubHandle StructHandle = Hub->AddAggregatorModifierStruct<FScopedHubTestPayload>(Host, Tag_Inf_AggStruct, EScopedAggregatorOp::Override, StructMod, 50);

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestTrue(TEXT("AddReferencedObjects keeps Struct UObject* alive through GC"), WeakRef.IsValid());

	FScopedHubTestPayload OutStruct;
	TestTrue(TEXT("TryGet Struct after GC"), Hub->TryGetAggregatorStruct<FScopedHubTestPayload>(Host, Tag_Inf_AggStruct, OutStruct));
	TestEqual(TEXT("Struct Count == 42"), OutStruct.Count, 42);
	TestEqual(TEXT("Struct ReferencedObject preserved through GC"), OutStruct.ReferencedObject.Get(), static_cast<UObject*>(TransientRef));

	Hub->Revoke(StructHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2BInPlaceUpdateAndAtomicOwnerRevokeTest,
	"ScopedHub.Stage2B.InPlaceUpdateAndAtomicOwnerRevoke",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2BInPlaceUpdateAndAtomicOwnerRevokeTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubInfluenceTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* OwnerA = Guard.World->SpawnActor<AActor>();
	AActor* ExternalListener = Guard.World->SpawnActor<AActor>();

	// 1. In-place UpdateAggregatorModifier: zero flicker (120 -> 150 directly, never 100).
	Hub->SetAggregatorBaseDouble(Host, Tag_Inf_AtomicAgg, 100.0);
	FScopedHubHandle Mod1 = Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AtomicAgg, EScopedAggregatorOp::Add, 20.0, 0, OwnerA, FName(TEXT("Aura")));

	TArray<double> AggEvents;
	Hub->SubscribeAggregatorDouble(Host, Tag_Inf_AtomicAgg, ExternalListener, [&](double Val)
	{
		AggEvents.Add(Val);
	}, /* bReplayCurrent = */ false);

	// No-op update -> 0 callbacks.
	TestTrue(TEXT("No-op update succeeds"), Hub->UpdateAggregatorModifierDouble(Mod1, EScopedAggregatorOp::Add, 20.0, 0));
	TestEqual(TEXT("No-op update emits 0 callbacks"), AggEvents.Num(), 0);

	// Real update -> single smooth transition 120 -> 150.
	TestTrue(TEXT("In-place update succeeds"), Hub->UpdateAggregatorModifierDouble(Mod1, EScopedAggregatorOp::Add, 50.0, 0));
	TestEqual(TEXT("In-place update emits exactly 1 callback"), AggEvents.Num(), 1);
	TestEqual(TEXT("Updated value == 150.0"), AggEvents[0], 150.0);

	// 2. 3-Phase Atomic RevokeByOwner:
	// OwnerA holds 1 State + 2 Gate leases + 3 Aggregator modifiers + own subscriptions on all 3 channels.
	Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AtomicAgg, EScopedAggregatorOp::Multiply, 2.0, 0, OwnerA);
	Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AtomicAgg, EScopedAggregatorOp::Add, 10.0, 0, OwnerA);
	// Now Agg = (100 + 50 + 10) * 2 = 320.
	Hub->AcquireGate(Host, Tag_Inf_AtomicGate, OwnerA, FName(TEXT("Lock1")));
	Hub->AcquireGate(Host, Tag_Inf_AtomicGate, OwnerA, FName(TEXT("Lock2")));
	Hub->SetStateInt32(Host, Tag_Inf_AtomicState, 99, OwnerA);

	int32 OwnerASelfCallbacks = 0;
	Hub->SubscribeStateInt32(Host, Tag_Inf_AtomicState, OwnerA, [&](int32) { ++OwnerASelfCallbacks; }, false, [&]() { ++OwnerASelfCallbacks; });
	Hub->SubscribeGate(Host, Tag_Inf_AtomicGate, OwnerA, [&](bool) { ++OwnerASelfCallbacks; }, false);
	Hub->SubscribeAggregatorDouble(Host, Tag_Inf_AtomicAgg, OwnerA, [&](double) { ++OwnerASelfCallbacks; }, false, [&]() { ++OwnerASelfCallbacks; });

	AggEvents.Reset();
	TArray<bool> GateEvents;
	bool bObservedConsistentGateDuringStateCleared = false;
	double ObservedAggDuringStateCleared = -1.0;

	Hub->SubscribeStateInt32(Host, Tag_Inf_AtomicState, ExternalListener, [](int32) {}, false, [&]()
	{
		// Because Phase 2D committed Gate & Aggregator BEFORE any Phase 3 callbacks fire,
		// sibling queries inside State::OnCleared must already see the final post-teardown state!
		bObservedConsistentGateDuringStateCleared = !Hub->IsGateActive(Host, Tag_Inf_AtomicGate);
		Hub->TryGetAggregatorDouble(Host, Tag_Inf_AtomicAgg, ObservedAggDuringStateCleared);
	});
	Hub->SubscribeGate(Host, Tag_Inf_AtomicGate, ExternalListener, [&](bool bActive) { GateEvents.Add(bActive); }, false);

	Hub->RevokeByOwner(OwnerA);

	TestEqual(TEXT("OwnerA received ZERO callbacks during its own teardown"), OwnerASelfCallbacks, 0);
	TestTrue(TEXT("Gate already false when State::OnCleared ran (atomic Phase 2D)"), bObservedConsistentGateDuringStateCleared);
	TestEqual(TEXT("Aggregator already 100.0 when State::OnCleared ran (atomic Phase 2D)"), ObservedAggDuringStateCleared, 100.0);
	TestEqual(TEXT("External Gate listener fired ONCE (false)"), GateEvents.Num(), 1);
	TestFalse(TEXT("GateEvents[0] == false"), GateEvents[0]);
	TestEqual(TEXT("External Aggregator listener fired ONCE despite 3 removed modifiers"), AggEvents.Num(), 1);
	TestEqual(TEXT("AggEvents[0] == 100.0"), AggEvents[0], 100.0);

	// 3. Dynamic component owner sweep triggers atomic cleanup.
	UScopedHubTestComponent* DynComp = NewObject<UScopedHubTestComponent>(Host);
	DynComp->RegisterComponent();
	Hub->AcquireGate(Host, Tag_Inf_AtomicGate, DynComp, FName(TEXT("DynLock")));
	Hub->AddAggregatorModifierDouble(Host, Tag_Inf_AtomicAgg, EScopedAggregatorOp::Add, 25.0, 0, DynComp);
	TestTrue(TEXT("Gate active from DynComp"), Hub->IsGateActive(Host, Tag_Inf_AtomicGate));

	DynComp->UnregisterComponent();
	Hub->SweepInvalidComponentOwners();
	TestFalse(TEXT("Gate cleared after SweepInvalidComponentOwners"), Hub->IsGateActive(Host, Tag_Inf_AtomicGate));
	double PostSweepAgg = 0.0;
	Hub->TryGetAggregatorDouble(Host, Tag_Inf_AtomicAgg, PostSweepAgg);
	TestEqual(TEXT("Agg reverted to 100.0 after sweep"), PostSweepAgg, 100.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2BCrossChannelCycleAndSlotRevisionTest,
	"ScopedHub.Stage2B.CrossChannelCycleAndSlotRevision",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2BCrossChannelCycleAndSlotRevisionTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubInfluenceTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();

	// 1. Cross-channel cycle: Gate -> Aggregator -> State -> Signal -> Gate.
	Hub->SetSuppressCycleEnsureForTests(true);
	AddExpectedError(TEXT("MaxDispatchDepth"), EAutomationExpectedErrorFlags::Contains, 1);

	AActor* CycleOwner = Guard.World->SpawnActor<AActor>();
	Hub->SetAggregatorBaseInt32(Host, Tag_Inf_CycleAgg, 0);
	int32 CycleCounter = 0;
	bool bToggleAcquire = false;

	Hub->SubscribeGate(Host, Tag_Inf_CycleGate, nullptr, [&](bool)
	{
		++CycleCounter;
		Hub->SetAggregatorBaseInt32(Host, Tag_Inf_CycleAgg, CycleCounter);
	}, /* bReplayCurrent = */ false);

	Hub->SubscribeAggregatorInt32(Host, Tag_Inf_CycleAgg, nullptr, [&](int32 Val)
	{
		Hub->SetStateInt32(Host, Tag_Inf_CycleState, Val);
	}, /* bReplayCurrent = */ false);

	Hub->SubscribeStateInt32(Host, Tag_Inf_CycleState, nullptr, [&](int32 Val)
	{
		Hub->EmitSignalInt32(Host, Tag_Inf_CycleSig, Val);
	}, /* bReplayCurrent = */ false);

	Hub->SubscribeSignalInt32(Host, Tag_Inf_CycleSig, nullptr, [&](int32)
	{
		if (bToggleAcquire)
		{
			bToggleAcquire = false;
			Hub->AcquireGate(Host, Tag_Inf_CycleGate, CycleOwner);
		}
		else
		{
			bToggleAcquire = true;
			Hub->RevokeByOwner(CycleOwner);
		}
	});

	Hub->AcquireGate(Host, Tag_Inf_CycleGate, CycleOwner);
	TestTrue(TEXT("Cycle broke safely at MaxDispatchDepth"), CycleCounter > 1 && CycleCounter <= UScopedHubSubsystem::MaxDispatchDepth);
	Hub->SetSuppressCycleEnsureForTests(false);

	// 2. SlotRevision guard on Aggregator: Sub1 mutates same Aggregator inside callback -> Sub2 NEVER receives stale outer value.
	Hub->SetAggregatorBaseInt32(Host, Tag_Inf_RevAgg, 10);
	TArray<int32> Sub2AggValues;
	bool bSub1Mutated = false;

	Hub->SubscribeAggregatorInt32(Host, Tag_Inf_RevAgg, nullptr, [&](int32 Val)
	{
		if (Val == 20 && !bSub1Mutated)
		{
			bSub1Mutated = true;
			Hub->SetAggregatorBaseInt32(Host, Tag_Inf_RevAgg, 30);
		}
	}, false);

	Hub->SubscribeAggregatorInt32(Host, Tag_Inf_RevAgg, nullptr, [&](int32 Val)
	{
		Sub2AggValues.Add(Val);
	}, false);

	Hub->SetAggregatorBaseInt32(Host, Tag_Inf_RevAgg, 20);
	TestEqual(TEXT("Sub2 only saw latest value (30), never overwritten by stale outer 20"), Sub2AggValues.Num(), 1);
	TestEqual(TEXT("Sub2AggValues[0] == 30"), Sub2AggValues[0], 30);

	// 3. SlotRevision guard on Gate: Sub1 releases the gate inside 0->1 callback -> Sub2 sees false (latest), not stale true after false.
	TArray<bool> Sub2GateValues;
	FScopedHubHandle ReentrantLease;
	Hub->SubscribeGate(Host, Tag_Inf_RevGate, nullptr, [&](bool bActive)
	{
		if (bActive && ReentrantLease.IsValid())
		{
			FScopedHubHandle ToRelease = ReentrantLease;
			ReentrantLease.Reset();
			Hub->Revoke(ToRelease);
		}
	}, false);
	Hub->SubscribeGate(Host, Tag_Inf_RevGate, nullptr, [&](bool bActive)
	{
		Sub2GateValues.Add(bActive);
	}, false);

	// Note: Sub1 runs during AcquireGate before ReentrantLease is assigned if assigned on return;
	// test the reverse (Sub1 acquires on 1->0 release!).
	FScopedHubHandle InitialLease = Hub->AcquireGate(Host, Tag_Inf_RevGate);
	Sub2GateValues.Reset();
	bool bReacquired = false;
	FScopedHubHandle Sub1Reacquire = Hub->SubscribeGate(Host, Tag_Inf_RevGate, nullptr, [&](bool bActive)
	{
		if (!bActive && !bReacquired)
		{
			bReacquired = true;
			ReentrantLease = Hub->AcquireGate(Host, Tag_Inf_RevGate);
		}
	}, false);
	TArray<bool> Sub3GateValues;
	Hub->SubscribeGate(Host, Tag_Inf_RevGate, nullptr, [&](bool bActive)
	{
		Sub3GateValues.Add(bActive);
	}, false);

	Hub->Revoke(InitialLease);
	// Sub1 re-acquired during release -> inner dispatch sent true to Sub3; outer loop saw Revision changed and broke without sending stale false!
	TestEqual(TEXT("Sub3 only saw latest true, not stale outer false"), Sub3GateValues.Num(), 1);
	TestTrue(TEXT("Sub3GateValues[0] == true"), Sub3GateValues[0]);
	Hub->Revoke(Sub1Reacquire);
	Hub->Revoke(ReentrantLease);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2BTypedCppKeysAndCategoryIsolationTest,
	"ScopedHub.Stage2B.TypedCppKeysAndCategoryIsolation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2BTypedCppKeysAndCategoryIsolationTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubInfluenceTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* Target = Guard.World->SpawnActor<AActor>();

	const TScopedGateKey MoveGateKey(Tag_Inf_GateMove);
	const TScopedAggregatorKey<double> SpeedKey(Tag_Inf_AggDouble);
	const TScopedAggregatorKey<FGameplayTag> CamKey(Tag_Inf_AggTag);
	const TScopedAggregatorKey<AActor*> TargetKey(Tag_Inf_AggObject);

	// 1. Typed keys operate cleanly.
	FScopedHubHandle GateLease = MoveGateKey.Acquire(Hub, Host, nullptr, FName(TEXT("TypedLock")));
	TestTrue(TEXT("TScopedGateKey IsActive"), MoveGateKey.IsActive(Hub, Host));
	TestEqual(TEXT("TScopedGateKey LeaseCount == 1"), MoveGateKey.GetLeaseCount(Hub, Host), 1);

	SpeedKey.SetBase(Hub, Host, 10.0);
	FScopedHubHandle SpeedMod = SpeedKey.AddModifier(Hub, Host, EScopedAggregatorOp::Multiply, 3.0);
	double SpeedOut = 0.0;
	TestTrue(TEXT("TScopedAggregatorKey<double> TryGet"), SpeedKey.TryGet(Hub, Host, SpeedOut));
	TestEqual(TEXT("SpeedOut == 30.0"), SpeedOut, 30.0);
	SpeedKey.UpdateModifier(Hub, SpeedMod, EScopedAggregatorOp::Multiply, 4.0);
	SpeedKey.TryGet(Hub, Host, SpeedOut);
	TestEqual(TEXT("Updated SpeedOut == 40.0"), SpeedOut, 40.0);

	CamKey.AddOverride(Hub, Host, Tag_Inf_ValCamADS, 10);
	FGameplayTag CamOut;
	TestTrue(TEXT("TScopedAggregatorKey<FGameplayTag> TryGet"), CamKey.TryGet(Hub, Host, CamOut));
	TestEqual(TEXT("CamOut == ADS"), CamOut, Tag_Inf_ValCamADS.GetTag());

	TargetKey.AddOverride(Hub, Host, Target, 10);
	AActor* TargetOut = nullptr;
	TestTrue(TEXT("TScopedAggregatorKey<AActor*> TryGet"), TargetKey.TryGet(Hub, Host, TargetOut));
	TestEqual(TEXT("TargetOut == Target"), TargetOut, Target);

	// 2. Strict category isolation across Gate / Aggregator / State / Signal.
	AddExpectedError(TEXT("Schema conflict"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("Gate channel rejects State write"), Hub->SetStateBool(Host, Tag_Inf_GateMove, true));
	TestFalse(TEXT("Aggregator channel rejects Signal emit"), Hub->EmitSignalDouble(Host, Tag_Inf_AggDouble, 1.0));

	AddExpectedError(TEXT("Category mismatch"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("Aggregator channel rejects IsGateActive"), Hub->IsGateActive(Host, Tag_Inf_AggDouble));
	TestFalse(TEXT("Gate channel rejects HasAggregatorValue"), Hub->HasAggregatorValue(Host, Tag_Inf_GateMove));

	Hub->Revoke(GateLease);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
