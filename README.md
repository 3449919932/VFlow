# VFlow 三合一后台（6.3.3）

一个插件整合三种 iPhone 多任务后台样式，在后台界面右上角齿轮面板里实时切换：

- **双排 5.0**：双列网格后台，卡片按屏幕比例排列，支持纵向浏览与横向滑动删除。
- **时间线**：交错瀑布流时间线，按应用最后使用时间分组显示。
- **胶囊双卡**：自定义背景 + 底部胶囊图标栏 + 左右双卡预览，底部滑动切换应用，上滑卡片清除后台。

## 6.3.3 功能

- 三种样式共用一个自定义背景开关：可在齿轮面板里打开/关闭「使用自定义背景（所有样式）」，并「从相册选择一张图」作为全局背景。
- 无自定义背景图时，双排 / 时间线使用深色渐变底板，避免透出主屏 Dock 图标。
- 实时切换样式：齿轮面板内点击「双排 5.0 / 时间线 / 胶囊」，无需注销或重启 SpringBoard。
- 保留各样式原有手势：双排 / 时间线支持横向拖动删除；胶囊支持上滑删除与底部胶囊栏滑动切换。
- 双排 / 时间线右上角内存文字与胶囊底部内存文字分别提供独立开关，互不影响。
- 底部 ✕ 一键清空后台；隐藏胶囊内存文字时 ✕ 自动居中。
- 横屏已适配三种样式，并修复横屏删除单张卡片时重复触发删除、连带删掉同排第二张卡的问题。
- 点击卡片使用系统原生放大动画进入 App；点空白或 Home 键返回。
- 支持 iOS 15.0 – 17.3.1，提供 RootHide（arm64e）与 Rootless（arm64）两个版本。
- 作者 / 维护者：大飞鱼。

## 安装

Sileo / Zebra 添加软件源 `https://3449919932.github.io/`，搜索「VFlow 三合一后台」安装。源内保留历史版本 4.50.0 / 5.0 / 6.1 / 6.1.5 的成品包，新版本 6.3.3 会作为最新版本显示。

对应成品包：

- Rootless / arm64：`com.vflow.tweak_6.3.3_iphoneos-arm64.deb`
- RootHide / arm64e：`com.vflow.tweak_6.3.3_iphoneos-arm64e.deb`

## 源码结构

- `Tweak.x`：模块引用、Logos hook 装配、`%ctor`
- `VFCommon.inc`：公共状态、样式枚举 `VF_MODE_GRID / TIMELINE / CAPSULE`、跨模块函数契约
- `VFPan.inc`：截图与拖拽浮层
- `VFGeometry.inc`：按样式分支的布局几何计算
- `VFCard.inc`：卡片命中 / 打开 / 删除
- `VFGestures.inc`：手势代理（按样式分派）
- `VFHUD.inc`：偏好读写、齿轮设置面板、样式切换、内存文字、✕ 清空、换背景选图
- `VFModifiers.inc`：SwitcherModifier 几何适配（按样式分支）
- `VFCapsule.inc`：胶囊双卡预览、底部图标栏、快照缓存与全局自定义背景同步
- `ARCHITECTURE.md`：模块职责与修改约定

## 源码构建

需要 Theos，`THEOS` 默认 `/usr/local/theos` 或本机 `/Users/macos/theos`：

```sh
export THEOS=/Users/macos/theos TARGET=iphone:clang:16.5:15.0 THEOS_PLATFORM_DEB_COMPRESSION_TYPE=gzip
make clean && make package FINALPACKAGE=1                        # RootHide (arm64e)
make clean && make package FINALPACKAGE=1 SCHEME=rootless        # Rootless (arm64)
```