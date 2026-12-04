// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubDomain.h"
#include "ScopedHubGameInstanceSubsystem.h"
#include "ScopedHubSubsystem.h"
#include "Influence/ScopedHubInfluenceKeys.h"
#include "Observe/ScopedHubObserveKeys.h"
#include "Query/ScopedHubQueryKeys.h"
#include "Tests/ScopedHubTestTypes.h"

#include "Components/ActorComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ScopedHubGameInstanceTestsPrivate
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_GI_State, "ScopedHub.Test.GI.State");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_GI_Signal, "ScopedHub.Test.GI.Signal");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_GI_Gate, "ScopedHub.Test.GI.Gate");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_GI_Agg, "ScopedHub.Test.GI.Agg");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_GI_Query, "ScopedHub.Test.GI.Query");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_GI_WorldState, "ScopedHub.Test.GI.WorldState");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_GI_CycleGI, "ScopedHub.Test.GI.CycleGI");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_GI_CycleWorld, "ScopedHub.Test.GI.CycleWorld");

	struct FTestGameInstanceGuard
	{
		TStrongObjectPtr<UGameInstance> GameInstance;
		UWorld* ActiveWorld = nullptr;
		bool bShutdownCalled = false;

		FTestGameInstanceGuard()
		{
			if (!GEngine)
			{
				return;
			}
			GameInstance.Reset(NewObject<UGameInstance>(GEngine));
			if (!GameInstance.IsValid())
			{
				return;
			}
			GameInstance->InitializeStandalone();
			ActiveWorld = GameInstance->GetWorld();
			if (ActiveWorld)
			{
				ActiveWorld->InitializeActorsForPlay(FURL());
				ActiveWorld->BeginPlay();
			}
		}

		~FTestGameInstanceGuard()
		{
			Cleanup();
		}

		bool IsValidGuard() const
		{
			return GameInstance.IsValid() && ActiveWorld != nullptr && GetGIHub() != nullptr && GetWorldHub() != nullptr;
		}

		UGameInstance* GetGI() const { return GameInstance.Get(); }
		UWorld* GetWorld() const { return ActiveWorld; }

		UScopedHubGameInstanceSubsystem* GetGIHub() const
		{
			return GameInstance.IsValid() ? GameInstance->GetSubsystem<UScopedHubGameInstanceSubsystem>() : nullptr;
		}

		UScopedHubSubsystem* GetWorldHub() const
		{
			return ActiveWorld ? ActiveWorld->GetSubsystem<UScopedHubSubsystem>() : nullptr;
		}

		/** Simulates OpenLevel: destroys ActiveWorld (triggering World Deinitialize -> GI batch revocation) and mounts a fresh World B under the same GI. */
		UWorld* TransitionToNewWorld()
		{
			if (!GameInstance.IsValid() || !GEngine)
			{
				return nullptr;
			}
			UWorld* DyingWorld = ActiveWorld;
			UWorld* NextWorld = UWorld::CreateWorld(EWorldType::Game, /* bInformEngineOfWorld = */ false);
			if (!NextWorld)
			{
				return nullptr;
			}

			NextWorld->SetGameInstance(GameInstance.Get());
			if (FWorldContext* WorldContext = GameInstance->GetWorldContext())
			{
				WorldContext->SetCurrentWorld(NextWorld);
			}
			if (UScopedHubGameInstanceSubsystem* GIHub = GetGIHub())
			{
				if (UScopedHubSubsystem* NextWorldHub = NextWorld->GetSubsystem<UScopedHubSubsystem>())
				{
					GIHub->RegisterWorldHub(NextWorldHub);
				}
			}

			if (DyingWorld)
			{
				DyingWorld->DestroyWorld(/* bInformEngineOfWorld = */ false);
			}

			ActiveWorld = NextWorld;
			ActiveWorld->InitializeActorsForPlay(FURL());
			ActiveWorld->BeginPlay();
			return ActiveWorld;
		}

		void ShutdownGameInstanceOnly()
		{
			if (bShutdownCalled)
			{
				return;
			}
			bShutdownCalled = true;
			UWorld* LastWorld = ActiveWorld;
			ActiveWorld = nullptr;
			if (GameInstance.IsValid())
			{
				GameInstance->Shutdown();
			}
			if (LastWorld)
			{
				if (GEngine)
				{
					GEngine->DestroyWorldContext(LastWorld);
				}
				LastWorld->DestroyWorld(/* bInformEngineOfWorld = */ false);
			}
		}

		void Cleanup()
		{
			ShutdownGameInstanceOnly();
			GameInstance.Reset();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubGameInstancePersistenceTest,
	"ScopedHub.GameInstance.PersistenceAcrossOpenLevel",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubGameInstancePersistenceTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubGameInstanceTestsPrivate;

	// Compile-time THost proofs for GameInstance-scoped TScoped*Key used with UScopedHubGameInstanceSubsystem* and UScopedHubDomain*.
	using FGIStateKey = TScopedStateKey<int32, UGameInstance>;
	using FGISignalKey = TScopedSignalKey<int32, UGameInstance>;
	using FGIGateKey = TScopedGateKey<UGameInstance>;
	using FGIAggKey = TScopedAggregatorKey<double, UGameInstance>;
	using FGIQueryKey = TScopedQueryKey<int32, int32, UGameInstance>;

	static_assert(std::is_invocable_v<decltype(&FGIStateKey::Set), const FGIStateKey*, UScopedHubGameInstanceSubsystem*, UGameInstance*, int32, UObject*>,
		"TScopedStateKey<int32, UGameInstance> must accept UScopedHubGameInstanceSubsystem*");
	static_assert(std::is_invocable_v<decltype(&FGIStateKey::Set), const FGIStateKey*, UScopedHubDomain*, UGameInstance*, int32, UObject*>,
		"TScopedStateKey<int32, UGameInstance> must accept UScopedHubDomain*");
	static_assert(!std::is_invocable_v<decltype(&FGIStateKey::Set), const FGIStateKey*, UScopedHubGameInstanceSubsystem*, AActor*, int32, UObject*>,
		"TScopedStateKey<int32, UGameInstance> must reject AActor*");

	FTestGameInstanceGuard Guard;
	if (!TestTrue(TEXT("TestGameInstanceGuard initialized"), Guard.IsValidGuard()))
	{
		return false;
	}

	UGameInstance* GI = Guard.GetGI();
	UWorld* WorldA = Guard.GetWorld();
	UScopedHubGameInstanceSubsystem* GIHub = Guard.GetGIHub();
	UScopedHubSubsystem* WorldAHub = Guard.GetWorldHub();

	UScopedHubTestObject* GIScopedHost = NewObject<UScopedHubTestObject>(GI);
	UScopedHubTestObject* GIScopedOwner = NewObject<UScopedHubTestObject>(GI);
	AActor* WorldAActor = WorldA->SpawnActor<AActor>();
	TestNotNull(TEXT("WorldAActor spawned"), WorldAActor);
	if (!WorldAActor)
	{
		return false;
	}

	// Deterministic ownership-based domain routing: GI objects -> GI domain; World objects -> World domain.
	TestEqual(TEXT("Domain::Get(GI) == GIHub->GetDomain()"), UScopedHubDomain::Get(GI), GIHub->GetDomain());
	TestEqual(TEXT("Domain::Get(GIHub) == GIHub->GetDomain()"), UScopedHubDomain::Get(GIHub), GIHub->GetDomain());
	TestEqual(TEXT("Domain::Get(GIScopedHost) == GIHub->GetDomain()"), UScopedHubDomain::Get(GIScopedHost), GIHub->GetDomain());
	TestEqual(TEXT("Domain::Get(WorldA) == WorldAHub->GetDomain()"), UScopedHubDomain::Get(WorldA), WorldAHub->GetDomain());
	TestEqual(TEXT("Domain::Get(WorldAActor) == WorldAHub->GetDomain()"), UScopedHubDomain::Get(WorldAActor), WorldAHub->GetDomain());
	TestEqual(TEXT("Domain::GetForGameInstance(WorldAActor) == GIHub->GetDomain()"), UScopedHubDomain::GetForGameInstance(WorldAActor), GIHub->GetDomain());
	TestEqual(TEXT("Domain::GetForWorld(GI) == WorldAHub->GetDomain()"), UScopedHubDomain::GetForWorld(GI), WorldAHub->GetDomain());

	const FGIStateKey StateKey(Tag_GI_State);
	const FGISignalKey SignalKey(Tag_GI_Signal);
	const FGIGateKey GateKey(Tag_GI_Gate);
	const FGIAggKey AggKey(Tag_GI_Agg);
	const FGIQueryKey QueryKey(Tag_GI_Query);

	// Populate all 5 facilities on GI Host using GIScopedOwner
	TestTrue(TEXT("GI State Set"), StateKey.Set(GIHub, GI, 777, GIScopedOwner));
	int32 SignalReceived = 0;
	FScopedHubHandle SigHandle = SignalKey.Subscribe(GIHub, GI, GIScopedOwner, [&](int32 V) { SignalReceived += V; });
	TestTrue(TEXT("GI Signal Handle valid"), SigHandle.IsValid());
	FScopedHubHandle GateHandle = GateKey.Acquire(GIHub, GI, GIScopedOwner, TEXT("SessionLock"));
	TestTrue(TEXT("GI Gate active"), GateKey.IsActive(GIHub, GI));
	TestTrue(TEXT("GI Agg SetBase"), AggKey.SetBase(GIHub, GI, 2.5, GIScopedOwner));
	FScopedHubHandle QueryHandle = QueryKey.RegisterHandler(GIHub, GI, GIScopedOwner, [](int32 Req, int32& Out)
	{
		Out = Req * 10;
		return true;
	});
	TestTrue(TEXT("GI Query Handle valid"), QueryHandle.IsValid());

	// Also populate World A state
	TestTrue(TEXT("World A state set"), WorldAHub->SetStateInt32(WorldAActor, Tag_GI_WorldState, 123));

	// Track silent GI shutdown
	int32 GIShutdownClearedCount = 0;
	StateKey.Subscribe(
		GIHub,
		GI,
		GIScopedOwner,
		[](int32) {},
		/* bReplayCurrent = */ false,
		[&]() { ++GIShutdownClearedCount; });

	// Simulate OpenLevel: World A -> World B under the same UGameInstance
	UWorld* WorldB = Guard.TransitionToNewWorld();
	TestNotNull(TEXT("Transitioned to World B"), WorldB);
	if (!WorldB)
	{
		return false;
	}

	// All 5 facilities on GI Host MUST survive OpenLevel intact!
	int32 OutState = 0;
	TestTrue(TEXT("GI State survives OpenLevel"), StateKey.TryGet(GIHub, GI, OutState));
	TestEqual(TEXT("GI State == 777"), OutState, 777);

	TestTrue(TEXT("GI Signal emits in World B"), SignalKey.Emit(GIHub, GI, 15));
	TestEqual(TEXT("GI Signal delivered after OpenLevel"), SignalReceived, 15);

	TestTrue(TEXT("GI Gate remains active after OpenLevel"), GateKey.IsActive(GIHub, GI));
	TestTrue(TEXT("GI Gate handle still active"), GIHub->IsHandleActive(GateHandle));

	double OutAgg = 0.0;
	TestTrue(TEXT("GI Agg survives OpenLevel"), AggKey.TryGet(GIHub, GI, OutAgg));
	TestEqual(TEXT("GI Agg == 2.5"), OutAgg, 2.5);

	int32 QueryOut = 0;
	TestEqual(TEXT("GI Query still handled in World B"), QueryKey.Execute(GIHub, GI, 4, QueryOut), EScopedQueryStatus::Handled);
	TestEqual(TEXT("GI Query result == 40"), QueryOut, 40);

	// World B starts isolated from World A's state (note: game subsystems may auto-register baseline hosts in a fresh World).
	UScopedHubSubsystem* WorldBHub = Guard.GetWorldHub();
	TestNotNull(TEXT("WorldBHub exists"), WorldBHub);
	TestFalse(TEXT("World B does not contain World A state"), WorldBHub && WorldBHub->HasState(WorldAActor, Tag_GI_WorldState));
	TestNotEqual(TEXT("World B has a distinct domain from World A"), WorldBHub ? WorldBHub->GetDomain() : nullptr, WorldAHub->GetDomain());

	// Shutdown GameInstance -> GI domain silently wipes with 0 OnCleared callbacks
	Guard.ShutdownGameInstanceOnly();
	TestEqual(TEXT("GI teardown is silent (0 OnCleared callbacks)"), GIShutdownClearedCount, 0);
	TestEqual(TEXT("GI active host count == 0 after Shutdown"), GIHub->GetActiveHostCount(), 0);
	TestEqual(TEXT("GI active handle count == 0 after Shutdown"), GIHub->GetActiveHandleCount(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubGameInstanceCrossLifetimeBatchTest,
	"ScopedHub.GameInstance.CrossLifetimeWorldOwnerBatchedRevocation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubGameInstanceCrossLifetimeBatchTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubGameInstanceTestsPrivate;

	FTestGameInstanceGuard Guard;
	if (!TestTrue(TEXT("TestGameInstanceGuard initialized"), Guard.IsValidGuard()))
	{
		return false;
	}

	UGameInstance* GI = Guard.GetGI();
	UWorld* WorldA = Guard.GetWorld();
	UScopedHubGameInstanceSubsystem* GIHub = Guard.GetGIHub();
	UScopedHubDomain* GIDomain = GIHub->GetDomain();

	UScopedHubTestObject* GIOwner = NewObject<UScopedHubTestObject>(GI);
	AActor* WorldAOwner1 = WorldA->SpawnActor<AActor>();
	AActor* WorldAOwner2 = WorldA->SpawnActor<AActor>();
	UActorComponent* WorldAComp = NewObject<UScopedHubTestComponent>(WorldAOwner1);
	WorldAOwner1->AddInstanceComponent(WorldAComp);
	WorldAComp->RegisterComponent();

	// GI Owner sets Aggregator Base = 100.0
	TestTrue(TEXT("GI base set"), GIDomain->SetAggregatorBaseDouble(GI, Tag_GI_Agg, 100.0, GIOwner));

	// World A Owners contribute across all facilities on GI Host:
	// - WorldAOwner1: State = 42, Gate lease #1, Aggregator +50, QueryHandler
	// - WorldAComp: Gate lease #2 (same Gate -> batch teardown must emit Gate=false ONCE!)
	TestTrue(TEXT("WorldA State on GI"), GIDomain->SetStateInt32(GI, Tag_GI_State, 42, WorldAOwner1));
	FScopedHubHandle GateLease1 = GIDomain->AcquireGate(GI, Tag_GI_Gate, WorldAOwner1, TEXT("ActorLease"));
	FScopedHubHandle GateLease2 = GIDomain->AcquireGate(GI, Tag_GI_Gate, WorldAComp, TEXT("CompLease"));
	FScopedHubHandle AggMod = GIDomain->AddAggregatorModifierDouble(GI, Tag_GI_Agg, EScopedAggregatorOp::Add, 50.0, 0, WorldAOwner1, TEXT("WorldBuff"));
	FScopedHubHandle QueryHandle = GIDomain->RegisterQueryHandlerRaw(
		GI,
		Tag_GI_Query,
		FScopedQuerySchema{ EScopedValueKind::Int32, nullptr, EScopedValueKind::Int32, nullptr },
		WorldAOwner1,
		[](const FScopedValueView& Req, FScopedValue& Out)
		{
			Out = FScopedValue::MakeInt32(Req.AsInt32() + 1);
			return true;
		},
		TEXT("WorldAProvider"));

	TestTrue(TEXT("GateLease1 valid"), GateLease1.IsValid());
	TestTrue(TEXT("GateLease2 valid"), GateLease2.IsValid());
	TestTrue(TEXT("AggMod valid"), AggMod.IsValid());
	TestTrue(TEXT("QueryHandle valid"), QueryHandle.IsValid());
	TestEqual(TEXT("GI tracks 2 World A owners (Actor + Comp)"), GIHub->GetTrackedWorldOwnerCount(), 2);

	// Subscribers:
	// 1. Dying World A subscribers (WorldAOwner1 and sibling WorldAOwner2) -> MUST receive ZERO callbacks during OpenLevel!
	int32 DyingWorldCallbacks = 0;
	GIDomain->SubscribeGate(GI, Tag_GI_Gate, WorldAOwner1, [&](bool) { ++DyingWorldCallbacks; }, /* bReplayCurrent = */ false);
	GIDomain->SubscribeGate(GI, Tag_GI_Gate, WorldAOwner2, [&](bool) { ++DyingWorldCallbacks; }, /* bReplayCurrent = */ false);
	GIDomain->SubscribeAggregatorDouble(GI, Tag_GI_Agg, WorldAOwner2, [&](double) { ++DyingWorldCallbacks; }, /* bReplayCurrent = */ false, [&]() { ++DyingWorldCallbacks; });
	GIDomain->SubscribeStateInt32(GI, Tag_GI_State, WorldAOwner2, [&](int32) { ++DyingWorldCallbacks; }, /* bReplayCurrent = */ false, [&]() { ++DyingWorldCallbacks; });
	TestEqual(TEXT("GI now tracks 3 World A owners"), GIHub->GetTrackedWorldOwnerCount(), 3);

	// 2. Surviving GI Owner subscriber -> MUST receive exact atomic notifications ONCE per affected channel!
	TArray<bool> GIGateHistory;
	TArray<double> GIAggHistory;
	int32 GIStateClearedCount = 0;
	bool bObservedAllClearedAtomically = false;
	GIDomain->SubscribeGate(GI, Tag_GI_Gate, GIOwner, [&](bool bActive)
	{
		GIGateHistory.Add(bActive);
	}, /* bReplayCurrent = */ false);
	GIDomain->SubscribeAggregatorDouble(GI, Tag_GI_Agg, GIOwner, [&](double Val)
	{
		GIAggHistory.Add(Val);
	}, /* bReplayCurrent = */ false);
	GIDomain->SubscribeStateInt32(GI, Tag_GI_State, GIOwner, [](int32) {}, /* bReplayCurrent = */ false, [&]()
	{
		++GIStateClearedCount;
		// Phase 2D committed ALL channels before Phase 3 started!
		double LiveAgg = 0.0;
		const bool bHasAgg = GIDomain->TryGetAggregatorDouble(GI, Tag_GI_Agg, LiveAgg);
		bObservedAllClearedAtomically = !GIDomain->IsGateActive(GI, Tag_GI_Gate) && bHasAgg && FMath::IsNearlyEqual(LiveAgg, 100.0);
	});

	// Transition World A -> World B (OpenLevel)
	UWorld* WorldB = Guard.TransitionToNewWorld();
	TestNotNull(TEXT("Transitioned to World B"), WorldB);

	// Verify 0 callbacks hit ANY dying World A subscriber!
	TestEqual(TEXT("Zero callbacks to dying World A subscribers"), DyingWorldCallbacks, 0);

	// Verify surviving GI subscriber received exact atomic post-World-A transitions ONCE each!
	TestEqual(TEXT("GI Gate received exactly 1 callback (false)"), GIGateHistory.Num(), 1);
	if (GIGateHistory.Num() == 1)
	{
		TestFalse(TEXT("GI Gate transitioned to false"), GIGateHistory[0]);
	}
	TestEqual(TEXT("GI Agg received exactly 1 callback (100.0)"), GIAggHistory.Num(), 1);
	if (GIAggHistory.Num() == 1)
	{
		TestEqual(TEXT("GI Agg fell back to GI Base 100.0"), GIAggHistory[0], 100.0);
	}
	TestEqual(TEXT("GI State OnCleared fired exactly once"), GIStateClearedCount, 1);
	TestTrue(TEXT("GI State OnCleared observed Gate=false and Agg=100.0 atomically"), bObservedAllClearedAtomically);

	// Verify zero leaked World A owners or handles on GI domain
	TestEqual(TEXT("Tracked World owner count == 0 after World A teardown"), GIHub->GetTrackedWorldOwnerCount(), 0);
	TestFalse(TEXT("WorldA GateLease1 inactive"), GIHub->IsHandleActive(GateLease1));
	TestFalse(TEXT("WorldA GateLease2 inactive"), GIHub->IsHandleActive(GateLease2));
	TestFalse(TEXT("WorldA AggMod inactive"), GIHub->IsHandleActive(AggMod));
	TestFalse(TEXT("WorldA QueryHandle inactive"), GIHub->IsHandleActive(QueryHandle));

	FScopedValue DummyOut;
	TestEqual(TEXT("WorldA QueryHandler evicted"),
		GIDomain->ExecuteQueryRaw(GI, Tag_GI_Query, FScopedValue::MakeInt32(5), EScopedValueKind::Int32, nullptr, DummyOut),
		EScopedQueryStatus::NoHandler);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubGameInstanceMidLevelCleanupTest,
	"ScopedHub.GameInstance.MidLevelActorComponentAndCascade",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubGameInstanceMidLevelCleanupTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubGameInstanceTestsPrivate;

	FTestGameInstanceGuard Guard;
	if (!TestTrue(TEXT("TestGameInstanceGuard initialized"), Guard.IsValidGuard()))
	{
		return false;
	}

	UGameInstance* GI = Guard.GetGI();
	UWorld* World = Guard.GetWorld();
	UScopedHubGameInstanceSubsystem* GIHub = Guard.GetGIHub();
	UScopedHubDomain* GIDomain = GIHub->GetDomain();
	UScopedHubSubsystem* WorldHub = Guard.GetWorldHub();

	UScopedHubTestObject* GIOwner = NewObject<UScopedHubTestObject>(GI);

	// 1. Mid-level Actor->Destroy() immediately revokes BOTH Actor and its Component on GI domain
	AActor* MidLevelActor = World->SpawnActor<AActor>();
	UActorComponent* MidLevelComp = NewObject<UScopedHubTestComponent>(MidLevelActor);
	MidLevelActor->AddInstanceComponent(MidLevelComp);
	MidLevelComp->RegisterComponent();

	TArray<bool> GateEvents;
	GIDomain->SubscribeGate(GI, Tag_GI_Gate, GIOwner, [&](bool bActive) { GateEvents.Add(bActive); }, /* bReplayCurrent = */ false);
	FScopedHubHandle ActorLease = GIDomain->AcquireGate(GI, Tag_GI_Gate, MidLevelActor, TEXT("ActorHold"));
	FScopedHubHandle CompLease = GIDomain->AcquireGate(GI, Tag_GI_Gate, MidLevelComp, TEXT("CompHold"));
	TestEqual(TEXT("Gate has 2 leases"), GIDomain->GetGateLeaseCount(GI, Tag_GI_Gate), 2);
	TestEqual(TEXT("Gate fired true once"), GateEvents.Num(), 1);

	TestTrue(TEXT("MidLevelActor->Destroy() succeeded"), MidLevelActor->Destroy());
	TestFalse(TEXT("Gate immediately inactive after Actor->Destroy()"), GIDomain->IsGateActive(GI, Tag_GI_Gate));
	TestFalse(TEXT("ActorLease inactive"), GIHub->IsHandleActive(ActorLease));
	TestFalse(TEXT("CompLease inactive"), GIHub->IsHandleActive(CompLease));
	TestEqual(TEXT("Gate fired false immediately"), GateEvents.Num(), 2);
	if (GateEvents.Num() == 2)
	{
		TestFalse(TEXT("Second Gate event is false"), GateEvents[1]);
	}

	// 2. Dynamic Component DestroyComponent + WorldHub->SweepInvalidComponentOwners() cascades to GI domain!
	AActor* HostActor = World->SpawnActor<AActor>();
	UActorComponent* DynComp = NewObject<UScopedHubTestComponent>(HostActor);
	HostActor->AddInstanceComponent(DynComp);
	DynComp->RegisterComponent();

	FScopedHubHandle DynLease = GIDomain->AcquireGate(GI, Tag_GI_Gate, DynComp, TEXT("DynCompHold"));
	TestTrue(TEXT("Gate active with DynComp"), GIDomain->IsGateActive(GI, Tag_GI_Gate));
	DynComp->DestroyComponent();
	WorldHub->SweepInvalidComponentOwners();
	TestFalse(TEXT("WorldHub sweep cascaded to GI and released DynComp lease"), GIDomain->IsGateActive(GI, Tag_GI_Gate));
	TestFalse(TEXT("DynLease inactive after cascaded sweep"), GIHub->IsHandleActive(DynLease));

	// 3. RevokeByOwner cascades both directions: WorldHub -> GI and GIHub -> WorldHub
	AActor* CrossActor = World->SpawnActor<AActor>();
	TestTrue(TEXT("CrossActor sets World state"), WorldHub->SetStateInt32(HostActor, Tag_GI_WorldState, 11, CrossActor));
	TestTrue(TEXT("CrossActor sets GI state"), GIDomain->SetStateInt32(GI, Tag_GI_State, 22, CrossActor));
	WorldHub->RevokeByOwner(CrossActor);
	TestFalse(TEXT("World state revoked"), WorldHub->HasState(HostActor, Tag_GI_WorldState));
	TestFalse(TEXT("GI state revoked via WorldHub->RevokeByOwner cascade"), GIDomain->HasState(GI, Tag_GI_State));

	TestTrue(TEXT("GIOwner sets World state"), WorldHub->SetStateInt32(HostActor, Tag_GI_WorldState, 33, GIOwner));
	TestTrue(TEXT("GIOwner sets GI state"), GIDomain->SetStateInt32(GI, Tag_GI_State, 44, GIOwner));
	GIHub->RevokeByOwner(GIOwner);
	TestFalse(TEXT("GI state revoked"), GIDomain->HasState(GI, Tag_GI_State));
	TestFalse(TEXT("World state revoked via GIHub->RevokeByOwner cascade"), WorldHub->HasState(HostActor, Tag_GI_WorldState));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubGameInstanceGuardsAndCycleTest,
	"ScopedHub.GameInstance.DomainGuardHandleIsolationAndCrossDomainCycle",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubGameInstanceGuardsAndCycleTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubGameInstanceTestsPrivate;

	FTestGameInstanceGuard Guard;
	if (!TestTrue(TEXT("TestGameInstanceGuard initialized"), Guard.IsValidGuard()))
	{
		return false;
	}

	UGameInstance* GI = Guard.GetGI();
	UWorld* World = Guard.GetWorld();
	UScopedHubGameInstanceSubsystem* GIHub = Guard.GetGIHub();
	UScopedHubDomain* GIDomain = GIHub->GetDomain();
	UScopedHubSubsystem* WorldHub = Guard.GetWorldHub();

	AActor* WorldActor = World->SpawnActor<AActor>();
	TestNotNull(TEXT("WorldActor spawned"), WorldActor);
	if (!WorldActor)
	{
		return false;
	}

	// 1. Hard Domain Guards reject cross-domain Hosts loudly with Error
	AddExpectedError(TEXT("Domain mismatch on channel"), EAutomationExpectedErrorFlags::Contains, 4);
	TestFalse(TEXT("WorldHub rejects GI Host"), WorldHub->SetStateInt32(GI, Tag_GI_State, 1));
	TestFalse(TEXT("GIDomain rejects World Actor Host (State)"), GIDomain->SetStateInt32(WorldActor, Tag_GI_State, 2));
	TestFalse(TEXT("GIDomain rejects World Actor Host (Gate)"), GIDomain->AcquireGate(WorldActor, Tag_GI_Gate).IsValid());
	TestFalse(TEXT("GIDomain rejects World Actor Host (Query)"),
		GIDomain->RegisterQueryHandlerRaw(
			WorldActor,
			Tag_GI_Query,
			FScopedQuerySchema{ EScopedValueKind::Empty, nullptr, EScopedValueKind::Empty, nullptr },
			nullptr,
			[](const FScopedValueView&, FScopedValue&) { return true; }).IsValid());

	// 2. Global Handle ID uniqueness: GI handle has bit 63 set and cannot collide with World handles
	FScopedHubHandle WorldHandle = WorldHub->AcquireGate(WorldActor, Tag_GI_Gate);
	FScopedHubHandle GIHandle = GIDomain->AcquireGate(GI, Tag_GI_Gate);
	TestTrue(TEXT("WorldHandle valid"), WorldHandle.IsValid());
	TestTrue(TEXT("GIHandle valid"), GIHandle.IsValid());
	TestTrue(TEXT("GIHandle has domain tag bit 63 set"), (GIHandle.GetId() & (1ULL << 63)) != 0);
	TestTrue(TEXT("WorldHandle has domain tag bit 63 clear"), (WorldHandle.GetId() & (1ULL << 63)) == 0);
	TestFalse(TEXT("WorldHub does not recognize GIHandle"), WorldHub->IsHandleActive(GIHandle));
	TestFalse(TEXT("GIHub does not recognize WorldHandle"), GIHub->IsHandleActive(WorldHandle));
	WorldHub->Revoke(GIHandle); // Safe no-op on wrong domain
	TestTrue(TEXT("GIHandle still active after wrong-domain Revoke"), GIHub->IsHandleActive(GIHandle));
	GIHub->Revoke(GIHandle);
	WorldHub->Revoke(WorldHandle);

	// 3. Cross-Domain 16-depth CycleGuard (GI State -> World Signal -> GI State)
	WorldHub->SetSuppressCycleEnsureForTests(true);
	GIHub->SetSuppressCycleEnsureForTests(true);
	AddExpectedError(TEXT("MaxDispatchDepth"), EAutomationExpectedErrorFlags::Contains, 1);

	int32 CycleSteps = 0;
	GIDomain->SubscribeStateInt32(GI, Tag_GI_CycleGI, nullptr, [&](int32 Val)
	{
		++CycleSteps;
		WorldHub->EmitSignalInt32(WorldActor, Tag_GI_CycleWorld, Val + 1);
	}, /* bReplayCurrent = */ false);

	WorldHub->SubscribeSignalInt32(WorldActor, Tag_GI_CycleWorld, nullptr, [&](int32 Val)
	{
		GIDomain->SetStateInt32(GI, Tag_GI_CycleGI, Val + 1);
	});

	GIDomain->SetStateInt32(GI, Tag_GI_CycleGI, 1);
	TestEqual(TEXT("Cross-domain cycle aborted cleanly at MaxDispatchDepth (16 = 8 GI+World pairs)"), CycleSteps, 8);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FScopedHubWorldActorAndPlainUObjectOwnerCleanupTest,
	"ScopedHub.GameInstance.WorldActorCrossHostAndPlainUObjectSweep",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FScopedHubWorldActorAndPlainUObjectOwnerCleanupTest::RunTest(const FString& Parameters)
{
	using namespace ScopedHubGameInstanceTestsPrivate;

	FTestGameInstanceGuard Guard;
	if (!TestTrue(TEXT("TestGameInstanceGuard initialized"), Guard.IsValidGuard()))
	{
		return false;
	}

	UGameInstance* GI = Guard.GetGI();
	UWorld* World = Guard.GetWorld();
	UScopedHubGameInstanceSubsystem* GIHub = Guard.GetGIHub();
	UScopedHubDomain* GIDomain = GIHub->GetDomain();
	UScopedHubSubsystem* WorldHub = Guard.GetWorldHub();

	AActor* HostActorB = World->SpawnActor<AActor>();
	AActor* OwnerActorA = World->SpawnActor<AActor>();
	AActor* WatcherActor = World->SpawnActor<AActor>();
	UScopedHubTestObject* GIWatcher = NewObject<UScopedHubTestObject>(GI);
	if (!TestNotNull(TEXT("HostActorB"), HostActorB)
		|| !TestNotNull(TEXT("OwnerActorA"), OwnerActorA)
		|| !TestNotNull(TEXT("WatcherActor"), WatcherActor))
	{
		return false;
	}

	// 1. World-domain cross-Host Actor Owner mid-level Destroy() immediately auto-revokes all contributions on HostActorB
	TestTrue(TEXT("World Agg base set on HostActorB"), WorldHub->SetAggregatorBaseDouble(HostActorB, Tag_GI_Agg, 10.0, WatcherActor));
	TestTrue(TEXT("OwnerActorA sets owned state on HostActorB"), WorldHub->SetStateInt32(HostActorB, Tag_GI_WorldState, 99, OwnerActorA));
	FScopedHubHandle CrossGateLease = WorldHub->AcquireGate(HostActorB, Tag_GI_Gate, OwnerActorA, TEXT("CrossActorHold"));
	FScopedHubHandle CrossAggMod = WorldHub->AddAggregatorModifierDouble(HostActorB, Tag_GI_Agg, EScopedAggregatorOp::Add, 5.0, 0, OwnerActorA, TEXT("CrossActorBuff"));
	FScopedHubHandle CrossQueryHandle = WorldHub->RegisterQueryHandlerRaw(
		HostActorB,
		Tag_GI_Query,
		FScopedQuerySchema{ EScopedValueKind::Int32, nullptr, EScopedValueKind::Int32, nullptr },
		OwnerActorA,
		[](const FScopedValueView& Req, FScopedValue& Out)
		{
			Out = FScopedValue::MakeInt32(Req.AsInt32() * 2);
			return true;
		},
		TEXT("CrossActorQuery"));

	int32 CrossStateCleared = 0;
	TArray<bool> CrossGateEvents;
	TArray<double> CrossAggEvents;
	WorldHub->SubscribeStateInt32(HostActorB, Tag_GI_WorldState, WatcherActor, [](int32) {}, /* bReplayCurrent = */ false, [&]() { ++CrossStateCleared; });
	WorldHub->SubscribeGate(HostActorB, Tag_GI_Gate, WatcherActor, [&](bool bActive) { CrossGateEvents.Add(bActive); }, /* bReplayCurrent = */ false);
	WorldHub->SubscribeAggregatorDouble(HostActorB, Tag_GI_Agg, WatcherActor, [&](double Val) { CrossAggEvents.Add(Val); }, /* bReplayCurrent = */ false);

	TestTrue(TEXT("OwnerActorA->Destroy() succeeded"), OwnerActorA->Destroy());

	TestFalse(TEXT("Cross-Host State immediately cleared on OwnerActorA Destroy"), WorldHub->HasState(HostActorB, Tag_GI_WorldState));
	TestFalse(TEXT("Cross-Host Gate immediately inactive on OwnerActorA Destroy"), WorldHub->IsGateActive(HostActorB, Tag_GI_Gate));
	double WorldAggAfterDestroy = 0.0;
	TestTrue(TEXT("Cross-Host Agg still has base"), WorldHub->TryGetAggregatorDouble(HostActorB, Tag_GI_Agg, WorldAggAfterDestroy));
	TestEqual(TEXT("Cross-Host Agg fell back to 10.0"), WorldAggAfterDestroy, 10.0);
	FScopedValue CrossQueryOut;
	TestEqual(TEXT("Cross-Host QueryHandler immediately evicted"),
		WorldHub->ExecuteQueryRaw(HostActorB, Tag_GI_Query, FScopedValue::MakeInt32(3), EScopedValueKind::Int32, nullptr, CrossQueryOut),
		EScopedQueryStatus::NoHandler);
	TestFalse(TEXT("CrossGateLease inactive"), WorldHub->IsHandleActive(CrossGateLease));
	TestFalse(TEXT("CrossAggMod inactive"), WorldHub->IsHandleActive(CrossAggMod));
	TestFalse(TEXT("CrossQueryHandle inactive"), WorldHub->IsHandleActive(CrossQueryHandle));
	TestEqual(TEXT("Cross-Host State OnCleared fired once"), CrossStateCleared, 1);
	TestEqual(TEXT("Cross-Host Gate fired false once"), CrossGateEvents.Num(), 1);
	if (CrossGateEvents.Num() == 1)
	{
		TestFalse(TEXT("Cross-Host Gate event is false"), CrossGateEvents[0]);
	}
	TestEqual(TEXT("Cross-Host Agg fired fallback 10.0 once"), CrossAggEvents.Num(), 1);
	if (CrossAggEvents.Num() == 1)
	{
		TestEqual(TEXT("Cross-Host Agg event == 10.0"), CrossAggEvents[0], 10.0);
	}

	// 2. Plain non-Actor / non-Component UObject Owner MarkAsGarbage() + Sweep auto-revokes on BOTH World & GI domains
	UScopedHubTestObject* PlainWorldOwner = NewObject<UScopedHubTestObject>(World);
	UScopedHubTestObject* PlainGIOwner = NewObject<UScopedHubTestObject>(GI);

	TestTrue(TEXT("PlainWorldOwner sets World state"), WorldHub->SetStateInt32(HostActorB, Tag_GI_WorldState, 7, PlainWorldOwner));
	FScopedHubHandle PlainWorldGate = WorldHub->AcquireGate(HostActorB, Tag_GI_Gate, PlainWorldOwner, TEXT("PlainWorldGate"));
	TestTrue(TEXT("PlainWorldOwner sets GI state"), GIDomain->SetStateInt32(GI, Tag_GI_State, 8, PlainWorldOwner));
	FScopedHubHandle PlainGIGateFromWorld = GIDomain->AcquireGate(GI, Tag_GI_Gate, PlainWorldOwner, TEXT("PlainGIGate"));

	int32 PlainWorldStateCleared = 0;
	int32 PlainGIStateCleared = 0;
	TArray<bool> PlainGIGateEvents;
	WorldHub->SubscribeStateInt32(HostActorB, Tag_GI_WorldState, WatcherActor, [](int32) {}, /* bReplayCurrent = */ false, [&]() { ++PlainWorldStateCleared; });
	GIDomain->SubscribeStateInt32(GI, Tag_GI_State, GIWatcher, [](int32) {}, /* bReplayCurrent = */ false, [&]() { ++PlainGIStateCleared; });
	GIDomain->SubscribeGate(GI, Tag_GI_Gate, GIWatcher, [&](bool bActive) { PlainGIGateEvents.Add(bActive); }, /* bReplayCurrent = */ false);

	PlainWorldOwner->MarkAsGarbage();
	WorldHub->SweepInvalidComponentOwners();

	TestFalse(TEXT("PlainWorldOwner World state cleared by Sweep"), WorldHub->HasState(HostActorB, Tag_GI_WorldState));
	TestFalse(TEXT("PlainWorldOwner World gate cleared by Sweep"), WorldHub->IsGateActive(HostActorB, Tag_GI_Gate));
	TestFalse(TEXT("PlainWorldGate inactive"), WorldHub->IsHandleActive(PlainWorldGate));
	TestFalse(TEXT("PlainWorldOwner GI state cleared by cascaded Sweep"), GIDomain->HasState(GI, Tag_GI_State));
	TestFalse(TEXT("PlainWorldOwner GI gate cleared by cascaded Sweep"), GIDomain->IsGateActive(GI, Tag_GI_Gate));
	TestFalse(TEXT("PlainGIGateFromWorld inactive"), GIHub->IsHandleActive(PlainGIGateFromWorld));
	TestEqual(TEXT("PlainWorldStateCleared == 1"), PlainWorldStateCleared, 1);
	TestEqual(TEXT("PlainGIStateCleared == 1"), PlainGIStateCleared, 1);
	TestEqual(TEXT("PlainGIGateEvents == 1 (false)"), PlainGIGateEvents.Num(), 1);
	if (PlainGIGateEvents.Num() == 1)
	{
		TestFalse(TEXT("PlainGIGateEvents[0] is false"), PlainGIGateEvents[0]);
	}

	// Plain GI-owned UObject swept via GIHub->SweepInvalidComponentOwners()
	FScopedHubHandle PlainGIGate = GIDomain->AcquireGate(GI, Tag_GI_Gate, PlainGIOwner, TEXT("PlainGIOwnerGate"));
	TestTrue(TEXT("GI Gate active via PlainGIOwner"), GIDomain->IsGateActive(GI, Tag_GI_Gate));
	PlainGIOwner->MarkAsGarbage();
	GIHub->SweepInvalidComponentOwners();
	TestFalse(TEXT("GI Gate cleared after PlainGIOwner MarkAsGarbage + GI Sweep"), GIDomain->IsGateActive(GI, Tag_GI_Gate));
	TestFalse(TEXT("PlainGIGate inactive"), GIHub->IsHandleActive(PlainGIGate));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
