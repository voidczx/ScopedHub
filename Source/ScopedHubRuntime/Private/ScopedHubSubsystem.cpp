// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubSubsystem.h"
#include "ScopedHubGameInstanceSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

FScopedHubRef::FScopedHubRef(UScopedHubSubsystem* InWorldHub)
	: Domain(InWorldHub ? InWorldHub->GetDomain() : nullptr)
{
}

FConstScopedHubRef::FConstScopedHubRef(const UScopedHubSubsystem* InWorldHub)
	: Domain(InWorldHub ? InWorldHub->GetDomain() : nullptr)
{
}

UScopedHubSubsystem::UScopedHubSubsystem() = default;

UScopedHubSubsystem::~UScopedHubSubsystem() = default;

UScopedHubSubsystem* UScopedHubSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject)
	{
		return nullptr;
	}
	if (const UScopedHubSubsystem* AsSub = Cast<UScopedHubSubsystem>(WorldContextObject))
	{
		return const_cast<UScopedHubSubsystem*>(AsSub);
	}

	UWorld* World = nullptr;
	UGameInstance* GameInstance = nullptr;
	if (UScopedHubDomain::ResolveObjectOwnership(WorldContextObject, World, GameInstance))
	{
		if (!World && GameInstance)
		{
			World = GameInstance->GetWorld();
		}
	}
	if (!World && GEngine)
	{
		World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	}
	return World ? World->GetSubsystem<UScopedHubSubsystem>() : nullptr;
}

void UScopedHubSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;

	Domain = NewObject<UScopedHubDomain>(this);
	Domain->InitializeDomain(EScopedHubDomainKind::World, World, GI);

	if (GI)
	{
		if (UScopedHubGameInstanceSubsystem* GIHub = GI->GetSubsystem<UScopedHubGameInstanceSubsystem>())
		{
			GIHub->RegisterWorldHub(this);
		}
	}
}

void UScopedHubSubsystem::Deinitialize()
{
	UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : (Domain ? Domain->GetOwningGameInstance() : nullptr);
	UScopedHubGameInstanceSubsystem* GIHub = GI ? GI->GetSubsystem<UScopedHubGameInstanceSubsystem>() : nullptr;
	if (GIHub)
	{
		GIHub->UnregisterWorldHub(this);
	}

	if (Domain)
	{
		Domain->ShutdownDomain();
	}

	if (GIHub && World)
	{
		GIHub->HandleWorldDeinitializing(World);
	}

	Super::Deinitialize();
}
