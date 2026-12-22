# VFlow 5.0 模块结构

`Tweak.x` 负责 #include 业务模块、装配 Logos `%hook` 与 `%ctor` 入口；具体业务逻辑都在各自 `.inc` 中。

> 说明：VFlow 是 Logos 单编译单元工程，模块通过 `.inc` 按依赖顺序包含，确保与单体版逐行等价（已验证编译后的 `__text` 机器码逐字节一致，仅 UUID / 签名不同）。

| 顺序 | 文件 | 职责 | 对外约定 |
|---|---|---|---|
| 1 | `VFCommon.inc` | 头文件、全局状态、前置声明、滚动冻结清理 | 所有跨层共享状态和函数契约集中于此 |
| 2 | `VFPan.inc` | 窗口截图、卡片裁剪、圆角遮罩与拖拽浮层 | 仅被手势层调用 |
| 3 | `VFGeometry.inc` | 双列竖向网格几何计算 | 纯计算，不读写 UI 状态 |
| 4 | `VFCard.inc` | 卡片命中、打开 App、删除卡片、退出 helper | 对卡片操作的唯一入口 |
| 5 | `VFGestures.inc` | `VFTapProxy` 手势代理 | 点按/横向拖拽统一走这里，不直接操作 HUD 内部 |
| 6 | `VFHUD.inc` | 偏好读写、内存文字、齿轮面板、✕ 清后台、显隐同步 | HUD 显隐和偏好只由本层 `VFClearSyncVisibility` / `VFLoadPrefs` 等管理 |
| 7 | `VFModifiers.inc` | `SBMixedGridSwitcherModifier` 几何覆盖与布局参数 | 只提供 modifier 辅助，不改 HUD |
| 8 | `Tweak.x`（Hooks 段） | 系统 hook 装配 + `%ctor` 入口 | 只做参数适配并转发到各层 API |

## 修改规则

- 改布局优先只动 `VFGeometry.inc` / `VFModifiers.inc`。
- 改手势只动 `VFGestures.inc`，需要打开/删除卡片时调用 `VFCard.inc`。
- 改 ✕、内存文字、齿轮设置只动 `VFHUD.inc`，外部通过 `VFClearSyncVisibility`、`VFClearHideForLeave` 同步。
- 改系统 hook 只动 `Tweak.x` 的 Hooks 段，不要把业务逻辑塞回 hook 里。
