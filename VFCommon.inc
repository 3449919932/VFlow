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

static void VFCapsuleEnsure(UIView *host);
static void VFCapsuleLayout(UIView *host);
static void VFCapsuleSyncVisibility(UIView *root, NSString *why);
static void VFCapsuleHide(void);
static void VFCapsuleRebuildBar(UIView *host);
static void VFCapsuleRequestRelayout(UIView *host);
static void VFCapsuleAfterDelete(NSInteger oldIndex);
static void VFCapsuleResetCaches(BOOL clearSavedSnapCache);
static void VFSelectIndex(NSInteger idx, BOOL logIt);
static BOOL VFCapsulePointInBar(UIView *root, CGPoint p);
static NSString *VFLayoutBundleID(id layout);
static void VFClearAllApps(void);
static void VFStampAppLastUsed(NSString *bid, NSDate *when);
static void VFSavePrefs(void);
static void VFClearSyncVisibility(UIView *root, NSString *why);
static NSInteger VFIndexForMostRecentLayout(void);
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
static id gVFPanLayoutItem = nil;
static UIView *gVFPanTargetCard = nil;        // vgrid11: card captured by host-level pan
static int gVFPanMode = 0;              // 0=undecided, 1=delete(horizontal), 2=scroll(vertical)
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
static BOOL gEnableLog = YES;
static UILabel *gVFToastLabel = nil;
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
static void VFHideHUD(void);
static void VFClearHideForLeave(void);
static void VFLayoutHUD(UIView *host);
static UIView *VFClearAnchorView(UIView *root);
static BOOL VFClearSwitcherOnScreen(UIView *root);
static BOOL VFPointInHUD(UIView *root, CGPoint p);

#pragma mark - Diagnostic layer (6.2.3 read-only probe)
// 只记录层级、frame、alpha、hidden、transform 和 bundleID；不改视图状态。
static NSString *const kVFFlowVersion = @"6.3.3";
static NSString *const kVFDiagLogPath = @"/var/mobile/Library/Preferences/com.vflow.tweak.log";
static BOOL gVFDiagEnabled = YES;

static BOOL VFDiagActive(void) {
    return gVFDiagEnabled && gEnableLog;
}

static void VFDiagWriteLine(NSString *line) {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSArray *paths = @[
        kVFDiagLogPath,
        @"/var/jb/var/mobile/Library/Preferences/com.vflow.tweak.log"
    ];
    for (NSString *path in paths) {
        if (![fm fileExistsAtPath:path]) {
            NSString *dir = [path stringByDeletingLastPathComponent];
            if ([fm fileExistsAtPath:dir]) {
                [fm createFileAtPath:path contents:nil attributes:nil];
            }
        }
        NSFileHandle *fh = [NSFileHandle fileHandleForWritingAtPath:path];
        if (!fh) continue;
        @try {
            [fh seekToEndOfFile];
            [fh writeData:[line dataUsingEncoding:NSUTF8StringEncoding]];
        } @catch (__unused NSException *e) {}
        [fh closeFile];
    }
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

static id VFDiagIvarObject(id obj, const char *name) {
    if (!obj || !name) return nil;
    Ivar ivar = class_getInstanceVariable(object_getClass(obj), name);
    if (!ivar) return nil;
    const char *type = ivar_getTypeEncoding(ivar);
    if (!type || !(type[0] == '@' || type[0] == '#')) return nil;
    return object_getIvar(obj, ivar);
}

static NSString *VFDiagBidForLayout(id layout) {
    if (!layout) return nil;
    SEL direct = @selector(bundleIdentifier);
    if ([layout respondsToSelector:direct]) {
        id bid = ((id (*)(id, SEL))objc_msgSend)(layout, direct);
        if ([bid isKindOfClass:[NSString class]] && [(NSString *)bid length]) return bid;
    }
    id item = nil;
    SEL center = @selector(centerItem);
    SEL all = @selector(allItems);
    if ([layout respondsToSelector:center]) item = ((id (*)(id, SEL))objc_msgSend)(layout, center);
    if (!item && [layout respondsToSelector:all]) {
        NSArray *items = ((NSArray * (*)(id, SEL))objc_msgSend)(layout, all);
        if ([items isKindOfClass:[NSArray class]] && items.count > 0) item = items.firstObject;
    }
    if (!item) return nil;
    if ([item respondsToSelector:direct]) {
        id bid = ((id (*)(id, SEL))objc_msgSend)(item, direct);
        if ([bid isKindOfClass:[NSString class]] && [(NSString *)bid length]) return bid;
    }
    return nil;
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

static BOOL VFDiagIsCardContainer(NSString *cn) {
    if (!cn || [cn containsString:@"Header"] || [cn containsString:@"Icon"]) return NO;
    return [cn containsString:@"SnapshotItemContainer"] ||
           [cn containsString:@"FluidSwitcherItemContainer"] ||
           [cn containsString:@"ItemContainer"];
}

static void VFDiagDumpIvars(id obj) {
    if (!obj) return;
    const char *known[] = {
        "_iconOverlayView", "_iconAndLabelHeader", "_iconAndLabelFooter",
        "_closeBox", "_blurView", "_shadowView", "_pageView",
        "_killScrollView", "_contentClippingView", "_window", NULL
    };
    Class cls = object_getClass(obj);
    while (cls && cls != [NSObject class]) {
        unsigned int count = 0;
        Ivar *ivars = class_copyIvarList(cls, &count);
        for (unsigned int i = 0; i < count; i++) {
            const char *name = ivar_getName(ivars[i]);
            const char *type = ivar_getTypeEncoding(ivars[i]);
            // 只读取对象/类类型 ivar；标量、BOOL、数值、结构体 ivar 不能当成 id 调用 isKindOfClass。
            if (!type || !(type[0] == '@' || type[0] == '#')) continue;
            id value = nil;
            @try { value = object_getIvar(obj, ivars[i]); } @catch (__unused NSException *e) {}
            if (!value) continue;
            if ([value isKindOfClass:[UIView class]]) {
                VFDiagLog(@"  ivar %@[%s] -> %@", @(name ?: ""), type ?: "?",
                          VFDiagDescribe((UIView *)value, gVFHostView));
            } else {
                NSString *cn = @(object_getClassName(value) ?: "?");
                VFDiagLog(@"  ivar %@[%s] -> %@ (non-view)", @(name ?: ""), type ?: "?", cn);
            }
        }
        if (ivars) free(ivars);
        cls = class_getSuperclass(cls);
    }
    for (unsigned int i = 0; known[i]; i++) {
        Ivar ivar = class_getInstanceVariable(object_getClass(obj), known[i]);
        if (!ivar) continue;
        const char *type = ivar_getTypeEncoding(ivar);
        if (!type || !(type[0] == '@' || type[0] == '#')) continue;
        id value = nil;
        @try { value = object_getIvar(obj, ivar); } @catch (__unused NSException *e) {}
        if (!value) {
            VFDiagLog(@"  ivar %@[%s] = nil", @(known[i]), type ?: "?");
        } else if ([value isKindOfClass:[UIView class]]) {
            VFDiagLog(@"  ivar %@[%s] -> %@", @(known[i]), type ?: "?",
                      VFDiagDescribe((UIView *)value, gVFHostView));
        }
    }
}

static void VFDiagDumpViewTree(UIView *root, UIView *host, NSInteger depth, NSInteger level) {
    if (!root || depth < 0) return;
    VFDiagLog(@"  L%ld %@", (long)level, VFDiagDescribe(root, host));
    if (depth == 0) return;
    for (UIView *sub in root.subviews) {
        VFDiagDumpViewTree(sub, host, depth - 1, level + 1);
    }
}

static void VFDiagDumpContainer(id container, NSString *event) {
    if (!VFDiagActive() || !container) return;
    id layout = VFDiagIvarObject(container, "_appLayout");
    NSString *bid = VFDiagBidForLayout(layout);
    VFDiagLog(@"EVENT %@ container=%@ bid=%@ self=%@", event,
              NSStringFromClass(object_getClass(container)), bid,
              VFDiagDescribe((UIView *)container, gVFHostView));
    VFDiagDumpIvars(container);
    VFDiagDumpViewTree((UIView *)container, gVFHostView, 6, 0);
}

static void VFDiagDumpGlobals(void) {
    NSArray *pairs = @[
        @[@"gVFPanOverlay", gVFPanOverlay ?: [NSNull null]],
        @[@"gVFPanReturnOverlay", gVFPanReturnOverlay ?: [NSNull null]],
        @[@"gVFPanCard", gVFPanCard ?: [NSNull null]],
        @[@"gVFPanReturnCard", gVFPanReturnCard ?: [NSNull null]],
        @[@"gVFPanHeader", gVFPanHeader ?: [NSNull null]],
        @[@"gVFPanReturnHeader", gVFPanReturnHeader ?: [NSNull null]],
    ];
    for (NSArray *pair in pairs) {
        NSString *name = pair[0];
        id value = pair[1];
        if ([value isKindOfClass:[UIView class]]) {
            VFDiagLog(@"GLOBAL %@ -> %@", name, VFDiagDescribe((UIView *)value, gVFHostView));
        } else {
            VFDiagLog(@"GLOBAL %@ = nil", name);
        }
    }
}

static void VFDiagDescribeNamedView(NSString *name, id value, UIView *host) {
    if ([value isKindOfClass:[UIView class]]) {
        VFDiagLog(@"HUDDUMP %@ -> %@", name, VFDiagDescribe((UIView *)value, host));
    } else {
        VFDiagLog(@"HUDDUMP %@ = nil", name);
    }
}

static void VFDiagDumpHUDState(NSString *why) {
    if (!VFDiagActive()) return;
    UIView *host = gVFHostView;
    VFDiagLog(@"HUDDUMP why=%@ mode=%ld presented=%d dismissed=%d exiting=%d clearing=%d",
              why ?: @"?", (long)gVFMode, (int)gVFClearPresented, (int)gVFClearDismissed,
              (int)gVFExiting, (int)gClearing);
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

static void VFDiagDumpWindows(NSString *event) {
    VFDiagLog(@"EVENT %@ windows", event);
    id app = [UIApplication sharedApplication];
    if (!app) return;
    NSArray *windows = [app windows];
    for (UIWindow *win in windows) {
        VFDiagLog(@"WINDOW %@", VFDiagDescribe(win, nil));
        VFDiagDumpViewTree(win, nil, 4, 0);
    }
}

static void VFDiagDumpHost(NSString *event, BOOL full) {
    if (!VFDiagActive()) return;
    VFDiagDumpGlobals();
    if (full) {
        VFDiagDumpWindows(event);
        return;
    }
    UIView *host = gVFHostView;
    if (!host) return;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 1200) {
        UIView *v = stack.lastObject;
        [stack removeLastObject];
        visited++;
        NSString *cn = NSStringFromClass([v class]);
        if (VFDiagIsCardContainer(cn)) {
            VFDiagDumpContainer(v, event);
            continue;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
}

static void VFDiagScheduleDump(NSString *event, NSTimeInterval delay, BOOL full) {
    if (!VFDiagActive()) return;
    dispatch_time_t when = dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay * NSEC_PER_SEC));
    dispatch_after(when, dispatch_get_main_queue(), ^{
        VFDiagDumpHost(event, full);
    });
}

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
    if (orphans.count > 0) VFDiagLog(@"drop-orphan-exit-overlays count=%lu", (unsigned long)orphans.count);
    for (UIView *ov in orphans) {
        [ov.layer removeAllAnimations];
        ov.alpha = 0.0;
        ov.hidden = YES;
        [ov removeFromSuperview];
        objc_setAssociatedObject(ov, "VFlowExitOverlay", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
}
