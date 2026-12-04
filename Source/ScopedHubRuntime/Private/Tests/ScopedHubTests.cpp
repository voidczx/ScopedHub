// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubSubsystem.h"
#include "Influence/ScopedHubInfluenceKeys.h"
#include "Observe/ScopedHubObserveKeys.h"
#include "Query/ScopedHubQueryKeys.h"
#include "Tests/ScopedHubTestCommon.h"
#include "Tests/ScopedHubTestTypes.h"

#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "UObject/GarbageCollection.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ScopedHubCoreTestsPrivate
{
	using FTestWorldGuard = ScopedHubTestCommon::FTestWorldGuard;

	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_Bool, "ScopedHub.Test.Bool");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_Int32, "ScopedHub.Test.Int32");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_Int64, "ScopedHub.Test.Int64");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_Double, "ScopedHub.Test.Double");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_Tag, "ScopedHub.Test.Tag");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_Object, "ScopedHub.Test.Object");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_Struct, "ScopedHub.Test.Struct");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_CycleA, "ScopedHub.Test.CycleA");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_CycleB, "ScopedHub.Test.CycleB");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_OwnerA, "ScopedHub.Test.OwnerA");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_OwnerB, "ScopedHub.Test.OwnerB");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubDualTrackValuesTest,
	"ScopedHub.Stage1.DualTrackValuesAndIdempotency",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubDualTrackValuesTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubCoreTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	TestNotNull(TEXT("ScopedHubSubsystem should exist in test world"), Hub);
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	TestNotNull(TEXT("Host actor spawned"), Host);

	// 1. Bool + idempotency
	int32 BoolNotifyCount = 0;
	bool LastBool = false;
	FScopedHubHandle BoolHandle = Hub->SubscribeStateBool(Host, Tag_Test_Bool, nullptr,
		[&](bool Value)
		{
			++BoolNotifyCount;
			LastBool = Value;
		},
		/* bReplayCurrent = */ false);
	TestTrue(TEXT("BoolHandle valid"), BoolHandle.IsValid());
	TestTrue(TEXT("SetStateBool true"), Hub->SetStateBool(Host, Tag_Test_Bool, true));
	TestEqual(TEXT("Bool notified once"), BoolNotifyCount, 1);
	TestTrue(TEXT("LastBool is true"), LastBool);

	TestTrue(TEXT("SetStateBool true again"), Hub->SetStateBool(Host, Tag_Test_Bool, true));
	TestEqual(TEXT("Idempotent SetStateBool does not re-notify"), BoolNotifyCount, 1);

	bool OutBool = false;
	TestTrue(TEXT("TryGetStateBool succeeds"), Hub->TryGetStateBool(Host, Tag_Test_Bool, OutBool));
	TestTrue(TEXT("OutBool is true"), OutBool);

	// 2. Int32 / Int64 / Double & Float interop / Tag / WeakObject
	TestTrue(TEXT("SetStateInt32"), Hub->SetStateInt32(Host, Tag_Test_Int32, 42));
	int32 OutInt32 = 0;
	TestTrue(TEXT("TryGetStateInt32"), Hub->TryGetStateInt32(Host, Tag_Test_Int32, OutInt32));
	TestEqual(TEXT("OutInt32 == 42"), OutInt32, 42);

	const int64 RoleId = 9007199254740993LL;
	TestTrue(TEXT("SetStateInt64"), Hub->SetStateInt64(Host, Tag_Test_Int64, RoleId));
	int64 OutInt64 = 0;
	TestTrue(TEXT("TryGetStateInt64"), Hub->TryGetStateInt64(Host, Tag_Test_Int64, OutInt64));
	TestEqual(TEXT("OutInt64 matches"), OutInt64, RoleId);

	TestTrue(TEXT("SetStateFloat stored as Double"), Hub->SetStateFloat(Host, Tag_Test_Double, 1.5f));
	double OutDouble = 0.0;
	float OutFloat = 0.0f;
	TestTrue(TEXT("TryGetStateDouble"), Hub->TryGetStateDouble(Host, Tag_Test_Double, OutDouble));
	TestTrue(TEXT("TryGetStateFloat"), Hub->TryGetStateFloat(Host, Tag_Test_Double, OutFloat));
	TestEqual(TEXT("OutDouble == 1.5"), OutDouble, 1.5);
	TestEqual(TEXT("OutFloat == 1.5f"), OutFloat, 1.5f);

	TestTrue(TEXT("SetStateTag"), Hub->SetStateTag(Host, Tag_Test_Tag, Tag_Test_Bool));
	FGameplayTag OutTag;
	TestTrue(TEXT("TryGetStateTag"), Hub->TryGetStateTag(Host, Tag_Test_Tag, OutTag));
	TestEqual(TEXT("OutTag matches"), OutTag, FGameplayTag(Tag_Test_Bool));

	TestTrue(TEXT("SetStateObject"), Hub->SetStateObject(Host, Tag_Test_Object, Host));
	UObject* OutObj = nullptr;
	TestTrue(TEXT("TryGetStateObject"), Hub->TryGetStateObject(Host, Tag_Test_Object, OutObj));
	TestEqual(TEXT("OutObj matches Host"), OutObj, static_cast<UObject*>(Host));

	// 3. InstancedStruct + Sticky Replay (default bReplayCurrent = true) + idempotency
	FScopedHubTestPayload Payload;
	Payload.Count = 7;
	Payload.Label = FName(TEXT("Alpha"));
	TestTrue(TEXT("SetStateStruct"), Hub->SetStateStruct(Host, Tag_Test_Struct, Payload));

	FScopedHubTestPayload ReadBack;
	TestTrue(TEXT("TryGetStateStruct"), Hub->TryGetStateStruct(Host, Tag_Test_Struct, ReadBack));
	TestEqual(TEXT("ReadBack.Count == 7"), ReadBack.Count, 7);
	TestEqual(TEXT("ReadBack.Label == Alpha"), ReadBack.Label, FName(TEXT("Alpha")));

	int32 StructNotifyCount = 0;
	int32 ObservedCount = 0;
	Hub->SubscribeStateStruct<FScopedHubTestPayload>(Host, Tag_Test_Struct, nullptr,
		[&](const FScopedHubTestPayload& Value)
		{
			++StructNotifyCount;
			ObservedCount = Value.Count;
		});
	TestEqual(TEXT("Default sticky replay fired once"), StructNotifyCount, 1);
	TestEqual(TEXT("ObservedCount == 7"), ObservedCount, 7);

	TestTrue(TEXT("SetStateStruct identical"), Hub->SetStateStruct(Host, Tag_Test_Struct, Payload));
	TestEqual(TEXT("Identical struct does not re-notify"), StructNotifyCount, 1);

	// ClearState ownership guard
	AActor* OwnerA = Guard.World->SpawnActor<AActor>();
	AActor* OwnerB = Guard.World->SpawnActor<AActor>();
	TestTrue(TEXT("OwnerA sets state"), Hub->SetStateInt32(Host, Tag_Test_OwnerA, 10, OwnerA));
	TestFalse(TEXT("OwnerB cannot clear OwnerA state"), Hub->ClearState(Host, Tag_Test_OwnerA, OwnerB));
	TestTrue(TEXT("State remains present"), Hub->HasState(Host, Tag_Test_OwnerA));
	TestTrue(TEXT("OwnerA clears own state"), Hub->ClearState(Host, Tag_Test_OwnerA, OwnerA));
	TestFalse(TEXT("State cleared"), Hub->HasState(Host, Tag_Test_OwnerA));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubSchemaValidationTest,
	"ScopedHub.Stage1.SchemaValidationAndInvalidTag",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubSchemaValidationTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubCoreTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();

	AddExpectedError(TEXT("Channel tag is invalid"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Invalid tag rejected"), Hub->SetStateBool(Host, FGameplayTag(), true));

	TestTrue(TEXT("Lock Double schema"), Hub->SetStateDouble(Host, Tag_Test_Double, 3.25));

	AddExpectedError(TEXT("Schema conflict on channel"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Mismatched Bool write rejected"), Hub->SetStateBool(Host, Tag_Test_Double, true));

	AddExpectedError(TEXT("Schema mismatch on channel"), EAutomationExpectedErrorFlags::Contains, 1);
	bool UnusedBool = false;
	TestFalse(TEXT("Mismatched Bool read rejected"), Hub->TryGetStateBool(Host, Tag_Test_Double, UnusedBool));

	double Preserved = 0.0;
	TestTrue(TEXT("Original Double preserved"), Hub->TryGetStateDouble(Host, Tag_Test_Double, Preserved));
	TestEqual(TEXT("Preserved == 3.25"), Preserved, 3.25);

	FScopedHubTestPayload PayloadA;
	PayloadA.Count = 5;
	TestTrue(TEXT("Lock StructA schema"), Hub->SetStateStruct(Host, Tag_Test_Struct, PayloadA));

	FScopedHubTestOtherPayload PayloadB;
	PayloadB.Weight = 9.0;
	AddExpectedError(TEXT("Schema conflict on channel"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Mismatched StructB write rejected"), Hub->SetStateStruct(Host, Tag_Test_Struct, PayloadB));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubHostEndPlayCleanupTest,
	"ScopedHub.Stage1.HostActorEndPlayCleanup",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubHostEndPlayCleanupTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubCoreTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	const int32 BaselineHosts = Hub->GetActiveHostCount();
	const int32 BaselineHandles = Hub->GetActiveHandleCount();

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* SubscriberOwner = Guard.World->SpawnActor<AActor>();

	FScopedHubHandle Handle = Hub->SubscribeStateInt32(Host, Tag_Test_Int32, SubscriberOwner, [](int32) {}, /* bReplayCurrent = */ false);
	TestTrue(TEXT("SetStateInt32 on Host"), Hub->SetStateInt32(Host, Tag_Test_Int32, 99, SubscriberOwner));
	TestEqual(TEXT("1 active host added"), Hub->GetActiveHostCount(), BaselineHosts + 1);
	TestEqual(TEXT("1 active handle added"), Hub->GetActiveHandleCount(), BaselineHandles + 1);

	TestTrue(TEXT("Host->Destroy() succeeded"), Host->Destroy());
	TestEqual(TEXT("Host bucket cleaned on EndPlay"), Hub->GetActiveHostCount(), BaselineHosts);
	TestEqual(TEXT("Active handles cleaned on Host EndPlay"), Hub->GetActiveHandleCount(), BaselineHandles);

	Hub->Revoke(Handle);
	TestEqual(TEXT("Handles stay at baseline after double revoke"), Hub->GetActiveHandleCount(), BaselineHandles);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubComponentOwnerCleanupTest,
	"ScopedHub.Stage1.ComponentOwnerRevokeAndSweep",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubComponentOwnerCleanupTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubCoreTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	const int32 BaselineHandles = Hub->GetActiveHandleCount();
	const int32 BaselineTrackedComps = Hub->GetTrackedComponentOwnerCount();

	AActor* Host = Guard.World->SpawnActor<AActor>();
	UActorComponent* CompA = NewObject<UScopedHubTestComponent>(Host);
	CompA->RegisterComponent();
	UActorComponent* CompB = NewObject<UScopedHubTestComponent>(Host);
	CompB->RegisterComponent();

	int32 CompACalls = 0;
	int32 CompBCalls = 0;
	Hub->SubscribeStateInt32(Host, Tag_Test_Int32, CompA, [&](int32) { ++CompACalls; }, /* bReplayCurrent = */ false);
	Hub->SubscribeStateInt32(Host, Tag_Test_Int32, CompB, [&](int32) { ++CompBCalls; }, /* bReplayCurrent = */ false);
	Hub->SetStateInt32(Host, Tag_Test_OwnerA, 111, CompA);
	Hub->SetStateInt32(Host, Tag_Test_OwnerB, 222, CompB);

	TestEqual(TEXT("2 tracked component owners added"), Hub->GetTrackedComponentOwnerCount(), BaselineTrackedComps + 2);

	CompA->DestroyComponent();
	Hub->SweepInvalidComponentOwners();

	TestEqual(TEXT("1 tracked component owner left above baseline"), Hub->GetTrackedComponentOwnerCount(), BaselineTrackedComps + 1);
	TestEqual(TEXT("1 active handle left above baseline"), Hub->GetActiveHandleCount(), BaselineHandles + 1);
	TestFalse(TEXT("CompA owned state cleared"), Hub->HasState(Host, Tag_Test_OwnerA));
	TestTrue(TEXT("CompB owned state preserved"), Hub->HasState(Host, Tag_Test_OwnerB));

	Hub->SetStateInt32(Host, Tag_Test_Int32, 5);
	TestEqual(TEXT("CompA callback not invoked after sweep"), CompACalls, 0);
	TestEqual(TEXT("CompB callback still invoked"), CompBCalls, 1);

	Hub->RevokeByOwner(CompB);
	TestEqual(TEXT("Tracked component owners returned to baseline"), Hub->GetTrackedComponentOwnerCount(), BaselineTrackedComps);
	TestEqual(TEXT("Active handles returned to baseline"), Hub->GetActiveHandleCount(), BaselineHandles);
	TestFalse(TEXT("CompB owned state cleared"), Hub->HasState(Host, Tag_Test_OwnerB));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubReentrancyAndCycleTest,
	"ScopedHub.Stage1.ReentrancyAndCycleGuard",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubReentrancyAndCycleTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubCoreTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}
	Hub->SetSuppressCycleEnsureForTests(true);

	AActor* Host = Guard.World->SpawnActor<AActor>();

	FScopedHubHandle HandleB;
	bool bBCalled = false;
	bool bCCalled = false;

	Hub->SubscribeStateInt32(Host, Tag_Test_Int32, nullptr,
		[&](int32)
		{
			Hub->Revoke(HandleB);
			Hub->SubscribeStateInt32(Host, Tag_Test_Int32, nullptr,
				[&](int32) { bCCalled = true; },
				/* bReplayCurrent = */ false);
		},
		/* bReplayCurrent = */ false);

	HandleB = Hub->SubscribeStateInt32(Host, Tag_Test_Int32, nullptr,
		[&](int32) { bBCalled = true; },
		/* bReplayCurrent = */ false);

	Hub->SetStateInt32(Host, Tag_Test_Int32, 1);
	TestFalse(TEXT("Callback B skipped after being revoked by Callback A"), bBCalled);
	TestFalse(TEXT("Callback C added during dispatch not fired in same wave"), bCCalled);

	Hub->SetStateInt32(Host, Tag_Test_Int32, 2);
	TestTrue(TEXT("Callback C fires on subsequent write"), bCCalled);

	int32 CycleStep = 0;
	Hub->SubscribeStateInt32(Host, Tag_Test_CycleA, nullptr,
		[&](int32 Val)
		{
			++CycleStep;
			Hub->SetStateInt32(Host, Tag_Test_CycleB, Val + 1);
		},
		/* bReplayCurrent = */ false);
	Hub->SubscribeStateInt32(Host, Tag_Test_CycleB, nullptr,
		[&](int32 Val)
		{
			++CycleStep;
			Hub->SetStateInt32(Host, Tag_Test_CycleA, Val + 1);
		},
		/* bReplayCurrent = */ false);

	AddExpectedError(TEXT("MaxDispatchDepth"), EAutomationExpectedErrorFlags::Contains, 1);
	Hub->SetStateInt32(Host, Tag_Test_CycleA, 1);
	TestEqual(TEXT("Cycle aborted exactly at MaxDispatchDepth"), CycleStep, UScopedHubSubsystem::MaxDispatchDepth);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubGarbageCollectionSafetyTest,
	"ScopedHub.Stage1.GarbageCollectionSafety",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubGarbageCollectionSafetyTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubCoreTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	UObject* StrongPayloadTarget = NewObject<UScopedHubTestObject>(GetTransientPackage());
	UObject* WeakTransientTarget = NewObject<UScopedHubTestObject>(GetTransientPackage());

	FScopedHubTestPayload Payload;
	Payload.Count = 123;
	Payload.ReferencedObject = StrongPayloadTarget;
	TestTrue(TEXT("Store struct with UObject reference"), Hub->SetStateStruct(Host, Tag_Test_Struct, Payload));
	TestTrue(TEXT("Store WeakObject reference"), Hub->SetStateObject(Host, Tag_Test_Object, WeakTransientTarget));

	TWeakObjectPtr<UObject> WeakCheckStrong(StrongPayloadTarget);
	TWeakObjectPtr<UObject> WeakCheckWeak(WeakTransientTarget);
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	TestTrue(TEXT("Struct-referenced UObject kept alive by AddReferencedObjects"), WeakCheckStrong.IsValid());
	FScopedHubTestPayload ReadBack;
	TestTrue(TEXT("Read back struct after GC"), Hub->TryGetStateStruct(Host, Tag_Test_Struct, ReadBack));
	TestEqual(TEXT("ReadBack.ReferencedObject still valid"), ReadBack.ReferencedObject.Get(), StrongPayloadTarget);

	TestFalse(TEXT("Unreferenced WeakObject was not pinned by ScopedHub"), WeakCheckWeak.IsValid());
	UObject* OutWeakObj = Host;
	TestTrue(TEXT("TryGetStateObject succeeds on expired weak slot"), Hub->TryGetStateObject(Host, Tag_Test_Object, OutWeakObj));
	TestNull(TEXT("Expired WeakObject resolves safely to nullptr"), OutWeakObj);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubWorldIsolationTest,
	"ScopedHub.Stage1.WorldIsolationAndDeinitialize",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubWorldIsolationTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubCoreTestsPrivate;
	FTestWorldGuard GuardB;
	UScopedHubSubsystem* HubB = GuardB.GetHub();
	if (!HubB)
	{
		return false;
	}

	AActor* HostB = GuardB.World->SpawnActor<AActor>();
	TestTrue(TEXT("Write in World B"), HubB->SetStateInt32(HostB, Tag_Test_Int32, 777));

	bool bCallbackReleased = false;
	{
		FTestWorldGuard GuardA;
		UScopedHubSubsystem* HubA = GuardA.GetHub();
		TestNotNull(TEXT("World A has separate hub"), HubA);
		TestNotEqual(TEXT("Hub A != Hub B"), HubA, HubB);

		AActor* HostA = GuardA.World->SpawnActor<AActor>();
		TestFalse(TEXT("World A does not see World B state"), HubA->HasState(HostB, Tag_Test_Int32));

		struct FReleaseProbe
		{
			bool* Flag = nullptr;
			~FReleaseProbe()
			{
				if (Flag)
				{
					*Flag = true;
				}
			}
		};
		TSharedPtr<FReleaseProbe> Probe = MakeShared<FReleaseProbe>();
		Probe->Flag = &bCallbackReleased;
		HubA->SubscribeStateInt32(HostA, Tag_Test_Int32, nullptr, [Probe](int32) {}, /* bReplayCurrent = */ false);
		Probe.Reset();
		TestFalse(TEXT("Callback still alive while World A active"), bCallbackReleased);
	}

	TestTrue(TEXT("World A Deinitialize released callback closure immediately"), bCallbackReleased);

	int32 ValueB = 0;
	TestTrue(TEXT("World B completely unaffected"), HubB->TryGetStateInt32(HostB, Tag_Test_Int32, ValueB));
	TestEqual(TEXT("World B value == 777"), ValueB, 777);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2DExternalHostOwnerLifecycleAndSweepTest,
	"ScopedHub.Stage2D.ExternalHostOwnerLifecycleAndSweep",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2DExternalHostOwnerLifecycleAndSweepTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubCoreTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	TArray<TPair<int32, bool>> RemovedHosts;
	TArray<int32> RevokedOwners;
	int32 DeinitCount = 0;

	const int32 ListenerId = Hub->RegisterExternalLifecycleListener(
		[&RemovedHosts](int32 HostToken, bool bNotifyCleared) { RemovedHosts.Emplace(HostToken, bNotifyCleared); },
		[&RevokedOwners](int32 OwnerToken) { RevokedOwners.Add(OwnerToken); },
		[&DeinitCount]() { ++DeinitCount; });
	TestTrue(TEXT("External lifecycle listener registered"), ListenerId > 0);

	const int32 BaselineHosts = Hub->GetActiveHostCount();
	const int32 BaselineTrackedComps = Hub->GetTrackedComponentOwnerCount();

	// 1. Tracked external host keeps HostBucket alive even when Native slots become empty, and fires on Actor Destroy.
	AActor* HostActor = Guard.World->SpawnActor<AActor>();
	TestTrue(TEXT("TrackExternalHost succeeds"), Hub->TrackExternalHost(HostActor, 1001));
	TestEqual(TEXT("1 active host bucket added for external host"), Hub->GetActiveHostCount(), BaselineHosts + 1);
	TestTrue(TEXT("Set native state on same host"), Hub->SetStateInt32(HostActor, Tag_Test_Int32, 12));
	TestTrue(TEXT("Clear native state on same host"), Hub->ClearState(HostActor, Tag_Test_Int32));
	TestEqual(TEXT("HostBucket retained while ExternalHostToken active"), Hub->GetActiveHostCount(), BaselineHosts + 1);

	HostActor->Destroy();
	TestEqual(TEXT("OnExternalHostRemoved fired once on Destroy"), RemovedHosts.Num(), 1);
	TestEqual(TEXT("Removed host token == 1001"), RemovedHosts[0].Key, 1001);
	TestTrue(TEXT("bNotifyCleared == true on Destroy"), RemovedHosts[0].Value);
	TestEqual(TEXT("HostBucket removed after Destroy"), Hub->GetActiveHostCount(), BaselineHosts);

	// 2. UntrackExternalHost suppresses callback and prunes empty bucket.
	AActor* UntrackedHost = Guard.World->SpawnActor<AActor>();
	TestTrue(TEXT("TrackExternalHost 1002"), Hub->TrackExternalHost(UntrackedHost, 1002));
	Hub->UntrackExternalHost(1002);
	TestEqual(TEXT("Bucket pruned immediately on UntrackExternalHost"), Hub->GetActiveHostCount(), BaselineHosts);
	UntrackedHost->Destroy();
	TestEqual(TEXT("No callback after UntrackExternalHost"), RemovedHosts.Num(), 1);

	// 3. TrackExternalOwner monitors UActorComponent even with 0 Native handles; Sweep fires OnExternalOwnerRevoked.
	AActor* OwnerHost = Guard.World->SpawnActor<AActor>();
	UScopedHubTestComponent* DynComp = NewObject<UScopedHubTestComponent>(OwnerHost);
	DynComp->RegisterComponent();
	TestTrue(TEXT("TrackExternalOwner 2001"), Hub->TrackExternalOwner(DynComp, 2001));
	TestEqual(TEXT("1 tracked component owner added"), Hub->GetTrackedComponentOwnerCount(), BaselineTrackedComps + 1);

	DynComp->UnregisterComponent();
	Hub->SweepInvalidComponentOwners();
	TestEqual(TEXT("OnExternalOwnerRevoked fired once on component sweep"), RevokedOwners.Num(), 1);
	TestEqual(TEXT("Revoked owner token == 2001"), RevokedOwners[0], 2001);
	TestEqual(TEXT("Tracked component owner cleared after sweep"), Hub->GetTrackedComponentOwnerCount(), BaselineTrackedComps);

	// 4. Explicit RevokeByOwner & UntrackExternalOwner
	UScopedHubTestComponent* DynComp2 = NewObject<UScopedHubTestComponent>(OwnerHost);
	DynComp2->RegisterComponent();
	TestTrue(TEXT("TrackExternalOwner 2002"), Hub->TrackExternalOwner(DynComp2, 2002));
	Hub->RevokeByOwner(DynComp2);
	TestEqual(TEXT("OnExternalOwnerRevoked fired on explicit RevokeByOwner"), RevokedOwners.Num(), 2);
	TestEqual(TEXT("Revoked owner token == 2002"), RevokedOwners[1], 2002);

	UScopedHubTestComponent* DynComp3 = NewObject<UScopedHubTestComponent>(OwnerHost);
	DynComp3->RegisterComponent();
	TestTrue(TEXT("TrackExternalOwner 2003"), Hub->TrackExternalOwner(DynComp3, 2003));
	Hub->UntrackExternalOwner(2003);
	TestEqual(TEXT("Tracked component owner removed on UntrackExternalOwner"), Hub->GetTrackedComponentOwnerCount(), BaselineTrackedComps);
	Hub->RevokeByOwner(DynComp3);
	TestEqual(TEXT("No callback after UntrackExternalOwner"), RevokedOwners.Num(), 2);

	Hub->UnregisterExternalLifecycleListener(ListenerId);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2DExternalLifecycleWorldDeinitAndGCTokenTest,
	"ScopedHub.Stage2D.ExternalLifecycleWorldDeinitializeAndGCTokenSafety",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2DExternalLifecycleWorldDeinitAndGCTokenTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubCoreTestsPrivate;
	TArray<TPair<int32, bool>> RemovedHosts;
	int32 DeinitCount = 0;
	bool bListenerClosureReleased = false;

	{
		FTestWorldGuard Guard;
		UScopedHubSubsystem* Hub = Guard.GetHub();
		if (!Hub)
		{
			return false;
		}

		struct FReleaseProbe
		{
			bool* Flag = nullptr;
			~FReleaseProbe()
			{
				if (Flag)
				{
					*Flag = true;
				}
			}
		};
		TSharedPtr<FReleaseProbe> Probe = MakeShared<FReleaseProbe>();
		Probe->Flag = &bListenerClosureReleased;

		const int32 ListenerId = Hub->RegisterExternalLifecycleListener(
			[&RemovedHosts, Probe](int32 HostToken, bool bNotifyCleared) { RemovedHosts.Emplace(HostToken, bNotifyCleared); },
			[](int32) {},
			[&DeinitCount]() { ++DeinitCount; });
		Probe.Reset();
		TestTrue(TEXT("Listener registered"), ListenerId > 0);
		TestFalse(TEXT("Listener closure alive before Deinitialize"), bListenerClosureReleased);

		// Track a non-Actor UObject host, mark it garbage and run GC -> PostGC/Sweep fires with integer token even after GC.
		UScopedHubTestObject* TransientHost = NewObject<UScopedHubTestObject>(GetTransientPackage());
		TestTrue(TEXT("TrackExternalHost on non-Actor UObject"), Hub->TrackExternalHost(TransientHost, 3001));
		TransientHost->MarkAsGarbage();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

		TestEqual(TEXT("GC sweep fired OnExternalHostRemoved for token 3001"), RemovedHosts.Num(), 1);
		TestEqual(TEXT("Removed GC host token == 3001"), RemovedHosts[0].Key, 3001);
		TestTrue(TEXT("bNotifyCleared == true on GC sweep"), RemovedHosts[0].Value);
	}

	TestEqual(TEXT("OnWorldDeinitializing fired once on World teardown"), DeinitCount, 1);
	TestTrue(TEXT("External lifecycle listener closure released immediately on Deinitialize"), bListenerClosureReleased);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubTypedHostKeyGatingTest,
	"ScopedHub.Stage2D.TypedHostKeyCompileTimeGating",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubTypedHostKeyGatingTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubCoreTestsPrivate;

	// Compile-time THost gating proofs across all 5 C++ typed key templates:
	// - Accepts exact THost* (AActor*) and derived subclass pointers (APawn*).
	// - Rejects base UObject*, unrelated UWorld*, and unrelated UObject subclasses.
	using FActorStateKey = TScopedStateKey<int32, AActor>;
	using FActorVoidSignalKey = TScopedSignalKey<void, AActor>;
	using FActorIntSignalKey = TScopedSignalKey<int32, AActor>;
	using FActorGateKey = TScopedGateKey<AActor>;
	using FActorAggKey = TScopedAggregatorKey<double, AActor>;
	using FActorQueryKey = TScopedQueryKey<int32, bool, AActor>;

	static_assert(std::is_invocable_v<decltype(&FActorStateKey::Set), const FActorStateKey*, UScopedHubSubsystem*, AActor*, int32, UObject*>,
		"TScopedStateKey<int32, AActor> must accept AActor*");
	static_assert(std::is_invocable_v<decltype(&FActorStateKey::Set), const FActorStateKey*, UScopedHubSubsystem*, APawn*, int32, UObject*>,
		"TScopedStateKey<int32, AActor> must accept derived APawn*");
	static_assert(!std::is_invocable_v<decltype(&FActorStateKey::Set), const FActorStateKey*, UScopedHubSubsystem*, UObject*, int32, UObject*>,
		"TScopedStateKey<int32, AActor> must reject base UObject*");
	static_assert(!std::is_invocable_v<decltype(&FActorStateKey::Set), const FActorStateKey*, UScopedHubSubsystem*, UWorld*, int32, UObject*>,
		"TScopedStateKey<int32, AActor> must reject unrelated UWorld*");

	static_assert(std::is_invocable_v<decltype(&FActorVoidSignalKey::Emit), const FActorVoidSignalKey*, UScopedHubSubsystem*, APawn*>,
		"TScopedSignalKey<void, AActor> must accept APawn*");
	static_assert(!std::is_invocable_v<decltype(&FActorVoidSignalKey::Emit), const FActorVoidSignalKey*, UScopedHubSubsystem*, UWorld*>,
		"TScopedSignalKey<void, AActor> must reject UWorld*");

	static_assert(std::is_invocable_v<decltype(&FActorIntSignalKey::Emit), const FActorIntSignalKey*, UScopedHubSubsystem*, AActor*, int32>,
		"TScopedSignalKey<int32, AActor> must accept AActor*");
	static_assert(!std::is_invocable_v<decltype(&FActorIntSignalKey::Emit), const FActorIntSignalKey*, UScopedHubSubsystem*, UScopedHubTestObject*, int32>,
		"TScopedSignalKey<int32, AActor> must reject UScopedHubTestObject*");

	static_assert(std::is_invocable_v<decltype(&FActorGateKey::IsActive), const FActorGateKey*, const UScopedHubSubsystem*, APawn*>,
		"TScopedGateKey<AActor> must accept APawn*");
	static_assert(!std::is_invocable_v<decltype(&FActorGateKey::IsActive), const FActorGateKey*, const UScopedHubSubsystem*, UWorld*>,
		"TScopedGateKey<AActor> must reject UWorld*");

	static_assert(std::is_invocable_v<decltype(&FActorAggKey::HasValue), const FActorAggKey*, const UScopedHubSubsystem*, APawn*>,
		"TScopedAggregatorKey<double, AActor> must accept APawn*");
	static_assert(!std::is_invocable_v<decltype(&FActorAggKey::HasValue), const FActorAggKey*, const UScopedHubSubsystem*, UWorld*>,
		"TScopedAggregatorKey<double, AActor> must reject UWorld*");
	static_assert(std::is_invocable_v<decltype(&FActorAggKey::HasBase), const FActorAggKey*, const UScopedHubSubsystem*, APawn*>,
		"TScopedAggregatorKey<double, AActor>::HasBase must accept APawn*");
	static_assert(!std::is_invocable_v<decltype(&FActorAggKey::HasBase), const FActorAggKey*, const UScopedHubSubsystem*, UWorld*>,
		"TScopedAggregatorKey<double, AActor>::HasBase must reject UWorld*");

	static_assert(std::is_invocable_v<decltype(&FActorQueryKey::template Execute<int32, bool>), const FActorQueryKey*, UScopedHubSubsystem*, APawn*, int32, bool&>,
		"TScopedQueryKey<int32, bool, AActor>::Execute must accept APawn*");
	static_assert(!std::is_invocable_v<decltype(&FActorQueryKey::template Execute<int32, bool>), const FActorQueryKey*, UScopedHubSubsystem*, UWorld*, int32, bool&>,
		"TScopedQueryKey<int32, bool, AActor>::Execute must reject UWorld*");
	static_assert(std::is_invocable_v<decltype(&FActorQueryKey::TryGetHandlerInfo), const FActorQueryKey*, const UScopedHubSubsystem*, APawn*, FScopedQueryHandlerInfo&>,
		"TScopedQueryKey<int32, bool, AActor>::TryGetHandlerInfo must accept APawn*");
	static_assert(!std::is_invocable_v<decltype(&FActorQueryKey::TryGetHandlerInfo), const FActorQueryKey*, const UScopedHubSubsystem*, UWorld*, FScopedQueryHandlerInfo&>,
		"TScopedQueryKey<int32, bool, AActor>::TryGetHandlerInfo must reject UWorld*");

	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	APawn* PawnHost = Guard.World->SpawnActor<APawn>();
	TestNotNull(TEXT("PawnHost spawned"), PawnHost);
	if (!PawnHost)
	{
		return false;
	}

	const FActorStateKey StateKey(Tag_Test_Int32);
	const FActorGateKey GateKey(Tag_Test_Bool);
	const FActorAggKey AggKey(Tag_Test_Double);

	TestTrue(TEXT("StateKey.Set on derived APawn*"), StateKey.Set(Hub, PawnHost, 77));
	int32 OutState = 0;
	TestTrue(TEXT("StateKey.TryGet on derived APawn*"), StateKey.TryGet(Hub, PawnHost, OutState));
	TestEqual(TEXT("OutState == 77"), OutState, 77);

	FScopedHubHandle GateHandle = GateKey.Acquire(Hub, PawnHost, nullptr, TEXT("TypedGate"));
	TestTrue(TEXT("GateKey active on APawn*"), GateKey.IsActive(Hub, PawnHost));
	Hub->Revoke(GateHandle);
	TestFalse(TEXT("GateKey inactive after revoke"), GateKey.IsActive(Hub, PawnHost));

	TestTrue(TEXT("AggKey.SetBase on APawn*"), AggKey.SetBase(Hub, PawnHost, 2.5));
	double OutAgg = 0.0;
	TestTrue(TEXT("AggKey.TryGet on APawn*"), AggKey.TryGet(Hub, PawnHost, OutAgg));
	TestEqual(TEXT("OutAgg == 2.5"), OutAgg, 2.5);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
