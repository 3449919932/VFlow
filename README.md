# VFlow 双排后台

让 iPhone 的多任务后台变成双列网格（类似 iPad 调度中心）。

## 功能

- 双列网格卡片，保持卡片原始比例（iPhone SE3 上约 147pt 宽）
- 上下滑动浏览后台卡片
- 左右滑动删除单张卡片
- 底部白色 ✕ 一键清空后台
- 右上角实时显示可用内存，齿轮可开关「内存文字 / 清空按钮」
- 点击卡片：使用系统原生「卡片放大到 App」动画
- 点击空白 / Home 键 / 清后台：整个后台页面瞬间消失，无残影
- 适配 iOS 15.0 – 17.3.1，Dopamine RootHide（arm64e）与 Rootless（arm64）双版本

## 安装

方式一：Sileo / Zebra 添加软件源 `https://3449919932.github.io/`，搜索「双排后台」安装。

方式二：在 Releases 下载 deb：

- RootHide / arm64e：`com.vflow.tweak_4.14.0_iphoneos-arm64e.deb`
- Rootless / arm64：`com.vflow.tweak_4.14.0_iphoneos-arm64.deb`

## 源码构建

需要 Theos，`THEOS` 默认 `/Users/macos/theos`：

```sh
make clean && make package FINALPACKAGE=1 THEOS_PLATFORM_DEB_COMPRESSION_TYPE=gzip            # RootHide (arm64e)
make clean && make package FINALPACKAGE=1 SCHEME=rootless THEOS_PLATFORM_DEB_COMPRESSION_TYPE=gzip  # Rootless (arm64)
```
