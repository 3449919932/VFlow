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

#pragma mark - State

static BOOL gEnabled = YES;
// nativegrid1: follow the proven iOS16 iPadSwitcher-Revived path. Let SpringBoard own
// grid geometry, scrolling, gestures, kill and home/app transitions. VFlow's custom
// interaction engine stays compiled but is gated off for this isolation build.
static BOOL gVFNativeGrid = YES;
// vgrid1: keep nativegrid1 interaction engine bypassed, enable vertical geometry/scroll only.
static BOOL gVFVerticalGrid = YES;
static BOOL gSpoofPadIdiom = NO;
static BOOL gClearing = NO;
static BOOL gVFExiting = NO;

static NSUInteger gVFCachedCount = 0;
#define VF_MODE_GRID 0
#define VF_MODE_TIMELINE 1
#define VF_MODE_CAPSULE 2
static NSInteger gVFMode = VF_MODE_CAPSULE;
static CGFloat gVFNativeScale = 0.42;     // default per-mode scale (set in VFLoadPrefs)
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
static BOOL gVFHUDRevealed = NO;

// Capsule mode: only two cards are shown (selected on the left, next app on the right).
static NSInteger gVFSelectedIndex = 0;
static BOOL gVFCapsuleVisible = NO;
static __weak UIView *gVFCapsuleBg = nil;
static __weak UIView *gVFCapsuleBar = nil;
static __weak UIScrollView *gVFCapsuleBarScroll = nil;
static __weak UILabel *gVFCapsuleHint = nil;
static __weak UILabel *gVFCapsuleArrow = nil;
static __weak UIButton *gVFCapsuleClearButton = nil;
static __weak UILabel *gVFCapsuleMemoryLabel = nil;
static __weak UIView *gVFCapsuleGradient = nil;
static NSString *const kVFCapsuleLogPath = @"/var/mobile/Library/Preferences/com.vflow.tweak.log";

static void VFCapsuleLog(NSString *fmt, ...);
static void VFCapsuleClearLog(void);
static void VFCapsuleCopyLog(void);
static void VFCapsuleEnsure(UIView *host);
static void VFCapsuleLayout(UIView *host);
static void VFCapsuleSyncVisibility(UIView *root, NSString *why);
static void VFCapsuleHide(void);
static void VFCapsuleRebuildBar(UIView *host);
static void VFCapsuleRequestRelayout(UIView *host);
static void VFCapsuleAfterDelete(NSInteger oldIndex);
static void VFSelectIndex(NSInteger idx, BOOL logIt);
static void VFSelectDelta(NSInteger delta);
static BOOL VFCapsulePointInBar(UIView *root, CGPoint p);
static NSString *VFLayoutBundleID(id layout);
static NSArray *VFRecentLayoutsSafe(void);
static NSString *VFFrontmostBundleID(void);
static NSInteger VFSelectedLayoutIndex(void);
static void VFResolveSelectedIndex(void);
static void VFClearAllApps(void);
static void VFStampAppLastUsed(NSString *bid, NSDate *when);
static void VFSavePrefs(void);
static void VFClearSyncVisibility(UIView *root, NSString *why);
static void VFSwitchMode(NSInteger mode);
static void VFCustomBackgroundSync(UIView *host);
static NSString *VFMemoryString(void);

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
static UIView *gVFPanTargetCard = nil;        // vgrid11: card captured by host-level pan
static int gVFPanMode = 0;              // 0=undecided, 1=delete(horizontal), 2=scroll(vertical)
static UIView *gVFPanCard = nil;        // real card container hidden during drag
static CGFloat gVFPanCardAlpha = 1.0;
static UIView *gVFPanOverlay = nil;     // rounded screenshot card being dragged
static CGPoint gVFPanHomeCenter = {0.0, 0.0};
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

static BOOL VFViewIsInCard(UIView *v, UIView *stop);
static BOOL VFAuthSwitcherVisible(UIView *host);
static UIView *VFCardContainerAtPoint(UIView *host, CGPoint p);
static void VFEnsureHostCardPan(UIView *host);
static void VFLockSingleCard(UIView *card);
// vgrid17: single bottom-centre ✕ clear-all button (no gear, no memory text).
// vgrid18: lifecycle-safe hide (the switcher VC's view lifecycle doesn't fire on native
// card->app dismiss, so the ✕ used to stay floating above the opened app).
static NSString *const kVFPrefsPath = @"/var/mobile/Library/Preferences/com.vflow.tweak.plist";
static BOOL gShowMemory = NO;   // 右上角内存文字（默认关）
static BOOL gShowClear = YES;   // 底部 ✕ 清空按钮（默认开）
static BOOL gVFEnableLog = YES; // 诊断日志开关（默认开，可在设置里关闭）
static UIButton *gVFClearButton = nil;
static UILabel *gVFMemoryLabel = nil;
static UIButton *gVFGearButton = nil;
static UIView *gVFSettingsView = nil;
static UISwitch *gVFMemorySwitch = nil;
static UISwitch *gVFClearSwitch = nil;
static UISwitch *gVFCustomBgSwitch = nil;
static UISwitch *gVFLogSwitch = nil;
static BOOL gShowCustomBg = YES;
static UILabel *gVFHintLabel = nil;
static BOOL gVFSettingsShown = NO;
static __weak UIView *gVFClearAnchorWeak = nil;
static BOOL gVFClearDismissed = NO;
// vgrid24: explicit presentation state. Phantom viewDidAppear (SpringBoard re-delivering
// it while an app/home is on screen) is NOT preceded by a switcher gesture / toggle,
// whereas every genuine switcher open is (log: GEST begin -> appear within ~10ms).
static BOOL gVFClearPresented = NO;
static double gVFClearGestureStamp = 0;
static double gVFClearExplicitOpenStamp = 0;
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
static void VFClearAllApps(void);
static void VFStampAppLastUsed(NSString *bid, NSDate *when);
static void VFSavePrefs(void);
static void VFClearSyncVisibility(UIView *root, NSString *why);
static void VFSwitchMode(NSInteger mode);
static void VFCustomBackgroundSync(UIView *host);
static void VFHideHUD(void);
static void VFClearHideForLeave(void);
static void VFLayoutHUD(UIView *host);
static UIView *VFClearAnchorView(UIView *root);
static BOOL VFClearSwitcherOnScreen(UIView *root);
static void VFClearSyncVisibility(UIView *root, NSString *why);
static BOOL VFPointInHUD(UIView *root, CGPoint p);
static void VFSavePrefs(void);
static NSString *VFMemoryString(void);
#pragma mark - Pan scroll freeze / pan state cleanup

static void VFRestorePanScroll(void) {
    if (gVFPanScrolls) {
        NSUInteger n = gVFPanScrolls.count;
        for (NSUInteger i = 0; i < n; i++) {
            UIScrollView *sv = gVFPanScrolls[i];
            BOOL was = [gVFPanScrollWasEnabled[i] boolValue];
            VFClearOwnSetScrollEnabled(sv, was);
            sv.panGestureRecognizer.enabled = YES;
        }
        gVFPanScrolls = nil;
        gVFPanScrollWasEnabled = nil;
        gVFPanScrollStarts = nil;
    }
}

static void VFFreezePanScrolls(void) {
    if (!gVFPanScrolls) return;
    NSUInteger n = gVFPanScrolls.count;
    for (NSUInteger i = 0; i < n; i++) {
        UIScrollView *sv = gVFPanScrolls[i];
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
}
