// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "Influence/ScopedHubInfluenceKeys.h"
#include "Observe/ScopedHubObserveKeys.h"
#include "Query/ScopedHubQueryKeys.h"
#include "ScopedHubSubsystem.h"
#include "Tests/ScopedHubTestCommon.h"
#include "Tests/ScopedHubTestTypes.h"

#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ScopedHubQueryTestsPrivate
{
	using FTestWorldGuard = ScopedHubTestCommon::FTestWorldGuard;

	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_VoidInvoke, "ScopedHub.QueryTest.VoidInvoke");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_VoidToBool, "ScopedHub.QueryTest.VoidToBool");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_Int32Invoke, "ScopedHub.QueryTest.Int32Invoke");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_Int64ToDouble, "ScopedHub.QueryTest.Int64ToDouble");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_TagToObj, "ScopedHub.QueryTest.TagToObj");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_StructToStruct, "ScopedHub.QueryTest.StructToStruct");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_Exclusive, "ScopedHub.QueryTest.Exclusive");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_StatusBool, "ScopedHub.QueryTest.StatusBool");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_StatusObj, "ScopedHub.QueryTest.StatusObj");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_StatusBadRaw, "ScopedHub.QueryTest.StatusBadRaw");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_AtomicState, "ScopedHub.QueryTest.AtomicState");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_AtomicQuery, "ScopedHub.QueryTest.AtomicQuery");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_SelfRevoke, "ScopedHub.QueryTest.SelfRevoke");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_HostDestroy, "ScopedHub.QueryTest.HostDestroy");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_Sweep, "ScopedHub.QueryTest.Sweep");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_CycleQuery, "ScopedHub.QueryTest.CycleQuery");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_CycleSignal, "ScopedHub.QueryTest.CycleSignal");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_CycleState, "ScopedHub.QueryTest.CycleState");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_SchemaExclusive, "ScopedHub.QueryTest.SchemaExclusive");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_SchemaStateFirst, "ScopedHub.QueryTest.SchemaStateFirst");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_SchemaConflict, "ScopedHub.QueryTest.SchemaConflict");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_ValAlpha, "ScopedHub.QueryTest.ValAlpha");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_ValBeta, "ScopedHub.QueryTest.ValBeta");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_RoutedInt32, "ScopedHub.QueryTest.RoutedInt32");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_RoutedEnum, "ScopedHub.QueryTest.RoutedEnum");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_RoutedInt64, "ScopedHub.QueryTest.RoutedInt64");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_RoutedTag, "ScopedHub.QueryTest.RoutedTag");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_RoutedStructItem, "ScopedHub.QueryTest.RoutedStructItem");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_RoutedStructUid, "ScopedHub.QueryTest.RoutedStructUid");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_RoutedStructKind, "ScopedHub.QueryTest.RoutedStructKind");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_RoutedStructTag, "ScopedHub.QueryTest.RoutedStructTag");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_RoutedBadField, "ScopedHub.QueryTest.RoutedBadField");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_RoutedConflict, "ScopedHub.QueryTest.RoutedConflict");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_FallbackUnkeyed, "ScopedHub.QueryTest.FallbackUnkeyed");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_FallbackKeyed, "ScopedHub.QueryTest.FallbackKeyed");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_CatRoot, "ScopedHub.QueryTest.Cat");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_CatEquipment, "ScopedHub.QueryTest.Cat.Equipment");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_CatEquipmentCore, "ScopedHub.QueryTest.Cat.Equipment.Core");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Q_CatAccessory, "ScopedHub.QueryTest.Cat.Accessory");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2CAllValueKindsInvokeAndZeroAllocMissTest,
	"ScopedHub.Stage2C.AllValueKindsInvokeAndZeroAllocMiss",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2CAllValueKindsInvokeAndZeroAllocMissTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubQueryTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	const int32 BaselineHosts = Hub->GetActiveHostCount();
	const int32 BaselineHandles = Hub->GetActiveHandleCount();

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* Owner = Guard.World->SpawnActor<AActor>();
	UScopedHubTestObject* TargetObj = NewObject<UScopedHubTestObject>(Host);

	const TScopedQueryKey<void, void> KVoidInvoke(Tag_Q_VoidInvoke);
	const TScopedQueryKey<void, bool> KVoidToBool(Tag_Q_VoidToBool);
	const TScopedQueryKey<int32, void> KInt32Invoke(Tag_Q_Int32Invoke);
	const TScopedQueryKey<int64, double> KInt64ToDouble(Tag_Q_Int64ToDouble);
	const TScopedQueryKey<FGameplayTag, UScopedHubTestObject*> KTagToObj(Tag_Q_TagToObj);
	const TScopedQueryKey<FScopedHubTestPayload, FScopedHubTestOtherPayload> KStructToStruct(Tag_Q_StructToStruct);

	// Misses must not allocate any HostBucket.
	TestEqual(TEXT("NoHandler before mount (void->void)"), KVoidInvoke.Execute(Hub, Host), EScopedQueryStatus::NoHandler);
	bool bBoolOut = true;
	TestEqual(TEXT("NoHandler before mount (void->bool)"), KVoidToBool.Execute(Hub, Host, bBoolOut), EScopedQueryStatus::NoHandler);
	TestTrue(TEXT("OutResponse untouched on NoHandler"), bBoolOut);
	FScopedQueryHandlerInfo MissingInfo;
	TestFalse(TEXT("TryGetHandlerInfo false before mount"), KVoidInvoke.TryGetHandlerInfo(Hub, Host, MissingInfo));
	TestEqual(TEXT("Zero HostBuckets allocated on miss"), Hub->GetActiveHostCount(), BaselineHosts);

	// 1. void -> void Invoke
	int32 InvokeCount = 0;
	FScopedHubHandle H1 = KVoidInvoke.RegisterHandler(Hub, Host, Owner, [&InvokeCount]() -> bool
	{
		++InvokeCount;
		return true;
	});
	TestTrue(TEXT("VoidInvoke handle valid"), H1.IsValid());
	TestTrue(TEXT("VoidInvoke TryQuery true"), KVoidInvoke.TryQuery(Hub, Host));
	TestEqual(TEXT("VoidInvoke ran once"), InvokeCount, 1);

	// 2. void -> bool
	FScopedHubHandle H2 = KVoidToBool.RegisterHandler(Hub, Host, Owner, [](bool& Out) -> bool
	{
		Out = false;
		return true;
	});
	TestTrue(TEXT("VoidToBool handle valid"), H2.IsValid());
	bBoolOut = true;
	TestTrue(TEXT("VoidToBool TryQuery true even when answer is false"), KVoidToBool.TryQuery(Hub, Host, bBoolOut));
	TestFalse(TEXT("VoidToBool wrote false"), bBoolOut);

	// 3. int32 -> void Invoke (accepts > 0, declines <= 0)
	int32 ConsumedTotal = 0;
	FScopedHubHandle H3 = KInt32Invoke.RegisterHandler(Hub, Host, Owner, [&ConsumedTotal](int32 Amount) -> bool
	{
		if (Amount <= 0)
		{
			return false;
		}
		ConsumedTotal += Amount;
		return true;
	});
	TestTrue(TEXT("Int32Invoke handle valid"), H3.IsValid());
	TestEqual(TEXT("Int32Invoke Handled for positive amount"), KInt32Invoke.Execute(Hub, Host, 5), EScopedQueryStatus::Handled);
	TestEqual(TEXT("Int32Invoke Declined for non-positive amount"), KInt32Invoke.Execute(Hub, Host, 0), EScopedQueryStatus::Declined);
	TestEqual(TEXT("ConsumedTotal accumulated"), ConsumedTotal, 5);

	// 4. int64 -> double
	FScopedHubHandle H4 = KInt64ToDouble.RegisterHandler(Hub, Host, Owner, [](int64 InVal, double& OutVal) -> bool
	{
		OutVal = static_cast<double>(InVal) * 0.5;
		return true;
	});
	TestTrue(TEXT("Int64ToDouble handle valid"), H4.IsValid());
	double DoubleOut = 0.0;
	TestTrue(TEXT("Int64ToDouble TryQuery succeeded"), KInt64ToDouble.TryQuery(Hub, Host, 9000000000LL, DoubleOut));
	TestEqual(TEXT("Int64ToDouble computed accurately"), DoubleOut, 4500000000.0);

	// 5. GameplayTag -> UObject* derived
	FScopedHubHandle H5 = KTagToObj.RegisterHandler(Hub, Host, Owner, [TargetObj](FGameplayTag InTag, UScopedHubTestObject*& OutObj) -> bool
	{
		if (InTag == Tag_Q_ValAlpha.GetTag())
		{
			OutObj = TargetObj;
			return true;
		}
		if (InTag == Tag_Q_ValBeta.GetTag())
		{
			OutObj = nullptr;
			return true;
		}
		return false;
	});
	TestTrue(TEXT("TagToObj handle valid"), H5.IsValid());
	UScopedHubTestObject* ObjOut = nullptr;
	TestTrue(TEXT("TagToObj returns TargetObj for Alpha"), KTagToObj.TryQuery(Hub, Host, Tag_Q_ValAlpha.GetTag(), ObjOut));
	TestEqual(TEXT("ObjOut matches TargetObj"), ObjOut, TargetObj);
	TestEqual(TEXT("TagToObj Handled with nullptr for Beta"), KTagToObj.Execute(Hub, Host, Tag_Q_ValBeta.GetTag(), ObjOut), EScopedQueryStatus::Handled);
	TestNull(TEXT("ObjOut explicitly set to nullptr"), ObjOut);

	// 6. UStruct -> UStruct
	FScopedHubHandle H6 = KStructToStruct.RegisterHandler(Hub, Host, Owner, [](const FScopedHubTestPayload& Req, FScopedHubTestOtherPayload& Out) -> bool
	{
		Out.Weight = static_cast<double>(Req.Count) * 2.5;
		return true;
	});
	TestTrue(TEXT("StructToStruct handle valid"), H6.IsValid());
	FScopedHubTestPayload StructReq;
	StructReq.Count = 4;
	StructReq.Label = TEXT("TestReq");
	FScopedHubTestOtherPayload StructOut;
	TestTrue(TEXT("StructToStruct TryQuery succeeded"), KStructToStruct.TryQuery(Hub, Host, StructReq, StructOut));
	TestEqual(TEXT("StructOut.Weight matches"), StructOut.Weight, 10.0);

	Hub->RevokeByOwner(Owner);
	TestEqual(TEXT("All handles cleaned after RevokeByOwner"), Hub->GetActiveHandleCount(), BaselineHandles);
	TestEqual(TEXT("HostBucket pruned when empty"), Hub->GetActiveHostCount(), BaselineHosts);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2CExclusiveSlotAndLazyDeadOwnerEvictionTest,
	"ScopedHub.Stage2C.ExclusiveSlotAndLazyDeadOwnerEviction",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2CExclusiveSlotAndLazyDeadOwnerEvictionTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubQueryTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	const int32 BaselineHandles = Hub->GetActiveHandleCount();

	AActor* Host = Guard.World->SpawnActor<AActor>();
	UScopedHubTestComponent* CompA = NewObject<UScopedHubTestComponent>(Host);
	CompA->RegisterComponent();
	UScopedHubTestComponent* CompB = NewObject<UScopedHubTestComponent>(Host);
	CompB->RegisterComponent();

	const TScopedQueryKey<void, int32> KExcl(Tag_Q_Exclusive);

	FScopedHubHandle HandleA = KExcl.RegisterHandler(Hub, Host, CompA, [](int32& Out) -> bool
	{
		Out = 101;
		return true;
	}, TEXT("ProviderA"));
	TestTrue(TEXT("ProviderA registered"), HandleA.IsValid());

	FScopedQueryHandlerInfo Info;
	TestTrue(TEXT("TryGetHandlerInfo true"), KExcl.TryGetHandlerInfo(Hub, Host, Info));
	TestEqual(TEXT("Info.Handle matches"), Info.Handle, HandleA);
	TestEqual(TEXT("Info.Owner matches CompA"), Info.Owner.Get(), static_cast<UObject*>(CompA));
	TestEqual(TEXT("Info.Reason matches"), Info.Reason, FName(TEXT("ProviderA")));

	// Duplicate registration while CompA is alive must fail loudly.
	AddExpectedError(TEXT("Exclusive 1-to-1 slot rejected duplicate registration"), EAutomationExpectedErrorFlags::Contains, 1);
	FScopedHubHandle DupHandle = KExcl.RegisterHandler(Hub, Host, CompB, [](int32& Out) -> bool
	{
		Out = 202;
		return true;
	}, TEXT("ProviderB"));
	TestFalse(TEXT("Duplicate handler rejected"), DupHandle.IsValid());

	int32 Val = 0;
	TestTrue(TEXT("ProviderA still serves query"), KExcl.TryQuery(Hub, Host, Val));
	TestEqual(TEXT("Value from ProviderA"), Val, 101);

	// Unregister CompA without calling RevokeByOwner / Sweep: lazy dead-owner check must treat it as absent.
	CompA->UnregisterComponent();
	TestFalse(TEXT("TryGetHandlerInfo false after CompA unregistered"), KExcl.TryGetHandlerInfo(Hub, Host, Info));
	TestEqual(TEXT("Execute returns NoHandler for unregistered owner"), KExcl.Execute(Hub, Host, Val), EScopedQueryStatus::NoHandler);

	// Registering CompB must defensively evict stale CompA and mount cleanly.
	AddExpectedMessagePlain(TEXT("Evicting stale dead-owner Query handler"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	FScopedHubHandle HandleB = KExcl.RegisterHandler(Hub, Host, CompB, [](int32& Out) -> bool
	{
		Out = 202;
		return true;
	}, TEXT("ProviderB"));
	TestTrue(TEXT("ProviderB took over after stale CompA evicted"), HandleB.IsValid());
	TestTrue(TEXT("Query now served by ProviderB"), KExcl.TryQuery(Hub, Host, Val));
	TestEqual(TEXT("Value from ProviderB"), Val, 202);
	TestEqual(TEXT("Only ProviderB handle remains active above baseline"), Hub->GetActiveHandleCount(), BaselineHandles + 1);

	Hub->Revoke(HandleB);
	TestEqual(TEXT("All handles cleaned back to baseline"), Hub->GetActiveHandleCount(), BaselineHandles);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2CStatusDistinctionAndInvalidResponseTest,
	"ScopedHub.Stage2C.StatusDistinctionHandledDeclinedNoHandlerInvalid",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2CStatusDistinctionAndInvalidResponseTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubQueryTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* Owner = Guard.World->SpawnActor<AActor>();

	const TScopedQueryKey<int32, bool> KStatusBool(Tag_Q_StatusBool);
	const TScopedQueryKey<int32, UObject*> KStatusObj(Tag_Q_StatusObj);

	// 1. Handled(false) vs Declined vs NoHandler
	FScopedHubHandle HBool = KStatusBool.RegisterHandler(Hub, Host, Owner, [](int32 Code, bool& Out) -> bool
	{
		if (Code == 0)
		{
			Out = false;
			return true; // Handled with false
		}
		if (Code == 1)
		{
			Out = true;
			return true; // Handled with true
		}
		return false; // Declined
	});
	TestTrue(TEXT("HBool valid"), HBool.IsValid());

	bool OutBool = true;
	TestEqual(TEXT("Code 0 -> Handled"), KStatusBool.Execute(Hub, Host, 0, OutBool), EScopedQueryStatus::Handled);
	TestFalse(TEXT("OutBool is false"), OutBool);

	OutBool = true;
	TestEqual(TEXT("Code 99 -> Declined"), KStatusBool.Execute(Hub, Host, 99, OutBool), EScopedQueryStatus::Declined);
	TestTrue(TEXT("OutBool untouched on Declined"), OutBool);
	TestFalse(TEXT("TryQuery returns false on Declined"), KStatusBool.TryQuery(Hub, Host, 99, OutBool));

	// 2. Handled(nullptr) vs Declined
	FScopedHubHandle HObj = KStatusObj.RegisterHandler(Hub, Host, Owner, [](int32 Code, UObject*& Out) -> bool
	{
		if (Code == 0)
		{
			Out = nullptr;
			return true;
		}
		return false;
	});
	TestTrue(TEXT("HObj valid"), HObj.IsValid());

	UObject* OutObj = Host;
	TestEqual(TEXT("Code 0 -> Handled(nullptr)"), KStatusObj.Execute(Hub, Host, 0, OutObj), EScopedQueryStatus::Handled);
	TestNull(TEXT("OutObj written as nullptr"), OutObj);

	OutObj = Host;
	TestEqual(TEXT("Code 1 -> Declined"), KStatusObj.Execute(Hub, Host, 1, OutObj), EScopedQueryStatus::Declined);
	TestEqual(TEXT("OutObj untouched on Declined"), OutObj, static_cast<UObject*>(Host));

	// 3. Raw handler returning wrong value kind must fail safely with Invalid.
	FScopedQuerySchema BadSchema;
	BadSchema.RequestKind = EScopedValueKind::Empty;
	BadSchema.ResponseKind = EScopedValueKind::Int32;
	FScopedHubHandle HBad = Hub->RegisterQueryHandlerRaw(
		Host,
		Tag_Q_StatusBadRaw.GetTag(),
		BadSchema,
		Owner,
		[](const FScopedValueView&, FScopedValue& OutVal) -> bool
		{
			OutVal = FScopedValue::MakeBool(true); // Mismatch: schema expects Int32
			return true;
		});
	TestTrue(TEXT("HBad valid"), HBad.IsValid());

	AddExpectedError(TEXT("mismatched response kind"), EAutomationExpectedErrorFlags::Contains, 1);
	FScopedValue RawOut;
	TestEqual(
		TEXT("Mismatched handler response returns Invalid"),
		Hub->ExecuteQueryRaw(Host, Tag_Q_StatusBadRaw.GetTag(), FScopedValue(), EScopedValueKind::Int32, nullptr, RawOut),
		EScopedQueryStatus::Invalid);

	// Invalid Host / Invalid Tag
	TestEqual(TEXT("Null Host returns Invalid"), KStatusBool.Execute(Hub, nullptr, 0, OutBool), EScopedQueryStatus::Invalid);
	TestEqual(TEXT("Invalid Tag returns Invalid"),
		Hub->ExecuteQueryRaw(Host, FGameplayTag(), FScopedValue(), EScopedValueKind::Empty, nullptr, RawOut),
		EScopedQueryStatus::Invalid);

	Hub->RevokeByOwner(Owner);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2CAtomicOwnerRevokeSelfRevokeHostDestroyAndSweepTest,
	"ScopedHub.Stage2C.AtomicOwnerRevokeSelfRevokeHostDestroyAndSweep",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2CAtomicOwnerRevokeSelfRevokeHostDestroyAndSweepTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubQueryTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* ProviderOwner = Guard.World->SpawnActor<AActor>();
	AActor* ExternalListener = Guard.World->SpawnActor<AActor>();

	const TScopedStateKey<int32> KState(Tag_Q_AtomicState);
	const TScopedQueryKey<void, int32> KQuery(Tag_Q_AtomicQuery);

	TestTrue(TEXT("SetState owned by ProviderOwner"), KState.Set(Hub, Host, 77, ProviderOwner));
	FScopedHubHandle HQuery = KQuery.RegisterHandler(Hub, Host, ProviderOwner, [](int32& Out) -> bool
	{
		Out = 77;
		return true;
	});
	TestTrue(TEXT("Query handler registered"), HQuery.IsValid());

	bool bSawCleared = false;
	bool bQueryAbsentDuringStateCleared = false;
	FScopedHubHandle HSub = KState.Subscribe(
		Hub,
		Host,
		ExternalListener,
		[](int32) {},
		/* bReplayCurrent = */ false,
		[Hub, Host, &KQuery, &bSawCleared, &bQueryAbsentDuringStateCleared]()
		{
			bSawCleared = true;
			int32 AtomicOut = 0;
			bQueryAbsentDuringStateCleared = (KQuery.Execute(Hub, Host, AtomicOut) == EScopedQueryStatus::NoHandler);
		});
	TestTrue(TEXT("State subscriber valid"), HSub.IsValid());

	// Phase 2 must atomically clear QueryHandler before Phase 3 fires State.OnCleared.
	TestTrue(TEXT("Query handle active before RevokeByOwner"), Hub->IsHandleActive(HQuery));
	TestTrue(TEXT("External subscriber active before RevokeByOwner"), Hub->IsHandleActive(HSub));
	Hub->RevokeByOwner(ProviderOwner);
	TestTrue(TEXT("External State.OnCleared fired"), bSawCleared);
	TestTrue(TEXT("QueryHandler already gone during State.OnCleared"), bQueryAbsentDuringStateCleared);
	TestFalse(TEXT("Query handle inactive after RevokeByOwner"), Hub->IsHandleActive(HQuery));
	TestTrue(TEXT("External subscriber still active after RevokeByOwner"), Hub->IsHandleActive(HSub));
	Hub->Revoke(HSub);
	TestFalse(TEXT("External subscriber inactive after Revoke"), Hub->IsHandleActive(HSub));

	// Self-revoking handler during ExecuteQuery must complete safely without crash.
	const TScopedQueryKey<void, int32> KSelf(Tag_Q_SelfRevoke);
	FScopedHubHandle SelfHandle;
	SelfHandle = KSelf.RegisterHandler(Hub, Host, ProviderOwner, [Hub, &SelfHandle](int32& Out) -> bool
	{
		Hub->Revoke(SelfHandle);
		Out = 42;
		return true;
	});
	TestTrue(TEXT("Self-revoking handle active before Execute"), Hub->IsHandleActive(SelfHandle));
	int32 SelfOut = 0;
	TestEqual(TEXT("Self-revoking handler returns Handled"), KSelf.Execute(Hub, Host, SelfOut), EScopedQueryStatus::Handled);
	TestEqual(TEXT("Self-revoking handler produced 42"), SelfOut, 42);
	TestFalse(TEXT("Self-revoking handle inactive after self-revoke"), Hub->IsHandleActive(SelfHandle));
	TestEqual(TEXT("Next Execute returns NoHandler"), KSelf.Execute(Hub, Host, SelfOut), EScopedQueryStatus::NoHandler);

	// Host destruction cleans up Query handler handles & owner tracking.
	const int32 BaselineHandles = Hub->GetActiveHandleCount();
	const int32 BaselineTrackedComps = Hub->GetTrackedComponentOwnerCount();
	AActor* TempHost = Guard.World->SpawnActor<AActor>();
	const TScopedQueryKey<void, void> KHostDestroy(Tag_Q_HostDestroy);
	FScopedHubHandle HTemp = KHostDestroy.RegisterHandler(Hub, TempHost, ProviderOwner, []() -> bool { return true; });
	TestTrue(TEXT("TempHost handler registered"), HTemp.IsValid());
	TestTrue(TEXT("TempHost handle active before destroy"), Hub->IsHandleActive(HTemp));
	TestEqual(TEXT("1 active handle added before TempHost destroy"), Hub->GetActiveHandleCount(), BaselineHandles + 1);
	TempHost->Destroy();
	TestFalse(TEXT("TempHost handle inactive after TempHost destroy"), Hub->IsHandleActive(HTemp));
	TestEqual(TEXT("Active handles returned to baseline after TempHost destroy"), Hub->GetActiveHandleCount(), BaselineHandles);

	// SweepInvalidComponentOwners revokes unregistered UActorComponent query owners.
	UScopedHubTestComponent* DynComp = NewObject<UScopedHubTestComponent>(Host);
	DynComp->RegisterComponent();
	const TScopedQueryKey<void, void> KSweep(Tag_Q_Sweep);
	FScopedHubHandle HSweep = KSweep.RegisterHandler(Hub, Host, DynComp, []() -> bool { return true; });
	TestTrue(TEXT("DynComp handler registered"), HSweep.IsValid());
	TestTrue(TEXT("DynComp handle active before sweep"), Hub->IsHandleActive(HSweep));
	TestEqual(TEXT("1 tracked component owner added"), Hub->GetTrackedComponentOwnerCount(), BaselineTrackedComps + 1);
	DynComp->UnregisterComponent();
	Hub->SweepInvalidComponentOwners();
	TestFalse(TEXT("DynComp handle inactive after sweep"), Hub->IsHandleActive(HSweep));
	TestEqual(TEXT("Active handles returned to baseline after Sweep"), Hub->GetActiveHandleCount(), BaselineHandles);
	TestEqual(TEXT("Tracked component owners returned to baseline after Sweep"), Hub->GetTrackedComponentOwnerCount(), BaselineTrackedComps);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2CCrossFacilityCycleDetectionTest,
	"ScopedHub.Stage2C.CrossFacilityCycleDetection",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2CCrossFacilityCycleDetectionTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubQueryTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	Hub->SetSuppressCycleEnsureForTests(true);
	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* Owner = Guard.World->SpawnActor<AActor>();

	const TScopedQueryKey<int32, int32> KCycleQ(Tag_Q_CycleQuery);
	const TScopedSignalKey<int32> KCycleSig(Tag_Q_CycleSignal);
	const TScopedStateKey<int32> KCycleState(Tag_Q_CycleState);

	int32 QueryCycleHitCount = 0;
	int32 SignalAbortCount = 0;
	EScopedQueryStatus DeepestStatus = EScopedQueryStatus::Handled;

	// Cycle: State -> Query -> Signal -> State
	FScopedHubHandle HQ = KCycleQ.RegisterHandler(Hub, Host, Owner, [Hub, Host, &KCycleSig, &SignalAbortCount](int32 Step, int32& Out) -> bool
	{
		if (!KCycleSig.Emit(Hub, Host, Step + 1))
		{
			++SignalAbortCount;
		}
		Out = Step;
		return true;
	});
	FScopedHubHandle HSig = KCycleSig.Subscribe(Hub, Host, Owner, [Hub, Host, &KCycleState](int32 Step)
	{
		KCycleState.Set(Hub, Host, Step, nullptr);
	});
	FScopedHubHandle HState = KCycleState.Subscribe(
		Hub,
		Host,
		Owner,
		[Hub, Host, &KCycleQ, &QueryCycleHitCount, &DeepestStatus](int32 Step)
		{
			int32 NestedOut = 0;
			const EScopedQueryStatus NestedStatus = KCycleQ.Execute(Hub, Host, Step + 1, NestedOut);
			if (NestedStatus == EScopedQueryStatus::CycleDetected)
			{
				++QueryCycleHitCount;
				DeepestStatus = NestedStatus;
			}
		},
		/* bReplayCurrent = */ false);
	TestTrue(TEXT("Cycle setup handles valid"), HQ.IsValid() && HSig.IsValid() && HState.IsValid());

	// 1. Start from State -> depth 16 lands on Query hop (returns EScopedQueryStatus::CycleDetected + Error + ensureMsgf).
	AddExpectedError(TEXT("MaxDispatchDepth"), EAutomationExpectedErrorFlags::Contains, 2);
	TestTrue(TEXT("Root State.Set completed safely after inner cycle abort"), KCycleState.Set(Hub, Host, 0, nullptr));
	TestEqual(TEXT("Inner Query detected cycle"), DeepestStatus, EScopedQueryStatus::CycleDetected);
	TestEqual(TEXT("Query cycle tripped exactly once"), QueryCycleHitCount, 1);

	// 2. Start from Query -> depth 16 lands on Signal hop (Emit returns false + Error + ensureMsgf, never silent).
	int32 RootOut = 0;
	TestEqual(TEXT("Root Query completed safely after inner Signal cycle abort"), KCycleQ.Execute(Hub, Host, 100, RootOut), EScopedQueryStatus::Handled);
	TestEqual(TEXT("Inner Signal aborted cycle loudly once"), SignalAbortCount, 1);

	Hub->RevokeByOwner(Owner);
	Hub->SetSuppressCycleEnsureForTests(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2CQuerySchemaIsolationAndValueBoxTest,
	"ScopedHub.Stage2C.QuerySchemaIsolationAndValueBox",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2CQuerySchemaIsolationAndValueBoxTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubQueryTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	// 1. Single-value FScopedChannelSchema must reject Category::Query (non-invasive separation).
	FScopedChannelSchema InvalidSingleSchema;
	InvalidSingleSchema.Category = EScopedChannelCategory::Query;
	InvalidSingleSchema.ValueKind = EScopedValueKind::Int32;
	TestFalse(TEXT("FScopedChannelSchema::IsValid rejects Query"), InvalidSingleSchema.IsValid());

	AddExpectedError(TEXT("Invalid schema"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("RegisterChannelSchema rejects Query category"), Hub->RegisterChannelSchema(Tag_Q_SchemaExclusive.GetTag(), InvalidSingleSchema));

	// 2. Register QuerySchema, then attempt State/Gate/Aggregator on same Tag -> rejected!
	const int32 BaselineSchemas = Hub->GetRegisteredSchemaCount();
	const TScopedQueryKey<int32, bool> KQueryFirst(Tag_Q_SchemaExclusive);
	TestTrue(TEXT("RegisterQuerySchema succeeds"), KQueryFirst.RegisterSchema(Hub));
	TestEqual(TEXT("Registered schema count includes QuerySchemas"), Hub->GetRegisteredSchemaCount(), BaselineSchemas + 1);

	FScopedQuerySchema QueriedSchema;
	TestTrue(TEXT("GetQuerySchema returns registered schema"), Hub->GetQuerySchema(Tag_Q_SchemaExclusive.GetTag(), QueriedSchema));
	TestEqual(TEXT("Schema RequestKind matches"), QueriedSchema.RequestKind, EScopedValueKind::Int32);
	TestEqual(TEXT("Schema ResponseKind matches"), QueriedSchema.ResponseKind, EScopedValueKind::Bool);

	AddExpectedError(TEXT("Schema conflict"), EAutomationExpectedErrorFlags::Contains, 2);
	const TScopedStateKey<int32> KConflictingState(Tag_Q_SchemaExclusive);
	TestFalse(TEXT("State schema conflicts with existing Query tag"), KConflictingState.RegisterSchema(Hub));
	const TScopedGateKey KConflictingGate(Tag_Q_SchemaExclusive);
	TestFalse(TEXT("Gate schema conflicts with existing Query tag"), KConflictingGate.RegisterSchema(Hub));

	// 3. Register State first, then attempt Query on same Tag -> rejected!
	const TScopedStateKey<int32> KStateFirst(Tag_Q_SchemaStateFirst);
	TestTrue(TEXT("State schema registered first"), KStateFirst.RegisterSchema(Hub));

	AddExpectedError(TEXT("Schema conflict"), EAutomationExpectedErrorFlags::Contains, 1);
	const TScopedQueryKey<int32, int32> KQueryOnStateTag(Tag_Q_SchemaStateFirst);
	TestFalse(TEXT("Query schema conflicts with existing State tag"), KQueryOnStateTag.RegisterSchema(Hub));

	// 4. Query schema mismatch (same tag, different signature) -> rejected!
	const TScopedQueryKey<int32, bool> KSigA(Tag_Q_SchemaConflict);
	const TScopedQueryKey<int32, double> KSigB(Tag_Q_SchemaConflict);
	TestTrue(TEXT("SigA registered"), KSigA.RegisterSchema(Hub));
	AddExpectedError(TEXT("Schema conflict"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("SigB conflicts with SigA"), KSigB.RegisterSchema(Hub));

	// 5. FScopedHubValueBox pack/unpack roundtrip across all value kinds.
	FScopedHubValueBox Box;
	TestTrue(TEXT("Fresh box is empty"), Box.IsEmpty());
	TestEqual(TEXT("Fresh box kind Empty"), Box.GetKind(), EScopedValueKind::Empty);

	Box.SetBool(true);
	bool bVal = false;
	TestTrue(TEXT("TryGetBool"), Box.TryGetBool(bVal) && bVal);

	Box.SetInt32(-42);
	int32 I32 = 0;
	TestTrue(TEXT("TryGetInt32"), Box.TryGetInt32(I32) && I32 == -42);

	Box.SetInt64(1234567890123LL);
	int64 I64 = 0;
	TestTrue(TEXT("TryGetInt64"), Box.TryGetInt64(I64) && I64 == 1234567890123LL);

	Box.SetDouble(3.25);
	double Dbl = 0.0;
	TestTrue(TEXT("TryGetDouble"), Box.TryGetDouble(Dbl) && Dbl == 3.25);

	Box.SetTag(Tag_Q_ValAlpha.GetTag());
	FGameplayTag TagOut;
	TestTrue(TEXT("TryGetTag"), Box.TryGetTag(TagOut) && TagOut == Tag_Q_ValAlpha.GetTag());

	UScopedHubTestObject* Obj = NewObject<UScopedHubTestObject>(Guard.World);
	Box.SetObject(Obj);
	UObject* ObjOut = nullptr;
	TestTrue(TEXT("TryGetObject"), Box.TryGetObject(ObjOut) && ObjOut == Obj);

	FScopedHubTestPayload PayloadIn;
	PayloadIn.Count = 19;
	PayloadIn.Label = TEXT("BoxStruct");
	Box.SetStruct(FScopedHubTestPayload::StaticStruct(), &PayloadIn);
	FScopedHubTestPayload PayloadOut;
	TestTrue(TEXT("CopyStructTo"), Box.CopyStructTo(FScopedHubTestPayload::StaticStruct(), &PayloadOut));
	TestEqual(TEXT("Struct Count roundtrip"), PayloadOut.Count, 19);
	TestEqual(TEXT("Struct Label roundtrip"), PayloadOut.Label, FName(TEXT("BoxStruct")));

	Box.Reset();
	TestTrue(TEXT("Reset clears box"), Box.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2DRoutedSmallScopePrecedenceAllKeyKindsTest,
	"ScopedHub.Stage2D.RoutedInt32EnumInt64TagAndSmallScopePrecedence",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2DRoutedSmallScopePrecedenceAllKeyKindsTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubQueryTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	const int32 BaselineHandles = Hub->GetActiveHandleCount();
	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* OwnerA = Guard.World->SpawnActor<AActor>();
	AActor* OwnerB = Guard.World->SpawnActor<AActor>();

	// 1. Int32 scalar Routed: Exact > narrow Range > wide Range > Fallback; higher Priority overrides smaller scope; Declined does NOT fall through.
	const auto KInt32 = TScopedQueryKey<int32, int32>::MakeRouted(Tag_Q_RoutedInt32.GetTag());
	int32 WideCalls = 0;
	int32 NarrowCalls = 0;
	int32 ExactCalls = 0;
	int32 FallbackCalls = 0;

	// Register intentionally out of specificity order (exact first, then wide, then fallback, then narrow) to verify order independence.
	FScopedHubHandle HExact = KInt32.RegisterHandler(
		Hub, Host, OwnerA,
		FScopedQueryRouteMatcher::ExactInt32(180150, 0),
		[&ExactCalls](int32 Req, int32& Out) -> bool
		{
			++ExactCalls;
			if (Req == 180150)
			{
				Out = 300;
				return true;
			}
			return false;
		}, TEXT("Exact180150"));
	FScopedHubHandle HWide = KInt32.RegisterHandler(
		Hub, Host, OwnerA,
		FScopedQueryRouteMatcher::RangeInt32(180000, 189999, 0),
		[&WideCalls](int32, int32& Out) -> bool
		{
			++WideCalls;
			Out = 100;
			return true;
		}, TEXT("WideRange"));
	FScopedHubHandle HFallback = KInt32.RegisterHandler(
		Hub, Host, OwnerA,
		FScopedQueryRouteMatcher::Fallback(0),
		[&FallbackCalls](int32, int32& Out) -> bool
		{
			++FallbackCalls;
			Out = 10;
			return true;
		}, TEXT("Fallback"));
	FScopedHubHandle HNarrow = KInt32.RegisterHandler(
		Hub, Host, OwnerB,
		FScopedQueryRouteMatcher::RangeInt32(180100, 180199, 0),
		[&NarrowCalls](int32 Req, int32& Out) -> bool
		{
			++NarrowCalls;
			if (Req == 180199)
			{
				return false; // Explicitly decline to verify NO fallthrough to WideRange in Routed mode.
			}
			Out = 200;
			return true;
		}, TEXT("NarrowRange"));

	TestTrue(TEXT("All 4 Int32 routed handles valid"), HExact.IsValid() && HWide.IsValid() && HFallback.IsValid() && HNarrow.IsValid());
	TestEqual(TEXT("Handler count is 4"), KInt32.GetHandlerCount(Hub, Host), 4);

	int32 OutVal = 0;
	TestTrue(TEXT("Exact 180150 wins over narrow & wide"), KInt32.TryQuery(Hub, Host, 180150, OutVal));
	TestEqual(TEXT("Exact response 300"), OutVal, 300);

	TestTrue(TEXT("Narrow range 180120 wins over wide"), KInt32.TryQuery(Hub, Host, 180120, OutVal));
	TestEqual(TEXT("Narrow response 200"), OutVal, 200);

	TestTrue(TEXT("Wide range 185000 wins over fallback"), KInt32.TryQuery(Hub, Host, 185000, OutVal));
	TestEqual(TEXT("Wide response 100"), OutVal, 100);

	TestTrue(TEXT("Unmatched 99999 hits fallback"), KInt32.TryQuery(Hub, Host, 99999, OutVal));
	TestEqual(TEXT("Fallback response 10"), OutVal, 10);

	const int32 WideBeforeDecline = WideCalls;
	TestEqual(TEXT("Declined in Narrow does NOT fall through in Routed mode"), KInt32.Execute(Hub, Host, 180199, OutVal), EScopedQueryStatus::Declined);
	TestEqual(TEXT("Wide handler was NOT invoked on Routed Declined"), WideCalls, WideBeforeDecline);

	// Higher Priority wide range overrides Priority 0 Exact!
	FScopedHubHandle HHighPri = KInt32.RegisterHandler(
		Hub, Host, OwnerB,
		FScopedQueryRouteMatcher::RangeInt32(180000, 189999, 10),
		[](int32, int32& Out) -> bool
		{
			Out = 999;
			return true;
		}, TEXT("HighPriOverride"));
	TestTrue(TEXT("High priority override handle valid"), HHighPri.IsValid());
	TestTrue(TEXT("High priority overrides Exact 180150"), KInt32.TryQuery(Hub, Host, 180150, OutVal));
	TestEqual(TEXT("High priority value 999"), OutVal, 999);
	Hub->Revoke(HHighPri);

	// 2. Enum scalar Routed (UENUM uint8 underlying)
	const auto KEnum = TScopedQueryKey<EScopedHubTestItemKind, int32>::MakeRouted(Tag_Q_RoutedEnum.GetTag());
	FScopedHubHandle HEnumEquip = KEnum.RegisterHandler(
		Hub, Host, OwnerA,
		FScopedQueryRouteMatcher::ExactEnum(EScopedHubTestItemKind::Equipment),
		[](EScopedHubTestItemKind, int32& Out) -> bool { Out = 42; return true; });
	FScopedHubHandle HEnumAcc = KEnum.RegisterHandler(
		Hub, Host, OwnerB,
		FScopedQueryRouteMatcher::ExactEnum(EScopedHubTestItemKind::Accessory),
		[](EScopedHubTestItemKind, int32& Out) -> bool { Out = 84; return true; });
	TestTrue(TEXT("Enum routed handles valid"), HEnumEquip.IsValid() && HEnumAcc.IsValid());
	TestTrue(TEXT("Enum Equipment routed"), KEnum.TryQuery(Hub, Host, EScopedHubTestItemKind::Equipment, OutVal));
	TestEqual(TEXT("Enum Equipment value"), OutVal, 42);
	TestTrue(TEXT("Enum Accessory routed"), KEnum.TryQuery(Hub, Host, EScopedHubTestItemKind::Accessory, OutVal));
	TestEqual(TEXT("Enum Accessory value"), OutVal, 84);
	TestEqual(TEXT("Enum Consumable NoHandler"), KEnum.Execute(Hub, Host, EScopedHubTestItemKind::Consumable, OutVal), EScopedQueryStatus::NoHandler);

	// 3. Int64 scalar Routed (including large 64-bit & signed-span ranges)
	const auto KInt64 = TScopedQueryKey<int64, int32>::MakeRouted(Tag_Q_RoutedInt64.GetTag());
	FScopedHubHandle HI64Wide = KInt64.RegisterHandler(
		Hub, Host, OwnerA,
		FScopedQueryRouteMatcher::RangeInt64(-1000000000000LL, 9000000000000LL),
		[](int64, int32& Out) -> bool { Out = 1; return true; });
	FScopedHubHandle HI64Narrow = KInt64.RegisterHandler(
		Hub, Host, OwnerB,
		FScopedQueryRouteMatcher::RangeInt64(5000000000000LL, 5000000001000LL),
		[](int64, int32& Out) -> bool { Out = 2; return true; });
	TestTrue(TEXT("Int64 routed handles valid"), HI64Wide.IsValid() && HI64Narrow.IsValid());
	TestTrue(TEXT("Int64 narrow wins"), KInt64.TryQuery(Hub, Host, 5000000000500LL, OutVal));
	TestEqual(TEXT("Int64 narrow value"), OutVal, 2);
	TestTrue(TEXT("Int64 negative in wide wins"), KInt64.TryQuery(Hub, Host, -500000000000LL, OutVal));
	TestEqual(TEXT("Int64 wide value"), OutVal, 1);

	// 4. GameplayTag scalar Routed: ExactTag > deep TagPrefix > shallow TagPrefix > Fallback
	const auto KTag = TScopedQueryKey<FGameplayTag, int32>::MakeRouted(Tag_Q_RoutedTag.GetTag());
	FScopedHubHandle HTagRoot = KTag.RegisterHandler(
		Hub, Host, OwnerA,
		FScopedQueryRouteMatcher::TagPrefix(Tag_Q_CatRoot.GetTag()),
		[](FGameplayTag, int32& Out) -> bool { Out = 11; return true; });
	FScopedHubHandle HTagEquipPrefix = KTag.RegisterHandler(
		Hub, Host, OwnerA,
		FScopedQueryRouteMatcher::TagPrefix(Tag_Q_CatEquipment.GetTag()),
		[](FGameplayTag, int32& Out) -> bool { Out = 22; return true; });
	FScopedHubHandle HTagEquipExact = KTag.RegisterHandler(
		Hub, Host, OwnerB,
		FScopedQueryRouteMatcher::ExactTag(Tag_Q_CatEquipment.GetTag()),
		[](FGameplayTag, int32& Out) -> bool { Out = 33; return true; });
	FScopedHubHandle HTagFallback = KTag.RegisterHandler(
		Hub, Host, OwnerB,
		FScopedQueryRouteMatcher::Fallback(),
		[](FGameplayTag, int32& Out) -> bool { Out = 44; return true; });
	TestTrue(TEXT("Tag routed handles valid"), HTagRoot.IsValid() && HTagEquipPrefix.IsValid() && HTagEquipExact.IsValid() && HTagFallback.IsValid());

	TestTrue(TEXT("ExactTag wins over same-tag TagPrefix"), KTag.TryQuery(Hub, Host, Tag_Q_CatEquipment.GetTag(), OutVal));
	TestEqual(TEXT("ExactTag value 33"), OutVal, 33);
	TestTrue(TEXT("Deeper TagPrefix wins for child Core"), KTag.TryQuery(Hub, Host, Tag_Q_CatEquipmentCore.GetTag(), OutVal));
	TestEqual(TEXT("Deep TagPrefix value 22"), OutVal, 22);
	TestTrue(TEXT("Shallow TagPrefix matches sibling Accessory"), KTag.TryQuery(Hub, Host, Tag_Q_CatAccessory.GetTag(), OutVal));
	TestEqual(TEXT("Shallow TagPrefix value 11"), OutVal, 11);
	TestTrue(TEXT("Empty tag falls back to Fallback"), KTag.TryQuery(Hub, Host, FGameplayTag(), OutVal));
	TestEqual(TEXT("Fallback value 44"), OutVal, 44);

	Hub->RevokeByOwner(OwnerA);
	Hub->RevokeByOwner(OwnerB);
	TestEqual(TEXT("All handles cleaned after RevokeByOwner"), Hub->GetActiveHandleCount(), BaselineHandles);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2DRoutedStructFieldReflectionAndSchemaTest,
	"ScopedHub.Stage2D.RoutedStructFieldReflectionAndSchemaValidation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2DRoutedStructFieldReflectionAndSchemaTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubQueryTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* Owner = Guard.World->SpawnActor<AActor>();

	// Struct routing by Int32, Int64, UENUM, and FGameplayTag fields
	const auto KByItemId = TScopedQueryKey<FScopedHubTestRoutedRequest, int32>::MakeRoutedByField<int32>(
		Tag_Q_RoutedStructItem.GetTag(), TEXT("ItemId"));
	const auto KByUid = TScopedQueryKey<FScopedHubTestRoutedRequest, int32>::MakeRoutedByField<int64>(
		Tag_Q_RoutedStructUid.GetTag(), TEXT("EntityUid"));
	const auto KByKind = TScopedQueryKey<FScopedHubTestRoutedRequest, int32>::MakeRoutedByField<EScopedHubTestItemKind>(
		Tag_Q_RoutedStructKind.GetTag(), TEXT("ItemKind"));
	const auto KByTag = TScopedQueryKey<FScopedHubTestRoutedRequest, int32>::MakeRoutedByField<FGameplayTag>(
		Tag_Q_RoutedStructTag.GetTag(), TEXT("CategoryTag"));

	TestTrue(TEXT("ItemId field handle"), KByItemId.RegisterHandler(
		Hub, Host, Owner, FScopedQueryRouteMatcher::RangeInt32(180000, 189999),
		[](const FScopedHubTestRoutedRequest& Req, int32& Out) -> bool { Out = Req.ItemId + 1; return true; }).IsValid());
	TestTrue(TEXT("Uid field handle"), KByUid.RegisterHandler(
		Hub, Host, Owner, FScopedQueryRouteMatcher::RangeInt64(10000000000LL, 20000000000LL),
		[](const FScopedHubTestRoutedRequest&, int32& Out) -> bool { Out = 64; return true; }).IsValid());
	TestTrue(TEXT("Kind enum field handle"), KByKind.RegisterHandler(
		Hub, Host, Owner, FScopedQueryRouteMatcher::ExactEnum(EScopedHubTestItemKind::Equipment),
		[](const FScopedHubTestRoutedRequest&, int32& Out) -> bool { Out = 77; return true; }).IsValid());
	TestTrue(TEXT("Tag field handle"), KByTag.RegisterHandler(
		Hub, Host, Owner, FScopedQueryRouteMatcher::TagPrefix(Tag_Q_CatEquipment.GetTag()),
		[](const FScopedHubTestRoutedRequest&, int32& Out) -> bool { Out = 88; return true; }).IsValid());

	FScopedHubTestRoutedRequest Req;
	Req.ItemId = 180005;
	Req.EntityUid = 15000000000LL;
	Req.ItemKind = EScopedHubTestItemKind::Equipment;
	Req.CategoryTag = Tag_Q_CatEquipmentCore.GetTag();

	int32 Out = 0;
	TestTrue(TEXT("Struct routed by Int32 field"), KByItemId.TryQuery(Hub, Host, Req, Out) && Out == 180006);
	TestTrue(TEXT("Struct routed by Int64 field"), KByUid.TryQuery(Hub, Host, Req, Out) && Out == 64);
	TestTrue(TEXT("Struct routed by UENUM field"), KByKind.TryQuery(Hub, Host, Req, Out) && Out == 77);
	TestTrue(TEXT("Struct routed by FGameplayTag field"), KByTag.TryQuery(Hub, Host, Req, Out) && Out == 88);

	// Invalid field name or mismatched field type must fail schema validation!
	const auto KMissingField = TScopedQueryKey<FScopedHubTestRoutedRequest, int32>::MakeRoutedByField<int32>(
		Tag_Q_RoutedBadField.GetTag(), TEXT("NoSuchField"));
	const auto KWrongTypeField = TScopedQueryKey<FScopedHubTestRoutedRequest, int32>::MakeRoutedByField<int32>(
		Tag_Q_RoutedBadField.GetTag(), TEXT("ContextLabel"));
	AddExpectedError(TEXT("Invalid Query schema"), EAutomationExpectedErrorFlags::Contains, 3);
	TestFalse(TEXT("Missing RouteKeyField rejected"), KMissingField.RegisterSchema(Hub));
	TestFalse(TEXT("Wrong type RouteKeyField rejected"), KWrongTypeField.RegisterSchema(Hub));
	TestEqual(TEXT("Execute with invalid schema returns Invalid"), KMissingField.Execute(Hub, Host, Req, Out), EScopedQueryStatus::Invalid);

	// Schema mismatch (Exclusive key querying a Routed channel) must fail loudly!
	const TScopedQueryKey<FScopedHubTestRoutedRequest, int32> KWrongMode(Tag_Q_RoutedStructItem.GetTag());
	AddExpectedError(TEXT("Schema mismatch"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("Exclusive key on Routed channel returns Invalid"), KWrongMode.Execute(Hub, Host, Req, Out), EScopedQueryStatus::Invalid);

	Hub->RevokeByOwner(Owner);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2DRoutedConflictRejectionAndPartialRevokeTest,
	"ScopedHub.Stage2D.RoutedConflictRejectionAndPartialOwnerRevoke",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2DRoutedConflictRejectionAndPartialRevokeTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubQueryTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	UScopedHubTestComponent* CompA = NewObject<UScopedHubTestComponent>(Host);
	CompA->RegisterComponent();
	UScopedHubTestComponent* CompB = NewObject<UScopedHubTestComponent>(Host);
	CompB->RegisterComponent();

	const auto KInt32 = TScopedQueryKey<int32, int32>::MakeRouted(Tag_Q_RoutedConflict.GetTag());

	FScopedHubHandle HA = KInt32.RegisterHandler(
		Hub, Host, CompA,
		FScopedQueryRouteMatcher::RangeInt32(100, 200, 0),
		[](int32, int32& Out) -> bool { Out = 1; return true; }, TEXT("CompA_100_200"));
	FScopedHubHandle HExact = KInt32.RegisterHandler(
		Hub, Host, CompA,
		FScopedQueryRouteMatcher::ExactInt32(150, 0),
		[](int32, int32& Out) -> bool { Out = 2; return true; }, TEXT("CompA_Exact150"));
	FScopedHubHandle HFallback = KInt32.RegisterHandler(
		Hub, Host, CompB,
		FScopedQueryRouteMatcher::Fallback(0),
		[](int32, int32& Out) -> bool { Out = 3; return true; }, TEXT("CompB_Fallback"));
	TestTrue(TEXT("Baseline non-conflicting routes valid"), HA.IsValid() && HExact.IsValid() && HFallback.IsValid());

	// All 5 same-priority conflict classes must be rejected:
	AddExpectedError(TEXT("conflict at Priority=0"), EAutomationExpectedErrorFlags::Contains, 5);
	TestFalse(TEXT("Identical range [100,200] rejected"), KInt32.RegisterHandler(
		Hub, Host, CompB, FScopedQueryRouteMatcher::RangeInt32(100, 200, 0),
		[](int32, int32& Out) -> bool { Out = 9; return true; }).IsValid());
	TestFalse(TEXT("Partial crossing range [150,250] rejected"), KInt32.RegisterHandler(
		Hub, Host, CompB, FScopedQueryRouteMatcher::RangeInt32(150, 250, 0),
		[](int32, int32& Out) -> bool { Out = 9; return true; }).IsValid());
	TestFalse(TEXT("Duplicate Exact(150) rejected"), KInt32.RegisterHandler(
		Hub, Host, CompB, FScopedQueryRouteMatcher::ExactInt32(150, 0),
		[](int32, int32& Out) -> bool { Out = 9; return true; }).IsValid());
	TestFalse(TEXT("Degenerate Range[150,150] vs Exact(150) rejected"), KInt32.RegisterHandler(
		Hub, Host, CompB, FScopedQueryRouteMatcher::RangeInt32(150, 150, 0),
		[](int32, int32& Out) -> bool { Out = 9; return true; }).IsValid());
	TestFalse(TEXT("Duplicate Fallback rejected in Routed mode"), KInt32.RegisterHandler(
		Hub, Host, CompA, FScopedQueryRouteMatcher::Fallback(0),
		[](int32, int32& Out) -> bool { Out = 9; return true; }).IsValid());

	// Strictly nested range [110,120] and different priority [100,200] MUST succeed.
	FScopedHubHandle HNested = KInt32.RegisterHandler(
		Hub, Host, CompB, FScopedQueryRouteMatcher::RangeInt32(110, 120, 0),
		[](int32, int32& Out) -> bool { Out = 4; return true; }, TEXT("CompB_Nested"));
	TestTrue(TEXT("Strictly nested range [110,120] allowed"), HNested.IsValid());

	// RevokeByOwner(CompA) removes ONLY CompA's entries while CompB's Nested & Fallback survive!
	Hub->RevokeByOwner(CompA);
	TestEqual(TEXT("CompB's 2 handlers remain active"), KInt32.GetHandlerCount(Hub, Host), 2);
	int32 Out = 0;
	TestTrue(TEXT("CompB Nested still serves 115"), KInt32.TryQuery(Hub, Host, 115, Out) && Out == 4);
	TestTrue(TEXT("150 now falls to CompB Fallback"), KInt32.TryQuery(Hub, Host, 150, Out) && Out == 3);

	// Stale dead-owner eviction on Routed slot: unregister CompB without explicit Revoke, then CompA reclaims [110,120]!
	CompB->UnregisterComponent();
	AddExpectedMessagePlain(TEXT("Evicting stale dead-owner Query handler"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	FScopedHubHandle HReclaim = KInt32.RegisterHandler(
		Hub, Host, CompA, FScopedQueryRouteMatcher::RangeInt32(110, 120, 0),
		[](int32, int32& OutVal) -> bool { OutVal = 55; return true; }, TEXT("CompA_Reclaim"));
	TestTrue(TEXT("CompA reclaimed [110,120] after stale CompB eviction"), HReclaim.IsValid());
	TestTrue(TEXT("Reclaimed handler serves 115"), KInt32.TryQuery(Hub, Host, 115, Out) && Out == 55);

	Hub->RevokeByOwner(CompA);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubStage2DFallbackChainPriorityAndReentrancyTest,
	"ScopedHub.Stage2D.FallbackChainPriorityFallthroughAndReentrancy",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubStage2DFallbackChainPriorityAndReentrancyTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubQueryTestsPrivate;
	FTestWorldGuard Guard;
	UScopedHubSubsystem* Hub = Guard.GetHub();
	if (!Hub)
	{
		return false;
	}

	AActor* Host = Guard.World->SpawnActor<AActor>();
	AActor* OwnerA = Guard.World->SpawnActor<AActor>();
	AActor* OwnerB = Guard.World->SpawnActor<AActor>();

	// 1. Unkeyed FallbackChain: Priority desc, HandleId desc tie-break, Declined falls through, Handled short-circuits.
	const auto KUnkeyed = TScopedQueryKey<int32, int32>::MakeFallbackChain(Tag_Q_FallbackUnkeyed.GetTag());
	TArray<int32> Order;

	FScopedHubHandle HLow = KUnkeyed.RegisterHandler(
		Hub, Host, OwnerA, FScopedQueryRouteMatcher::Fallback(0),
		[&Order](int32 Req, int32& Out) -> bool
		{
			Order.Add(1);
			if (Req == 1)
			{
				Out = 101;
				return true;
			}
			return false;
		});
	FScopedHubHandle HLowNewer = KUnkeyed.RegisterHandler(
		Hub, Host, OwnerB, FScopedQueryRouteMatcher::Fallback(0),
		[&Order](int32 Req, int32& Out) -> bool
		{
			Order.Add(2);
			if (Req == 2)
			{
				Out = 202;
				return true;
			}
			return false;
		});
	FScopedHubHandle HHigh = KUnkeyed.RegisterHandler(
		Hub, Host, OwnerA, FScopedQueryRouteMatcher::Fallback(10),
		[&Order](int32 Req, int32& Out) -> bool
		{
			Order.Add(3);
			if (Req == 3)
			{
				Out = 303;
				return true;
			}
			return false;
		});
	TestTrue(TEXT("FallbackChain handles valid"), HLow.IsValid() && HLowNewer.IsValid() && HHigh.IsValid());

	int32 Out = 0;
	// Request 3 handled by HHigh -> short-circuits (HLowNewer & HLow NOT invoked!)
	Order.Reset();
	TestTrue(TEXT("Req 3 handled by high priority"), KUnkeyed.TryQuery(Hub, Host, 3, Out) && Out == 303);
	TestEqual(TEXT("Short-circuited after 1 call"), Order.Num(), 1);
	TestEqual(TEXT("Only HHigh ran"), Order[0], 3);

	// Request 1 declines HHigh(3) -> declines HLowNewer(2) -> handled by HLow(1)
	Order.Reset();
	TestTrue(TEXT("Req 1 fell through to HLow"), KUnkeyed.TryQuery(Hub, Host, 1, Out) && Out == 101);
	TestEqual(TEXT("3 calls in Priority desc / HandleId desc order"), Order.Num(), 3);
	if (Order.Num() == 3)
	{
		TestEqual(TEXT("First HHigh"), Order[0], 3);
		TestEqual(TEXT("Second HLowNewer"), Order[1], 2);
		TestEqual(TEXT("Third HLow"), Order[2], 1);
	}

	// Request 999 declined by all -> Declined
	Order.Reset();
	TestEqual(TEXT("All declined returns Declined"), KUnkeyed.Execute(Hub, Host, 999, Out), EScopedQueryStatus::Declined);
	TestEqual(TEXT("All 3 candidates tried"), Order.Num(), 3);

	// 2. Keyed FallbackChain with re-entrant revocation: Handler #1 revokes Handler #2 mid-chain and declines -> Handler #2 skipped cleanly!
	const auto KKeyed = TScopedQueryKey<FScopedHubTestRoutedRequest, int32>::MakeKeyedFallbackChainByField<int32>(
		Tag_Q_FallbackKeyed.GetTag(), TEXT("ItemId"));
	FScopedHubHandle HMid;
	int32 MidCalls = 0;
	int32 BroadCalls = 0;

	FScopedHubHandle HBroad = KKeyed.RegisterHandler(
		Hub, Host, OwnerA, FScopedQueryRouteMatcher::RangeInt32(100, 200, 0),
		[&BroadCalls](const FScopedHubTestRoutedRequest&, int32& OutVal) -> bool
		{
			++BroadCalls;
			OutVal = 777;
			return true;
		});
	HMid = KKeyed.RegisterHandler(
		Hub, Host, OwnerB, FScopedQueryRouteMatcher::RangeInt32(110, 150, 0),
		[&MidCalls](const FScopedHubTestRoutedRequest&, int32& OutVal) -> bool
		{
			++MidCalls;
			OutVal = 666;
			return true;
		});
	FScopedHubHandle HExactRevoker = KKeyed.RegisterHandler(
		Hub, Host, OwnerA, FScopedQueryRouteMatcher::ExactInt32(120, 0),
		[Hub, &HMid](const FScopedHubTestRoutedRequest&, int32&) -> bool
		{
			Hub->Revoke(HMid);
			return false; // Decline -> must skip revoked HMid and fall through to HBroad!
		});
	TestTrue(TEXT("Keyed FallbackChain handles valid"), HBroad.IsValid() && HMid.IsValid() && HExactRevoker.IsValid());

	FScopedHubTestRoutedRequest Req;
	Req.ItemId = 120;
	TestTrue(TEXT("Mid-chain revoked handler skipped cleanly, broad handled"), KKeyed.TryQuery(Hub, Host, Req, Out) && Out == 777);
	TestEqual(TEXT("Revoked Mid handler never called"), MidCalls, 0);
	TestEqual(TEXT("Broad handler called once"), BroadCalls, 1);

	Hub->RevokeByOwner(OwnerA);
	Hub->RevokeByOwner(OwnerB);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
