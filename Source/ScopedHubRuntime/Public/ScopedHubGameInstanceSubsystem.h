// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ScopedHubDomain.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ScopedHubGameInstanceSubsystem.generated.h"

class UScopedHubSubsystem;
class UWorld;

/**
 * GameInstance-scoped ScopedHub coordinator (persists across OpenLevel / ClientTravel, isolated per PIE instance,
 * silently wiped on GameInstance Deinitialize / PIE stop).
 *
 * Works seamlessly with all C++ TScoped*Key helpers via FScopedHubRef / FConstScopedHubRef, and coordinates with
 * active UScopedHubSubsystem (World) instances so World-owned Owners holding leases or subscriptions on GameInstance Hosts
 * are atomically revoked with notifications to surviving GI subscribers whenever their owning World deinitializes.
 */
UCLASS()
class SCOPEDHUBRUNTIME_API UScopedHubGameInstanceSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UScopedHubGameInstanceSubsystem* Get(const UObject* Context);

	//~ Begin USubsystem interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End USubsystem interface

	UScopedHubDomain* GetDomain() const { return Domain; }

	// ---- Lifecycle & Schema Forwarding ----

	bool RegisterChannelSchema(FGameplayTag Channel, const FScopedChannelSchema& Schema)
	{
		return Domain ? Domain->RegisterChannelSchema(Channel, Schema) : false;
	}

	bool RegisterQuerySchema(FGameplayTag Channel, const FScopedQuerySchema& Schema)
	{
		return Domain ? Domain->RegisterQuerySchema(Channel, Schema) : false;
	}

	void Revoke(FScopedHubHandle Handle)
	{
		if (Domain)
		{
			Domain->Revoke(Handle);
		}
	}

	bool IsHandleActive(FScopedHubHandle Handle) const
	{
		return Domain ? Domain->IsHandleActive(Handle) : false;
	}

	void RevokeByOwner(UObject* Owner)
	{
		if (Domain)
		{
			Domain->RevokeByOwner(Owner);
		}
	}

	void SweepInvalidComponentOwners()
	{
		if (Domain)
		{
			Domain->SweepInvalidComponentOwners();
		}
	}

	// ---- Diagnostics ----

	int32 GetActiveHostCount() const { return Domain ? Domain->GetActiveHostCount() : 0; }
	int32 GetActiveHandleCount() const { return Domain ? Domain->GetActiveHandleCount() : 0; }
	int32 GetTrackedComponentOwnerCount() const { return Domain ? Domain->GetTrackedComponentOwnerCount() : 0; }
	int32 GetTrackedWorldOwnerCount() const { return Domain ? Domain->GetTrackedWorldOwnerCount() : 0; }
	int32 GetRegisteredSchemaCount() const { return Domain ? Domain->GetRegisteredSchemaCount() : 0; }

#if WITH_DEV_AUTOMATION_TESTS
	void SetSuppressCycleEnsureForTests(bool bSuppress)
	{
		if (Domain)
		{
			Domain->SetSuppressCycleEnsureForTests(bSuppress);
		}
	}
#endif

	// ---- Internal World <-> GameInstance Coordination ----

	void RegisterWorldHub(UScopedHubSubsystem* WorldHub);
	void UnregisterWorldHub(UScopedHubSubsystem* WorldHub);
	void HandleWorldDeinitializing(UWorld* DyingWorld);
	void RevokeOwnerInRegisteredWorlds(UObject* Owner);

private:
	UPROPERTY(Transient)
	TObjectPtr<UScopedHubDomain> Domain;

	TArray<TWeakObjectPtr<UScopedHubSubsystem>> RegisteredWorldHubs;
};
