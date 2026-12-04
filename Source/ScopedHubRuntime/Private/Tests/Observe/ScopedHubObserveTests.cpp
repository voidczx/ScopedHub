// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "Observe/ScopedHubObserveKeys.h"
#include "ScopedHubSubsystem.h"
#include "Tests/ScopedHubTestCommon.h"
#include "Tests/ScopedHubTestTypes.h"

#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ScopedHubObserveTestsPrivate
{
	using FTestWorldGuard = ScopedHubTestCommon::FTestWorldGuard;

	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_Bool, "ScopedHub.ObserveTest.Bool");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_Int32, "ScopedHub.ObserveTest.Int32");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_OwnerA, "ScopedHub.ObserveTest.OwnerA");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_OwnerB, "ScopedHub.ObserveTest.OwnerB");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_SigVoid, "ScopedHub.ObserveTest.SigVoid");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_SigInt32, "ScopedHub.ObserveTest.SigInt32");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_SigStruct, "ScopedHub.ObserveTest.SigStruct");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_SigOnce, "ScopedHub.ObserveTest.SigOnce");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_SigActor, "ScopedHub.ObserveTest.SigActor");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_CycleState, "ScopedHub.ObserveTest.CycleState");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_CycleSig, "ScopedHub.ObserveTest.CycleSig");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_KeyStateInt, "ScopedHub.ObserveTest.KeyStateInt");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_KeyStateActor, "ScopedHub.ObserveTest.KeyStateActor");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Obs_KeyStateStruct, "ScopedHub.ObserveTest.KeyStateStruct");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2ASignalVoidAndNoDedupTest,
	"ScopedHub.Stage2A.SignalVoidAndPayloadNoDedup",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2ASignalVoidAndNoDedupTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubObserveTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	const int32 BaselineHosts = Hub->GetActiveHostCount();
	const int32 BaselineHandles = Hub->GetActiveHandleCount();

	AActor* Host = Guard.World->SpawnActor<AActor>();

	// 1. Zero-listener fast path: emitting signals creates zero HostBucket and allocates nothing.
	TestTrue(TEXT("Emit Void signal with 0 listeners succeeds"), Hub->EmitSignal(Host, Tag_Obs_SigVoid));
	TestTrue(TEXT("Emit Int32 signal with 0 listeners succeeds"), Hub->EmitSignalInt32(Host, Tag_Obs_SigInt32, 10));
	FScopedHubTestPayload ZeroListenerStruct;
	ZeroListenerStruct.Count = 5;
	TestTrue(TEXT("Emit Struct signal with 0 listeners succeeds"), Hub->EmitSignalStruct(Host, Tag_Obs_SigStruct, ZeroListenerStruct));
	TestEqual(TEXT("No HostBucket allocated when 0 listeners"), Hub->GetActiveHostCount(), BaselineHosts);
	TestEqual(TEXT("No active handles allocated"), Hub->GetActiveHandleCount(), BaselineHandles);

	// 2. Late subscriber does NOT receive past signals (transient, no sticky replay).
	int32 VoidCalls = 0;
	FScopedHubHandle VoidHandle = Hub->SubscribeSignal(Host, Tag_Obs_SigVoid, nullptr, [&]() { ++VoidCalls; });
	TestEqual(TEXT("Signal never replays prior emits"), VoidCalls, 0);
	TestEqual(TEXT("1 signal subscriber"), Hub->GetSignalSubscriberCount(Host, Tag_Obs_SigVoid), 1);

	TestTrue(TEXT("Emit Void #1"), Hub->EmitSignal(Host, Tag_Obs_SigVoid));
	TestTrue(TEXT("Emit Void #2"), Hub->EmitSignal(Host, Tag_Obs_SigVoid));
	TestEqual(TEXT("Void signal fired twice"), VoidCalls, 2);

	// 3. Identical payloads NEVER deduplicate on Signal.
	int32 Int32Calls = 0;
	int32 Int32Sum = 0;
	Hub->SubscribeSignalInt32(Host, Tag_Obs_SigInt32, nullptr, [&](int32 Val)
	{
		++Int32Calls;
		Int32Sum += Val;
	});
	TestTrue(TEXT("Emit Int32(7) #1"), Hub->EmitSignalInt32(Host, Tag_Obs_SigInt32, 7));
	TestTrue(TEXT("Emit Int32(7) #2"), Hub->EmitSignalInt32(Host, Tag_Obs_SigInt32, 7));
	TestEqual(TEXT("Identical Int32 signal fired twice"), Int32Calls, 2);
	TestEqual(TEXT("Int32Sum == 14"), Int32Sum, 14);

	int32 StructCalls = 0;
	FName LastLabel = NAME_None;
	Hub->SubscribeSignalStruct<FScopedHubTestPayload>(Host, Tag_Obs_SigStruct, nullptr, [&](const FScopedHubTestPayload& Val)
	{
		++StructCalls;
		LastLabel = Val.Label;
	});
	FScopedHubTestPayload SigPayload;
	SigPayload.Count = 3;
	SigPayload.Label = FName(TEXT("Hit"));
	TestTrue(TEXT("Emit Struct #1"), Hub->EmitSignalStruct(Host, Tag_Obs_SigStruct, SigPayload));
	TestTrue(TEXT("Emit Struct #2"), Hub->EmitSignalStruct(Host, Tag_Obs_SigStruct, SigPayload));
	TestEqual(TEXT("Identical Struct signal fired twice"), StructCalls, 2);
	TestEqual(TEXT("LastLabel == Hit"), LastLabel, FName(TEXT("Hit")));

	Hub->Revoke(VoidHandle);
	TestEqual(TEXT("Void subscriber revoked"), Hub->GetSignalSubscriberCount(Host, Tag_Obs_SigVoid), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2ASignalOnceAndReentrancyTest,
	"ScopedHub.Stage2A.SignalOnceAndReentrancy",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2ASignalOnceAndReentrancyTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubObserveTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	const int32 BaselineHosts = Hub->GetActiveHostCount();
	const int32 BaselineHandles = Hub->GetActiveHandleCount();

	AActor* Host = Guard.World->SpawnActor<AActor>();

	// 1. Re-arming SubscribeSignalOnce on the SAME channel inside the Once callback (as the sole subscriber!)
	int32 RemainingDeps = 3;
	TArray<int32> ObservedSteps;
	TFunction<void()> ArmNextWait;
	ArmNextWait = [&]()
	{
		Hub->SubscribeSignalInt32(Host, Tag_Obs_SigOnce, nullptr,
			[&](int32 StepId)
			{
				ObservedSteps.Add(StepId);
				--RemainingDeps;
				if (RemainingDeps > 0)
				{
					ArmNextWait();
				}
			},
			/* bOnce = */ true);
	};

	ArmNextWait();
	TestEqual(TEXT("1 active handle after initial arm"), Hub->GetActiveHandleCount(), BaselineHandles + 1);

	TestTrue(TEXT("Emit step 1"), Hub->EmitSignalInt32(Host, Tag_Obs_SigOnce, 101));
	TestEqual(TEXT("Only step 1 fired in wave 1"), ObservedSteps.Num(), 1);
	TestEqual(TEXT("Re-armed handle still active"), Hub->GetActiveHandleCount(), BaselineHandles + 1);

	TestTrue(TEXT("Emit step 2"), Hub->EmitSignalInt32(Host, Tag_Obs_SigOnce, 102));
	TestEqual(TEXT("Step 2 fired in wave 2"), ObservedSteps.Num(), 2);
	TestEqual(TEXT("Re-armed handle still active"), Hub->GetActiveHandleCount(), BaselineHandles + 1);

	TestTrue(TEXT("Emit step 3"), Hub->EmitSignalInt32(Host, Tag_Obs_SigOnce, 103));
	TestEqual(TEXT("Step 3 fired in wave 3"), ObservedSteps.Num(), 3);
	TestEqual(TEXT("Final Once auto-cleaned all handles"), Hub->GetActiveHandleCount(), BaselineHandles);
	TestEqual(TEXT("Final Once pruned empty HostBucket"), Hub->GetActiveHostCount(), BaselineHosts);

	TestTrue(TEXT("Emit step 4"), Hub->EmitSignalInt32(Host, Tag_Obs_SigOnce, 104));
	TestEqual(TEXT("No extra firing after final Once"), ObservedSteps.Num(), 3);

	// 2. Re-entrant EmitSignal inside a Once callback MUST NOT double-fire the same Once handle.
	TestFalse(TEXT("Default invalid handle is inactive"), Hub->IsHandleActive(FScopedHubHandle()));
	int32 ReentrantOnceCalls = 0;
	FScopedHubHandle ReentrantHandle;
	ReentrantHandle = Hub->SubscribeSignal(Host, Tag_Obs_SigVoid, nullptr,
		[&]()
		{
			++ReentrantOnceCalls;
			Hub->Revoke(ReentrantHandle);
			Hub->EmitSignal(Host, Tag_Obs_SigVoid);
		},
		/* bOnce = */ true);

	TestTrue(TEXT("Once handle active before emit"), Hub->IsHandleActive(ReentrantHandle));
	TestTrue(TEXT("Emit Void for re-entrant Once test"), Hub->EmitSignal(Host, Tag_Obs_SigVoid));
	TestEqual(TEXT("Once handle fired strictly once despite re-entrant emit"), ReentrantOnceCalls, 1);
	TestFalse(TEXT("Once handle inactive after firing"), Hub->IsHandleActive(ReentrantHandle));
	TestEqual(TEXT("Handles returned to baseline"), Hub->GetActiveHandleCount(), BaselineHandles);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2AStateOnClearedAndHostDestroyTest,
	"ScopedHub.Stage2A.StateOnClearedAndOwnerRevoke",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2AStateOnClearedAndHostDestroyTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubObserveTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	const int32 BaselineHosts = Hub->GetActiveHostCount();

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* ExternalObserver = Guard.World->SpawnActor<AActor>();
	UActorComponent* WriterComp = NewObject<UScopedHubTestComponent>(Host);
	WriterComp->RegisterComponent();
	UActorComponent* HostAttachedObserverComp = NewObject<UScopedHubTestComponent>(Host);
	HostAttachedObserverComp->RegisterComponent();

	// 1. Revoke(Handle) and RevokeByOwner(Listener) NEVER trigger OnCleared.
	int32 ExternalClearCount = 0;
	int32 ValueCount = 0;
	FScopedHubHandle ListenerHandle = Hub->SubscribeStateInt32(Host, Tag_Obs_OwnerA, ExternalObserver,
		[&](int32) { ++ValueCount; },
		/* bReplayCurrent = */ true,
		[&]() { ++ExternalClearCount; });

	TestTrue(TEXT("Writer sets OwnerA state"), Hub->SetStateInt32(Host, Tag_Obs_OwnerA, 50, WriterComp));
	TestEqual(TEXT("External observer saw value"), ValueCount, 1);
	TestEqual(TEXT("No clear yet"), ExternalClearCount, 0);

	Hub->Revoke(ListenerHandle);
	TestEqual(TEXT("Revoke(Handle) never triggers OnCleared"), ExternalClearCount, 0);
	TestTrue(TEXT("State still intact after subscriber revoke"), Hub->HasState(Host, Tag_Obs_OwnerA));

	// Re-subscribe external observer + writer self-subscription
	int32 WriterSelfClearCount = 0;
	bool bSiblingAlreadyClearedInCallback = false;
	Hub->SubscribeStateInt32(Host, Tag_Obs_OwnerA, WriterComp,
		[](int32) {},
		/* bReplayCurrent = */ false,
		[&]() { ++WriterSelfClearCount; });
	Hub->SubscribeStateInt32(Host, Tag_Obs_OwnerA, ExternalObserver,
		[&](int32) {},
		/* bReplayCurrent = */ false,
		[&]()
		{
			++ExternalClearCount;
			bSiblingAlreadyClearedInCallback = !Hub->HasState(Host, Tag_Obs_OwnerB);
		});
	TestTrue(TEXT("Writer sets sibling OwnerB state"), Hub->SetStateInt32(Host, Tag_Obs_OwnerB, 60, WriterComp));

	// 2. Writer Component unmount -> SweepInvalidComponentOwners clears both states atomically & fires OnCleared to external observer only.
	WriterComp->DestroyComponent();
	Hub->SweepInvalidComponentOwners();
	TestEqual(TEXT("External observer notified on Writer unmount"), ExternalClearCount, 1);
	TestEqual(TEXT("Writer self subscription did NOT receive redundant OnCleared"), WriterSelfClearCount, 0);
	TestTrue(TEXT("Sibling state was already cleared atomically before OnCleared fired"), bSiblingAlreadyClearedInCallback);
	TestFalse(TEXT("OwnerA cleared"), Hub->HasState(Host, Tag_Obs_OwnerA));
	TestFalse(TEXT("OwnerB cleared"), Hub->HasState(Host, Tag_Obs_OwnerB));

	// 3. ClearState + fallback re-entrant write inside OnCleared must NOT be erroneously pruned.
	int32 FallbackClearCount = 0;
	Hub->SubscribeStateInt32(Host, Tag_Obs_Int32, ExternalObserver,
		[](int32) {},
		/* bReplayCurrent = */ false,
		[&]()
		{
			++FallbackClearCount;
			if (FallbackClearCount == 1)
			{
				Hub->SetStateInt32(Host, Tag_Obs_Int32, 999);
			}
		});
	TestTrue(TEXT("Set initial Int32 state"), Hub->SetStateInt32(Host, Tag_Obs_Int32, 123));
	TestTrue(TEXT("ClearState fires fallback OnCleared"), Hub->ClearState(Host, Tag_Obs_Int32));
	TestEqual(TEXT("Fallback OnCleared fired once"), FallbackClearCount, 1);
	int32 FallbackVal = 0;
	TestTrue(TEXT("Fallback value written inside OnCleared survived prune"), Hub->TryGetStateInt32(Host, Tag_Obs_Int32, FallbackVal));
	TestEqual(TEXT("FallbackVal == 999"), FallbackVal, 999);

	// 4. Option B: Host Actor destruction triggers OnCleared for external subscribers (NOT host-attached ones)
	// and blocks re-entrant writes back to the dying Host via RemovingHostKeys.
	int32 HostDestroyExternalClearCount = 0;
	int32 HostDestroySelfClearCount = 0;
	int32 HostDestroyAttachedCompClearCount = 0;
	bool bReentrantWriteToDyingHostResult = true;
	FScopedHubHandle ReentrantSubHandle;

	Hub->SubscribeStateBool(Host, Tag_Obs_Bool, ExternalObserver,
		[](bool) {},
		/* bReplayCurrent = */ false,
		[&]()
		{
			++HostDestroyExternalClearCount;
			bReentrantWriteToDyingHostResult = Hub->SetStateBool(Host, Tag_Obs_Bool, false);
			ReentrantSubHandle = Hub->SubscribeStateBool(Host, Tag_Obs_Bool, ExternalObserver, [](bool) {}, false);
		});
	Hub->SubscribeStateBool(Host, Tag_Obs_Bool, Host,
		[](bool) {},
		/* bReplayCurrent = */ false,
		[&]() { ++HostDestroySelfClearCount; });
	Hub->SubscribeStateBool(Host, Tag_Obs_Bool, HostAttachedObserverComp,
		[](bool) {},
		/* bReplayCurrent = */ false,
		[&]() { ++HostDestroyAttachedCompClearCount; });

	TestTrue(TEXT("Set Bool state on Host"), Hub->SetStateBool(Host, Tag_Obs_Bool, true));

	AddExpectedError(TEXT("currently being destroyed"), EAutomationExpectedErrorFlags::Contains, 2);
	TestTrue(TEXT("Host->Destroy() succeeded"), Host->Destroy());

	TestEqual(TEXT("External observer received OnCleared on Host destroy"), HostDestroyExternalClearCount, 1);
	TestEqual(TEXT("Host self-owned observer skipped on Host destroy"), HostDestroySelfClearCount, 0);
	TestEqual(TEXT("Host-attached component observer skipped on Host destroy"), HostDestroyAttachedCompClearCount, 0);
	TestFalse(TEXT("Re-entrant SetState on dying Host refused"), bReentrantWriteToDyingHostResult);
	TestFalse(TEXT("Re-entrant SubscribeState on dying Host refused"), ReentrantSubHandle.IsValid());
	TestEqual(TEXT("Host bucket fully cleaned"), Hub->GetActiveHostCount(), BaselineHosts);

	// 5. World Deinitialize MUST NOT fire OnCleared.
	int32 WorldTeardownClearCount = 0;
	{
		FTestWorldGuard TeardownGuard;
		UScopedHubSubsystem* TeardownHub = TeardownGuard.GetHub();
		AActor* TeardownHost = TeardownGuard.World->SpawnActor<AActor>();
		TeardownHub->SetStateInt32(TeardownHost, Tag_Obs_Int32, 42);
		TeardownHub->SubscribeStateInt32(TeardownHost, Tag_Obs_Int32, nullptr, [](int32) {}, false,
			[&]() { ++WorldTeardownClearCount; });
	}
	TestEqual(TEXT("World Deinitialize never triggers OnCleared"), WorldTeardownClearCount, 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2ACategorySchemaIsolationTest,
	"ScopedHub.Stage2A.CategorySchemaIsolation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2ACategorySchemaIsolationTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubObserveTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();

	FScopedChannelSchema BadStateEmpty{ EScopedChannelCategory::State, EScopedValueKind::Empty, nullptr };
	AddExpectedError(TEXT("Invalid schema"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("State rejects Empty schema"), Hub->RegisterChannelSchema(Tag_Obs_Int32, BadStateEmpty));

	FScopedChannelSchema GoodSignalEmpty{ EScopedChannelCategory::Signal, EScopedValueKind::Empty, nullptr };
	TestTrue(TEXT("Signal accepts Empty schema"), Hub->RegisterChannelSchema(Tag_Obs_SigVoid, GoodSignalEmpty));

	AddExpectedError(TEXT("Schema conflict"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Void Signal rejects Bool payload"), Hub->EmitSignalBool(Host, Tag_Obs_SigVoid, true));

	AddExpectedError(TEXT("Schema conflict"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Signal tag rejects SetState"), Hub->SetStateBool(Host, Tag_Obs_SigVoid, true));

	AddExpectedError(TEXT("Category mismatch"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Signal tag rejects HasState"), Hub->HasState(Host, Tag_Obs_SigVoid));

	TestTrue(TEXT("Lock Tag_Obs_Int32 as State"), Hub->SetStateInt32(Host, Tag_Obs_Int32, 10));

	AddExpectedError(TEXT("Schema conflict"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("State tag rejects EmitSignalInt32"), Hub->EmitSignalInt32(Host, Tag_Obs_Int32, 10));

	AddExpectedError(TEXT("Schema conflict"), EAutomationExpectedErrorFlags::Contains, 1);
	FScopedHubHandle BadSigSub = Hub->SubscribeSignalInt32(Host, Tag_Obs_Int32, nullptr, [](int32) {});
	TestFalse(TEXT("State tag rejects SubscribeSignalInt32"), BadSigSub.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2ACrossChannelCycleGuardTest,
	"ScopedHub.Stage2A.CrossChannelCycleGuard",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2ACrossChannelCycleGuardTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubObserveTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}
	Hub->SetSuppressCycleEnsureForTests(true);

	AActor* Host = Guard.World->SpawnActor<AActor>();
	int32 Steps = 0;
	int32 Counter = 1;
	bool bOverflowReportedFalse = false;

	Hub->SubscribeStateInt32(Host, Tag_Obs_CycleState, nullptr,
		[&](int32)
		{
			++Steps;
			if (!Hub->EmitSignal(Host, Tag_Obs_CycleSig))
			{
				bOverflowReportedFalse = true;
			}
		},
		/* bReplayCurrent = */ false,
		[&]()
		{
			++Steps;
			if (!Hub->SetStateInt32(Host, Tag_Obs_CycleState, ++Counter))
			{
				bOverflowReportedFalse = true;
			}
		});

	Hub->SubscribeSignal(Host, Tag_Obs_CycleSig, nullptr,
		[&]()
		{
			++Steps;
			Hub->ClearState(Host, Tag_Obs_CycleState);
		});

	AddExpectedError(TEXT("MaxDispatchDepth"), EAutomationExpectedErrorFlags::Contains, 1);
	Hub->SetStateInt32(Host, Tag_Obs_CycleState, Counter);

	TestEqual(TEXT("Cross-channel cycle stopped at MaxDispatchDepth"), Steps, UScopedHubSubsystem::MaxDispatchDepth);
	TestTrue(TEXT("Overflowing dispatch explicitly returned false"), bOverflowReportedFalse);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2ATypedCppKeysTest,
	"ScopedHub.Stage2A.TypedCppKeys",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2ATypedCppKeysTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubObserveTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* TargetActor = Guard.World->SpawnActor<AActor>();

	const TScopedStateKey<int32> IntStateKey(Tag_Obs_KeyStateInt);
	const TScopedStateKey<AActor*> ActorStateKey(Tag_Obs_KeyStateActor);
	const TScopedStateKey<FScopedHubTestPayload> StructStateKey(Tag_Obs_KeyStateStruct);
	const TScopedSignalKey<void> VoidSigKey(Tag_Obs_SigVoid);
	const TScopedSignalKey<AActor*> ActorSigKey(Tag_Obs_SigActor);

	TestTrue(TEXT("Register IntStateKey schema"), IntStateKey.RegisterSchema(Hub));
	TestTrue(TEXT("Register ActorStateKey schema"), ActorStateKey.RegisterSchema(Hub));
	TestTrue(TEXT("Register StructStateKey schema"), StructStateKey.RegisterSchema(Hub));
	TestTrue(TEXT("Register VoidSigKey schema"), VoidSigKey.RegisterSchema(Hub));
	TestTrue(TEXT("Register ActorSigKey schema"), ActorSigKey.RegisterSchema(Hub));

	TestTrue(TEXT("Set IntStateKey"), IntStateKey.Set(Hub, Host, 88));
	int32 ObservedInt = 0;
	int32 ClearCalls = 0;
	IntStateKey.Subscribe(Hub, Host, nullptr, [&](int32 Val) { ObservedInt = Val; }, /* bReplayCurrent = */ true, [&]() { ++ClearCalls; });
	TestEqual(TEXT("IntStateKey replayed 88"), ObservedInt, 88);
	TestTrue(TEXT("Clear IntStateKey"), IntStateKey.Clear(Hub, Host));
	TestEqual(TEXT("IntStateKey OnCleared fired"), ClearCalls, 1);

	TestTrue(TEXT("Set ActorStateKey"), ActorStateKey.Set(Hub, Host, TargetActor));
	AActor* OutActor = nullptr;
	TestTrue(TEXT("TryGet ActorStateKey"), ActorStateKey.TryGet(Hub, Host, OutActor));
	TestEqual(TEXT("OutActor == TargetActor"), OutActor, TargetActor);

	FScopedHubTestPayload StructIn;
	StructIn.Count = 42;
	StructIn.Label = FName(TEXT("KeyTest"));
	TestTrue(TEXT("Set StructStateKey"), StructStateKey.Set(Hub, Host, StructIn));
	FScopedHubTestPayload StructOut;
	TestTrue(TEXT("TryGet StructStateKey"), StructStateKey.TryGet(Hub, Host, StructOut));
	TestEqual(TEXT("StructOut.Count == 42"), StructOut.Count, 42);

	int32 VoidCount = 0;
	VoidSigKey.SubscribeOnce(Hub, Host, nullptr, [&]() { ++VoidCount; });
	TestTrue(TEXT("Emit VoidSigKey #1"), VoidSigKey.Emit(Hub, Host));
	TestTrue(TEXT("Emit VoidSigKey #2"), VoidSigKey.Emit(Hub, Host));
	TestEqual(TEXT("VoidSigKey Once fired once"), VoidCount, 1);

	AActor* ReceivedSigActor = nullptr;
	ActorSigKey.SubscribeOnce(Hub, Host, nullptr, [&](AActor* Actor) { ReceivedSigActor = Actor; });
	TestTrue(TEXT("Emit ActorSigKey"), ActorSigKey.Emit(Hub, Host, TargetActor));
	TestEqual(TEXT("ActorSigKey delivered TargetActor"), ReceivedSigActor, TargetActor);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
