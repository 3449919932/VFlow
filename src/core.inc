// VFlow 7.0 module: core.inc
// 7.0.1 rewrite: generated from verified platform behavior with unified session layer.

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

#import <stdio.h>
#import <math.h>
#import <unistd.h>
#import <dispatch/dispatch.h>
// VFlow 6.4.0: pure-C switcher visibility state machine.
// 职责：只描述“后台是否处于呼出/展示/退场”，不依赖 UIKit，不读写视图。
// 所有 hook 只投递事件，由 VFStateReduce 统一决定状态与副作用（隐藏 / 同步显示）。
// 本文件会被 scripts/test_state.sh 直接作为 C 源编译测试。

#include <stdint.h>

typedef enum {
    VFPhaseHidden = 0,  // 未展示（初始或已彻底退场）
    VFPhaseArmed,       // 已收到呼出手势/显式打开，等待系统可见确认
    VFPhaseOpening,     // 已确认展示，仍处于呼出过渡；忽略瞬态不可见回调
    VFPhaseOpen,        // 已稳定展示
    VFPhaseClosing      // 明确离场，屏蔽旧回调直到新的呼出授权
} VFPhase;

typedef enum {
    VFEvtGestureBegan = 0,
    VFEvtGestureEnded,       // flag = 1 表示手势结束时宿主已在屏，0 表示尚未在屏
    VFEvtToggleOpen,         // Home 键/外部显式打开
    VFEvtToggleClose,
    VFEvtAppearWillAuth,     // viewWillAppear 且系统权威可见
    VFEvtAppearDidAuth,      // viewDidAppear 且系统权威可见
    VFEvtAppearDidNoAuth,    // viewDidAppear 但系统可见态为 NO（需要手势/显式打开授权）
    VFEvtScrollEnabledYes,
    VFEvtScrollEnabledNo,
    VFEvtLayoutVisible,
    VFEvtLayoutHidden,
    VFEvtDismiss,            // 点应用/空白/返回桌面等明确离场
    VFEvtModeSwitch,
    VFEvtClearHide,          // 非胶囊模式一键清空时主动隐藏 HUD
    VFEvtOpenSettled,        // 呼出过渡结束（过渡完成回调/兜底检查点）
    VFEvtSystemDismissBegin,
    VFEvtSystemDismissEnd,
    VFEvtCardsVisible          // 宿主已上屏且真实卡片可见：兜底恢复慢速/异常时序下漏判的呼出
} VFVisEvent;

enum {
    VFEffectNone   = 0,
    VFEffectHide   = 1u << 0,
    VFEffectSync   = 1u << 1
};

typedef struct {
    VFPhase phase;
    uint8_t dismissLock;   // 离场抑制：只有新的呼出授权（手势/显式打开/权威可见）能解除
    uint8_t systemDismiss; // 系统 dismiss 同步调用期间的重入保护
    uint8_t hudRevealed;   // 渲染层标志：网格/时间线 HUD 已显示
    uint8_t capsuleVisible;// 渲染层标志：胶囊控件已显示
    uint32_t session;      // 每次进入呼出/退场递增，便于后续失效旧回调
} VFVisState;

static inline int VFStatePresented(const VFVisState *s) {
    return s && (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen);
}

static inline int VFStateDismissed(const VFVisState *s) {
    return s && s->dismissLock != 0;
}

static inline int VFStateSuppressed(const VFVisState *s) {
    return s && s->dismissLock != 0;
}

static inline int VFStateInSystemDismiss(const VFVisState *s) {
    return s && s->systemDismiss != 0;
}

static inline const char *VFStatePhaseName(const VFVisState *s) {
    if (!s) return "?";
    switch (s->phase) {
        case VFPhaseHidden: return "hidden";
        case VFPhaseArmed: return "armed";
        case VFPhaseOpening: return "opening";
        case VFPhaseOpen: return "open";
        case VFPhaseClosing: return "closing";
        default: return "?";
    }
}

static inline uint32_t VFStateClose(VFVisState *s) {
    if (!s) return VFEffectNone;
    // 已处于离场锁定状态时保持幂等，避免重复隐藏/重复日志/重复定时器。
    if (s->phase == VFPhaseClosing && s->dismissLock) return VFEffectNone;
    s->phase = VFPhaseClosing;
    s->dismissLock = 1;
    s->hudRevealed = 0;
    s->capsuleVisible = 0;
    s->session++;
    return VFEffectHide;
}

static inline uint32_t VFStateOpen(VFVisState *s) {
    if (!s) return VFEffectNone;
    if (s->phase != VFPhaseOpening && s->phase != VFPhaseOpen) {
        s->phase = VFPhaseOpening;
        s->session++;
    }
    s->dismissLock = 0;
    return VFEffectSync;
}

static inline uint32_t VFStateReduce(VFVisState *s, VFVisEvent ev, int flag) {
    if (!s) return VFEffectNone;

    switch (ev) {
        case VFEvtGestureBegan:
            if (s->systemDismiss) return VFEffectNone;
            // 退场同一次上滑手势的延迟 didBeginGesture 不授权重新打开，避免控件残留在桌面/应用上。
            if (!flag) return VFEffectNone;
            s->dismissLock = 0;
            if (s->phase == VFPhaseClosing || s->phase == VFPhaseHidden) {
                s->phase = VFPhaseArmed;
                s->session++;
            }
            return VFEffectNone;

        case VFEvtGestureEnded:
            if (s->systemDismiss) return VFEffectNone;
            if (flag) {
                if (s->phase == VFPhaseArmed) return VFStateOpen(s);
                if (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen) return VFEffectSync;
                return VFEffectNone;
            }
            // 手势结束时宿主还未在屏：交给 AppearDid/OpenSettled 判定，不立即隐藏已展开的控件。
            return VFEffectNone;

        case VFEvtToggleOpen:
            if (s->systemDismiss) return VFEffectHide;
            return VFStateOpen(s);

        case VFEvtToggleClose:
        case VFEvtDismiss:
            return VFStateClose(s);

        case VFEvtClearHide:
            return VFStateClose(s);

        case VFEvtAppearWillAuth:
            if (s->systemDismiss) return VFEffectNone;
            s->dismissLock = 0;
            if (s->phase != VFPhaseOpening && s->phase != VFPhaseOpen) {
                s->phase = VFPhaseOpening;
                s->session++;
            }
            return VFEffectNone;

        case VFEvtAppearDidAuth:
            if (s->systemDismiss) return VFEffectNone;
            if (s->dismissLock) return VFEffectNone;
            return VFStateOpen(s);

        case VFEvtAppearDidNoAuth:
            if (s->systemDismiss) return VFEffectNone;
            if (s->dismissLock) return VFEffectNone;
            if (s->phase == VFPhaseArmed) return VFStateOpen(s);
            if (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen) return VFEffectSync;
            return VFEffectNone;

        case VFEvtScrollEnabledYes:
        case VFEvtLayoutVisible:
            if (s->systemDismiss) return VFEffectNone;
            if (s->dismissLock) return VFEffectNone;
            if (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen) return VFEffectSync;
            // 初始 Hidden 或旧会话遗留回调不再直接打开控件。
            if (s->phase == VFPhaseArmed) return VFStateOpen(s);
            return VFEffectNone;

        case VFEvtScrollEnabledNo:
        case VFEvtLayoutHidden:
            if (s->systemDismiss) return VFEffectNone;
            // 呼出过程中（Armed/Opening）的瞬态 NO 不触发隐藏，根治上滑呼出闪烁。
            if (s->phase == VFPhaseArmed || s->phase == VFPhaseOpening) return VFEffectNone;
            if (s->phase == VFPhaseOpen || (s->phase == VFPhaseHidden && !s->dismissLock)) {
                return VFStateClose(s);
            }
            return VFEffectNone;

        case VFEvtModeSwitch:
            if (s->systemDismiss) return VFEffectNone;
            if (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen) s->dismissLock = 0;
            return VFEffectNone;

        case VFEvtOpenSettled:
            if (s->phase == VFPhaseOpening) {
                s->phase = VFPhaseOpen;
                s->dismissLock = 0;
                return VFEffectNone;
            } else if (s->phase == VFPhaseArmed) {
                // 等了一整个呼出窗口仍未被任何可见信号确认，视为取消手势。
                s->phase = VFPhaseHidden;
                s->dismissLock = 1;
                s->session++;
            }
            return VFEffectNone;

        case VFEvtSystemDismissBegin:
            s->systemDismiss = 1;
            return VFEffectNone;

        case VFEvtSystemDismissEnd:
            s->systemDismiss = 0;
            return VFEffectNone;

        case VFEvtCardsVisible:
            if (s->systemDismiss) return VFEffectNone;
            if (!flag) return VFEffectNone;
            s->dismissLock = 0;
            if (s->phase == VFPhaseClosing || s->phase == VFPhaseHidden) return VFStateOpen(s);
            if (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen) return VFEffectSync;
            return VFEffectNone;

        default:
            return VFEffectNone;
    }
}

static inline void VFStateSetHUDRevealed(VFVisState *s, int on) {
    if (s) s->hudRevealed = on ? 1 : 0;
}

static inline void VFStateSetCapsuleVisible(VFVisState *s, int on) {
    if (s) s->capsuleVisible = on ? 1 : 0;
}

#pragma mark - State

static BOOL gEnabled = YES;
static BOOL gSpoofPadIdiom = NO;
static BOOL gClearing = NO;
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
// 7.1.6: 同一后台会话内切换模式时，背景不跟随旧 HUD 隐藏再重建；保留到胶囊控件揭示完成。
static BOOL gVFModeSwitchBgHold = NO;
// 7.1.9: 模式切换期间布局回调不得抢先隐藏/重算背景，避免壁纸闪烁。
static BOOL gVFModeSwitching = NO;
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

// Capsule mode: only two cards are shown (selected on the left, next app on the right).
static NSInteger gVFSelectedIndex = 0;

static __weak UIView *gVFCapsuleBg = nil;
static __weak UIView *gVFCapsuleBar = nil;
static __weak UIScrollView *gVFCapsuleBarScroll = nil;
static __weak UILabel *gVFCapsuleHint = nil;
static __weak UILabel *gVFCapsuleArrow = nil;
static __weak UIButton *gVFCapsuleClearButton = nil;
static __weak UILabel *gVFCapsuleMemoryLabel = nil;
static NSInteger gVFCapsuleDock = 0;
static BOOL gVFCapsuleSideRight = YES;
static const CGFloat kVFCapsuleSideBarW = 62.0;
static const CGFloat kVFCapsuleSideBarEdge = 4.0;
static const CGFloat kVFCapsuleSideCorridorW = 94.0;
static const CGFloat kVFCapsuleSideCardScale = 0.3813;
static const CGFloat kVFHUDGearSize = 32.0;
static const CGFloat kVFHUDGearRightInset = 10.0;
static CGFloat gVFCapsuleCardScale = kVFCapsuleSideCardScale;
static void VFCapsuleCancelDeleteSettle(void);
static __weak UIButton *gVFCapsuleSideToggle = nil;
static BOOL gVFCapsuleBottomBarSuspended = NO;
static BOOL VFCapsuleSideMode(void) { return (gVFMode == VF_MODE_CAPSULE && gVFCapsuleDock != 0); }

static void VFCapsuleEnsure(UIView *host);
static void VFCapsuleLayout(UIView *host);
static void VFCapsuleSyncVisibility(UIView *root, NSString *why);
static void VFCapsuleHide(void);
static void VFCapsuleHideForLeaveFade(void);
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
static void VFRecoverAttempt(UIView *hv, uint32_t session, int attempt, NSInteger mode);
static NSInteger VFIndexForMostRecentLayout(void);
static void VFSwitchMode(NSInteger mode);
static void VFBackgroundUpdate(UIView *host, NSString *why);
static BOOL VFBackgroundIsConsistent(UIView *host);
static NSString *VFMemoryString(void);
static void VFCapsuleInvalidateBgCache(void);
static UIImage *VFCapsuleLoadBg(void);
static void VFThemeInvalidateBgRev(void);

static NSInteger cardStyle = 2;
static double cornerRadius = 16.0;       // pre-scale (native card radius)
static double vertSpacingPort = 50.0;
static double horizSpacingPort = 50.0;
static double vertSpacingLand = 50.0;
static double horizSpacingLand = 50.0;

// Weak reference to the switcher's host view (SBFluidSwitcherTouchPassThroughView).
static __weak UIView *gVFHostView = nil;
// 7.1.1 perf P0-2: generation for the single active appear-sync chain; bumped on
// every new appearance/leave so stale delayed checks exit before doing work.
static NSInteger gVFAppearSyncGen = 0;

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
static BOOL gVFVibrationEnabled = YES; // 三种样式统一触感震动开关
static BOOL gVFSoundEnabled = YES;     // 清脆“哒”提示音开关（与震动独立）
static UISwitch *gVFVibrationSwitch = nil;
static UISwitch *gVFSoundSwitch = nil;
static UILabel *gVFToastLabel = nil;
static UILabel *gVFHintLabel = nil;
static BOOL gVFSettingsShown = NO;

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
static NSString *const kVFFlowVersion = @"7.1.9";
static BOOL gVFDiagEnabled = YES;
static BOOL VFDiagActive(void) {
    return gVFDiagEnabled && gEnableLog;
}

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
    VFDiagLogf(@"HUDDUMP why=%@ mode=%ld phase=%s presented=%d dismissed=%d clearing=%d vis=0x%x",
              why ?: @"?", (long)gVFMode, VFStatePhaseName(&gVFVisState), (int)gVFClearPresented, (int)gVFClearDismissed,
              (int)gClearing, visMask);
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
        // 7.0.1: Changed 每帧只在状态确实变化时写属性，避免重复触发 setter/hook。
        if (sv.scrollEnabled) VFClearOwnSetScrollEnabled(sv, NO);
        if (sv.panGestureRecognizer.enabled) sv.panGestureRecognizer.enabled = NO;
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
