// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

#include "ScopedHubModule.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogScopedHub);

void FScopedHubRuntimeModule::StartupModule()
{
}

void FScopedHubRuntimeModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FScopedHubRuntimeModule, ScopedHubRuntime)
