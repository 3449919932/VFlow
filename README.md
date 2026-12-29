# VFlow 三合一后台（7.1.9）

一个插件整合三种 iPhone 多任务后台样式，在后台界面右上角齿轮面板里实时切换：

- **双排 5.0**：双列网格后台，卡片按屏幕比例排列，支持纵向浏览与横向滑动删除。
- **时间线**：交错瀑布流时间线，按应用最后使用时间分组显示。
- **胶囊双卡**：自定义背景 + 底部胶囊图标栏 + 左右双卡预览，底部滑动切换应用，上滑卡片清除后台；图标栏支持底部 / 左侧 / 右侧停靠。

## 7.1.9 更新

- 修复从双排 / 时间线切换到胶囊时残留外层滚动偏移把胶囊卡片顶出屏幕、卡片不出现的问题；切入胶囊时同步复位外层滚动偏移。
- 消除模式切换瞬间背景先隐藏再显示造成的壁纸闪烁，自定义背景与控件同步揭示 / 淡出；修复胶囊背景透明残留。
- 震动（触感反馈）与「哒哒音」拆分为两个独立开关，支持分别保存与即时生效。
- 优化拖动阴影、归位动画与删卡判定：归位更快更稳，拖动阴影随进度自然渐入，收紧轻滑误删阈值。
- 动画节奏统一调整：图标栏切换、胶囊揭示、dock 切换、删卡残影与离场淡出更自然连贯。
- 保留 7.x 稳定性与性能优化：局部卡片渲染、呼出同步链合并、主题幂等、胶囊快照按屏幕尺寸捕获、系统主题采样按壁纸版本缓存；离开后台后不保留持续开销。
- 支持 iOS 15.0 – 17.3.1，提供 RootHide（arm64e）与 Rootless（arm64）两个版本。
- 作者 / 维护者：大飞鱼。

## 安装

Sileo / Zebra 添加软件源 `https://3449919932.github.io/`，搜索「VFlow 三合一后台」安装。源内保留历史版本，新版本 7.1.9 会作为最新版本显示。

对应成品包：

- Rootless / arm64：`com.vflow.tweak_7.1.9_iphoneos-arm64.deb`
- RootHide / arm64e：`com.vflow.tweak_7.1.9_iphoneos-arm64e.deb`

## 源码结构

- `Tweak.x`：模块引用、Logos hook 装配、`%ctor`
- `src/core.inc`：偏好、全局状态、诊断与纯 C 显隐状态机
- `src/session.inc` / `src/switcher.inc`：会话不变量、可见性恢复与 SpringBoard 适配
- `src/geometry.inc`：三种样式统一布局几何
- `src/card.inc` / `src/cardlock.inc`：卡片命中、打开、删除与滚动锁定
- `src/gesture.inc` / `src/overlay.inc`：手势路由、拖拽浮层与遮罩
- `src/hud.inc` / `src/hud_clear.inc`：齿轮设置、HUD 显隐与清空后台任务链
- `src/capsule*.inc`：胶囊栏、侧栏、快照缓存、揭示与背景同步
- `src/theme.inc` / `src/haptic.inc`：自适应明暗主题与独立触感 / 提示音反馈
- `ARCHITECTURE.md` / `REGRESSION.md` / `VISION.md`：架构、回归清单与设计约束

## 源码构建与检查

需要 Theos，`THEOS` 默认 `/Users/macos/theos`：

```sh
export THEOS=/Users/macos/theos TARGET=iphone:clang:16.5:15.0 THEOS_PLATFORM_DEB_COMPRESSION_TYPE=gzip
bash scripts/test_state.sh && bash scripts/test_geometry.sh && bash scripts/check.sh
make clean && make package FINALPACKAGE=1                        # RootHide (arm64e)
make clean && make package FINALPACKAGE=1 SCHEME=rootless        # Rootless (arm64)
```
