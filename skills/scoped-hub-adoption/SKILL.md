---
name: scoped-hub-adoption
description: Guides Unreal Engine ScopedHub channel design, strongly-typed key declaration, World/GameInstance domain and host selection, lifecycle revocation, and cross-language bridge checklists.
metadata:
  version: 1.0.0
  domain: Development
  keywords: [scoped-hub, ScopedHub, decouple, gate, aggregator, state, signal, query, invoke, gamemode, gamestate, gameinstance, unreal-engine]
---

# ScopedHub 选型与接入规范

本规范面向在 Unreal Engine 项目中使用 `ScopedHub` 插件的开发者与 Agent，覆盖原语选型、双域宿主约定、生命周期与性能口径、跨语言桥接清单及常见反模式。

## When To Use / 适用场景

当你需要做以下工作时触发本规范：
- 跨模块、跨层或跨插件 / GameFeature 边界进行解耦通信；
- 声明新的通道契约键（C++ `TScopedStateKey` / `TScopedSignalKey` / `TScopedGateKey` / `TScopedAggregatorKey` / `TScopedQueryKey`，或项目脚本层的强类型 Key 包装），或评审已有键的归属宿主与原语类型；
- 需要 C++ 模块之间，或 C++ 与脚本层（如 TypeScript / Lua / 蓝图桥接层）共享 State / Signal / Gate / Aggregator / Query；
- 处理跨 `OpenLevel` / `ClientTravel` 存活对象（`GameInstance` 域）或组件 / UI 生命周期自动与显式回收；
- 替代过时的能力登记表、字符串消息总线或胖 Service Locator 接口。

### 何时不要用 ScopedHub（反模式）
- **同模块内部直接父子/组合调用**：直接调用方法或传递依赖引用，不要多绕一层 Hub。
- **C++ 每帧极热内层循环**（如网络相关性判定、粒子发射器逐帧评估、海量实例 Tick 内层循环）：不要在热循环里直读 Hub，改为初始化期订阅 Gate / State 并在原生类内缓存本地 `bool` / 数值 / 弱指针。
- **把 Query 退化为 Service Locator（返回控制器或 `this`）**：严禁注册返回胖管理器或 `this` 的 Query；按独立领域动词与不可变状态事实拆分窄契约键。

---

## 模块入口与工程守卫建议

### C++ 公开入口分工

| 头文件 | 职责 |
| --- | --- |
| `ScopedHubDomain.h` | **核心域运行时**：`UScopedHubDomain::Get / GetForWorld / GetForGameInstance`、`Revoke` / `RevokeByOwner`、Schema 校验及外部语言生命周期钩子 |
| `ScopedHubSubsystem.h` / `ScopedHubGameInstanceSubsystem.h` | **双域子系统入口**：`UScopedHubSubsystem`（World 域）与 `UScopedHubGameInstanceSubsystem`（GameInstance 域），可通过 `FScopedHubRef` / `FConstScopedHubRef` 无缝传入所有 Key 辅助方法 |
| `Observe/ScopedHubObserveKeys.h` | **Observe 强类型契约键**：`TScopedStateKey<TValue, THost>`、`TScopedSignalKey<TPayload, THost>` |
| `Influence/ScopedHubInfluenceKeys.h` | **Influence 强类型契约键**：`TScopedGateKey<THost>`、`TScopedAggregatorKey<TValue, THost>` |
| `Query/ScopedHubQueryKeys.h` | **Query / Invoke 强类型契约键**：`TScopedQueryKey<TRequest, TResponse, THost>`（支持 `void` 请求/响应组合） |
| `ScopedHubTypes.h` / `ScopedHubValue.h` / `Influence/ScopedHubInfluenceTypes.h` / `Query/ScopedHubQueryTypes.h` | **基础类型与值载体**：`FScopedHubHandle`、`FScopedChannelSchema`、`FScopedQuerySchema`、`EScopedAggregatorOp`、`EScopedQueryStatus`、`FScopedValue`、`FScopedHubValueBox` |

### 推荐工程守卫
1. **静态顶层契约键**：所有通道 `FGameplayTag` 应通过 `UE_DECLARE_GAMEPLAY_TAG_EXTERN` / `UE_DEFINE_GAMEPLAY_TAG_COMMENT` 统一声明，并将 `TScoped*Key` 放在独立的契约头文件中；禁止在业务函数或循环内动态拼接字符串 Key。
2. **值快照语义**：`State` 与 `Override` 聚合通道应传递值快照（基本类型、`FGameplayTag`、弱 `UObject*` 或 `USTRUCT` 快照；如接入脚本层应拒绝共享可变容器），避免隐式旁路修改。
3. **显式 Schema 锁定**：通道在首次使用时自动锁定 Schema；建议在模块初始化期或自动化测试中调用 `Key.RegisterSchema(Hub)` 显式锁定原语分类与载荷类型，防止跨模块或跨语言漂移。
4. **测试隔离边界**：测试复位、诊断与断言抑制钩子须隔离在 `#if WITH_DEV_AUTOMATION_TESTS` 内，严禁在生产公共接口暴露测试专用开关。
5. **脚本层门面隔离（可选）**：若接入项目在脚本侧封装了桥接门面，建议将“契约键定义”、“运行时操作”、“纯类型枚举”拆分为独立入口，禁止业务侧绕过门面直接访问内部存储。

---

## 五原语选型矩阵

| 原语 | 语义 | 多来源 | 订阅回放 | 典型场景 |
| --- | --- | --- | --- | --- |
| **State** | 粘滞快照（单一当前值） | 单写入者覆盖 | 默认 `true` | 世界就绪态、队伍成员快照、当前目标/视角归属者 |
| **Signal** | 瞬时广播事件 | 任意发射 | 无回放、不去重 | 怪物出生/死亡、回合结束、界面展示完成 |
| **Gate** | 单调引用计数布尔门闩（`0→1` / `1→0`） | 多租约独立计票 | 默认 `true` | 隐身/隐藏控制、禁用输入门闩、启用追踪开关 |
| **Aggregator** | 多源数值管线或优先级覆写栈 | 多 Modifier 组合 | 默认 `true` | 攻击力/移速/透明度多源合成（`Add → Multiply → ClampMin → ClampMax → Override`）、移动模式/交互策略优先级覆写（`Override`） |
| **Query / Invoke** | 1 对 1 独占同步问答 / 指令 | 单 Handler 独占 | 不适用 | 同步状态询问（`CanJump` / 掉落计算）、无硬依赖同步指令（立即销毁投射物） |

关键约束：
- **禁止 `TScopedAggregatorKey<bool>`**（C++ 编译期已通过 `static_assert` 拒绝）：单调开关用 `TScopedGateKey`，优先级策略切换用 `FGameplayTag` / 枚举 / 结构体类型的 `TScopedAggregatorKey`。
- **禁止前置探测“有没有 Handler”**：直接调用 `Execute` / `TryQuery` 并显式处理 `EScopedQueryStatus`（`Handled` / `NoHandler` / `Declined` / `Invalid` / `CycleDetected`）；Handler 返回 `false` 表示 `Declined`。
- **重入保护**：World 与 GameInstance 共享最大派发嵌套深度上限 `MaxDispatchDepth = 16`，超限触发 `CycleDetected` 保护。

---

## 域路由与宿主约定

### 双域自动路由
`UScopedHubDomain::Get(HostOrContext)` 根据 `Host` 的所有权链自动路由到对应域，无需手动分辨：
- **World 域（`UScopedHubSubsystem`）**：接受 `UWorld`、`AActor`、`UActorComponent`、`UWorldSubsystem` 及 Outer 链归属 `UWorld` 的 `UObject`；拒绝 GameInstance 宿主。World 反初始化或 PIE 退出时整域静默清空。
- **GameInstance 域（`UScopedHubGameInstanceSubsystem`）**：接受 `UGameInstance`、`UGameInstanceSubsystem`、`ULocalPlayer` 及 Outer 链归属 `UGameInstance` 的 `UObject`；拒绝 World 宿主。跨 `OpenLevel` / `ClientTravel` 持久存活且多 PIE 实例彼此隔离；当任一 World 卸载时，挂在 GameInstance 宿主上的全部该 World `Owner` 订阅与贡献会执行 **3 阶段原子批量撤销**（1. 静默移除垂死 World 订阅者 → 2. 清理其贡献 → 3. 向存活的 GameInstance 订阅者合并通知 Gate `1→0` / Aggregator / State 变化）。
- *（可选扩展）* 若业务确有 World 创建前的进程启动期注入需求，可在项目侧额外维护独立的 Process 级注册表，但**严禁**将局内或每 PIE 世界状态放入进程级作用域。

### 宿主选择铁律（特别是联机代码）
- **`AGameModeBase`**：纯权威服务器规则、决策查询、对局调度与路由控制面（客户端永不访问）。
- **`AGameStateBase`**：需要面向双端/客户端呈现或同步的世界状态，以及 `GameState` 组件承载的双端控制面。
- **`UWorld`**：客户端本地单槽或世界级全局特性门闩/开关。
- **实体宿主（`APawn` / `APlayerController` / 具体玩法 Actor 或组件 / `UGameInstance` 子对象）**：强绑定具体实例的局部状态、门闩、聚合与信号。**务必将 `THost` 收窄到最小合法类型**（例如仅作用于受控 Pawn 的隐身门闩应约束为 `TScopedGateKey<APawn>` 而非 `TScopedGateKey<AActor>`）。

---

## 生命周期、Owner 与性能口径

1. **终态 `RevokeByOwner(this)` vs 局部 `Revoke(Handle)`**
   - 仅在对象**终态析构钩子**（如 `EndPlay`、`OnUnregister`、`Deinitialize`、`BeginDestroy` 或 UI/脚本对象终态销毁回调）中调用 `Domain->RevokeByOwner(this)`。
   - **非终态局部逻辑严禁调用 `RevokeByOwner(this)`**（会误杀同实例上其他所有订阅与租约）；局部开关、状态切换或重绑必须保存单条 `FScopedHubHandle` 并调用 `Domain->Revoke(Handle)`。
   - `RevokeByOwner(Owner)` 保证 O(1) 级联清理成对的 World + GameInstance 域内该 Owner 的全部订阅、Modifier、Gate 租约与 Query Handler。

2. **引擎同步回收与 PostGC Sweep 兜底**
   - `AActor` 首次作为 Host 或 Owner 登记时，自动绑定其 `OnEndPlay` / `OnDestroyed` 同步撤销；`UActorComponent` 随所属 `AActor::OnEndPlay` 同步撤销；`UWorld` / `UGameInstance` / Subsystem 随域反初始化同步撤销。
   - 对于引擎未提供单对象同步销毁回调的动态脱离组件（`DestroyComponent()`）与普通 `UObject`（如 UI Widget），**主动收口依赖对象在终态显式调用 `RevokeByOwner(this)`**，同时框架提供 `SweepInvalidComponentOwners()` 与 UE **PostGC Sweep** 作为最终安全兜底（不会出现悬空指针回调）。

3. **高频大量短生命周期实体使用 Batch Proxy**
   - `AActor` 首次作为 Host 或 Owner 登记时，会绑定其动态多播委托（单 Actor 微秒级，同 Actor 多组件共享 1 次绑定）。
   - 对于常驻与中长寿命实体（GameMode、GameState、PlayerController、玩家 Pawn、常规机关）开销可忽略；但对于**高频大量生灭的短生命周期实体**（弹道、投射物、高频特效载体、大群小怪等），**应避免让每个短命实例直接作为 ScopedHub Host 或 Owner**，改由外部长生命周期的 **Batch Proxy / 池化管理器** 统一托管状态与分发。

---

## 跨语言桥接与验证清单

若项目通过脚本运行时（如 TypeScript/Puerts、Lua 等）或蓝图访问 `ScopedHub`：
1. **Tag 名称单一事实源**：先在 C++ 侧定义 `UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_ScopedHub_..., "ScopedHub...", "...")`，再通过项目的类型/Tag 导出管线暴露给脚本层引用，禁止两端各自手写裸字符串。
2. **双端核对三项 Schema**：确保两端对**原语分类**、**载荷类型**（`EScopedValueKind` / `UScriptStruct`）与**Host 类型**保持一致，并在初始化期或自动化测试中调用 `RegisterSchema` 做防漂移校验。
3. **复用外部生命周期钩子与 ValueBox**：`UScopedHubDomain` 提供了语言无关的 `TrackExternalHost` / `TrackExternalOwner` / `RegisterExternalLifecycleListener` 冷路径生命周期钩子及 `FScopedHubValueBox` 传输载体，供脚本桥接层实现跨语言同步回收与低 FFI 开销封装。
4. **自动化测试闭环**：插件在 `Source/ScopedHubRuntime/Private/Tests/` 下自带完整的 UE Automation Tests（覆盖 Observe / Influence / Query / World-GameInstance 跨生命周期撤销），修改或接入后应编译插件并运行 `ScopedHub` 自动化测试套件。

---

## Example (C++)

```cpp
// 1. 契约头文件（仅声明 Tag 与强类型 Key，不包含业务实现依赖）
#pragma once

#include "NativeGameplayTags.h"
#include "Influence/ScopedHubInfluenceKeys.h"
#include "Observe/ScopedHubObserveKeys.h"
#include "Query/ScopedHubQueryKeys.h"

class AGameModeBase;
class APawn;

UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_ScopedHub_Demo_MatchReady);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_ScopedHub_Demo_StealthConceal);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_ScopedHub_Demo_MoveSpeedScale);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_ScopedHub_Demo_CanJump);

inline TScopedStateKey<bool, AGameModeBase> GetMatchReadyStateKey()
{
	return TScopedStateKey<bool, AGameModeBase>(TAG_ScopedHub_Demo_MatchReady);
}

inline TScopedGateKey<APawn> GetStealthConcealGateKey()
{
	return TScopedGateKey<APawn>(TAG_ScopedHub_Demo_StealthConceal);
}

inline TScopedAggregatorKey<float, APawn> GetMoveSpeedScaleKey()
{
	return TScopedAggregatorKey<float, APawn>(TAG_ScopedHub_Demo_MoveSpeedScale);
}

inline TScopedQueryKey<void, bool, APawn> GetCanJumpQueryKey()
{
	return TScopedQueryKey<void, bool, APawn>(TAG_ScopedHub_Demo_CanJump);
}
```

```cpp
// 2. 消费与提供方组件（自动域路由，局部用 Revoke(Handle)，终态用 RevokeByOwner(this)）
#include "ScopedHubDomain.h"

void UMyGameplayComponent::BeginPlay()
{
	Super::BeginPlay();

	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	UScopedHubDomain* Hub = UScopedHubDomain::Get(OwnerPawn);
	if (!Hub || !OwnerPawn)
	{
		return;
	}

	// 注册 Query Handler（由 Owner 托管生命周期）
	GetCanJumpQueryKey().RegisterHandler(Hub, OwnerPawn, this, [this](bool& bOutCanJump) -> bool
	{
		bOutCanJump = bHasJumpAnim;
		return true;
	}, TEXT("JumpAbility"));

	// 叠加数值修饰器（保留单条 Handle 以便局部取消）
	SlowModifierHandle = GetMoveSpeedScaleKey().AddModifier(
		Hub, OwnerPawn, EScopedAggregatorOp::Multiply, 0.7f, /*Priority=*/0, this, TEXT("MudSlow"));

	// 订阅 Gate 并在原生类内缓存，避免热循环直读 Hub
	GetStealthConcealGateKey().Subscribe(Hub, OwnerPawn, this, [this](bool bConcealed)
	{
		bCachedConcealed = bConcealed;
	});
}

void UMyGameplayComponent::OnExitMud()
{
	// 局部提前释放：只撤销单条 Handle，绝不调用 RevokeByOwner(this)
	if (UScopedHubDomain* Hub = UScopedHubDomain::Get(GetOwner()))
	{
		Hub->Revoke(SlowModifierHandle);
		SlowModifierHandle.Reset();
	}
}

void UMyGameplayComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 终态统一原子撤销该 Owner 在 World + GameInstance 域下的全部登记
	if (UScopedHubDomain* Hub = UScopedHubDomain::Get(GetOwner()))
	{
		Hub->RevokeByOwner(this);
	}
	Super::EndPlay(EndPlayReason);
}
```
