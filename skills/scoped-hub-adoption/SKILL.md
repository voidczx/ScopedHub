---
name: scoped-hub-adoption
description: Guides Unreal Engine ScopedHub channel design, strongly-typed key declaration, World/GameInstance domain and host selection, lifecycle revocation, and cross-language bridge checklists.
metadata:
  version: 1.1.0
  domain: Development
  keywords: [scoped-hub, ScopedHub, decouple, gate, aggregator, state, signal, query, invoke, routed, fallback-chain, gamemode, gamestate, gameinstance, unreal-engine]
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
| `Query/ScopedHubQueryKeys.h` | **Query / Invoke 强类型契约键**：`TScopedQueryKey<TRequest, TResponse, THost>`（支持 `void`、标量、`enum`/`UENUM` 与 `USTRUCT` 组合；提供 `MakeRouted` / `MakeRoutedByField<TField>` / `MakeFallbackChain` / `MakeKeyedFallbackChain` / `MakeKeyedFallbackChainByField<TField>`） |
| `ScopedHubTypes.h` / `ScopedHubValue.h` / `Influence/ScopedHubInfluenceTypes.h` / `Query/ScopedHubQueryTypes.h` | **基础类型与值载体**：`FScopedHubHandle`、`FScopedChannelSchema`、`FScopedQuerySchema`、`EScopedAggregatorOp`、`EScopedQueryStatus`、`EScopedQueryDispatchMode`、`EScopedQueryRouteKeyKind`、`EScopedQueryRouteMatchKind`、`FScopedQueryRouteMatcher`、`FScopedHubQueryRouteBox`、`FScopedValue`、`FScopedHubValueBox` |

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
| **Query / Invoke** | 严格同步单一胜出问答 / 指令 | 默认独占；可选 `Routed`（静态键分区）或 `FallbackChain`（优先级责任链） | 不适用 | 同步状态询问（`CanJump` / 掉落计算）、按号段/Tag 分区的扩展分发、责任链认领指令 |

关键约束：
- **禁止 `TScopedAggregatorKey<bool>`**（C++ 编译期已通过 `static_assert` 拒绝）：单调开关用 `TScopedGateKey`，优先级策略切换用 `FGameplayTag` / 枚举 / 结构体类型的 `TScopedAggregatorKey`。
- **禁止前置探测“有没有 Handler”**：直接调用 `Execute` / `TryQuery` 并显式处理 `EScopedQueryStatus`（`Handled` / `NoHandler` / `Declined` / `Invalid` / `CycleDetected`）；Handler 返回 `false` 表示 `Declined`。
- **Query 严格同步（禁用异步）**：Query / Invoke 仅用于同步问答与同步指令，绝不返回异步句柄或等待协程；若业务需异步回传，请用同步 `Invoke` 发起，再通过 `Signal` / `State` 异步回推结果。
- **重入保护**：World 与 GameInstance 共享最大派发嵌套深度上限 `MaxDispatchDepth = 16`，超限触发 `CycleDetected` 保护。

### Query 多绑定单一胜出规则（`Exclusive` / `Routed` / `FallbackChain`）

`FScopedQuerySchema` 内置 `DispatchMode`、`RouteKeyKind` 与 `RouteKeyField`，所有模式均保证**单次执行至多产出 1 个 `Handled` 胜出者**（默认仍为 0 额外堆分配的 `Exclusive` 1 对 1 槽位）：

1. **三种分发模式（`EScopedQueryDispatchMode`）**
   - **`Exclusive`（默认）**：1 对 1 独占；重复注册、或传入非默认 `FScopedQueryRouteMatcher` / 非 0 `Priority` 一律在注册期报错拒绝。
   - **`Routed`（静态键分区路由）**：必须声明 `RouteKeyKind`（`Int32` 含 `<=32bit enum`、`Int64` 含 `64bit enum`、`GameplayTag`），支持直接以标量 `TRequest` 作为路由键，或通过 `MakeRoutedByField<TField>(Tag, FieldName)` 从 `USTRUCT` 声明式提键（`RegisterQuerySchema` 时经 UE 反射校验并缓存 `const FProperty*`）。执行时按 `(Priority 降序, Specificity 降序)` 选出**唯一**活跃匹配 Handler 并仅调用它；若该胜出者返回 `Declined`，**绝不静默落穿**到次优候选。
   - **`FallbackChain`（优先级责任链）**：支持无键（`MakeFallbackChain`）或附带静态路由键预过滤（`MakeKeyedFallbackChain` / `MakeKeyedFallbackChainByField<TField>`）；按 `(Priority 降序, Specificity 降序, HandleId 降序)` 依次尝试匹配的活跃候选，**首个 `Handled` 立即短路返回**，`Declined` 自动落穿下一候选。

2. **小 Scope 胜出阶梯与 `Routed` 注册期冲突硬拒**
   - 同一 `Priority` 内的 Specificity 阶梯：`Exact`（Tier 3）> `Range`（区间跨度越小越优）/ `TagPrefix`（Tag 层级越深越优）（Tier 2）> `Fallback`（Tier 1）。
   - `Routed` 在同一 `Priority` 下采用**层状小 Scope 共存 + 冲突注册期硬拒**（数学上 100% 与注册/加载顺序无关）：
     - **允许共存**：严格嵌套区间（如 `[100, 199]` 与 `[110, 120]`）、`Exact` 落入非退化区间（如 `115` 与 `[100, 199]`）、严格父子 `TagPrefix`（如 `Item` 与 `Item.Weapon`）、以及不同 `Priority` 的覆盖；执行时更窄范围确定性胜出。
     - **注册期直接报错拒绝**：重复 `Exact`、相同 `Range`、交叉部分重叠的 `Range`（如 `[100, 150]` 与 `[120, 200]`）、退化单点 `Range [V, V]` 与 `Exact(V)` 碰撞、重复 `TagPrefix`、重复 `Fallback`、以及单个 `RouteMatcher` 内部自冲突或空子句。
   - 单条 `FScopedHubHandle` 原子拥有该次注册的全部匹配子句，`Revoke(Handle)` / `RevokeByOwner(Owner)` 仅精准摘除对应条目，不影响同槽其他提供者。

3. **多源只读收集的拆解范式（不引入 `Collect` 原语）**
   - 当调用方需要向多个活跃模块收集只读数据（例如聚合多模块候选项）时，不要试图扩展多返回值 Query，而是拆解为现有原语组合：调用方先挂载独占 `Exclusive Invoke(Publish...)` 接收端，再广播 `Signal(Refresh...)`，由各活跃订阅者同步回调 `Publish` 上报不可变快照。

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
2. **双端核对完整 Schema**：确保两端对**原语分类**、**载荷类型**（`EScopedValueKind` / `UScriptStruct`）、**Host 类型**以及 Query 的 **`DispatchMode` / `RouteKeyKind` / `RouteKeyField`** 保持一致，并在初始化期或自动化测试中调用 `RegisterSchema` 做防漂移校验。
3. **复用外部生命周期钩子、ValueBox 与 RouteBox**：`UScopedHubDomain` 提供了语言无关的 `TrackExternalHost` / `TrackExternalOwner` / `RegisterExternalLifecycleListener` 冷路径生命周期钩子、`FScopedHubValueBox` 传输载体与 `FScopedHubQueryRouteBox` 路由匹配器载体，供脚本桥接层实现跨语言同步回收与多绑定路由对齐（桥接层传递空 `RouteKeyField` 时须显式传 `NAME_None`，避免脚本 `undefined` 隐式转成非空 `FName`）。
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
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_ScopedHub_Demo_ResolveItemPrice);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_ScopedHub_Demo_TryConsumeByUid);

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

// 假设 FDemoPriceRequest 为包含 UPROPERTY() int32 ItemId 的 USTRUCT
inline TScopedQueryKey<void, bool, APawn> GetCanJumpQueryKey()
{
	return TScopedQueryKey<void, bool, APawn>(TAG_ScopedHub_Demo_CanJump);
}

inline TScopedQueryKey<FDemoPriceRequest, int32, AGameModeBase> GetResolveItemPriceQueryKey()
{
	return TScopedQueryKey<FDemoPriceRequest, int32, AGameModeBase>::MakeRoutedByField<int32>(
		TAG_ScopedHub_Demo_ResolveItemPrice, GET_MEMBER_NAME_CHECKED(FDemoPriceRequest, ItemId));
}

inline TScopedQueryKey<int64, void, AGameModeBase> GetTryConsumeByUidInvokeKey()
{
	return TScopedQueryKey<int64, void, AGameModeBase>::MakeFallbackChain(TAG_ScopedHub_Demo_TryConsumeByUid);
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

	// 注册独占 Query Handler（由 Owner 托管生命周期）
	GetCanJumpQueryKey().RegisterHandler(Hub, OwnerPawn, this, [this](bool& bOutCanJump) -> bool
	{
		bOutCanJump = bHasJumpAnim;
		return true;
	}, TEXT("JumpAbility"));

	// 示例：Routed 按号段注册（同优先级下更窄 Range 或 Exact 自动胜出，交叉重叠在注册期报错拒绝）
	if (AGameModeBase* GameMode = GetWorld()->GetAuthGameMode())
	{
		GetResolveItemPriceQueryKey().RegisterHandler(
			Hub, GameMode, this,
			FScopedQueryRouteMatcher::RangeInt32(10000, 19999),
			[](const FDemoPriceRequest& Req, int32& OutPrice) -> bool
			{
				OutPrice = Req.ItemId % 1000;
				return true;
			}, TEXT("StandardItemPricing"));

		// 示例：FallbackChain 按优先级尝试认领，返回 false（Declined）自动落穿下一候选
		GetTryConsumeByUidInvokeKey().RegisterHandler(
			Hub, GameMode, this,
			FScopedQueryRouteMatcher::Fallback(/*InPriority=*/10),
			[this](int64 Uid) -> bool
			{
				return TryConsumeOwnedUid(Uid);
			}, TEXT("InventoryA"));
	}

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
