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
static CGFloat gVFNativeScale = 0.392;    // 147pt cards on a 375pt screen (original proportion)
static CGFloat gVFLastGridOffsetY = 0.0;
static CGFloat gVFSafeTopInset = 0.0;   // 4.54: real top safe area (Dynamic Island ~59pt, SE3 20pt)
static BOOL gVFSafeTopInsetLocked = NO; // 4.55: freeze once per switcher session (no layout jitter)
static BOOL gVFHasGridOffset = NO;

static double gVFLastPanEnd = 0.0;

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
static UIButton *gVFClearButton = nil;
static UILabel *gVFMemoryLabel = nil;
static UIButton *gVFGearButton = nil;
static UIView *gVFSettingsView = nil;
static UISwitch *gVFMemorySwitch = nil;
static UISwitch *gVFClearSwitch = nil;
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

#pragma mark - Screenshot helpers (window capture, card crop, rounded mask)

// Full-window screenshot of the switcher window (real on-screen pixels; works for the
// private snapshot layers where snapshotViewAfterScreenUpdates / per-view drawing fail).
static UIImage *VFCaptureWindowImage(UIWindow *win) {
    if (!win) return nil;
    CGFloat scale = win.screen ? win.screen.scale : [UIScreen mainScreen].scale;
    if (scale < 1.0) scale = 1.0;
    UIImage *img = nil;
    @try {
        UIGraphicsImageRendererFormat *fmt = [UIGraphicsImageRendererFormat defaultFormat];
        fmt.scale = scale;
        fmt.opaque = NO;
        UIGraphicsImageRenderer *ren = [[UIGraphicsImageRenderer alloc] initWithBounds:win.bounds format:fmt];
        img = [ren imageWithActions:^(UIGraphicsImageRendererContext *ctx) {
            [win drawViewHierarchyInRect:win.bounds afterScreenUpdates:NO];
        }];
    } @catch (NSException *e) { img = nil; }
    return img;
}

static UIImageView *VFCropImageView(UIImage *full, CGRect winRect, CGRect containerWinRect, CGFloat scale) {
    if (!full || !full.CGImage) return nil;
    CGRect crop = CGRectMake(winRect.origin.x * scale, winRect.origin.y * scale,
                             winRect.size.width * scale, winRect.size.height * scale);
    CGImageRef cg = CGImageCreateWithImageInRect(full.CGImage, crop);
    if (!cg) return nil;
    UIImage *img = [UIImage imageWithCGImage:cg scale:scale orientation:UIImageOrientationUp];
    CGImageRelease(cg);
    UIImageView *iv = [[UIImageView alloc] initWithImage:img];
    iv.frame = CGRectMake(winRect.origin.x - containerWinRect.origin.x,
                          winRect.origin.y - containerWinRect.origin.y,
                          winRect.size.width, winRect.size.height);
    iv.userInteractionEnabled = NO;
    return iv;
}

// Re-render the cropped screenshot with transparent corners so the dragged card looks
// like a real floating card instead of an opaque rectangle cut out of the wallpaper.
static UIImage *VFRoundCornerImage(UIImage *img, CGFloat radius) {
    if (!img || radius <= 0.3) return img;
    CGSize sz = img.size;
    if (sz.width < 1.0 || sz.height < 1.0) return img;
    UIImage *out = nil;
    @try {
        UIGraphicsImageRendererFormat *fmt = [UIGraphicsImageRendererFormat defaultFormat];
        fmt.scale = img.scale;
        fmt.opaque = NO;
        UIGraphicsImageRenderer *ren = [[UIGraphicsImageRenderer alloc] initWithSize:sz format:fmt];
        out = [ren imageWithActions:^(UIGraphicsImageRendererContext *ctx) {
            UIBezierPath *path = [UIBezierPath bezierPathWithRoundedRect:CGRectMake(0.0, 0.0, sz.width, sz.height)
                                                               cornerRadius:radius];
            [path addClip];
            [img drawInRect:CGRectMake(0.0, 0.0, sz.width, sz.height)];
        }];
    } @catch (NSException *e) { out = nil; }
    return out ?: img;
}

// Visual corner radius of the card on screen, read from the real layer (scaled through
// the container transform), with a sane fallback matching the configured radius.
static CGFloat VFCardVisualCornerRadius(UIView *card, CGRect winRect) {
    CGFloat result = 0.0;
    @try {
        NSMutableArray *stack = [NSMutableArray arrayWithObject:card];
        int visited = 0;
        while (stack.count > 0 && visited < 80) {
            UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
            CGFloat bw = v.bounds.size.width;
            CGFloat cr = v.layer.cornerRadius;
            if (cr > 0.5 && bw > 1.0) {
                CGFloat vis = cr * (winRect.size.width / bw);
                if (vis > result && vis < 30.0) result = vis;
            }
            for (UIView *s in v.subviews) [stack addObject:s];
        }
    } @catch (NSException *e) {}
    if (result <= 0.5) result = cornerRadius * (winRect.size.width / 375.0);
    return result;
}

// The app-icon + name header sits ABOVE its card (header bottom == card top).
static UIView *VFFindHeaderForCard(UIView *card, UIWindow *win) {
    if (!card || !win) return nil;
    CGRect cr = [card convertRect:card.bounds toView:win];
    UIView *best = nil;
    CGFloat bestScore = CGFLOAT_MAX;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:win];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if ([cn containsString:@"ItemContainerHeaderView"]) {
            CGRect r = [v convertRect:v.bounds toView:win];
            if (r.size.width > 4.0 && r.size.height > 2.0) {
                BOOL xOverlap = (r.origin.x < CGRectGetMaxX(cr)) && (CGRectGetMaxX(r) > cr.origin.x);
                CGFloat gap = cr.origin.y - CGRectGetMaxY(r);
                if (xOverlap && gap > -25.0 && gap < 80.0) {
                    CGFloat score = fabs(r.origin.x - cr.origin.x) + fabs(gap);
                    if (score < bestScore) { bestScore = score; best = v; }
                }
            }
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return best;
}

// Outer grid scroll views (FluidSwitcherTouchPassThroughScrollView / AppSwitcherScrollView)
// that are NOT inside a card. There can be several; callers pick the one they need.
static NSArray *VFFindOuterScrolls(UIView *anyView) {
    if (!anyView) return @[];
    UIView *start = anyView.window ?: anyView;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:start];
    NSMutableArray *out = [NSMutableArray array];
    int visited = 0;
    while (stack.count > 0 && visited < 5000) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        if ([v isKindOfClass:[UIScrollView class]] && !VFViewIsInCard(v, start)) {
            NSString *cn = NSStringFromClass([v class]);
            if ([cn containsString:@"FluidSwitcherTouchPassThroughScrollView"] ||
                [cn containsString:@"AppSwitcherScrollView"]) {
                [out addObject:v];
            }
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return out;
}

static UIScrollView *VFFindOuterScroll(UIView *anyView) {
    NSArray *all = VFFindOuterScrolls(anyView);
    UIScrollView *best = nil;
    CGFloat bestH = -1.0;
    for (UIScrollView *sv in all) {
        CGFloat h = sv.contentSize.height + (fabs(sv.contentOffset.y) > 0.5 ? 10000.0 : 0.0);
        if (h > bestH) { bestH = h; best = sv; }
    }
    return best;
}

// Build the dragged card overlay: the card's own pixels, masked to its real rounded
// corners, on a transparent container with a soft shadow. The app-icon/name header is
// NOT part of the overlay (it is hidden while the card is lifted -> see handleCardPan).
static UIView *VFCaptureCardOverlay(UIView *card, UIView **outHeader, CGRect *outWinRect) {
    if (outHeader) *outHeader = nil;
    UIWindow *win = card.window;
    if (!win) return nil;
    CGRect rect = [card convertRect:card.bounds toView:win];
    if (CGRectIsEmpty(rect) || rect.size.width < 4.0 || rect.size.height < 4.0) return nil;

    UIView *header = VFFindHeaderForCard(card, win);
    if (header) {
        CGRect hrect = [header convertRect:header.bounds toView:win];
        if (CGRectIsEmpty(hrect) || hrect.size.width < 4.0 || hrect.size.height < 2.0) header = nil;
    }
    if (outWinRect) *outWinRect = rect;

    CGFloat scale = win.screen ? win.screen.scale : [UIScreen mainScreen].scale;
    if (scale < 1.0) scale = 1.0;
    // vgrid10: rapid consecutive deletes can leave a previous card overlay flying
    // over the window; hide those exit overlays while taking this card's screenshot
    // so they never get baked into the new overlay.
    NSMutableArray *hiddenExits = nil;
    for (UIView *sv in win.subviews) {
        if (objc_getAssociatedObject(sv, "VFlowExitOverlay") && !sv.hidden) {
            if (!hiddenExits) hiddenExits = [NSMutableArray array];
            [hiddenExits addObject:sv];
            sv.hidden = YES;
        }
    }
    UIImage *full = VFCaptureWindowImage(win);
    for (UIView *sv in hiddenExits) sv.hidden = NO;
    if (!full || !full.CGImage) return nil;

    UIImageView *cardView = VFCropImageView(full, rect, rect, scale);
    if (!cardView) return nil;
    CGFloat rad = VFCardVisualCornerRadius(card, rect);
    cardView.image = VFRoundCornerImage(cardView.image, rad);

    UIView *container = [[UIView alloc] initWithFrame:rect];
    container.backgroundColor = [UIColor clearColor];
    container.userInteractionEnabled = NO;
    [container addSubview:cardView];
    if (rad > 0.3) {
        container.layer.shadowColor = [UIColor blackColor].CGColor;
        container.layer.shadowOpacity = 0.32;
        container.layer.shadowRadius = 12.0;
        container.layer.shadowOffset = CGSizeMake(0.0, 6.0);
        container.layer.shadowPath = [UIBezierPath bezierPathWithRoundedRect:container.bounds cornerRadius:rad].CGPath;
    }
    if (outHeader) *outHeader = header;
    return container;
}

static void VFLoadPrefs(void) {
    NSDictionary *d = [NSDictionary dictionaryWithContentsOfFile:kVFPrefsPath];
    if (![d isKindOfClass:[NSDictionary class]]) d = nil;
    gEnabled = YES;   // the dual-column layout is always on
    gShowMemory = d[@"showMemory"] ? [d[@"showMemory"] boolValue] : NO;
    gShowClear = d[@"showClear"] ? [d[@"showClear"] boolValue] : YES;
}

static void VFSavePrefs(void) {
    NSDictionary *d = @{ @"showMemory": @(gShowMemory), @"showClear": @(gShowClear) };
    [d writeToFile:kVFPrefsPath atomically:YES];
}

static NSString *VFMemoryString(void) {
    uint64_t total = 0;
    size_t sz = sizeof(total);
    if (sysctlbyname("hw.memsize", &total, &sz, NULL, 0) != 0 || total == 0) {
        total = [NSProcessInfo processInfo].physicalMemory;
    }
    uint64_t available = 0;
    mach_port_t host = mach_host_self();
    vm_size_t pageSize = 0;
    if (host_page_size(host, &pageSize) == KERN_SUCCESS) {
        vm_statistics64_data_t vmstat;
        mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
        if (host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vmstat, &count) == KERN_SUCCESS) {
            uint64_t pages = (uint64_t)vmstat.free_count + (uint64_t)vmstat.inactive_count +
                             (uint64_t)vmstat.speculative_count + (uint64_t)vmstat.purgeable_count;
            available = pages * (uint64_t)pageSize;
        }
    }
    return [NSString stringWithFormat:@"%.1f G 可用 | %.1f G",
            (double)available / 1073741824.0, (double)total / 1073741824.0];
}

static id VFCoordinator(void) {
    Class cls = NSClassFromString(@"SBMainSwitcherControllerCoordinator");
    if (!cls) return nil;
    return ((id (*)(id, SEL))objc_msgSend)(cls, NSSelectorFromString(@"sharedInstance"));
}

// Authoritative "is the switcher actually presented to the user" signal: SpringBoard's
// own coordinator state (the switcher view/window is cached after a dismiss, so looking
// at subviews alone gives false positives).
static BOOL VFAuthSwitcherVisible(UIView *host) {
    id coord = VFCoordinator();
    BOOL responded = NO;
    BOOL visible = NO;
    if (coord) {
        NSArray *sels = @[@"isAnySwitcherVisible", @"isAppSwitcherVisible", @"isMainSwitcherVisible",
                          @"switcherIsVisible", @"isSwitcherVisible", @"switcherVisible"];
        for (NSString *sn in sels) {
            SEL sel = NSSelectorFromString(sn);
            if ([coord respondsToSelector:sel]) {
                responded = YES;
                BOOL v = ((BOOL (*)(id, SEL))objc_msgSend)(coord, sel);
                if (v) visible = YES;
            }
        }
    }
    BOOL keyWinSwitcher = NO;
    Class uiApp = NSClassFromString(@"UIApplication");
    id app = uiApp ? ((id (*)(id, SEL))objc_msgSend)(uiApp, @selector(sharedApplication)) : nil;
    if (app && [app respondsToSelector:NSSelectorFromString(@"keyWindow")]) {
        UIWindow *kw = ((id (*)(id, SEL))objc_msgSend)(app, @selector(keyWindow));
        if (kw && host && kw == host.window) keyWinSwitcher = YES;
        if (!keyWinSwitcher) {
            NSString *kcn = NSStringFromClass([kw class]);
            NSString *krcn = NSStringFromClass([kw.rootViewController class]);
            keyWinSwitcher = ([kcn containsString:@"Switcher"] || [krcn containsString:@"Switcher"] ||
                              [kcn containsString:@"Fluid"]);
        }
    }
    return responded ? visible : keyWinSwitcher;
}

// True while the switcher is genuinely on screen and can be dismissed by us.
static BOOL VFSwitcherCanExit(void) {
    UIView *host = gVFHostView;
    if (!host) return NO;
    UIWindow *w = host.window;
    if (!w || w.hidden || w.alpha < 0.05) return NO;
    return VFAuthSwitcherVisible(host);
}

#pragma mark - Layout (2-column vertical grid, single source of truth)

typedef struct {
    CGRect bounds;
    NSUInteger count;
    NSUInteger rows;
    CGFloat cardW;
    CGFloat cardH;
    CGFloat cellW;
    CGFloat cellH;
    CGFloat fullW;
    CGFloat fullH;
    CGFloat headerH;
    CGFloat gapX;
    CGFloat gapY;
    CGFloat marginX;
    CGFloat topInset;
    CGFloat bottomInset;
    CGFloat rowPitch;
    CGFloat contentH;
} VFLayout;

static NSUInteger VFRecentAppCount(void) {
    id coord = VFCoordinator();
    if (!coord) return 0;
    SEL sel = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:sel]) return 0;
    NSArray *layouts = ((id (*)(id, SEL))objc_msgSend)(coord, sel);
    return [layouts isKindOfClass:[NSArray class]] ? layouts.count : 0;
}

static void VFCaptureSafeTopInset(UIView *host) {
    if (!host || gVFSafeTopInsetLocked) return;
    CGFloat st = 0.0;
    if (@available(iOS 11.0, *)) {
        st = host.safeAreaInsets.top;
        if (host.window && host.window.safeAreaInsets.top > st) st = host.window.safeAreaInsets.top;
    }
    if (st > 0.5 && st < 120.0) {
        gVFSafeTopInset = st;
        gVFSafeTopInsetLocked = YES;
    }
}

static CGFloat VFCurrentSafeTopInset(void) {
    // 4.55: never consult keyWindow here — it flips between app/switcher windows
    // while scrolling and made topInset jump up and down (visible card wobble).
    return gVFSafeTopInset;
}

static VFLayout VFLayoutMake(NSUInteger count, CGRect b, CGFloat nativeHeader, CGFloat scale) {
    VFLayout L;
    memset(&L, 0, sizeof(L));
    if (b.size.width < 1.0 || b.size.height < 1.0) b = [UIScreen mainScreen].bounds;
    if (b.size.width < 1.0 || b.size.height < 1.0) b = CGRectMake(0, 0, 375, 667);
    L.bounds = b;
    L.count = count;
    L.rows = (count + 1) / 2;
    L.fullW = b.size.width;
    L.fullH = b.size.height;
    if (!(scale > 0.15 && scale < 1.0)) scale = 0.3813;
    L.cellW = L.fullW * scale;
    L.cellH = L.fullH * scale;
    L.cardW = L.cellW;
    L.cardH = L.cellH;
    // 4.0.1 proportions: 2 columns of ~147pt, ~26pt gutter, ~27.5pt outer margins.
    L.marginX = 27.5;
    L.gapX = b.size.width - 2.0 * L.marginX - 2.0 * L.cellW;
    if (L.gapX < 14.0) {
        L.gapX = 14.0;
        L.marginX = (b.size.width - 2.0 * L.cellW - L.gapX) * 0.5;
    }
    L.gapY = 20.0;   // vgrid1: MIUI-style compact vertical row gap
    // 4.54: 74pt was tuned on 20pt status bar (SE3). Dynamic Island devices have
    // ~59pt top safe area; add the difference so the first row clears the island.
    CGFloat st = VFCurrentSafeTopInset();
    CGFloat extraTop = (st > 20.5) ? (st - 20.0) : 0.0;
    L.topInset = 54.0 + extraTop;   // vgrid1: fits 2 rows on 375x667 like nativegrid1
    L.bottomInset = 18.0;
    L.headerH = nativeHeader;
    if (!(L.headerH > 16.0) || L.headerH > 40.0) L.headerH = 26.0;
    L.rowPitch = L.headerH + L.cellH + L.gapY;
    if (L.rows == 0) {
        L.contentH = b.size.height;
    } else {
        L.contentH = L.topInset + (CGFloat)L.rows * L.rowPitch - L.gapY + L.bottomInset;
        if (L.contentH < b.size.height) L.contentH = b.size.height;
    }
    return L;
}

// Visible (already scaled by native transform) card rect used for ranges/hit testing.
static CGRect VFCellFrame(VFLayout L, NSUInteger index, CGFloat scrollY) {
    NSUInteger col = index % 2ULL;
    NSUInteger row = index / 2ULL;
    CGFloat x = L.bounds.origin.x + L.marginX + (CGFloat)col * (L.cellW + L.gapX);
    CGFloat y = L.bounds.origin.y + L.topInset + (CGFloat)row * L.rowPitch + L.headerH - scrollY;
    return CGRectMake(x, y, L.cellW, L.cellH);
}

// Modifier frame stays at native full-screen card size: SBFluidSwitcherItemContainer
// applies scaleForIndex: as a transform around the frame center, so position the
// full-size frame with its center on the grid cell center.
static CGRect VFCardFrame(VFLayout L, NSUInteger index, CGFloat scrollY) {
    CGRect cell = VFCellFrame(L, index, scrollY);
    CGFloat cx = CGRectGetMidX(cell);
    CGFloat cy = CGRectGetMidY(cell);
    return CGRectMake(cx - L.fullW * 0.5, cy - L.fullH * 0.5, L.fullW, L.fullH);
}

#pragma mark - Card hit-testing / open / kill helpers

static BOOL VFIsCardContainerClass(NSString *cn) {
    if (!cn) return NO;
    if ([cn containsString:@"Header"] || [cn containsString:@"Icon"]) return NO;
    return [cn containsString:@"SnapshotItemContainer"] || [cn containsString:@"FluidSwitcherItemContainer"] ||
           [cn containsString:@"ItemContainer"];
}

// YES if v is a card container or is a descendant of one (within stop).
static BOOL VFViewIsInCard(UIView *v, UIView *stop) {
    UIView *a = v; int hops = 0;
    while (a && hops < 16) {
        if (VFIsCardContainerClass(NSStringFromClass([a class]))) return YES;
        if (a == stop) break;
        a = a.superview; hops++;
    }
    return NO;
}

// Climb to the switcher host view from any view a gesture may be attached to.
static UIView *VFHostForGestureView(UIView *v) {
    UIView *a = v; int hops = 0;
    while (a && hops < 16) {
        if ([NSStringFromClass([a class]) containsString:@"SBFluidSwitcherTouchPassThroughView"]) return a;
        a = a.superview; hops++;
    }
    return v.window ?: v;
}

// Offset of the outer grid scroll view: prefer the authoritative offset captured in the
// modifier's layout pass, fall back to the scroll view with the tallest content.
static CGFloat VFOuterScrollOffsetY(UIView *host) {
    if (gVFHasGridOffset) return gVFLastGridOffsetY;
    UIScrollView *sv = VFFindOuterScroll(host);
    return sv ? sv.contentOffset.y : 0.0;
}

// Maps a card container view to its grid index (nearest cell center).
static NSInteger VFCardIndexForView(UIView *card, UIView *host) {
    if (!card || !host) return -1;
    NSUInteger count = VFRecentAppCount();
    if (count == 0) count = gVFCachedCount;
    if (count == 0) return -1;
    CGFloat oy = VFOuterScrollOffsetY(host);
    VFLayout L = VFLayoutMake(count, host.bounds, 26.0, gVFNativeScale);
    CGRect cr = [card convertRect:card.bounds toView:host];
    CGPoint q = CGPointMake(CGRectGetMidX(cr), CGRectGetMidY(cr));
    NSInteger best = -1;
    CGFloat bestD = CGFLOAT_MAX;
    for (NSUInteger i = 0; i < count; i++) {
        CGRect cell = VFCellFrame(L, i, oy);
        CGFloat d = hypot(q.x - CGRectGetMidX(cell), q.y - CGRectGetMidY(cell));
        if (d < bestD) { bestD = d; best = (NSInteger)i; }
    }
    if (bestD > 200.0) return -1;
    return best;
}

// Strict card-at-point lookup: the point must be inside a real visible card container.
// Blank space (including the gaps between cards and the header band above a card)
// returns -1 -> blank tap -> return to Home.
static UIView *VFCardContainerAtPoint(UIView *host, CGPoint p) {
    if (!host) return nil;
    UIView *hitCard = nil;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn) && !v.hidden && v.alpha > 0.05) {
            CGRect r = [v convertRect:v.bounds toView:host];
            if (r.size.width > 6.0 && r.size.height > 6.0 &&
                CGRectContainsPoint(CGRectInset(r, -1.0, -1.0), p)) {
                hitCard = v;
                break;
            }
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return hitCard;
}


// Opens the app for the given card index through the coordinator's switcher->app
// selector. Our coordinator hook intercepts it and runs the unified exit engine.
static void VFOpenCardAtIndex(NSInteger idx) {
    if (idx < 0) return;
    id coord = VFCoordinator();
    if (!coord) return;
    SEL rsel = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:rsel]) return;
    NSArray *layouts = ((id (*)(id, SEL))objc_msgSend)(coord, rsel);
    if (![layouts isKindOfClass:[NSArray class]] || (NSUInteger)idx >= layouts.count) {
        
        return;
    }
    id layout = layouts[(NSUInteger)idx];
    SEL ds = NSSelectorFromString(@"_dismissSwitcherNoninteractivelyToAppLayout:dismissFloatingSwitcher:animated:");
    if (![coord respondsToSelector:ds]) {
        
        return;
    }
    
    // vgrid18: leaving the switcher into an app — the ✕ must go with the switcher.
    VFClearHideForLeave();
    @try {
        ((void (*)(id, SEL, id, BOOL, BOOL))objc_msgSend)(coord, ds, layout, NO, YES);
    } @catch (NSException *e) {
        
    }
}

// ---- 4.15.0: contextual dismiss (opened from an app -> zoom its card to the app;
//      opened from Home -> shrink/fade away like app->home) ------------------------

// Bundle id of the app currently sitting behind the switcher, or nil when the
// switcher was opened from the Home screen / SpringBoard itself.

static NSString *VFDisplayItemBundleID(id it) {
    if (!it) return nil;
    for (NSString *key in @[@"bundleIdentifier", @"_bundleIdentifier"]) {
        SEL sel = NSSelectorFromString(key);
        @try {
            if ([it respondsToSelector:sel]) {
                id v = ((id (*)(id, SEL))objc_msgSend)(it, sel);
                if ([v isKindOfClass:[NSString class]] && [v length]) return v;
            }
        } @catch (NSException *e) {}
    }
    @try { id v = [it valueForKey:@"bundleIdentifier"]; if ([v isKindOfClass:[NSString class]] && [v length]) return v; } @catch (NSException *e) {}
    return nil;
}

static NSString *VFLayoutBundleID(id layout) {
    if (!layout) return nil;
    NSString *bid = VFDisplayItemBundleID(layout);
    if (bid) return bid;
    NSArray *items = nil;
    @try {
        SEL as = NSSelectorFromString(@"allItems");
        if ([layout respondsToSelector:as]) {
            id a = ((id (*)(id, SEL))objc_msgSend)(layout, as);
            if ([a isKindOfClass:[NSArray class]]) items = a;
        }
    } @catch (NSException *e) {}
    if (!items) {
        @try {
            SEL cs = NSSelectorFromString(@"centerItem");
            if ([layout respondsToSelector:cs]) {
                id c = ((id (*)(id, SEL))objc_msgSend)(layout, cs);
                if (c) items = @[c];
            }
        } @catch (NSException *e) {}
    }
    for (id it in items) {
        NSString *b = VFDisplayItemBundleID(it);
        if (b) return b;
    }
    return nil;
}

// Index of the current (frontmost) app's card in recentAppLayouts, or -1 when
// the switcher is over Home (or the app cannot be matched).

// Display item / layout deletion helpers. We capture the display item at swipe
// commit time so a delayed deletion (after the slide-out animation) never deletes
// the wrong card if SpringBoard shifts indices in between.
static id VFCardDisplayItemAtIndex(NSInteger idx) {
    if (idx < 0) return nil;
    id coord = VFCoordinator();
    if (!coord) return nil;
    SEL rsel = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:rsel]) return nil;
    NSArray *layouts = ((id (*)(id, SEL))objc_msgSend)(coord, rsel);
    if (![layouts isKindOfClass:[NSArray class]] || (NSUInteger)idx >= layouts.count) return nil;
    id layout = layouts[(NSUInteger)idx];
    id item = nil;
    SEL cSel = NSSelectorFromString(@"centerItem");
    if ([layout respondsToSelector:cSel]) item = ((id (*)(id, SEL))objc_msgSend)(layout, cSel);
    if (!item) {
        SEL aSel = NSSelectorFromString(@"allItems");
        if ([layout respondsToSelector:aSel]) {
            NSArray *all = ((id (*)(id, SEL))objc_msgSend)(layout, aSel);
            if ([all isKindOfClass:[NSArray class]] && all.count > 0) item = all.firstObject;
        }
    }
    return item;
}

static BOOL VFKillCardItem(id item) {
    if (!item) return NO;
    id coord = VFCoordinator();
    if (!coord) return NO;
    SEL delSel = NSSelectorFromString(@"deleteAppLayoutForDisplayItem:");
    if (![coord respondsToSelector:delSel]) return NO;
    BOOL did = YES;
    @try { ((void (*)(id, SEL, id))objc_msgSend)(coord, delSel, item); }
    @catch (NSException *e) { did = NO; }
    NSUInteger remain = VFRecentAppCount();
    gVFCachedCount = remain > 0 ? remain : 1;
    return did;
}

#pragma mark - Unified exit engine
//
//  VFlow 4.15.0 — native card->app zoom + fast transaction settle (fix quick re-open bounce-back)
//
//  SpringBoard's own animated switcher transitions sample the layout modifier's card
//  frames (wrong for our 2-column grid -> stranded cards / flash), so VFlow always
//  tears the switcher down synchronously with the NON-animated native dismiss and plays
//  the visible transition itself on a screenshot overlay (zero residue on SpringBoard's
//  own views -> no grey screen, no leftover, next open is pristine).
//
//  4.3 transitions (smooth iOS-style easing, no spring / no overshoot):
//
//    Card tap -> App   continuous zoom from the tapped card:
//        the tapped card is cropped out of the snapshot and moves + scales directly
//        to the screen centre in one ease-in-out animation. Its corner radius stays
//        untouched; there is no independent rounded-to-square animation. The rest of
//        the switcher fades away and the enlarged card dissolves into the live app.
//
//    Blank tap / Home / clear-all -> Home   smooth retreat:
//        the whole frozen frame eases to 90% and fades in ONE animation, revealing
//        the Home Screen behind. No spring, no rebound, no velocity kick.
//
//  Triggers:
//    Main  = dismissMainSwitcherNoninteractivelyAnimated:
//    ToApp = _dismissSwitcherNoninteractivelyToAppLayout:dismissFloatingSwitcher:animated:
//            (our own card tap -> zoom style; any other call such as the Home button
//             -> retreat style)
//    All   = dismissAllSwitchersNoninteractivelyAnimated:
//



#pragma mark - Tap / swipe gesture proxy

@interface VFTapProxy : NSObject <UIGestureRecognizerDelegate>
+ (instancetype)shared;
- (void)handleCardPan:(UIPanGestureRecognizer *)pan;
- (void)handleCardTap:(UITapGestureRecognizer *)tap;
- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer *)gestureRecognizer;
@end

@implementation VFTapProxy

+ (instancetype)shared {
    static VFTapProxy *inst = nil;
    if (!inst) inst = [[VFTapProxy alloc] init];
    return inst;
}

- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer *)gestureRecognizer {
    if (!objc_getAssociatedObject(gestureRecognizer, "VFlowOwned")) return YES;
    if (![gestureRecognizer isKindOfClass:[UIPanGestureRecognizer class]]) return YES;
    if (!gEnabled || gClearing || gVFExiting) return NO;
    if (gVFNativeGrid && gVFVerticalGrid) {
        UIPanGestureRecognizer *pan = (UIPanGestureRecognizer *)gestureRecognizer;
        UIView *pv = pan.view;
        if (!pv) return NO;
        CGPoint t = [pan translationInView:pv];
        CGPoint vel = [pan velocityInView:pv];
        // vgrid9: card pan is horizontal delete only (left/right). Require a real
        // horizontal drag so taps stay taps. Tap input itself is handled by our own
        // single-tap recognizer on each card container (below), not by this pan.
        BOOL horizontal = (fabs(t.x) >= 6.0 && fabs(t.x) > fabs(t.y) * 0.75) ||
                          (fabs(vel.x) >= 140.0 && fabs(vel.x) > fabs(vel.y) * 1.15);
        if (!horizontal) return NO;
        if (objc_getAssociatedObject(gestureRecognizer, "VFlowHostPan")) {
            UIView *host = gVFHostView ?: pv;
            CGPoint p = [pan locationInView:host];
            if (VFPointInHUD(host, p)) return NO;
            if (!VFCardContainerAtPoint(host, p)) return NO;
        }
    }
    return YES;
}

- (void)handleCardTap:(UITapGestureRecognizer *)tap {
    UIView *v = tap.view;
    if (!v || !gEnabled || gClearing || gVFExiting) return;
    double nowTap = CFAbsoluteTimeGetCurrent();
    // Only suppress when a real horizontal drag locked (mode 1) or just finished.
    // A pan that began from micro-jitter but never locked (mode 0) must not block
    // the single tap recognizer.
    if (gVFPanMode == 1 || (nowTap - gVFLastPanEnd) < 0.25) {
                return;
    }
    if (!VFSwitcherCanExit() || !VFAuthSwitcherVisible(v)) return;
    UIView *host = VFHostForGestureView(v);
    NSInteger idx = VFCardIndexForView(v, host);
        if (idx >= 0) VFOpenCardAtIndex(idx);
}


- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gestureRecognizer
shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer *)otherGestureRecognizer {
    // vgrid11: restore vgrid4 behavior (return YES). Tightening this to VFlowOwned-only
    // in vgrid10 blocked the grid's outer UIScrollView pan, freezing vertical scrolling.
    return YES;
}


- (void)handleCardPan:(UIPanGestureRecognizer *)pan {
    UIView *gestureView = pan.view;
    if (!gestureView || gClearing) return;
    UIGestureRecognizerState st = pan.state;
    BOOL hostPan = (objc_getAssociatedObject(pan, "VFlowHostPan") != nil);
    UIView *v = hostPan ? gVFPanTargetCard : gestureView;
    if (st == UIGestureRecognizerStateBegan) {
        if (hostPan) {
            UIView *host = gVFHostView ?: gestureView;
            CGPoint p = [pan locationInView:host];
            v = VFCardContainerAtPoint(host, p);
            gVFPanTargetCard = v;
        } else {
            gVFPanTargetCard = gestureView;
        }
        if (!v || !VFAuthSwitcherVisible(v)) { gVFPanTargetCard = nil; VFCancelPanOverlay(); return; }
    }
    if (!v) { VFCancelPanOverlay(); return; }
    if (gVFExiting || !VFAuthSwitcherVisible(v)) { gVFPanTargetCard = nil; VFCancelPanOverlay(); return; }

    UIWindow *win = v.window;
    CGPoint t = [pan translationInView:win ?: gestureView];
    CGFloat dx = t.x;
    CGFloat dy = t.y;

    if (st == UIGestureRecognizerStateBegan) {
                VFLockSingleCard(v);
        VFCancelPanOverlay();               // also finishes a pending snap-back overlay
        gVFPanTargetCard = v;               // VFCancelPanOverlay cleared it; re-anchor this drag
        gVFPanActive = YES;                 // suppress the tap that follows a swipe
        NSArray *cands = VFFindOuterScrolls(v);
        gVFPanScrolls = [NSMutableArray array];
        gVFPanScrollWasEnabled = [NSMutableArray array];
        gVFPanScrollStarts = [NSMutableArray array];
        for (UIScrollView *sv in cands) {
            [gVFPanScrolls addObject:sv];
            [gVFPanScrollWasEnabled addObject:@(sv.scrollEnabled)];
            [gVFPanScrollStarts addObject:[NSValue valueWithCGPoint:sv.contentOffset]];
        }
        VFFreezePanScrolls();
        return;
    }

    if (st == UIGestureRecognizerStateChanged) {
        if (gVFPanMode == 0) {
            // [minus-scroll] vertical scrolling removed: pan is horizontal swipe-to-delete only.
            // vgrid7: left or right horizontal drag.
            CGFloat ax = fabs(dx), ay = fabs(dy);
            if (ax >= 18.0 && ay < ax * 0.90) {
                gVFPanMode = 1;               // clearly horizontal delete gesture
                NSInteger idx = -1;
                UIView *host = VFHostForGestureView(v);
                NSString *vcn = NSStringFromClass([v class]);
                if ([vcn containsString:@"ItemContainer"] && ![vcn containsString:@"Header"] && ![vcn containsString:@"Icon"]) {
                    idx = VFCardIndexForView(v, host);
                }
                // Horizontal drag: freeze EVERY outer grid scroll and restore the
                // gesture-start offset (the deck must not move up/down while swiping).
                VFFreezePanScrolls();
                gVFPanIdx = idx;
                                if (win) {
                    CGRect wr = CGRectZero;
                    UIView *header = nil;
                    UIView *ov = VFCaptureCardOverlay(v, &header, &wr);
                    if (ov) {
                        gVFPanOverlay = ov;
                        gVFPanHomeCenter = ov.center;
                        gVFPanCard = v;
                        gVFPanCardAlpha = (v.alpha > 0.01) ? v.alpha : 1.0;
                        [win addSubview:ov];
                        v.alpha = 0.0;
                        v.layer.opacity = 0.0f;   // layout passes do not touch opacity
                        if (header) {
                            gVFPanHeader = header;
                            gVFPanHeaderAlpha = (header.alpha > 0.01) ? header.alpha : 1.0;
                            header.alpha = 0.0;
                            header.layer.opacity = 0.0f;
                        }
                    }
                }
                
            } else {
                return;
            }
        }
        if (gVFPanMode != 1) return;
        VFFreezePanScrolls();               // re-assert: offset cannot drift while dragging
        if (gVFPanCard) {
            // Some SpringBoard layout passes reset alpha -> re-assert every frame.
            gVFPanCard.alpha = 0.0;
            gVFPanCard.layer.opacity = 0.0f;
        }
        if (gVFPanHeader) {
            gVFPanHeader.alpha = 0.0;
            gVFPanHeader.layer.opacity = 0.0f;
        }
        if (gVFPanOverlay) {
            CGPoint c = gVFPanHomeCenter;
            gVFPanOverlay.center = CGPointMake(c.x + dx, c.y);
            CGFloat prog = MIN(1.0, fabs(dx) / 160.0);
            CGFloat sc = 1.0 - 0.035 * prog;
            gVFPanOverlay.transform = CGAffineTransformMakeScale(sc, sc);
            gVFPanOverlay.layer.shadowOpacity = 0.32f * (0.55f + 0.45f * (float)prog);
        }
        return;
    }

    if (st == UIGestureRecognizerStateEnded || st == UIGestureRecognizerStateCancelled) {
        int mode = gVFPanMode;
        NSInteger target = gVFPanIdx;
        CGFloat finalDX = dx;

        BOOL commit = NO;
        CGFloat adx = fabs(finalDX);
        BOOL horizontalOverall = (fabs(dy) < adx * 1.0);
        if (mode == 1 && st == UIGestureRecognizerStateEnded && target >= 0 && horizontalOverall && adx > 0.0) {
            commit = (adx >= 72.0);
            if (!commit && adx >= 42.0) {
                CGPoint vel = [pan velocityInView:win ?: gestureView];
                CGFloat vdir = (finalDX < 0.0) ? -vel.x : vel.x;
                commit = (vdir > 450.0 && fabs(vel.x) > fabs(vel.y) * 1.8);
            }
        }

                gVFPanTargetCard = nil;
        gVFPanActive = NO;
        if (mode == 1) gVFLastPanEnd = CFAbsoluteTimeGetCurrent();
        VFRestorePanScroll();                 // unfreeze the grid scroll

        UIView *ov = gVFPanOverlay;
        UIView *card = gVFPanCard;
        UIView *hdr = gVFPanHeader;
        CGFloat cardAlpha = gVFPanCardAlpha;
        CGFloat hdrAlpha = gVFPanHeaderAlpha;
        gVFPanOverlay = nil; gVFPanCard = nil; gVFPanHeader = nil;
        gVFPanHeaderAlpha = 1.0;
        gVFPanIdx = -1; gVFPanMode = 0;

        if (commit) {
            // vgrid10: restore the real card/header and delete its captured display
            // item IMMEDIATELY in this same runloop (so the grid relayouts at once and
            // the next swipe can start without waiting). The captured overlay then
            // flies offscreen independently; its completion only removes itself and
            // never touches recycled card/header views.
            id killItem = VFCardDisplayItemAtIndex(target);
            if (card) {
                card.alpha = (cardAlpha > 0.01) ? cardAlpha : 1.0;
                card.layer.opacity = 1.0f;
            }
            if (hdr) {
                hdr.alpha = (hdrAlpha > 0.01) ? hdrAlpha : 1.0;
                hdr.layer.opacity = 1.0f;
            }
            BOOL ok = VFKillCardItem(killItem);
                        if (ov && win) {
                objc_setAssociatedObject(ov, "VFlowExitOverlay", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                __weak UIView *wov = ov;
                CGFloat screenW = win.bounds.size.width;
                // vgrid13: fly the exit overlay fully off-screen (not just past its
                // centre) and fade it out. The old path left the card half-visible at
                // alpha 0.88 for the 0.16s flight -> faint ghost on rapid deletes.
                CGFloat outX = (finalDX < 0.0)
                    ? (-ov.bounds.size.width - 40.0)
                    : (screenW + ov.bounds.size.width + 40.0);
                CGPoint outC = CGPointMake(outX, gVFPanHomeCenter.y);
                [UIView animateWithDuration:0.16 delay:0.0
                                    options:(UIViewAnimationOptionCurveEaseOut | UIViewAnimationOptionBeginFromCurrentState)
                                 animations:^{
                    wov.center = outC;
                    wov.transform = CGAffineTransformMakeScale(0.94, 0.94);
                    wov.alpha = 0.0;
                } completion:^(BOOL finished) {
                    [wov removeFromSuperview];
                }];
            } else if (ov) {
                [ov removeFromSuperview];
            }
            return;
        }
        if (mode == 1) {
            if (ov) {
                CGPoint home = gVFPanHomeCenter;
                gVFPanReturnOverlay = ov;
                gVFPanReturnCard = card;
                gVFPanReturnAlpha = cardAlpha;
                gVFPanReturnHeader = hdr;
                gVFPanReturnHeaderAlpha = hdrAlpha;
                __weak UIView *wov = ov;
                __weak UIView *wcard = card;
                __weak UIView *whdr = hdr;
                [UIView animateWithDuration:0.22 delay:0.0
                                    options:(UIViewAnimationOptionCurveEaseOut | UIViewAnimationOptionBeginFromCurrentState)
                                 animations:^{
                    wov.center = home;
                    wov.transform = CGAffineTransformIdentity;
                    wov.alpha = 1.0;
                    wov.layer.shadowOpacity = 0.32f;
                } completion:^(BOOL finished) {
                    // Only the return that still owns the globals may finish: a new drag
                    // on the same card may have taken over (otherwise we would unhide the
                    // real card under the new overlay = two cards).
                    if (gVFPanReturnOverlay != wov) return;
                    [wov removeFromSuperview];
                    gVFPanReturnOverlay = nil;
                    if (gVFPanReturnHeader == whdr) {
                        UIView *rh = whdr;
                        gVFPanReturnHeader = nil;
                        gVFPanReturnHeaderAlpha = 1.0;
                        if (rh) {
                            rh.alpha = (hdrAlpha > 0.01) ? hdrAlpha : 1.0;
                            rh.layer.opacity = 1.0f;
                        }
                    }
                    if (gVFPanReturnCard == wcard) {
                        UIView *rc = wcard;
                        gVFPanReturnCard = nil;   // clear marker first so restore passes the guard
                        gVFPanReturnAlpha = 1.0;
                        if (rc) {
                            rc.alpha = (cardAlpha > 0.01) ? cardAlpha : 1.0;
                            rc.layer.opacity = 1.0f;
                        }
                    }
                }];
            } else {
                if (card) {
                    card.alpha = (cardAlpha > 0.01) ? cardAlpha : 1.0;
                    card.layer.opacity = 1.0f;
                }
                if (hdr) {
                    hdr.alpha = (hdrAlpha > 0.01) ? hdrAlpha : 1.0;
                    hdr.layer.opacity = 1.0f;
                }
            }
            
        }
        return;
    }

    if (st == UIGestureRecognizerStateFailed) {
        gVFPanTargetCard = nil;
        VFCancelPanOverlay();
    }
}
@end

#pragma mark - Clear-all button (vgrid17: single ✕, no gear / no memory HUD)

static NSMutableArray *gVFClearPendingItems = nil;
static NSInteger gVFClearPendingIndex = 0;
static __weak id gVFClearPendingCoord = nil;
static NSMutableArray *gVFClearPendingBundleIDs = nil;
static NSInteger gVFClearPendingBundleIndex = 0;
static __weak id gVFClearPendingKiller = nil;
static SEL gVFClearBulkSelector = NULL;
static void VFClearKillNext(void);
static void VFClearBulkNext(void);
static BOOL VFClearSwitcherOnScreen(UIView *root);

static void VFHUDSettingsTapped(void);
static void VFHUDSettingChanged(NSInteger tag, BOOL isOn);

@interface VFClearTarget : NSObject
- (void)clearTapped;
- (void)gearTapped;
- (void)settingChanged:(UISwitch *)sw;
@end

@implementation VFClearTarget
- (void)clearTapped {
    VFClearAllApps();
}
- (void)gearTapped {
    VFHUDSettingsTapped();
}
- (void)settingChanged:(UISwitch *)sw {
    VFHUDSettingChanged(sw.tag, sw.isOn);
}
@end

// vgrid20: borrow QuickAppsKill's host = SBAppSwitcherScrollView.superview, so the ✕
// lives inside the switcher's own view tree and leaves with it (no watchdog needed).
static UIView *VFClearAnchorView(UIView *root) {
    UIView *cap = gVFClearAnchorWeak;
    if (cap) return cap;
    if (!root) return nil;
    UIView *found = nil;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:root];
    NSUInteger guard = 0;
    while (stack.count && guard++ < 1200) {
        UIView *v = stack.lastObject;
        [stack removeLastObject];
        if ([NSStringFromClass([v class]) isEqualToString:@"SBAppSwitcherScrollView"]) {
            found = v;
            break;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    if (found && found.superview) return found.superview;
    return root;
}

// vgrid20: clear all running apps through SpringBoard's own bulk API
// `_deleteAppLayoutsMatchingBundleIdentifier:` (same API QuickAppsKill uses), then
// dismiss the switcher like before. Falls back to per-item deletion if missing.
static void VFClearAllApps(void) {
    if (gClearing) return;
    id coord = VFCoordinator();
    if (!coord) return;
    gClearing = YES;
    gVFClearDismissed = YES;
    VFHideHUD();
    SEL rsel = NSSelectorFromString(@"recentAppLayouts");
    NSArray *layouts = nil;
    if ([coord respondsToSelector:rsel]) {
        id obj = ((id (*)(id, SEL))objc_msgSend)(coord, rsel);
        if ([obj isKindOfClass:[NSArray class]]) layouts = (NSArray *)obj;
    }
    // collect unique bundle identifiers, keeping layout order
    NSMutableArray *bundleIDs = [NSMutableArray array];
    NSMutableArray *items = [NSMutableArray array];
    for (id layout in layouts) {
        SEL isel = NSSelectorFromString(@"allItems");
        if (![layout respondsToSelector:isel]) continue;
        id allObj = ((id (*)(id, SEL))objc_msgSend)(layout, isel);
        if (![allObj isKindOfClass:[NSArray class]]) continue;
        NSArray *arr = (NSArray *)allObj;
        for (id it in arr) {
            if (it && ![items containsObject:it]) [items addObject:it];
        }
        id first = arr.firstObject;
        NSString *bid = nil;
        if (first) {
            SEL bsel = NSSelectorFromString(@"bundleIdentifier");
            if ([first respondsToSelector:bsel]) bid = ((id (*)(id, SEL))objc_msgSend)(first, bsel);
            else bid = VFLayoutBundleID(first);
        }
        if ([bid isKindOfClass:[NSString class]] && bid.length > 0 && ![bundleIDs containsObject:bid])
            [bundleIDs addObject:bid];
    }
    SEL bulkSel = NSSelectorFromString(@"_deleteAppLayoutsMatchingBundleIdentifier:");
    id killer = nil;
    if ([coord respondsToSelector:bulkSel]) {
        killer = coord;
    } else {
        Class vcCls = NSClassFromString(@"SBMainSwitcherViewController");
        id vc = nil;
        if (vcCls && [vcCls respondsToSelector:@selector(sharedInstance)])
            vc = ((id (*)(id, SEL))objc_msgSend)(vcCls, @selector(sharedInstance));
        if (vc && [vc respondsToSelector:bulkSel]) killer = vc;
    }
    if (killer && bundleIDs.count > 0) {
                // vgrid21: stagger one app every 0.05s (keeps the old nice sequential clear
        // animation) then dismiss the switcher with its native animated exit.
        gVFClearPendingKiller = killer;
        gVFClearBulkSelector = bulkSel;
        gVFClearPendingBundleIDs = bundleIDs;
        gVFClearPendingBundleIndex = 0;
        gVFClearPendingCoord = coord;
        VFClearBulkNext();
        return;
    }
    // fallback: legacy per-item delete with small delay
        gVFClearPendingCoord = coord;
    gVFClearPendingItems = items;
    gVFClearPendingIndex = 0;
    VFClearKillNext();
}

static void VFClearBulkNext(void) {
    id coord = gVFClearPendingCoord;
    if (!coord) { gClearing = NO; return; }
    id killer = gVFClearPendingKiller;
    if (!killer || !gVFClearBulkSelector ||
        !gVFClearPendingBundleIDs || gVFClearPendingBundleIndex >= (NSInteger)gVFClearPendingBundleIDs.count) {
        gVFClearPendingBundleIDs = nil;
        gVFClearPendingBundleIndex = 0;
        gVFClearPendingKiller = nil;
        gVFClearPendingCoord = nil;
        SEL ds = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
        if ([coord respondsToSelector:ds]) {
            @try { ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, ds, YES); } @catch (__unused NSException *e) {}
        }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.6 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            gClearing = NO;
        });
        return;
    }
    id bid = gVFClearPendingBundleIDs[(NSUInteger)gVFClearPendingBundleIndex];
    gVFClearPendingBundleIndex += 1;
    @try { ((void (*)(id, SEL, id))objc_msgSend)(killer, gVFClearBulkSelector, bid); } @catch (__unused NSException *e) {}
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.05 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        VFClearBulkNext();
    });
}

static void VFClearKillNext(void) {
    id coord = gVFClearPendingCoord;
    if (!coord) { gClearing = NO; return; }
    if (!gVFClearPendingItems || gVFClearPendingIndex >= (NSInteger)gVFClearPendingItems.count) {
        gVFClearPendingItems = nil;
        gVFClearPendingIndex = 0;
        gVFClearPendingCoord = nil;
        SEL ds = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
        if ([coord respondsToSelector:ds]) {
            @try { ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, ds, YES); } @catch (__unused NSException *e) {}
        }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.6 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            gClearing = NO;
        });
        return;
    }
    id item = gVFClearPendingItems[(NSUInteger)gVFClearPendingIndex];
    gVFClearPendingIndex += 1;
    SEL delSel = NSSelectorFromString(@"deleteAppLayoutForDisplayItem:");
    if ([coord respondsToSelector:delSel]) {
        @try { ((void (*)(id, SEL, id))objc_msgSend)(coord, delSel, item); } @catch (__unused NSException *e) {}
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.05 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        VFClearKillNext();
    });
}

static UIButton *VFEnsureClearButton(UIView *root) {
    UIView *host = VFClearAnchorView(root);
    if (!host) return nil;
    if (gVFClearButton && gVFClearButton.superview == host) {
        [host bringSubviewToFront:gVFClearButton];
        return gVFClearButton;
    }
    if (gVFClearButton) { [gVFClearButton removeFromSuperview]; gVFClearButton = nil; }
    UIButton *btn = [UIButton buttonWithType:UIButtonTypeCustom];
    btn.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.94];
    btn.layer.cornerRadius = 20.0;
    btn.layer.shadowColor = [UIColor blackColor].CGColor;
    btn.layer.shadowOpacity = 0.18;
    btn.layer.shadowRadius = 8.0;
    btn.layer.shadowOffset = CGSizeMake(0.0, 2.0);
    UIImage *xmark = [UIImage systemImageNamed:@"xmark"
                             withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:17.0
                                                                                                       weight:UIImageSymbolWeightSemibold]];
    if (xmark) {
        [btn setImage:xmark forState:UIControlStateNormal];
        btn.tintColor = [UIColor colorWithWhite:0.12 alpha:1.0];
    } else {
        [btn setTitle:@"✕" forState:UIControlStateNormal];
        [btn setTitleColor:[UIColor colorWithWhite:0.12 alpha:1.0] forState:UIControlStateNormal];
        btn.titleLabel.font = [UIFont systemFontOfSize:18.0 weight:UIFontWeightSemibold];
    }
    btn.accessibilityLabel = @"清后台";
    btn.exclusiveTouch = NO;
    static VFClearTarget *target = nil;
    if (!target) target = [[VFClearTarget alloc] init];
    [btn addTarget:target action:@selector(clearTapped) forControlEvents:UIControlEventTouchUpInside];
    gVFClearButton = btn;
    [host addSubview:btn];
    [host bringSubviewToFront:btn];
    return btn;
}

// Build gear + memory label + settings panel once and attach to the same anchor host
// the ✕ uses (SBAppSwitcherScrollView.superview). All positions are computed in root
// (switcher) coordinates and converted into the anchor's coordinates.
static UIView *VFEnsureHUDViews(UIView *root) {
    UIView *host = VFClearAnchorView(root);
    if (!host) return nil;
    static VFClearTarget *target = nil;
    if (!target) target = [[VFClearTarget alloc] init];

    if (!gVFGearButton || gVFGearButton.superview != host) {
        for (UIView *v in @[gVFMemoryLabel ?: [NSNull null], gVFGearButton ?: [NSNull null],
                            gVFSettingsView ?: [NSNull null], gVFClearButton ?: [NSNull null]]) {
            if ([v isKindOfClass:[UIView class]]) [(UIView *)v removeFromSuperview];
        }
        gVFMemoryLabel = nil; gVFGearButton = nil; gVFSettingsView = nil;
        gVFMemorySwitch = nil; gVFClearSwitch = nil; gVFHintLabel = nil;
        gVFSettingsShown = NO;

        UILabel *label = [[UILabel alloc] initWithFrame:CGRectZero];
        label.backgroundColor = [UIColor clearColor];
        label.textColor = [UIColor whiteColor];
        label.font = [UIFont monospacedDigitSystemFontOfSize:15.0 weight:UIFontWeightSemibold];
        label.textAlignment = NSTextAlignmentRight;
        label.adjustsFontSizeToFitWidth = YES;
        label.minimumScaleFactor = 0.8;
        label.userInteractionEnabled = NO;
        label.layer.shadowColor = [UIColor blackColor].CGColor;
        label.layer.shadowOpacity = 0.7;
        label.layer.shadowRadius = 3.0;
        label.layer.shadowOffset = CGSizeMake(0.0, 1.0);
        label.text = VFMemoryString();
        label.hidden = YES;
        objc_setAssociatedObject(label, "VFlowHUD", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        gVFMemoryLabel = label;

        UIButton *gear = [UIButton buttonWithType:UIButtonTypeCustom];
        gear.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.16];
        gear.layer.cornerRadius = 15.0;
        UIImage *gimg = [UIImage systemImageNamed:@"gearshape.fill"
                                  withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:15.0
                                                                                                            weight:UIImageSymbolWeightMedium]];
        if (gimg) {
            [gear setImage:gimg forState:UIControlStateNormal];
            gear.tintColor = [UIColor whiteColor];
        } else {
            [gear setTitle:@"⚙" forState:UIControlStateNormal];
            [gear setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
        }
        gear.accessibilityLabel = @"VFlow 设置";
        [gear addTarget:target action:@selector(gearTapped) forControlEvents:UIControlEventTouchUpInside];
        gear.hidden = YES;
        objc_setAssociatedObject(gear, "VFlowHUD", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        gVFGearButton = gear;

        UIView *sv = [[UIView alloc] initWithFrame:CGRectZero];
        sv.backgroundColor = [UIColor colorWithWhite:0.08 alpha:0.92];
        sv.layer.cornerRadius = 14.0;
        sv.layer.masksToBounds = YES;
        sv.hidden = YES;
        objc_setAssociatedObject(sv, "VFlowHUD", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        gVFSettingsView = sv;

        NSArray *titles = @[@"显示右上角内存文字", @"显示底部 ✕ 清空按钮"];
        for (int i = 0; i < 2; i++) {
            UILabel *l = [[UILabel alloc] initWithFrame:CGRectZero];
            l.text = titles[i];
            l.textColor = [UIColor whiteColor];
            l.font = [UIFont systemFontOfSize:14.0 weight:UIFontWeightMedium];
            l.tag = 201 + i;
            [sv addSubview:l];
            UISwitch *sw = [[UISwitch alloc] initWithFrame:CGRectZero];
            sw.tag = 101 + i;
            sw.onTintColor = [UIColor systemGreenColor];
            [sw addTarget:target action:@selector(settingChanged:) forControlEvents:UIControlEventValueChanged];
            [sv addSubview:sw];
            if (i == 0) gVFMemorySwitch = sw;
            else gVFClearSwitch = sw;
        }

        UILabel *hint = [[UILabel alloc] initWithFrame:CGRectZero];
        hint.text = @"改完立即生效 · 点齿轮关闭";
        hint.textColor = [UIColor colorWithWhite:0.7 alpha:1.0];
        hint.font = [UIFont systemFontOfSize:11.0];
        hint.numberOfLines = 2;
        hint.textAlignment = NSTextAlignmentCenter;
        [sv addSubview:hint];
        gVFHintLabel = hint;

        for (UIView *v in @[label, gear, sv]) [host addSubview:v];
    }
    return host;
}

static void VFLayoutHUD(UIView *host) {
    if (!host || !host.window) return;
    UIView *sv = VFClearAnchorView(host);
    if (!sv) return;
    CGFloat W = host.bounds.size.width;
    CGFloat H = host.bounds.size.height;
    if (W < 1.0 || H < 1.0) return;

    CGFloat safeTop = gVFSafeTopInset;
    if (safeTop < 1.0) {
        if (@available(iOS 11.0, *)) {
            safeTop = host.safeAreaInsets.top;
            if (safeTop < 1.0 && host.window) safeTop = host.window.safeAreaInsets.top;
        }
    }
    CGFloat topY = (safeTop > 20.5) ? (safeTop + 6.0) : 22.0;

    #define VF_SET_ROOT_FRAME(v, rect) do { \
        CGRect _r = [host convertRect:(rect) toView:sv]; \
        UIView *_v = (v); \
        if (!CGRectEqualToRect(_v.frame, _r)) _v.frame = _r; \
    } while (0)

    if (gVFGearButton) {
        CGFloat gearS = 32.0;
        VF_SET_ROOT_FRAME(gVFGearButton, CGRectMake(W - 10.0 - gearS, topY, gearS, gearS));
    }
    if (gVFMemoryLabel) {
        CGFloat labelW = 170.0, labelH = 21.0;
        VF_SET_ROOT_FRAME(gVFMemoryLabel, CGRectMake(W - 12.0 - 32.0 - 6.0 - labelW, topY + 5.0, labelW, labelH));
    }
    if (gVFClearButton) {
        CGFloat d = 40.0;
        VF_SET_ROOT_FRAME(gVFClearButton, CGRectMake((W - d) * 0.5, H - d - 16.0, d, d));
    }
    if (gVFSettingsView) {
        CGFloat swW = MIN(310.0, W - 28.0);
        CGFloat swH = 148.0;
        VF_SET_ROOT_FRAME(gVFSettingsView, CGRectMake((W - swW) * 0.5, topY + 30.0, swW, swH));
        for (int i = 0; i < 2; i++) {
            UIView *l = [gVFSettingsView viewWithTag:201 + i];
            UIView *sw = [gVFSettingsView viewWithTag:101 + i];
            CGFloat rowY = 16.0 + (CGFloat)i * 48.0;
            l.frame = CGRectMake(16.0, rowY, swW - 16.0 - 60.0 - 12.0, 31.0);
            sw.frame = CGRectMake(swW - 16.0 - 51.0, rowY, 51.0, 31.0);
        }
        if (gVFHintLabel) gVFHintLabel.frame = CGRectMake(8.0, 112.0, swW - 16.0, 24.0);
    }
    #undef VF_SET_ROOT_FRAME

    if (gVFMemoryLabel && !gVFMemoryLabel.hidden) [sv bringSubviewToFront:gVFMemoryLabel];
    if (gVFGearButton && !gVFGearButton.hidden) [sv bringSubviewToFront:gVFGearButton];
    if (gVFClearButton && !gVFClearButton.hidden) [sv bringSubviewToFront:gVFClearButton];
    if (gVFSettingsView && !gVFSettingsView.hidden) [sv bringSubviewToFront:gVFSettingsView];
}

static void VFRefreshMemoryLabel(void) {
    if (!gVFMemoryLabel || gVFMemoryLabel.hidden) return;
    NSString *text = VFMemoryString();
    if (![gVFMemoryLabel.text isEqualToString:text]) gVFMemoryLabel.text = text;
}

static void VFHUDSettingsTapped(void) {
    if (!gVFGearButton || gVFGearButton.hidden) return;
    gVFSettingsShown = !gVFSettingsShown;
    if (gVFMemorySwitch) gVFMemorySwitch.on = gShowMemory;
    if (gVFClearSwitch) gVFClearSwitch.on = gShowClear;
    VFClearSyncVisibility(gVFHostView, @"gear");
    VFLayoutHUD(gVFHostView);
}

static void VFHUDSettingChanged(NSInteger tag, BOOL isOn) {
    if (tag == 101) gShowMemory = isOn;
    else if (tag == 102) gShowClear = isOn;
    VFSavePrefs();
        VFClearSyncVisibility(gVFHostView, @"setting");
    VFLayoutHUD(gVFHostView);
}

static void VFHideHUD(void) {
    if (gVFClearButton) { gVFClearButton.hidden = YES; gVFClearButton.enabled = NO; }
    if (gVFMemoryLabel) gVFMemoryLabel.hidden = YES;
    if (gVFGearButton) gVFGearButton.hidden = YES;
    if (gVFSettingsView) gVFSettingsView.hidden = YES;
    gVFSettingsShown = NO;
}

// explicit "we are leaving the switcher" hide (cheap, no polling).
static void VFClearHideForLeave(void) {
    gVFClearDismissed = YES;
    gVFClearPresented = NO;
    VFHideHUD();
}

// Purely visual check: host/window visible + apps present. Event-driven only (no timer).
static BOOL VFClearSwitcherOnScreen(UIView *root) {
    UIView *host = root ?: gVFHostView;
    if (!host) return NO;
    UIWindow *w = host.window;
    if (!w || w.hidden || w.alpha < 0.05) return NO;
    if (host.hidden || host.alpha < 0.05) return NO;
    return VFRecentAppCount() > 0;
}

// Returns YES when p (in root coordinates) falls on any visible VFlow HUD control.
static BOOL VFPointInHUD(UIView *root, CGPoint p) {
    if (!root) return NO;
    for (UIView *v in @[gVFGearButton ?: [NSNull null], gVFMemoryLabel ?: [NSNull null],
                        gVFMemoryLabel ? gVFSettingsView ?: [NSNull null] : [NSNull null],
                        gVFClearButton ?: [NSNull null]]) {
        if (![v isKindOfClass:[UIView class]]) continue;
        UIView *hv = (UIView *)v;
        if (hv.hidden || !hv.window) continue;
        if (![hv isDescendantOfView:root] && hv != root) continue;
        CGRect r = [hv convertRect:hv.bounds toView:root];
        if (CGRectContainsPoint(CGRectInset(r, -3.0, -3.0), p)) return YES;
    }
    return NO;
}

static void VFClearSyncVisibility(UIView *root, NSString *why) {
    UIView *hv = root ?: gVFHostView;
    if (!hv) return;
    BOOL onScreen = VFClearSwitcherOnScreen(hv);
    BOOL baseWant = (gEnabled && gVFNativeGrid && gVFVerticalGrid && !gVFExiting && !gClearing &&
                     !gVFClearDismissed && gVFClearPresented && onScreen);
    if (baseWant) {
        BOOL wasHidden = (!gVFGearButton || gVFGearButton.hidden);
        gVFClearDismissed = NO;
        VFEnsureHUDViews(hv);
        if (gShowClear && VFEnsureClearButton(hv)) { /* ✕ */ }
        if (gVFClearButton) {
            gVFClearButton.hidden = !gShowClear;
            gVFClearButton.enabled = gShowClear;
        }
        if (gVFMemoryLabel) {
            gVFMemoryLabel.hidden = !gShowMemory;
            if (gShowMemory) VFRefreshMemoryLabel();
        }
        if (gVFGearButton) gVFGearButton.hidden = NO;
        if (gVFSettingsView) gVFSettingsView.hidden = !gVFSettingsShown;
        VFLayoutHUD(hv);
    } else {
        BOOL wasVisible = (gVFGearButton && !gVFGearButton.hidden);
        VFHideHUD();
    }
}

#pragma mark - Modifier / scroll-view helpers

@interface SBMixedGridSwitcherModifier : NSObject
- (double)_cardCornerRadiusInSwitcher;
- (unsigned long long)_numberOfFullScreenAppLayouts;
- (unsigned long long)_numberOfFullScreenRows;
- (unsigned long long)_numberOfFullScreenColumns;
- (CGRect)_frameForIndex:(unsigned long long)index applyScrollViewContentOffset:(BOOL)apply;
- (CGRect)scaledFrameForIndex:(unsigned long long)index;
- (CGSize)_scaledCardSizeForIndex:(unsigned long long)index;
- (CGSize)fullScreenCardSize;
- (NSRange)rangeOfVisibleAppLayouts;
- (NSArray *)appLayouts;
- (BOOL)isIndexVisible:(unsigned long long)index;
- (BOOL)isIndexFullyVisible:(unsigned long long)index;
- (NSRange)_visibleAppLayoutRangeForContentOffset:(CGPoint)offset;
- (NSRange)_visibleAppLayoutRangeForContentOffset:(CGPoint)offset lastVisibleIndex:(unsigned long long)last;
- (unsigned long long)_numberOfOffScreenTrailingFullScreenCardsForContentOffset:(CGPoint)offset;
- (CGRect)_frameForIndex:(unsigned long long)index ignoringScrollOffset:(BOOL)ignoringScrollOffset;
- (CGRect)frameForIndex:(unsigned long long)index;
- (CGPoint)contentOffsetForIndex:(unsigned long long)index alignment:(long long)alignment;
- (double)scaleForIndex:(unsigned long long)index;
- (CGPoint)scrollViewContentOffset;
- (CGRect)switcherViewBounds;
- (double)_cardHeaderHeight;
- (unsigned long long)_indexOfLeadingCard;
@end

static NSUInteger VFModifierCount(SBMixedGridSwitcherModifier *m) {
    if ([m respondsToSelector:@selector(_numberOfFullScreenAppLayouts)]) {
        NSUInteger n = (NSUInteger)[m _numberOfFullScreenAppLayouts];
        if (n > 0) { gVFCachedCount = n; return n; }
    }
    return gVFCachedCount;
}

static VFLayout VFLayoutFromModifier(SBMixedGridSwitcherModifier *m) {
    CGRect b = CGRectZero;
    if ([m respondsToSelector:@selector(switcherViewBounds)]) b = [m switcherViewBounds];
    if (b.size.width < 1.0 || b.size.height < 1.0) b = [UIScreen mainScreen].bounds;
    CGFloat hh = 26.0;
    if ([m respondsToSelector:@selector(_cardHeaderHeight)]) {
        CGFloat v = [m _cardHeaderHeight];
        if (v > 16.0 && v < 40.0) hh = v;
    }
    // Do NOT query [m scaleForIndex:] here: SpringBoard's implementation calls
    // _frameForIndex:applyScrollViewContentOffset:, which would recurse forever.
    if (gVFNativeScale <= 0.0) gVFNativeScale = 0.392;
    return VFLayoutMake(VFModifierCount(m), b, hh, gVFNativeScale);
}

// vgrid1: read the live vertical scroll offset from SpringBoard's own scroll view.
static CGFloat VFCurrentOffsetY(SBMixedGridSwitcherModifier *m) {
    if (!gVFVerticalGrid) return 0.0;
    if ([m respondsToSelector:@selector(scrollViewContentOffset)]) {
        CGPoint p = [m scrollViewContentOffset];
        return p.y;
    }
    return 0.0;
}

static NSRange VFVisibleRangeForOffset(SBMixedGridSwitcherModifier *m, CGPoint offset) {
    VFLayout L = VFLayoutFromModifier(m);
    NSUInteger arrCount = L.count;
    SEL appSel = @selector(appLayouts);
    if ([m respondsToSelector:appSel]) {
        id arrobj = ((id (*)(id, SEL))objc_msgSend)(m, appSel);
        if ([arrobj isKindOfClass:[NSArray class]]) {
            NSUInteger c = [(NSArray *)arrobj count];
            if (c < arrCount) arrCount = c;
        }
    }
    if (arrCount == 0 || L.count == 0 || L.rows == 0) return NSMakeRange(0, 0);

    CGFloat viewTop = offset.y;
    CGFloat viewBottom = viewTop + L.bounds.size.height;
    NSInteger first = -1;
    NSInteger last = -1;
    for (NSUInteger r = 0; r < L.rows; r++) {
        CGFloat rTop = L.bounds.origin.y + L.topInset + (CGFloat)r * L.rowPitch;
        CGFloat rBot = rTop + L.headerH + L.cellH;
        if (rBot > viewTop - 2.0 && rTop < viewBottom + 2.0) {
            NSUInteger i0 = r * 2;
            if (i0 >= L.count) break;
            NSUInteger i1 = (i0 + 1 < L.count) ? (i0 + 1) : (L.count - 1);
            if (first < 0) first = (NSInteger)i0;
            last = (NSInteger)i1;
        }
    }
    if (first < 0 || last < first) return NSMakeRange(0, 0);
    if ((NSUInteger)first >= arrCount) return NSMakeRange(0, 0);
    if ((NSUInteger)last >= arrCount) last = (NSInteger)arrCount - 1;
    if (last < first) return NSMakeRange(0, 0);
    return NSMakeRange((NSUInteger)first, (NSUInteger)(last - first + 1));
}

static BOOL VFIsSwitcherScrollView(UIScrollView *sv) {
    if (!sv) return NO;
    if (gVFNativeGrid && !gVFVerticalGrid) return NO;
    if (gVFExiting) return NO;
    if (VFViewIsInCard(sv, nil)) return NO;    // scroll views inside a card snapshot are not the grid
    Class sc = NSClassFromString(@"SBAppSwitcherScrollView");
    if (sc && [sv isKindOfClass:sc]) return YES;
    Class pt = NSClassFromString(@"SBFluidSwitcherTouchPassThroughScrollView");
    if (pt && [sv isKindOfClass:pt]) return YES;
    UIView *v = sv.superview;
    for (int i = 0; i < 5 && v; i++) {
        NSString *cn = NSStringFromClass([v class]);
        if ([cn containsString:@"Switcher"]) return YES;
        v = v.superview;
    }
    return NO;
}

// vgrid1: grid content height = rows * rowPitch + insets.
static CGSize VFGridContentSize(void) {
    CGRect b = [UIScreen mainScreen].bounds;
    NSUInteger count = gVFCachedCount;
    if (count == 0) return b.size;
    VFLayout L = VFLayoutMake(count, b, 26.0, gVFNativeScale);
    return CGSizeMake(L.bounds.size.width, L.contentH);
}


#pragma mark - Layout settings helpers

static double CardScaleTargetForStyle(void) {
    switch (cardStyle) {
        case 0: return 0.30;
        case 1: return 0.34;
        case 2: return 0.35;
        case 3: return 0.42;
        default: return 0.35;
    }
}
static double CardScaleFactorForStyle(void) { return CardScaleTargetForStyle() / 0.30; }
static double SettingsScaledAppExposeValue(double native) {
    if (!gEnabled) return native;
    return native * CardScaleFactorForStyle();
}
static BOOL IsLandscape(void) {
    CGSize size = [UIScreen mainScreen].bounds.size;
    return size.width > size.height;
}
static double SpacingMultiplier(BOOL vertical) {
    double value = 0.0;
    if (IsLandscape()) value = vertical ? vertSpacingLand : horizSpacingLand;
    else value = vertical ? vertSpacingPort : horizSpacingPort;
    if (value <= 0.0) return 1.0;
    return value / 50.0;
}

#pragma mark - Hooks (enable the native iPad-style grid switcher on iPhone)

@interface SBFluidSwitcherViewController : UIViewController
@end

%hook SBAppSwitcherSettings

- (long long)switcherStyle {
    if (gEnabled) return 2; // native iPad grid switcher
    return %orig;
}
- (long long)effectiveSwitcherStyle {
    if (gEnabled) return 2;
    return %orig;
}
- (double)gridSwitcherPageScale {
    return %orig;
}
- (double)appExposeNonFloatingSingleRowScale { return SettingsScaledAppExposeValue(%orig); }
- (double)appExposeNonFloatingDoubleRowScale { return SettingsScaledAppExposeValue(%orig); }
- (double)appExposeFloatingDoubleRowScale { return SettingsScaledAppExposeValue(%orig); }
- (double)gridSwitcherHorizontalInterpageSpacingPortrait {
    double value = %orig; if (gEnabled) value *= SpacingMultiplier(NO); return value;
}
- (double)gridSwitcherVerticalNaturalSpacingPortrait {
    double value = %orig; if (gEnabled) value *= SpacingMultiplier(YES); return value;
}
- (double)gridSwitcherHorizontalInterpageSpacingLandscape {
    double value = %orig; if (gEnabled) value *= SpacingMultiplier(NO); return value;
}
- (double)gridSwitcherVerticalNaturalSpacingLandscape {
    double value = %orig; if (gEnabled) value *= SpacingMultiplier(YES); return value;
}
- (double)spacingBetweenLeadingEdgeAndIcon {
    double value = %orig;
    if (gEnabled) return MIN(value, 8.0);
    return value;
}

%end

%hook UIDevice

- (long long)userInterfaceIdiom {
    if (gEnabled && gSpoofPadIdiom) return 1; // UIUserInterfaceIdiomPad while loading switcher content
    return %orig;
}

%end

// ---- Native grid modifier hooks (vertical continuous grid) ----

// vgrid13: swallow the native grid swipe-up-to-kill. On the iPad mixed grid an
// up-swipe on a card lifts it and closes the app through handleSwipeToKillEvent:.
// VFlow replaces that with left/right swipe-to-delete, so block the event at the
// modifier base class. handleScrollEvent: (the outer vertical scroll) is untouched,
// so the deck still scrolls while cards no longer lift / up-swipe-kill.
%hook SBSwitcherModifier
- (id)handleSwipeToKillEvent:(id)event {
    if (gEnabled && gVFNativeGrid && gVFVerticalGrid && !gVFExiting) {
        return nil;
    }
    return %orig;
}
%end

// The mixed-grid modifier forwards swipe-to-kill to its internal grid modifier
// (SBGridSwitcherModifier), which overrides handleSwipeToKillEvent: and drives the
// card lift / scale while the finger moves up. Block it there too; the outer
// vertical scroll (handleScrollEvent:) stays untouched.
%hook SBGridSwitcherModifier
- (id)handleSwipeToKillEvent:(id)event {
    if (gEnabled && gVFNativeGrid && gVFVerticalGrid && !gVFExiting) {
        return nil;
    }
    return %orig;
}
%end

// vgrid15: SBSwipeToKillSwitcherModifier is the modifier that actually drives the
// card lift/scale while the finger moves up. It overrides handleSwipeToKillEvent:
// (holds _progress/_translation/_isDragging and updates frameForIndex:/scaleForIndex:),
// so the base-class and SBGridSwitcherModifier hooks never saw the real event path.
// Return nil here so the card stays put; the outer vertical scroll is untouched.
%hook SBSwipeToKillSwitcherModifier
- (id)handleSwipeToKillEvent:(id)event {
    if (gEnabled && gVFNativeGrid && gVFVerticalGrid && !gVFExiting) {
        return nil;
    }
    return %orig;
}
%end

%hook SBMixedGridSwitcherModifier

// vgrid13: neuter the native grid swipe-up-to-kill. A huge kill threshold means the
// up-swipe never reaches "kill", and rubberband=NO stops the card from lifting and
// tracking the finger. Left/right swipe-to-delete (VFlow) takes over instead.
- (double)minimumTranslationToKillIndex:(unsigned long long)index {
    if (gEnabled && gVFVerticalGrid) return 1.0e9;
    return %orig;
}

- (BOOL)isIndexRubberbandableForSwipeToKill:(unsigned long long)index {
    if (gEnabled && gVFVerticalGrid) return NO;
    return %orig;
}

- (double)_cardCornerRadiusInSwitcher {
    if (gEnabled) return cornerRadius;
    return %orig;
}

- (double)scaleForIndex:(unsigned long long)index {
    if (gEnabled && gVFVerticalGrid) return gVFNativeScale;
    return %orig(index);
}

- (CGRect)frameForIndex:(unsigned long long)index {
    if (!gEnabled || !gVFVerticalGrid) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return CGRectZero;
    CGFloat oy = VFCurrentOffsetY(self);
    gVFLastGridOffsetY = oy;
    gVFHasGridOffset = YES;
    CGRect f = VFCardFrame(L, (NSUInteger)index, oy);
    
    return f;
}

- (CGRect)scaledFrameForIndex:(unsigned long long)index {
    if (!gEnabled || !gVFVerticalGrid) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return CGRectZero;
    return VFCellFrame(L, (NSUInteger)index, VFCurrentOffsetY(self));
}

- (CGRect)_frameForIndex:(unsigned long long)index applyScrollViewContentOffset:(BOOL)apply {
    if (!gEnabled || !gVFVerticalGrid) return %orig(index, apply);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return CGRectZero;
    CGFloat oy = apply ? VFCurrentOffsetY(self) : 0.0;
    return VFCardFrame(L, (NSUInteger)index, oy);
}

- (NSRange)_visibleAppLayoutRangeForContentOffset:(CGPoint)offset {
    if (!gEnabled || !gVFVerticalGrid) return %orig(offset);
    return VFVisibleRangeForOffset(self, offset);
}

- (NSRange)_visibleAppLayoutRangeForContentOffset:(CGPoint)offset lastVisibleIndex:(unsigned long long)last {
    if (!gEnabled || !gVFVerticalGrid) return %orig(offset, last);
    return VFVisibleRangeForOffset(self, offset);
}

- (NSRange)rangeOfVisibleAppLayouts {
    if (!gEnabled || !gVFVerticalGrid) return %orig;
    return VFVisibleRangeForOffset(self, CGPointMake(0.0, VFCurrentOffsetY(self)));
}

- (BOOL)isIndexVisible:(unsigned long long)index {
    if (!gEnabled || !gVFVerticalGrid) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return NO;
    return CGRectIntersectsRect(VFCellFrame(L, (NSUInteger)index, VFCurrentOffsetY(self)), L.bounds);
}

- (BOOL)isIndexFullyVisible:(unsigned long long)index {
    if (!gEnabled || !gVFVerticalGrid) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return NO;
    return CGRectContainsRect(L.bounds, VFCellFrame(L, (NSUInteger)index, VFCurrentOffsetY(self)));
}

- (unsigned long long)_indexOfLeadingCard {
    if (!gEnabled || !gVFVerticalGrid) return %orig;
    NSRange r = VFVisibleRangeForOffset(self, CGPointMake(0.0, VFCurrentOffsetY(self)));
    if (r.length == 0) return 0;
    return (unsigned long long)r.location;
}

- (unsigned long long)_numberOfOffScreenTrailingFullScreenCardsForContentOffset:(CGPoint)offset {
    if (!gEnabled || !gVFVerticalGrid) return %orig(offset);
    NSUInteger count = VFModifierCount(self);
    NSRange r = VFVisibleRangeForOffset(self, offset);
    if (r.length == 0) return 0;
    NSUInteger end = r.location + r.length;
    return end < count ? (count - end) : 0;
}

- (CGPoint)contentOffsetForIndex:(unsigned long long)index alignment:(long long)alignment {
    if (!gEnabled || !gVFVerticalGrid) return %orig(index, alignment);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count || L.count == 0) return CGPointZero;
    CGRect cell = VFCellFrame(L, (NSUInteger)index, 0.0);
    CGFloat rTop = cell.origin.y;
    CGFloat rBot = CGRectGetMaxY(cell);
    CGFloat safeTop = L.bounds.origin.y + L.topInset;
    CGFloat safeBottom = L.bounds.origin.y + L.bounds.size.height - L.bottomInset;
    CGFloat y;
    if (alignment == 0) y = rTop - safeTop;
    else if (alignment == 2) y = rBot - safeBottom;
    else y = (rTop + rBot) * 0.5 - (safeTop + safeBottom) * 0.5;
    CGFloat maxY = L.contentH - L.bounds.size.height;
    if (maxY < 0.0) maxY = 0.0;
    if (y < 0.0) y = 0.0;
    if (y > maxY) y = maxY;
    return CGPointMake(0.0, y);
}

- (CGSize)_contentSize {
    if (gEnabled && gVFVerticalGrid) {
        VFLayout L = VFLayoutFromModifier(self);
        return CGSizeMake(L.bounds.size.width, L.contentH);
    }
    return %orig;
}

%end

// vgrid1: SpringBoard's grid->Home transition flies cards sideways using a
// horizontal distance calculation (numberOfRows:1). For a vertical grid that
// leaves columns stranded at the end of the transition. Delegate geometry to
// the live vertical grid and move the final frame down offscreen instead.
%hook SBMixedGridToHomeSwitcherModifier

- (CGRect)frameForIndex:(unsigned long long)index {
    if (!gEnabled || !gVFVerticalGrid) return %orig(index);
    id me = (id)self;
    unsigned long long phase = 0;
    SEL phSel = NSSelectorFromString(@"transitionPhase");
    if ([me respondsToSelector:phSel])
        phase = ((unsigned long long (*)(id, SEL))objc_msgSend)(me, phSel);
    long long dir = 0;
    @try { dir = [[me valueForKey:@"direction"] longLongValue]; } @catch (__unused NSException *e) { dir = 0; }

    // vgrid3: dir==1 is SpringBoard's own Home->grid opening transition. Let the
    // original implementation run (it queries our vertical SBMixedGrid child and
    // applies the native home->grid entrance offset). Overriding it returned the
    // final grid frame for both prepare and update phases, so the cards appeared
    // already in place and the Home-button open looked like an instant pop.
    if (dir != 0) {
        CGRect r = %orig(index);
        static double sLastOpenLog = 0.0;
        double now = CFAbsoluteTimeGetCurrent();
        if (now - sLastOpenLog > 0.25) {
            sLastOpenLog = now;
                    }
        return r;
    }

    // dir==0 is grid->Home exit. Keep our vertical fly-down final frame so the
    // horizontal grid distance calculation cannot strand the side columns.
    CGRect base = CGRectZero;
    id gm = nil;
    @try { gm = [me valueForKey:@"mixedGridModifier"]; } @catch (__unused NSException *e) { gm = nil; }
    SEL txSel = NSSelectorFromString(@"performTransactionWithTemporaryChildModifier:usingBlock:");
    if (gm && [me respondsToSelector:txSel]) {
        __block CGRect br = CGRectZero;
        @try {
            ((void (*)(id, SEL, id, dispatch_block_t))objc_msgSend)(me, txSel, gm, ^{
                br = ((CGRect (*)(id, SEL, unsigned long long))objc_msgSend)(gm, @selector(frameForIndex:), index);
            });
            base = br;
        } @catch (__unused NSException *e) { base = CGRectZero; }
    }
    if (base.size.width < 1.0 || base.size.height < 1.0) {
        VFLayout L = VFLayoutFromModifier((SBMixedGridSwitcherModifier *)self);
        if (index < L.count) base = VFCardFrame(L, (NSUInteger)index, 0.0);
    }
    BOOL shift = (phase == 2);
    CGFloat preY = base.origin.y;
    if (shift && base.size.height > 1.0) {
        CGFloat screenH = [UIScreen mainScreen].bounds.size.height;
        if (preY + base.size.height <= 0.0) {
            // Fully above the viewport: keep it above instead of dragging it down
            // through the screen.
            base.origin.y = preY - screenH;
        } else {
            // Scrolled rows can start above the viewport (e.g. y=-420). Adding
            // screenH used to land them at y=247/545, leaving cards visible on the
            // Home screen. Clamp every visible/below card to fully below screen.
            CGFloat target = preY + screenH + 20.0;
            CGFloat minOffscreen = screenH + 24.0;
            base.origin.y = (target < minOffscreen) ? minOffscreen : target;
        }
    }
    static unsigned long long sLastPhase = 999;
    static double sLastLog = 0.0;
    double nowLog = CFAbsoluteTimeGetCurrent();
    if (phase != sLastPhase || nowLog - sLastLog > 0.25) {
        sLastPhase = phase; sLastLog = nowLog;
            }
    return base;
}

%end

static BOOL VFIsSwitcherScroll(UIScrollView *sv) {
    return VFIsSwitcherScrollView(sv);
}

%hook UIScrollView

// [minus-scroll] vertical scrolling removed: keep the grid scroll view locked to one
// screen (no content overflow, no bounce, no paging, offset always zero).

- (void)setContentSize:(CGSize)contentSize {
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) {
        contentSize = VFGridContentSize();
    }
    %orig(contentSize);
}

- (void)setContentOffset:(CGPoint)contentOffset {
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) contentOffset.x = 0.0;
    %orig(contentOffset);
}

- (void)setContentOffset:(CGPoint)contentOffset animated:(BOOL)animated {
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) contentOffset.x = 0.0;
    %orig(contentOffset, animated);
}

- (void)setPagingEnabled:(BOOL)pagingEnabled {
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) pagingEnabled = NO;
    %orig(pagingEnabled);
}

- (void)setAlwaysBounceHorizontal:(BOOL)b {
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) b = NO;
    %orig(b);
}

- (void)setAlwaysBounceVertical:(BOOL)b {
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) b = gVFVerticalGrid ? YES : NO;
    %orig(b);
}

- (void)setScrollEnabled:(BOOL)enabled {
    BOOL sysArg = enabled;
    BOOL isSV = (gEnabled && VFIsSwitcherScroll(self));
    if (isSV && gVFNativeGrid && gVFVerticalGrid && gVFClearOwnScrollWrite == 0) {
        if ((int)sysArg != gVFClearLastSystemScrollEnabled) {
            gVFClearLastSystemScrollEnabled = (int)sysArg;
                        if (sysArg) {
                gVFClearPresented = YES;
                gVFClearDismissed = NO;
                VFClearSyncVisibility(gVFHostView, @"system-scroll YES");
            } else {
                VFClearHideForLeave();
            }
        }
    }
    if (isSV && !gVFExiting) enabled = gVFVerticalGrid ? YES : NO;
    %orig(enabled);
}

- (void)setContentInset:(UIEdgeInsets)inset {
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) inset = UIEdgeInsetsZero;
    %orig(inset);
}

- (void)layoutSubviews {
    %orig;
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) {
        if (self.pagingEnabled) self.pagingEnabled = NO;
        if (gVFVerticalGrid) {
            if (!self.alwaysBounceVertical) self.alwaysBounceVertical = YES;
            if (self.scrollEnabled != YES) VFClearOwnSetScrollEnabled(self, YES);
        } else {
            if (self.alwaysBounceVertical) self.alwaysBounceVertical = NO;
            if (self.scrollEnabled) VFClearOwnSetScrollEnabled(self, NO);
        }
        if (self.alwaysBounceHorizontal) self.alwaysBounceHorizontal = NO;
        if (!UIEdgeInsetsEqualToEdgeInsets(self.contentInset, UIEdgeInsetsZero)) self.contentInset = UIEdgeInsetsZero;
        CGPoint p = self.contentOffset;
        if (gVFVerticalGrid) {
            if (fabs(p.x) > 0.5) { p.x = 0.0; self.contentOffset = p; }
        } else {
            if (fabs(p.x) > 0.5 || fabs(p.y) > 0.5) self.contentOffset = CGPointZero;
        }
        if (gVFCachedCount > 0) {
            CGSize want = VFGridContentSize();
            if (want.width > 1.0 &&
                (fabs(self.contentSize.width - want.width) > 0.5 || fabs(self.contentSize.height - want.height) > 0.5)) {
                self.contentSize = want;
            }
        }
    }
}

%end

// Card containers stay inert to SpringBoard's own gestures (no lift / reorder); the only
// pan they accept is VFlow's horizontal swipe-to-delete. Native tap recognizers inside
// the switcher are disabled as well so our tap recognizer is the single tap authority.
static BOOL VFIsStatusBarView(UIView *v) {
    UIView *a = v; int hops = 0;
    while (a && hops < 12) {
        NSString *cn = NSStringFromClass([a class]);
        if ([cn containsString:@"StatusBar"] || [cn containsString:@"Breadcrumb"] ||
            [cn containsString:@"BackIndicator"]) return YES;
        if (a == gVFHostView) break;
        a = a.superview; hops++;
    }
    return NO;
}


// 4.55: only mark & disable the gestures that actually fight VFlow. SpringBoard's
// status bar tap-to-top / breadcrumb-back gestures live in the same window hierarchy
// on some devices; blanket-disabling every outside-card recognizer (4.53) broke them.
static void VFBlockRecognizer(UIGestureRecognizer *gr) {
    if (!gr) return;
    UIView *gv = gr.view;
    if ([gv isKindOfClass:[UIScrollView class]]) {
        UIScrollView *sv = (UIScrollView *)gv;
        if (gr == sv.panGestureRecognizer && VFIsSwitcherScrollView(sv)) return;
    }
    // vgrid16: always stamp the VFlowBlocked marker, even when the recognizer is
    // currently disabled (a disabled recognizer used to skip the marker, so
    // SpringBoard's later re-enable via _updateKillScrollViewEnabled brought the
    // native swipe-up-to-kill pan straight back).
    objc_setAssociatedObject(gr, "VFlowBlocked", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if (gr.enabled) gr.enabled = NO;
}

// vgrid16: YES while the native vertical grid owns gestures (card vertical drag /
// swipe-to-kill must stay dead; VFlow's horizontal host pan handles delete).
static BOOL VFBlockNativeKillActive(void) {
    return gEnabled && gVFNativeGrid && gVFVerticalGrid && !gVFExiting;
}

// vgrid16: force the item container's internal kill scroll view (the scroll view that
// used to lift a card straight up on a vertical drag) off and stamp its pan recognizer
// VFlowBlocked so SpringBoard cannot re-enable it.
static void VFNeutralizeKillScrollView(id container) {
    if (!container) return;
    static Ivar sKillIvar = NULL;
    static BOOL sKillLooked = NO;
    if (!sKillLooked) {
        sKillLooked = YES;
        Class cls = NSClassFromString(@"SBFluidSwitcherItemContainer");
        if (cls) sKillIvar = class_getInstanceVariable(cls, "_killScrollView");
    }
    if (!sKillIvar) return;
    id sv = object_getIvar(container, sKillIvar);
    if (!sv || ![sv isKindOfClass:[UIScrollView class]]) return;
    UIScrollView *ksv = (UIScrollView *)sv;
    UIGestureRecognizer *pan = ksv.panGestureRecognizer;
    if (pan) objc_setAssociatedObject(pan, "VFlowBlocked", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if (ksv.scrollEnabled) ksv.scrollEnabled = NO;
    if (pan.enabled) pan.enabled = NO;
    static BOOL sKillLogged = NO;
    if (!sKillLogged) {
        sKillLogged = YES;
            }
}


// 4.53: lock a single card container immediately when it enters the window / is reused
// while scrolling. Cards recycled during a fast scroll used to miss the idle full-tree
// pass, keeping SpringBoard's native swipe-up-to-kill gesture alive.
// vgrid11: one host-level horizontal pan instead of per-card pans. Per-card pans
// changed SpringBoard's scroll/lift arbitration (grid scroll froze, single cards
// lifted vertically). A host pan leaves the card hierarchy exactly like vgrid4.
static void VFEnsureHostCardPan(UIView *host) {
    if (!host || !gEnabled || gVFExiting) return;
    if (!(gVFNativeGrid && gVFVerticalGrid)) return;
    if (objc_getAssociatedObject(host, "VFlowHostPanInstalled")) return;
    objc_setAssociatedObject(host, "VFlowHostPanInstalled", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    UIPanGestureRecognizer *pan = [[UIPanGestureRecognizer alloc] initWithTarget:[VFTapProxy shared] action:@selector(handleCardPan:)];
    pan.delegate = [VFTapProxy shared];
    pan.cancelsTouchesInView = NO;
    pan.delaysTouchesBegan = NO;
    pan.delaysTouchesEnded = NO;
    pan.maximumNumberOfTouches = 1;
    objc_setAssociatedObject(pan, "VFlowOwned", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(pan, "VFlowHostPan", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    [host addGestureRecognizer:pan];
    }

static void VFLockSingleCard(UIView *card) {
    BOOL nativeVertical = (gVFNativeGrid && gVFVerticalGrid);
    if (gVFNativeGrid && !nativeVertical) return;
    if (!card || !gEnabled || gVFExiting) return;
    if (!nativeVertical && !objc_getAssociatedObject(card, "VFlowPan")) {
        objc_setAssociatedObject(card, "VFlowPan", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        UIPanGestureRecognizer *pan = [[UIPanGestureRecognizer alloc] initWithTarget:[VFTapProxy shared] action:@selector(handleCardPan:)];
        pan.delegate = [VFTapProxy shared];
        pan.cancelsTouchesInView = NO;
        pan.delaysTouchesBegan = NO;
        pan.delaysTouchesEnded = NO;
        pan.maximumNumberOfTouches = 1;
        objc_setAssociatedObject(pan, "VFlowOwned", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [card addGestureRecognizer:pan];
    }
    // vgrid9: own single-tap recognizer on every card container. Single tap always
    // opens the app; it does not depend on SpringBoard's internal card tap gesture.
    if (nativeVertical && !objc_getAssociatedObject(card, "VFlowCardTap")) {
        objc_setAssociatedObject(card, "VFlowCardTap", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        UITapGestureRecognizer *tap = [[UITapGestureRecognizer alloc] initWithTarget:[VFTapProxy shared] action:@selector(handleCardTap:)];
        tap.numberOfTapsRequired = 1;
        tap.numberOfTouchesRequired = 1;
        tap.delegate = [VFTapProxy shared];
        tap.cancelsTouchesInView = NO;
        tap.delaysTouchesBegan = NO;
        tap.delaysTouchesEnded = NO;
        objc_setAssociatedObject(tap, "VFlowOwned", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [card addGestureRecognizer:tap];
    }
    NSMutableArray *q = [NSMutableArray arrayWithObject:card];
    int visited = 0;
    while (q.count > 0 && visited < 160) {
        UIView *v = q.lastObject; [q removeLastObject]; visited++;
        if (VFIsStatusBarView(v)) continue;
        if ([v isKindOfClass:[UIScrollView class]]) {
            UIScrollView *sv = (UIScrollView *)v;
            if (sv.scrollEnabled) sv.scrollEnabled = NO;
        }
        for (UIGestureRecognizer *gr in v.gestureRecognizers) {
            if (objc_getAssociatedObject(gr, "VFlowOwned")) continue;
            // vgrid9: disable SpringBoard's own card recognizers (including its
            // unreliable tap recognizer); our VFlowOwned tap recognizer above handles
            // single-tap-to-open directly.
            // vgrid16: stamp VFlowBlocked on disabled recognizers too (they were
            // skipped before and SpringBoard re-enabled them later).
            VFBlockRecognizer(gr);
        }
        for (UIView *sub in v.subviews) [q addObject:sub];
    }
    if (nativeVertical) VFNeutralizeKillScrollView(card);
    objc_setAssociatedObject(card, "VFlowCardLocked", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

// vgrid5: lock every currently-present card container in the native vertical grid.
static void VFLockVerticalNativeCards(UIView *root) {
    if (!root || !gEnabled || gVFExiting || !gVFNativeGrid || !gVFVerticalGrid) return;
    NSMutableArray *q = [NSMutableArray arrayWithObject:root];
    int visited = 0;
    while (q.count > 0 && visited < 1400) {
        UIView *v = q.lastObject; [q removeLastObject]; visited++;
        if (VFIsStatusBarView(v)) continue;
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn)) {
            VFLockSingleCard(v);
            continue;
        }
        for (UIView *sub in v.subviews) [q addObject:sub];
    }
}

%hook UIGestureRecognizer
// Keep the recognizers we neutralized from being silently re-enabled mid-scroll.
- (void)setEnabled:(BOOL)enabled {
    UIView *gv = self.view;
    if ([gv isKindOfClass:[UIScrollView class]]) {
        UIScrollView *sv = (UIScrollView *)gv;
        if (self == sv.panGestureRecognizer && VFIsSwitcherScrollView(sv)) { %orig(enabled); return; }
    }
    if (enabled && gEnabled && !gVFExiting &&
        objc_getAssociatedObject(self, "VFlowBlocked")) {
        if (gVFNativeGrid && gVFVerticalGrid) enabled = NO;
    }
    %orig(enabled);
}
%end

// vgrid16: shutdown of SpringBoard's native swipe-up-to-kill. The card container owns a
// private kill scroll view (SBFluidSwitcherTouchPassThroughScrollView) whose pan lifts
// the card straight up. Returning NO from _scrollViewShouldPanGestureTryToBegin: stops
// the lift before it starts; _updateKillScrollViewEnabled / setKillable: keep the kill
// scroll view disabled; the view controller callbacks are swallowed as a final guard.
%hook SBFluidSwitcherItemContainer

- (BOOL)_scrollViewShouldPanGestureTryToBegin:(id)scrollView {
    if (VFBlockNativeKillActive()) return NO;
    return %orig;
}

- (void)_updateKillScrollViewEnabled {
    %orig;
    if (VFBlockNativeKillActive()) VFNeutralizeKillScrollView(self);
}

- (void)setKillable:(BOOL)killable {
    if (VFBlockNativeKillActive()) killable = NO;
    %orig(killable);
}

%end

// SpringBoard re-applies alpha on card containers during its layout passes; intercept
// the assignment while the card / header is hidden by our swipe overlay (otherwise the
// real card would flash under the overlay).
%hook SBReusableSnapshotItemContainer

- (void)didMoveToWindow {
    %orig;
    if (gEnabled && !gVFExiting && ((UIView *)self).window) VFLockSingleCard((UIView *)self);
}

- (void)didMoveToSuperview {
    %orig;
    if (gEnabled && !gVFExiting && ((UIView *)self).superview) VFLockSingleCard((UIView *)self);
}

- (void)layoutSubviews {
    %orig;
    if (gEnabled && !gVFExiting && !objc_getAssociatedObject(self, "VFlowCardLocked")) VFLockSingleCard((UIView *)self);
}

- (void)setAlpha:(CGFloat)alpha {
    if (gEnabled && (self == (id)gVFPanCard || self == (id)gVFPanReturnCard)) {
        %orig(0.0);
        return;
    }
    %orig(alpha);
}

%end

%hook SBFluidSwitcherItemContainerHeaderView

- (void)setAlpha:(CGFloat)alpha {
    if (gEnabled && (self == (id)gVFPanHeader || self == (id)gVFPanReturnHeader)) {
        %orig(0.0);
        return;
    }
    %orig(alpha);
}

%end






// vgrid20: QuickAppsKill-style anchor hook — whenever the switcher's own scroll view
// enters a window, make sure the ✕ sits on its superview (and follows it).
%hook SBAppSwitcherScrollView

- (void)didMoveToWindow {
    %orig;
    if (!gEnabled || !gVFNativeGrid || !gVFVerticalGrid) return;
    UIView *sv = (UIView *)self;
    if (!sv.window) {
        VFHideHUD();
        return;
    }
    gVFClearAnchorWeak = sv.superview;
    UIView *root = gVFHostView;
    if (!root) return;
    if (gVFExiting || gVFClearDismissed || gClearing) return;
    UIView *host = VFClearAnchorView(root);
    if (gVFGearButton && host && gVFGearButton.superview == host) {
        VFLayoutHUD(root);
    }
    VFClearSyncVisibility(root, @"scrollview");
}
%end

// vgrid26: Vaon (GitHub) pattern — SBMainSwitcherViewController's own
// _updateDisplayLayoutElementForLayoutState: fires with switcher layout changes and
// isAnySwitcherVisible there reflects the real presented state; the transition
// request hook fires when entering an app. Event-driven, no timer.
%hook SBMainSwitcherViewController

- (void)_updateDisplayLayoutElementForLayoutState:(id)arg1 {
    %orig;
    if (!gEnabled || !gVFNativeGrid || !gVFVerticalGrid) return;
    BOOL vis = NO;
    id vc = self;
    if ([vc respondsToSelector:NSSelectorFromString(@"isAnySwitcherVisible")])
        vis = ((BOOL (*)(id, SEL))objc_msgSend)(vc, NSSelectorFromString(@"isAnySwitcherVisible"));
    else if ([vc respondsToSelector:NSSelectorFromString(@"isMainSwitcherVisible")])
        vis = ((BOOL (*)(id, SEL))objc_msgSend)(vc, NSSelectorFromString(@"isMainSwitcherVisible"));
    static int lastVis = -1;
    if ((int)vis != lastVis) {
        lastVis = (int)vis;
            }
    if (vis) {
        gVFClearPresented = YES;
        gVFClearDismissed = NO;
        VFClearSyncVisibility(gVFHostView, @"layout-state YES");
    } else {
        VFClearHideForLeave();
    }
}

- (void)_configureRequest:(id)arg1 forSwitcherTransitionRequest:(id)arg2 withEventLabel:(id)arg3 {
    %orig;
    if (gEnabled && gVFNativeGrid && gVFVerticalGrid) {
                VFClearHideForLeave();
    }
}

%end

%hook SBFluidSwitcherViewController

- (BOOL)isDevicePad {
    if (gEnabled) return YES;
    return %orig;
}

// vgrid16: swallow the native swipe-to-kill progress callbacks in the vertical grid so
// a card can never be lifted / faded by SpringBoard's own kill gesture.
- (void)containerWillBeginSwipingToKill:(id)container {
    if (VFBlockNativeKillActive()) return;
    %orig;
}

- (void)containerDidEndSwipingToKill:(id)container {
    if (VFBlockNativeKillActive()) return;
    %orig;
}

- (void)scrollViewKillingProgressUpdated:(double)progress translation:(CGPoint)translation isDragging:(BOOL)dragging decelerationTargetProgress:(double)targetProgress forContainer:(id)container {
    if (VFBlockNativeKillActive()) return;
    %orig(progress, translation, dragging, targetProgress, container);
}

- (void)viewWillAppear:(BOOL)animated {
    if (gEnabled) {
        if (self.view.hidden) self.view.hidden = NO;
        if (!CGAffineTransformIsIdentity(self.view.transform)) self.view.transform = CGAffineTransformIdentity;
        if (gVFHostView) { gVFHostView.hidden = NO; if (!CGAffineTransformIsIdentity(gVFHostView.transform)) gVFHostView.transform = CGAffineTransformIdentity; }
        UIWindow *vw = self.view.window;
        if (vw && !CGAffineTransformIsIdentity(vw.transform)) vw.transform = CGAffineTransformIdentity;
    }
        gVFHostView = self.view;
    VFHideHUD();
    VFEnsureHostCardPan(self.view);
    %orig;
}

- (void)viewDidAppear:(BOOL)animated {
    %orig;
    if (!gEnabled) return;
        gVFHostView = self.view;
    VFCaptureSafeTopInset(self.view);
    NSUInteger rc = VFRecentAppCount();
    if (rc > 0) gVFCachedCount = rc;
        VFEnsureHostCardPan(self.view);
    VFLockVerticalNativeCards(self.view);
    double nowAp = CFAbsoluteTimeGetCurrent();
    BOOL realOpen = ((nowAp - gVFClearGestureStamp) < 0.5 ||
                     (nowAp - gVFClearExplicitOpenStamp) < 1.5);
    if (realOpen) {
        gVFClearPresented = YES;
        gVFClearDismissed = NO;
    }
        VFClearSyncVisibility(self.view, @"appear");
    // coordinator only reports visible after the open gesture settles; a few
    // one-shot checks (no repeating timer) cover that settle window.
    __weak UIView *wcr = self.view;
    NSArray *delays = @[@0.25, @0.6, @1.0];
    for (NSNumber *dn in delays) {
        double dsec = dn.doubleValue;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(dsec * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            UIView *hv = wcr;
            if (!hv || !gEnabled || !gVFNativeGrid || !gVFVerticalGrid) return;
            if (gVFExiting || gClearing) return;
            VFClearSyncVisibility(hv, [NSString stringWithFormat:@"appear+%.2f", dsec]);
        });
    }
    __weak UIView *wv = self.view;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.25 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        UIView *hv = wv;
        if (gEnabled && !gVFExiting && hv) VFLockVerticalNativeCards(hv);
    });
}

- (void)viewDidLayoutSubviews {
    %orig;
    if (!gVFSafeTopInsetLocked) VFCaptureSafeTopInset(self.view);
    if (gVFNativeGrid && gVFVerticalGrid && gVFHostView) {
        VFLayoutHUD(gVFHostView);
        if ((!gVFGearButton || gVFGearButton.hidden) && !gClearing) {
            static double lastLayoutSync = 0;
            double nowL = CFAbsoluteTimeGetCurrent();
            if (nowL - lastLayoutSync > 0.25) {
                lastLayoutSync = nowL;
                VFClearSyncVisibility(gVFHostView, @"layout");
            }
        }
        if (gVFMemoryLabel && !gVFMemoryLabel.hidden) {
            static double lastMemRefresh = 0;
            double nowM = CFAbsoluteTimeGetCurrent();
            if (nowM - lastMemRefresh > 0.8) { lastMemRefresh = nowM; VFRefreshMemoryLabel(); }
        }
    }
}

- (void)viewWillDisappear:(BOOL)animated {
        VFClearHideForLeave();
    %orig;
}

- (void)viewDidDisappear:(BOOL)animated {
    %orig;
        VFClearHideForLeave();
    VFCancelPanOverlay();
}

%end


%hook SBMainSwitcherControllerCoordinator


// 4.55.2: NEVER swallow fluid gesture callbacks — doing so left SpringBoard's
// gesture state half-initialized and crashed to safe mode on swipe-up-to-home.
// Forward only; remember genuine open requests for phantom detection.
- (void)fluidSwitcherGestureManager:(id)mgr didBeginGesture:(id)gesture {
    if (gEnabled && gVFNativeGrid) gVFClearGestureStamp = CFAbsoluteTimeGetCurrent();
    %orig(mgr, gesture);
}
- (void)fluidSwitcherGestureManager:(id)mgr didUpdateGesture:(id)gesture {
    %orig(mgr, gesture);
}
- (void)fluidSwitcherGestureManager:(id)mgr didEndGesture:(id)gesture {
    %orig(mgr, gesture);
    if (gEnabled && gVFNativeGrid && gVFVerticalGrid && !gVFExiting && !gClearing && gVFHostView)
        VFClearSyncVisibility(gVFHostView, @"gest-end");
}

// Every switcher->app / Home-button dismiss funnels through these three selectors.
// Exit itself is left to SpringBoard; we only make sure the ✕ goes with it.
- (BOOL)_dismissSwitcherNoninteractivelyToAppLayout:(id)layout dismissFloatingSwitcher:(BOOL)floating animated:(BOOL)animated {
        VFClearHideForLeave();
    return %orig(layout, floating, animated);
}

- (void)dismissMainSwitcherNoninteractivelyAnimated:(BOOL)animated {
        VFClearHideForLeave();
    %orig(animated);
}

- (void)dismissAllSwitchersNoninteractivelyAnimated:(BOOL)animated {
        VFClearHideForLeave();
    %orig(animated);
}

// 4.45: SE3 Home button toggles the main switcher directly through this method;
// it bypasses dismissMain/dismissAll/dismissToApp completely. Intercept only when the
// switcher is visible and we are closing it from Home.
- (void)toggleMainSwitcherNoninteractivelyWithSource:(long long)source animated:(BOOL)animated windowScene:(id)windowScene {
    id sid = (id)self;
    BOOL vis = NO;
    SEL vs = NSSelectorFromString(@"isMainSwitcherVisible");
    if ([sid respondsToSelector:vs]) vis = ((BOOL (*)(id, SEL))objc_msgSend)(sid, vs);
        if (vis) {
        VFClearHideForLeave();
    } else {
        gVFClearExplicitOpenStamp = CFAbsoluteTimeGetCurrent();
        gVFClearPresented = YES;
        gVFClearDismissed = NO;
    }
    %orig;
}
- (void)_toggleSwitcherTransitionValidatorAnimated:(BOOL)animated windowScene:(id)windowScene {
    %orig;
}
- (void)_loadContentViewControllerIfNecessaryForWindowScene:(id)windowScene {
    if (!gEnabled) {
        %orig(windowScene);
        return;
    }
    VFLoadPrefs();
        gSpoofPadIdiom = YES;
    %orig(windowScene);
    gSpoofPadIdiom = NO;
    
}

%end


%ctor {
    @autoreleasepool {
        VFLoadPrefs();
    }
}

