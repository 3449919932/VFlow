# VFlow 双排后台

让 iPhone 的多任务后台变成可上下滚动的双列卡片网格（类似 iPad 调度中心），保留应用图标与名称头。

## 功能

- 双列纵向连续滚动卡片（iPhone SE3 上约 147pt 宽、圆角 16，带图标与名称头）
- 上下滑动浏览后台卡片，左右滑动删除单张卡片
- 底部白色 ✕ 一键清空后台
- 右上角实时显示可用内存，齿轮可开关「内存文字 / 清空按钮」
- 点击卡片：使用系统原生「卡片放大到 App」动画
- 桌面按 Home 退出后台：卡片向屏幕中心收拢并淡出，退出期间连续按 Home 不会触发系统原生过渡
- 适配 iOS 15.0 – 17.3.1，Dopamine RootHide（arm64e）与 Rootless（arm64）双版本
- 公开版已关闭诊断日志；需要排查时可使用 Releases 中的 `VFlow-4.46.0-source.zip`（带日志定稿源码）自行开启

## 安装

方式一：Sileo / Zebra 添加软件源 `https://3449919932.github.io/`，搜索「双排后台」安装。

方式二：在 Releases 下载 deb：

- RootHide / arm64e：`com.vflow.tweak_4.50.0_iphoneos-arm64e.deb`
- Rootless / arm64：`com.vflow.tweak_4.50.0_iphoneos-arm64.deb`
- 定稿前的带日志源码包：`VFlow-4.46.0-source.zip`

## 源码构建

需要 Theos，`THEOS` 默认 `/Users/macos/theos`：

```sh
make clean && make package FINALPACKAGE=1 THEOS_PLATFORM_DEB_COMPRESSION_TYPE=gzip            # RootHide (arm64e)
make clean && make package FINALPACKAGE=1 SCHEME=rootless THEOS_PLATFORM_DEB_COMPRESSION_TYPE=gzip  # Rootless (arm64)
```
