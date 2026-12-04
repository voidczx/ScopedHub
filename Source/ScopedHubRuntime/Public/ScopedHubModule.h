// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

SCOPEDHUBRUNTIME_API DECLARE_LOG_CATEGORY_EXTERN(LogScopedHub, Log, All);

class FScopedHubRuntimeModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
