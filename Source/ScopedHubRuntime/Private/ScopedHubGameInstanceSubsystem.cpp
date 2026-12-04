// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubGameInstanceSubsystem.h"
#include "ScopedHubSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

FScopedHubRef::FScopedHubRef(UScopedHubGameInstanceSubsystem* InGameInstanceHub)
	: Domain(InGameInstanceHub ? InGameInstanceHub->GetDomain() : nullptr)
{
}

FConstScopedHubRef::FConstScopedHubRef(const UScopedHubGameInstanceSubsystem* InGameInstanceHub)
	: Domain(InGameInstanceHub ? InGameInstanceHub->GetDomain() : nullptr)
{
}

UScopedHubGameInstanceSubsystem* UScopedHubGameInstanceSubsystem::Get(const UObject* Context)
{
	if (!Context)
	{
		return nullptr;
	}
	if (const UScopedHubGameInstanceSubsystem* AsSub = Cast<UScopedHubGameInstanceSubsystem>(Context))
	{
		return const_cast<UScopedHubGameInstanceSubsystem*>(AsSub);
	}

	UWorld* World = nullptr;
	UGameInstance* GameInstance = nullptr;
	UScopedHubDomain::ResolveObjectOwnership(Context, World, GameInstance);
	if (!GameInstance && World)
	{
		GameInstance = World->GetGameInstance();
	}
	if (!GameInstance && GEngine)
	{
		if (UWorld* FallbackWorld = GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull))
		{
			GameInstance = FallbackWorld->GetGameInstance();
		}
	}
	return GameInstance ? GameInstance->GetSubsystem<UScopedHubGameInstanceSubsystem>() : nullptr;
}

void UScopedHubGameInstanceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	Domain = NewObject<UScopedHubDomain>(this);
	Domain->InitializeDomain(EScopedHubDomainKind::GameInstance, nullptr, GetGameInstance());
}

void UScopedHubGameInstanceSubsystem::Deinitialize()
{
	RegisteredWorldHubs.Reset();

	if (Domain)
	{
		Domain->ShutdownDomain();
	}

	Super::Deinitialize();
}

void UScopedHubGameInstanceSubsystem::RegisterWorldHub(UScopedHubSubsystem* WorldHub)
{
	if (!WorldHub)
	{
		return;
	}
	for (int32 Index = RegisteredWorldHubs.Num() - 1; Index >= 0; --Index)
	{
		if (!RegisteredWorldHubs[Index].IsValid())
		{
			RegisteredWorldHubs.RemoveAtSwap(Index);
		}
		else if (RegisteredWorldHubs[Index].Get() == WorldHub)
		{
			return;
		}
	}
	RegisteredWorldHubs.Add(WorldHub);
}

void UScopedHubGameInstanceSubsystem::UnregisterWorldHub(UScopedHubSubsystem* WorldHub)
{
	if (!WorldHub)
	{
		return;
	}
	for (int32 Index = RegisteredWorldHubs.Num() - 1; Index >= 0; --Index)
	{
		if (!RegisteredWorldHubs[Index].IsValid() || RegisteredWorldHubs[Index].Get() == WorldHub)
		{
			RegisteredWorldHubs.RemoveAtSwap(Index);
		}
	}
}

void UScopedHubGameInstanceSubsystem::HandleWorldDeinitializing(UWorld* DyingWorld)
{
	if (Domain && DyingWorld)
	{
		Domain->HandleWorldDeinitializing(DyingWorld);
	}
}

void UScopedHubGameInstanceSubsystem::RevokeOwnerInRegisteredWorlds(UObject* Owner)
{
	if (!Owner)
	{
		return;
	}

	TArray<UScopedHubSubsystem*> LiveWorldHubs;
	for (int32 Index = RegisteredWorldHubs.Num() - 1; Index >= 0; --Index)
	{
		if (UScopedHubSubsystem* WorldHub = RegisteredWorldHubs[Index].Get())
		{
			LiveWorldHubs.AddUnique(WorldHub);
		}
		else
		{
			RegisteredWorldHubs.RemoveAtSwap(Index);
		}
	}

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UWorld* ActiveWorld = GI->GetWorld())
		{
			if (UScopedHubSubsystem* ActiveWorldHub = ActiveWorld->GetSubsystem<UScopedHubSubsystem>())
			{
				LiveWorldHubs.AddUnique(ActiveWorldHub);
			}
		}
	}

	for (UScopedHubSubsystem* WorldHub : LiveWorldHubs)
	{
		if (UScopedHubDomain* WorldDomain = WorldHub->GetDomain())
		{
			WorldDomain->RevokeByOwnerLocalOnly(Owner);
		}
	}
}
