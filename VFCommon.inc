// VFlow 5.0 module: VFCommon.inc
// 职责：公共基础层：头文件、全局状态、跨模块前置声明、滚动冻结清理
// 注意：本文件由 Tweak.x 按依赖顺序包含，只通过共享契约与其它层交互。

//
//  VFlow 5.0 — 双列竖向连续最近任务 (iPhone / iOS 16.1)
//  RootHide + Rootless
//
//  在原生 iPad 混合网格 (switcherStyle 2 + Pad idiom) 基础上：
//    * 两列竖向连续滚动的卡片几何（SBMixedGridSwitcherModifier 统一计算）
//    * 卡片不可上下拖 / 不可上滑杀后台；左右横滑删除
//    * 底部居中纯圆 ✕ 一键清后台并自动退出（宿主 = SBAppSwitcherScrollView.superview）
//    * 保留 SpringBoard 原生打开/退场动画
//
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>
#import <objc/runtime.h>
#import <mach/mach.h>
#import <mach/vm_statistics.h>
#import <sys/sysctl.h>

// 4.55.7: test build — hand ALL switcher exit paths back to SpringBoard native.
#import <stdio.h>
#import <math.h>
#import <unistd.h>
#import <dispatch/dispatch.h>
#include "VFState.inc"

#pragma mark - State

static BOOL gEnabled = YES;
static BOOL gSpoofPadIdiom = NO;
static BOOL gClearing = NO;
static BOOL gVFExiting = NO;
static double gVFLastLeaveAt = 0.0;   // 6.4.2: 最近一次离场触发时间，用于过滤退场同一次手势的延迟回调

static NSUInteger gVFCachedCount = 0;
static CGRect gVFModuleExclusionRect = { {0.0, 0.0}, {0.0, 0.0} };

FOUNDATION_EXPORT void VFlowCapsuleSetModuleExclusionRect(CGRect r) {
    gVFModuleExclusionRect = r;
}

static BOOL VFPointInModuleExclusion(CGPoint p) {
    if (CGRectIsNull(gVFModuleExclusionRect) || CGRectIsEmpty(gVFModuleExclusionRect)) return NO;
    return CGRectContainsPoint(CGRectInset(gVFModuleExclusionRect, -4.0, -4.0), p);
}
#define VF_MODE_GRID 0
#define VF_MODE_TIMELINE 1
#define VF_MODE_CAPSULE 2
static NSInteger gVFMode = VF_MODE_CAPSULE;
static CGFloat gVFNativeScale = 0.42;     // default per-mode scale (set in VFLoadPrefs)
static BOOL gVFLayoutLandscape = NO;
static CGFloat gVFLastGridOffsetY = 0.0;
static CGFloat gVFSafeTopInset = 0.0;   // 4.54: real top safe area (Dynamic Island ~59pt, SE3 20pt)
static CGFloat gVFSafeBottomInset = 0.0; // home-indicator safe area for ratio layout on full-screen iPhones
static BOOL gVFSafeTopInsetLocked = NO; // 4.55: freeze once per switcher session (no layout jitter)
static BOOL gVFHasGridOffset = NO;

static double gVFLastPanEnd = 0.0;
static double gVFBlankExitStamp = 0.0;
static NSMutableDictionary *gVFAppLastUsed = nil;
static UIView *gVFTimelineAxis = nil;
static NSArray *gVFTimelineLabels = nil;
static NSArray *gVFTimelineAxisSegments = nil;
static NSMutableDictionary *gVFSnapshotTimeCache = nil;
// 6.4.0: 显隐渲染标志统一由 gVFVisState 管理（见 VFState.inc / VFVisibility.inc）

// Capsule mode: only two cards are shown (selected on the left, next app on the right).
static NSInteger gVFSelectedIndex = 0;

static __weak UIView *gVFCapsuleBg = nil;
static __weak UIView *gVFCapsuleBar = nil;
static __weak UIScrollView *gVFCapsuleBarScroll = nil;
static __weak UILabel *gVFCapsuleHint = nil;
static __weak UILabel *gVFCapsuleArrow = nil;
static __weak UIButton *gVFCapsuleClearButton = nil;
static __weak UILabel *gVFCapsuleMemoryLabel = nil;
// 6.3.11: 胶囊图标栏位置：0=底部（原胶囊基线），1=右侧，2=左侧（1/2 使用独立竖向双卡布局）。
static NSInteger gVFCapsuleDock = 0;
static BOOL gVFCapsuleSideRight = YES;
// 6.3.12: 侧栏胶囊几何常量集中定义，避免 VFGeometry 与 VFCapsuleSide 双份硬编码漂移。
static const CGFloat kVFCapsuleSideBarW = 62.0;
static const CGFloat kVFCapsuleSideBarEdge = 4.0;
static const CGFloat kVFCapsuleSideCorridorW = 94.0;
static const CGFloat kVFCapsuleSideCardScale = 0.3813;
// 6.3.21: 设置齿轮与侧栏切换按钮共用尺寸/右距，保证两者垂直对齐。
static const CGFloat kVFHUDGearSize = 32.0;
static const CGFloat kVFHUDGearRightInset = 10.0;
static CGFloat gVFCapsuleCardScale = kVFCapsuleSideCardScale;
static void VFCapsuleCancelDeleteSettle(void);
static __weak UIButton *gVFCapsuleSideToggle = nil;
static BOOL VFCapsuleSideMode(void) { return (gVFMode == VF_MODE_CAPSULE && gVFCapsuleDock != 0); }

static void VFCapsuleEnsure(UIView *host);
static void VFCapsuleLayout(UIView *host);
static void VFCapsuleSyncVisibility(UIView *root, NSString *why);
static void VFCapsuleHide(void);
static void VFCapsuleRebuildBar(UIView *host);
static void VFCapsuleRequestRelayout(UIView *host);
static void VFCapsuleDockChanged(UIView *host);
static void VFCapsuleAfterDelete(NSInteger oldIndex);
static void VFCapsuleResetCaches(BOOL clearSavedSnapCache);
static void VFSelectIndex(NSInteger idx, BOOL logIt);
static BOOL VFCapsulePointInBar(UIView *root, CGPoint p);
static NSString *VFLayoutBundleID(id layout);
static void VFClearAllApps(void);
static void VFDragScrimSetProgress(UIView *host, CGFloat progress);
static void VFDragScrimFadeOut(void);
static void VFDragScrimReset(void);
static BOOL VFClearTryStageCardDelete(NSString *bid, id killer, SEL bulkSel, void (^completed)(void));
static void VFStampAppLastUsed(NSString *bid, NSDate *when);
static void VFSavePrefs(void);
static void VFClearSyncVisibility(UIView *root, NSString *why);
static NSInteger VFIndexForMostRecentLayout(void);
static void VFSwitchMode(NSInteger mode);
static void VFCustomBackgroundSync(UIView *host);
static NSString *VFMemoryString(void);
static void VFCapsuleInvalidateBgCache(void);
static void VFThemeInvalidateBgRev(void);

static NSInteger cardStyle = 2;
static double cornerRadius = 16.0;       // pre-scale (native card radius)
static double vertSpacingPort = 50.0;
static double horizSpacingPort = 50.0;
static double vertSpacingLand = 50.0;
static double horizSpacingLand = 50.0;

// Weak reference to the switcher's host view (SBFluidSwitcherTouchPassThroughView).
static __weak UIView *gVFHostView = nil;

// Horizontal swipe-to-delete state (window-coordinate screenshot overlay).
static BOOL gVFPanActive = NO;
static NSInteger gVFPanIdx = -1;
static id gVFPanLayoutItem = nil;
static UIView *gVFPanTargetCard = nil;        // vgrid11: card captured by host-level pan
static int gVFPanMode = 0;              // 0=undecided, 1=horizontal delete, 3=capsule vertical delete
static UIView *gVFPanCard = nil;        // real card container hidden during drag
static CGFloat gVFPanCardAlpha = 1.0;
static UIView *gVFPanOverlay = nil;     // rounded screenshot card being dragged
static CGPoint gVFPanHomeCenter = {0.0, 0.0};
static CGFloat gVFPanStartDX = 0.0;     // 6.2: anchor translation when overlay activates
static CGFloat gVFPanStartDY = 0.0;
static UIView *gVFPanHeader = nil;      // app icon + name header (hidden while dragging)
static CGFloat gVFPanHeaderAlpha = 1.0;
static NSMutableArray *gVFPanScrolls = nil;
static NSMutableArray *gVFPanScrollWasEnabled = nil;
static NSMutableArray *gVFPanScrollStarts = nil;
static UIView *gVFPanReturnOverlay = nil;
static UIView *gVFPanReturnCard = nil;
static CGFloat gVFPanReturnAlpha = 1.0;
static UIView *gVFPanReturnHeader = nil;
static CGFloat gVFPanReturnHeaderAlpha = 1.0;
static __weak UIGestureRecognizer *gVFPanOwner = nil;

static BOOL VFViewIsInCard(UIView *v, UIView *stop);
static BOOL VFAuthSwitcherVisible(UIView *host);
static UIView *VFCardContainerAtPoint(UIView *host, CGPoint p);
static void VFEnsureHostCardPan(UIView *host);
static void VFLockSingleCard(UIView *card);
// Lifecycle-safe hide (the switcher VC's view lifecycle doesn't fire on native
// card->app dismiss, so the ✕ used to stay floating above the opened app).
static NSString *const kVFPrefsPath = @"/var/mobile/Library/Preferences/com.vflow.tweak.plist";
static BOOL gShowMemory = NO;   // 双排/时间线右上角内存文字（默认关）
static BOOL gShowCapsuleMemory = YES; // 胶囊底部内存文字（默认开，保持旧版显示行为）
static BOOL gShowClear = YES;   // 底部 ✕ 清空按钮（默认开）
static UIButton *gVFClearButton = nil;
static UILabel *gVFMemoryLabel = nil;
static UIButton *gVFGearButton = nil;
static UIView *gVFSettingsView = nil;
static UISwitch *gVFMemorySwitch = nil;
static UISwitch *gVFClearSwitch = nil;
static UISwitch *gVFCustomBgSwitch = nil;
static BOOL gShowCustomBg = YES;
static UISwitch *gVFLogSwitch = nil;
static BOOL gEnableLog = NO; // 6.3.45: 默认关闭诊断日志，避免主线程 I/O 与发热
static BOOL gVFVibrationEnabled = YES; // 6.3.32: 三种样式统一震动开关
static UISwitch *gVFVibrationSwitch = nil;
static UILabel *gVFToastLabel = nil;
static UILabel *gVFHintLabel = nil;
static BOOL gVFSettingsShown = NO;

// 6.3.16: 设置面板淡入淡出（状态仍由 VFHUD 的 hidden 属性与 gVFSettingsShown 决定）。
static void VFHUDSettingsPanelTransition(BOOL show, BOOL wasShown) {
    UIView *sv = gVFSettingsView;
    if (!sv || UIAccessibilityIsReduceMotionEnabled()) return;
    if (show) {
        sv.hidden = NO;
        sv.userInteractionEnabled = YES;
        sv.alpha = 0.0;
        [UIView animateWithDuration:0.20 delay:0.0
                            options:(UIViewAnimationOptionCurveEaseOut |
                                     UIViewAnimationOptionBeginFromCurrentState |
                                     UIViewAnimationOptionAllowUserInteraction)
                         animations:^{ sv.alpha = 1.0; }
                         completion:nil];
    } else if (wasShown) {
        // 布局可能刚把 hidden 置 YES；先临时恢复可见完成淡出，再在结束时隐藏。
        sv.hidden = NO;
        sv.alpha = 1.0;
        sv.userInteractionEnabled = NO;
        [UIView animateWithDuration:0.16 delay:0.0
                            options:(UIViewAnimationOptionCurveEaseOut |
                                     UIViewAnimationOptionBeginFromCurrentState |
                                     UIViewAnimationOptionAllowUserInteraction)
                         animations:^{ sv.alpha = 0.0; }
                         completion:^(BOOL finished) {
            if (!gVFSettingsShown && sv.alpha < 0.05) sv.hidden = YES;
        }];
    }
}
static __weak UIView *gVFClearAnchorWeak = nil;
// 6.4.0: 统一显隐状态机（替换 6.3.x 的 presented/dismissed/leaveStamp/gestureStamp 多份隐式状态）。
static VFVisState gVFVisState = { VFPhaseHidden, 0, 0, 0, 0, 0 };
#define gVFClearPresented (VFStatePresented(&gVFVisState))
#define gVFClearDismissed (VFStateDismissed(&gVFVisState))
#define gVFHUDRevealed (gVFVisState.hudRevealed)
#define gVFCapsuleVisible (gVFVisState.capsuleVisible)
static BOOL gVFCapsuleChromeShown = NO; // 6.4.5: 供 VFHUD 共享齿轮就绪门控使用
#define gVFInSystemDismiss (VFStateInSystemDismiss(&gVFVisState))
static BOOL VFClearLeaveSuppressed(void);
static uint32_t VFVisDispatch(VFVisEvent ev, int flag, NSString *why);
// vgrid25: QuitAll/CloseAll GitHub pattern — SBAppSwitcherScrollView's system
// setScrollEnabled:NO/YES is SpringBoard saying "switcher leaving / present".
// Guard our own internal writes so they never fake a switcher transition.
static int gVFClearOwnScrollWrite = 0;
static int gVFClearLastSystemScrollEnabled = 1;
static void VFClearOwnSetScrollEnabled(UIScrollView *sv, BOOL en) {
    if (!sv) return;
    gVFClearOwnScrollWrite++;
    sv.scrollEnabled = en;
    gVFClearOwnScrollWrite--;
}
static void VFHideHUD(void);
static void VFClearHideForLeave(void);
static void VFLayoutHUD(UIView *host);
static UIView *VFClearAnchorView(UIView *root);
static BOOL VFClearSwitcherOnScreen(UIView *root);
static BOOL VFPointInHUD(UIView *root, CGPoint p);

#pragma mark - Diagnostic layer (6.2.3 read-only probe)
// 只记录层级、frame、alpha、hidden、transform 和 bundleID；不改视图状态。
static NSString *const kVFFlowVersion = @"6.4.11";
static BOOL gVFDiagEnabled = YES;
// 6.3.45: 诊断日志异步串行写盘，主线程只做内存入队与格式化；默认关闭 gEnableLog。
static BOOL VFDiagActive(void) {
    return gVFDiagEnabled && gEnableLog;
}

// 6.3.15: 只选当前安装形态对应的唯一日志路径，避免 Rootless 同时写两份、复制时内容重复。
static NSString *VFDiagActiveLogPath(void) {
    static NSString *path = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        if ([[NSFileManager defaultManager] fileExistsAtPath:@"/var/jb/Library/MobileSubstrate/DynamicLibraries/VFlow.dylib"]) {
            path = @"/var/jb/var/mobile/Library/Preferences/com.vflow.tweak.log";
        } else {
            path = @"/var/mobile/Library/Preferences/com.vflow.tweak.log";
        }
    });
    return path;
}

static NSMutableDictionary *gVFDiagFileHandles = nil;
static NSMutableDictionary *gVFDiagFileInodes = nil;
static NSUInteger gVFDiagWriteCount = 0;
static int gVFDiagPendingCount = 0;
static const int kVFDiagMaxPending = 256;
static const unsigned long long kVFDiagMaxBytes = 2ULL * 1024ULL * 1024ULL;

static dispatch_queue_t VFDiagQueue(void) {
    static dispatch_queue_t q = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        q = dispatch_queue_create("com.vflow.diag.write", DISPATCH_QUEUE_SERIAL);
    });
    return q;
}

// 仅在诊断队列内调用。
static void VFDiagCloseHandleLocked(NSString *path) {
    if (!path.length) return;
    NSFileHandle *fh = gVFDiagFileHandles[path];
    if (fh) {
        @try { [fh closeFile]; } @catch (__unused NSException *e) {}
        [gVFDiagFileHandles removeObjectForKey:path];
    }
    if (gVFDiagFileInodes) [gVFDiagFileInodes removeObjectForKey:path];
}

static void VFDiagCloseFileHandles(void) {
    dispatch_sync(VFDiagQueue(), ^{
        for (NSString *key in gVFDiagFileHandles.allKeys) {
            NSFileHandle *fh = gVFDiagFileHandles[key];
            @try { [fh closeFile]; } @catch (__unused NSException *e) {}
        }
        [gVFDiagFileHandles removeAllObjects];
        [gVFDiagFileInodes removeAllObjects];
    });
}

static void VFDiagWriteLineLocked(NSString *line) {
    NSString *path = VFDiagActiveLogPath();
    if (!path.length || !VFDiagActive()) return;
    NSFileManager *fm = [NSFileManager defaultManager];
    if (!gVFDiagFileHandles) gVFDiagFileHandles = [NSMutableDictionary dictionary];
    if (!gVFDiagFileInodes) gVFDiagFileInodes = [NSMutableDictionary dictionary];
    gVFDiagWriteCount++;
    BOOL checkSize = ((gVFDiagWriteCount % 128ULL) == 1ULL);
    NSData *data = [line dataUsingEncoding:NSUTF8StringEncoding];
    if (checkSize) {
        NSDictionary *attrs = [fm attributesOfItemAtPath:path error:nil];
        BOOL exists = [attrs isKindOfClass:[NSDictionary class]];
        NSNumber *inode = exists ? attrs[NSFileSystemFileNumber] : nil;
        NSNumber *cachedInode = gVFDiagFileInodes[path];
        if (gVFDiagFileHandles[path] &&
            (!exists || (cachedInode && inode && ![cachedInode isEqualToNumber:inode]))) {
            VFDiagCloseHandleLocked(path);
        }
        NSNumber *sz = exists ? attrs[NSFileSize] : nil;
        if ([sz isKindOfClass:[NSNumber class]] && sz.unsignedLongLongValue > kVFDiagMaxBytes) {
            VFDiagCloseHandleLocked(path);
            NSData *mark = [@"[VFlow] log truncated (size cap)\n" dataUsingEncoding:NSUTF8StringEncoding];
            [fm createFileAtPath:path contents:mark attributes:nil];
        }
    }
    NSFileHandle *fh = gVFDiagFileHandles[path];
    if (!fh) {
        if (![fm fileExistsAtPath:path]) {
            NSString *dir = [path stringByDeletingLastPathComponent];
            if (![fm fileExistsAtPath:dir]) return;
            [fm createFileAtPath:path contents:nil attributes:nil];
        }
        fh = [NSFileHandle fileHandleForWritingAtPath:path];
        if (!fh) return;
        @try { [fh seekToEndOfFile]; } @catch (__unused NSException *e) {}
        gVFDiagFileHandles[path] = fh;
        NSDictionary *attrs = [fm attributesOfItemAtPath:path error:nil];
        NSNumber *inode = [attrs isKindOfClass:[NSDictionary class]] ? attrs[NSFileSystemFileNumber] : nil;
        if (inode) gVFDiagFileInodes[path] = inode;
    }
    @try {
        [fh writeData:data];
    } @catch (__unused NSException *e) {
        VFDiagCloseHandleLocked(path);
    }
}

static void VFDiagWriteLine(NSString *line) {
    if (!line.length || !VFDiagActive()) return;
    if (__sync_add_and_fetch(&gVFDiagPendingCount, 1) > kVFDiagMaxPending) {
        __sync_sub_and_fetch(&gVFDiagPendingCount, 1);
        return;
    }
    NSString *copy = [line copy];
    dispatch_async(VFDiagQueue(), ^{
        @autoreleasepool {
            VFDiagWriteLineLocked(copy);
            __sync_sub_and_fetch(&gVFDiagPendingCount, 1);
        }
    });
}

// 6.3.13: 胶囊布局幂等写入辅助。
static void VFCapsuleSetFrameIfChanged(UIView *v, CGRect r) {
    if (v && !CGRectEqualToRect(v.frame, r)) v.frame = r;
}

static void VFCapsuleSetLayerFrameIfChanged(CALayer *l, CGRect r) {
    if (l && !CGRectEqualToRect(l.frame, r)) l.frame = r;
}

static void VFCapsuleSetHiddenIfChanged(UIView *v, BOOL hidden) {
    if (v && v.hidden != hidden) v.hidden = hidden;
}

static void VFCapsuleBringToFrontIfNeeded(UIView *host, UIView *v) {
    if (!host || v.superview != host) return;
    if (host.subviews.lastObject != v) [host bringSubviewToFront:v];
}

static BOOL VFDiagThrottleKey(NSString *key, NSTimeInterval interval) {
    static NSString *lastKey = nil;
    static double lastAt = 0.0;
    double now = CFAbsoluteTimeGetCurrent();
    if (lastKey && [lastKey isEqualToString:key] && now - lastAt < interval) return NO;
    lastKey = [key copy];
    lastAt = now;
    return YES;
}

static void VFDiagLog(NSString *fmt, ...) {
    if (!VFDiagActive() || !fmt) return;
    va_list ap;
    va_start(ap, fmt);
    NSString *msg = [[NSString alloc] initWithFormat:fmt arguments:ap];
    va_end(ap);
    NSString *line = [NSString stringWithFormat:@"[%12.3f] VFlow %@ %@\n", CFAbsoluteTimeGetCurrent(), kVFFlowVersion, msg];
    VFDiagWriteLine(line);
}
// 6.4.3: 只有日志真正开启时才求值格式化参数；避免关闭日志时仍执行视图树扫描、字符串拼接等昂贵参数计算。
#define VFDiagLogf(...) do { if (VFDiagActive()) VFDiagLog(__VA_ARGS__); } while (0)

static id VFDiagIvarObject(id obj, const char *name) {
    if (!obj || !name) return nil;
    Ivar ivar = class_getInstanceVariable(object_getClass(obj), name);
    if (!ivar) return nil;
    const char *type = ivar_getTypeEncoding(ivar);
    if (!type || !(type[0] == '@' || type[0] == '#')) return nil;
    return object_getIvar(obj, ivar);
}

static CGRect VFDiagHostFrame(UIView *v, UIView *host) {
    if (!v) return CGRectZero;
    UIView *anchor = host ?: v.window;
    if (!anchor) return v.bounds;
    @try { return [v convertRect:v.bounds toView:anchor]; }
    @catch (__unused NSException *e) { return v.bounds; }
}

static NSString *VFDiagDescribe(UIView *v, UIView *host) {
    if (!v) return @"nil";
    CGRect r = VFDiagHostFrame(v, host);
    CGAffineTransform t = v.transform;
    NSString *sp = v.superview ? NSStringFromClass([v.superview class]) : @"-";
    NSString *exitMark = objc_getAssociatedObject(v, "VFlowExitOverlay") ? @" exit=1" : @"";
    return [NSString stringWithFormat:@"%@ frame=(%.1f,%.1f %.1fx%.1f) alpha=%.2f hidden=%d clips=%d super=%@ transform=(%.3f,%.3f,%.3f,%.3f,%.1f,%.1f)%@",
            NSStringFromClass([v class]),
            r.origin.x, r.origin.y, r.size.width, r.size.height,
            v.alpha, v.hidden, v.clipsToBounds, sp,
            t.a, t.b, t.c, t.d, t.tx, t.ty, exitMark];
}

static void VFDiagDescribeNamedView(NSString *name, id value, UIView *host) {
    if ([value isKindOfClass:[UIView class]]) {
        VFDiagLogf(@"HUDDUMP %@ -> %@", name, VFDiagDescribe((UIView *)value, host));
    } else {
        VFDiagLogf(@"HUDDUMP %@ = nil", name);
    }
}

// 6.3.15: HUD 是否仍有可见控件；退出后若还有可见项则视为异常并输出完整快照。
// bit0 clearButton bit1 memoryLabel bit2 gear bit3 settings bit4 toast
// bit5 capsuleBg bit6 capsuleBar bit7 capsuleBarScroll bit8 capsuleHint bit9 capsuleArrow
// bit10 capsuleClearButton bit11 capsuleMemoryLabel
static BOOL VFDiagViewEffectivelyVisible(UIView *v) {
    if (!v || !v.window) return NO;
    for (UIView *cur = v; cur; cur = cur.superview) {
        if (cur.hidden || cur.alpha <= 0.01) return NO;
    }
    return YES;
}

static unsigned VFDiagHUDVisibilityMask(void) {
    unsigned m = 0;
    UIView *views[] = { gVFClearButton, gVFMemoryLabel, gVFGearButton, gVFSettingsView, gVFToastLabel,
                        gVFCapsuleBg, gVFCapsuleBar, gVFCapsuleBarScroll, gVFCapsuleHint, gVFCapsuleArrow,
                        gVFCapsuleClearButton, gVFCapsuleMemoryLabel };
    for (NSUInteger i = 0; i < sizeof(views) / sizeof(views[0]); i++) {
        if (VFDiagViewEffectivelyVisible(views[i])) m |= (1u << i);
    }
    return m;
}

static void VFDiagDumpHUDState(NSString *why) {
    if (!VFDiagActive()) return;
    unsigned visMask = VFDiagHUDVisibilityMask();
    VFDiagLogf(@"HUDDUMP why=%@ mode=%ld phase=%s presented=%d dismissed=%d exiting=%d clearing=%d vis=0x%x",
              why ?: @"?", (long)gVFMode, VFStatePhaseName(&gVFVisState), (int)gVFClearPresented, (int)gVFClearDismissed,
              (int)gVFExiting, (int)gClearing, visMask);
    BOOL anomaly = (gVFClearDismissed && visMask != 0);
    if (!anomaly) return;
    UIView *host = gVFHostView;
    VFDiagDescribeNamedView(@"gVFClearAnchor", gVFClearAnchorWeak, host);
    VFDiagDescribeNamedView(@"gVFClearButton", gVFClearButton, host);
    VFDiagDescribeNamedView(@"gVFMemoryLabel", gVFMemoryLabel, host);
    VFDiagDescribeNamedView(@"gVFGearButton", gVFGearButton, host);
    VFDiagDescribeNamedView(@"gVFSettingsView", gVFSettingsView, host);
    VFDiagDescribeNamedView(@"gVFToastLabel", gVFToastLabel, host);
    VFDiagDescribeNamedView(@"gVFCapsuleBg", gVFCapsuleBg, host);
    VFDiagDescribeNamedView(@"gVFCapsuleBar", gVFCapsuleBar, host);
    VFDiagDescribeNamedView(@"gVFCapsuleBarScroll", gVFCapsuleBarScroll, host);
    VFDiagDescribeNamedView(@"gVFCapsuleHint", gVFCapsuleHint, host);
    VFDiagDescribeNamedView(@"gVFCapsuleArrow", gVFCapsuleArrow, host);
    VFDiagDescribeNamedView(@"gVFCapsuleClearButton", gVFCapsuleClearButton, host);
    VFDiagDescribeNamedView(@"gVFCapsuleMemoryLabel", gVFCapsuleMemoryLabel, host);
}

#pragma mark - Pan scroll freeze / pan state cleanup

static BOOL VFPanScrollArraysValid(NSUInteger n) {
    return gVFPanScrolls && gVFPanScrollWasEnabled && gVFPanScrollStarts &&
           gVFPanScrollWasEnabled.count == n && gVFPanScrollStarts.count == n;
}

static void VFRestorePanScroll(void) {
    NSUInteger n = gVFPanScrolls.count;
    if (n > 0 && VFPanScrollArraysValid(n)) {
        for (NSUInteger i = 0; i < n; i++) {
            UIScrollView *sv = gVFPanScrolls[i];
            if (![sv isKindOfClass:[UIScrollView class]]) continue;
            BOOL was = [gVFPanScrollWasEnabled[i] boolValue];
            VFClearOwnSetScrollEnabled(sv, was);
            sv.panGestureRecognizer.enabled = YES;
        }
    }
    gVFPanScrolls = nil;
    gVFPanScrollWasEnabled = nil;
    gVFPanScrollStarts = nil;
}

static BOOL VFPanScrollIsFrozen(UIView *view) {
    if (!view || !gVFPanActive || gVFPanScrolls.count == 0) return NO;
    for (id obj in gVFPanScrolls) {
        if (obj == view) return YES;
    }
    return NO;
}

static void VFFreezePanScrolls(void) {
    NSUInteger n = gVFPanScrolls.count;
    if (n == 0 || !VFPanScrollArraysValid(n)) return;
    for (NSUInteger i = 0; i < n; i++) {
        UIScrollView *sv = gVFPanScrolls[i];
        if (![sv isKindOfClass:[UIScrollView class]]) continue;
        VFClearOwnSetScrollEnabled(sv, NO);
        sv.panGestureRecognizer.enabled = NO;
        CGPoint s = [gVFPanScrollStarts[i] CGPointValue];
        CGPoint co = sv.contentOffset;
        if (fabs(co.y - s.y) > 0.01) {
            co.y = s.y;
            sv.contentOffset = co;
        }
    }
}

static void VFFinishPanReturn(void) {
    if (gVFPanReturnOverlay) {
        [gVFPanReturnOverlay.layer removeAllAnimations];
        [gVFPanReturnOverlay removeFromSuperview];
        gVFPanReturnOverlay = nil;
    }
    if (gVFPanReturnHeader) {
        UIView *rh = gVFPanReturnHeader;
        CGFloat rha = gVFPanReturnHeaderAlpha;
        gVFPanReturnHeader = nil;
        gVFPanReturnHeaderAlpha = 1.0;
        rh.alpha = (rha > 0.01) ? rha : 1.0;
        rh.layer.opacity = 1.0f;
    }
    if (gVFPanReturnCard) {
        UIView *rc = gVFPanReturnCard;
        CGFloat ra = gVFPanReturnAlpha;
        gVFPanReturnCard = nil;          // clear marker first: setAlpha guard then allows it
        gVFPanReturnAlpha = 1.0;
        rc.alpha = (ra > 0.01) ? ra : 1.0;
        rc.layer.opacity = 1.0f;
    }
}

// Clear all drag state, remove the overlay and unhide the real card. Safe to repeat.
static void VFCancelPanOverlay(void) {
    gVFPanTargetCard = nil;
    gVFPanStartDX = 0.0;
    gVFPanStartDY = 0.0;
    VFFinishPanReturn();
    VFRestorePanScroll();
    if (gVFPanOverlay) { [gVFPanOverlay removeFromSuperview]; gVFPanOverlay = nil; }
    if (gVFPanHeader) {
        UIView *h = gVFPanHeader;
        CGFloat ha = gVFPanHeaderAlpha;
        gVFPanHeader = nil;
        gVFPanHeaderAlpha = 1.0;
        h.alpha = (ha > 0.01) ? ha : 1.0;
        h.layer.opacity = 1.0f;
    }
    if (gVFPanCard) {
        UIView *c = gVFPanCard;
        CGFloat ca = gVFPanCardAlpha;
        gVFPanCard = nil;                // clear marker first: setAlpha guard then allows it
        c.alpha = (ca > 0.01) ? ca : 1.0;
        c.layer.opacity = 1.0f;
    }
    gVFPanIdx = -1;
    gVFPanMode = 0;
    gVFPanActive = NO;
    gVFPanOwner = nil;
    VFDragScrimFadeOut();
}

// 6.2.7: A prior delete's screenshot overlay can still be flying when the next
// swipe starts. Drop those orphan exit overlays before the new card overlay is
// captured, so an old card corner cannot stack on top of the freshly relaid-out card.
static void VFDropOrphanExitOverlays(UIWindow *win) {
    if (!win) return;
    NSMutableArray *orphans = [NSMutableArray array];
    for (UIView *sv in win.subviews) {
        if (objc_getAssociatedObject(sv, "VFlowExitOverlay")) [orphans addObject:sv];
    }
    if (orphans.count > 0) VFDiagLogf(@"drop-orphan-exit-overlays count=%lu", (unsigned long)orphans.count);
    for (UIView *ov in orphans) {
        [ov.layer removeAllAnimations];
        ov.alpha = 0.0;
        ov.hidden = YES;
        [ov removeFromSuperview];
        objc_setAssociatedObject(ov, "VFlowExitOverlay", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
}
