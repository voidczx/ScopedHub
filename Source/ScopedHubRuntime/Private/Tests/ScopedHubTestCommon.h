// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "ScopedHubSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ScopedHubTestCommon
{
	struct FTestWorldGuard
	{
		UWorld* World = nullptr;
		bool bHasWorldContext = false;

		FTestWorldGuard()
		{
			World = UWorld::CreateWorld(EWorldType::Game, /* bInformEngineOfWorld = */ false);
			if (World)
			{
				if (GEngine)
				{
					FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
					WorldContext.SetCurrentWorld(World);
					bHasWorldContext = true;
				}
				World->InitializeActorsForPlay(FURL());
				World->BeginPlay();
			}
		}

		~FTestWorldGuard()
		{
			if (World)
			{
				if (bHasWorldContext && GEngine)
				{
					GEngine->DestroyWorldContext(World);
					bHasWorldContext = false;
				}
				World->DestroyWorld(/* bInformEngineOfWorld = */ false);
				World = nullptr;
			}
		}

		UScopedHubSubsystem* GetHub() const
		{
			return World ? World->GetSubsystem<UScopedHubSubsystem>() : nullptr;
		}
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
