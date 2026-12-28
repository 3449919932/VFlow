# VFlow 6.4.11 模块结构

`Tweak.x` 负责 `#include` 业务模块、装配 Logos `%hook` 与 `%ctor` 入口；具体业务逻辑都在各自 `.inc` 中。6.x 在 5.0 双排后台基础上并入时间线（VFlowTimeline 0.1.6）与胶囊双卡（VFlow 5.5）两套实现，由 `gVFMode` 在运行时统一分派。

> 说明：VFlow 是 Logos 单编译单元工程，模块通过 `.inc` 按依赖顺序包含。

| 顺序 | 文件 | 职责 | 对外约定 |
|---|---|---|---|
| 1 | `VFCommon.inc` | 头文件、样式枚举与全局状态、前置声明、诊断与基础工具 | 所有跨层共享状态和函数契约集中于此；`VF_MODE_GRID=0`、`VF_MODE_TIMELINE=1`、`VF_MODE_CAPSULE=2` |
| 2 | `VFHaptic.inc` | 统一点击音与短促触觉反馈 | 由 `gVFVibrationEnabled` 统一开关控制 |
| 3 | `VFPan.inc` | 窗口截图、卡片裁剪、圆角遮罩、拖拽浮层与偏好持久化 | 仅被手势层调用；提供 `VFAuthSwitcherVisible` 等查询 |
| 4 | `VFTheme.inc` | 自适应明暗主题与背景取色缓存 | 仅在后台进入、背景/模式/横竖屏切换时重算 |
| 5 | `VFGeometry.inc` / `VFGeometryPure.inc` | 按 `gVFMode` 分支的布局几何计算与纯 C 数学 | 提供 `VFLayoutMake`、`VFCellFrame`、`VFCardFrame`、`VFScaleForIndex`、`VFCellSize` 与屏外占位 frame |
| 6 | `VFCard.inc` | 卡片命中、打开 App、删除卡片、退出 helper | 对卡片操作的唯一入口 |
| 7 | `VFGestures.inc` | `VFTapProxy` 手势代理 | 按样式分派：胶囊只允许上滑删除/底部栏切换；双排/时间线保留横向拖动删除 |
| 8 | `VFHUD.inc` / `VFHUDClear.inc` | 偏好读写、内存文字、齿轮设置面板、样式切换、✕ 清后台、换背景选图、显隐同步、清空任务链 | HUD 显隐、`gVFMode` 与 `gShowCustomBg` 偏好只由本层统一管理 |
| 9 | `VFState.inc` / `VFVisibility.inc` | 纯 C 显隐状态机及其 UIKit 适配 | 所有显隐事件先进入 `VFStateReduce`，再执行隐藏/同步副作用；恢复卡片可见要求 switcher 前台可见 |
| 10 | `VFModifiers.inc` | `SBMixedGridSwitcherModifier` 几何覆盖与布局参数（按样式分支） | 只提供 modifier 辅助，不改 HUD |
| 11 | `VFCapsule.inc` / `VFCapsuleChrome.inc` / `VFCapsuleSide.inc` / `VFCapsuleSnapshots.inc` | 胶囊双卡预览、底部图标栏与外观、侧栏/竖向双卡、快照缓存、全局自定义背景视图 | `VFCustomBackgroundSync` 让双排/时间线复用胶囊背景；显隐受 `gShowCustomBg` 控制 |
| 12 | `VFCardLock.inc` | 卡片/滚动锁定与转场同步辅助（非 Logos hook） | 由 `Tweak.x` 调用 |
| 13 | `Tweak.x`（Hooks 段） | 系统 hook 装配 + `%ctor` 入口 | 只做参数适配并转发到各层 API |

## 运行时状态

- `gVFMode`：0 双排 5.0，1 时间线，2 胶囊（默认 2）。
- `gVFVisState`：显隐状态机（Hidden / Armed / Opening / Open / Closing）与渲染标志。
- `gShowCustomBg`：所有样式共用的自定义背景开关，默认 YES；偏好键 `customBg`。
- `gShowMemory` / `gShowCapsuleMemory`：双排/时间线与胶囊各自的内存文字开关，互不影响。
- 背景图片路径：`/var/mobile/Library/Preferences/com.vflow.capsule.bg.jpg`（备用 `.png`）。
- 偏好文件：`/var/mobile/Library/Preferences/com.vflow.tweak.plist`。

## 修改规则

- 改布局优先只动 `VFGeometry.inc` / `VFModifiers.inc`，注意三种样式的分支都要保留；越界索引返回屏外占位 frame，不能返回 `CGRectZero`。
- 改手势只动 `VFGestures.inc`，需要打开/删除卡片时调用 `VFCard.inc`；不要改删卡判定、布局状态机和核心转场。
- 改显隐只走 `VFVisibility.inc` 的事件入口，不在 hook 中直接改 HUD 视图状态。
- 改 ✕、内存文字、齿轮设置、样式切换、换背景只动 `VFHUD.inc`，外部通过 `VFClearSyncVisibility`、`VFCustomBackgroundSync` 同步。
- 胶囊专属背景、图标栏、侧栏、快照缓存只动 `VFCapsule*.inc`，不要破坏双排/时间线共用的背景同步逻辑。
- 改系统 hook 只动 `Tweak.x` 的 Hooks 段，不要把业务逻辑塞回 hook 里。
- 诊断日志默认关闭；排查结束后关闭日志开关以减少 I/O 与发热。