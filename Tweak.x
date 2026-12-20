//
//  VFlow 4.15.0 — 双排后台 (2-column grid app switcher for iPhone)
//  iOS 16.1 / iPhone SE 3 (375x667) / Dopamine rootHide + Rootless
//
//  Layout: SpringBoard's own iPad-style grid switcher (switcherStyle 2, Pad idiom)
//  with a 2-column vertical continuous grid computed from one layout function.
//
//  4.6.0 — "silky" app-open: no pop, no flash, one continuous hand-off.
//            * 4.5's critically-damped spring settled most of the zoom in the first
//              few frames ("pops big"), then a short 0.16s dissolve revealed the app
//              while it was still launching ("flash, then the app opens").
//            * now the card zoom uses a smooth S-curve (cubic bezier 0.3,0,0.2,1) over
//              0.52s: gradual acceleration, long gentle deceleration, zero overshoot.
//            * the hand-off to the live app is a LONG 0.28s cross-fade that starts at
//              0.44s — after the app underneath has finished rendering — so there is
//              no flash and no second "app opens" stage. One continuous motion.
//            * retreat (blank/Home/clear) uses the same S-curve for a consistent feel.
//
//  4.5.0 — reliable exits + critically-damped (zero-overshoot) iOS-style motion:
//            * 4.4's "let SpringBoard animate natively" approach HANGS with the rewritten
//              grid geometry (native animated transition never completes -> switcher
//              stuck). Restored the proven engine: synchronous NON-animated native
//              teardown under a frozen snapshot, overlay plays the visible motion.
//            * card tap -> app: the cropped card zooms from its grid rect to full screen
//              with a critically damped spring (damping 1.0 = no bounce, no velocity
//              kick, monotonic settle like UIKit's own app-open), corner radius melts
//              to 0 in the SAME animation, then dissolves into the live app.
//            * blank / Home / clear-all: one critically damped scale-to-0.92 + fade.
//            * coordinator fallthrough now forces animated:NO whenever VFlow is on,
//              so even if the overlay engine cannot run the dismiss still completes.
//              The switcher can never get stuck open again.
//
//  4.3.0 — completely bounce-free transitions:
//            * all exit springs removed; every movement uses a single smooth ease-in-out
//              curve with no overshoot and no initial velocity kick.
//            * card tap -> app: one continuous transform zooms and recentres the tapped
//              card to the screen. Its corner radius is NOT animated separately (4.2's
//              frame + corner-to-zero animation looked like a rounded card pausing and
//              then stretching). The enlarged card cross-dissolves into the live app.
//            * blank tap / Home / clear-all: one combined 0.34s scale-to-0.90 + fade,
//              replacing the spring retreat that visibly bounced.
//
//  4.2.0 — iOS-native-feeling exit animations (keeps 4.0.1 proportions + 4.1 white xmark):
//            * card tap -> app: native "zoom from card". The tapped card is cropped
//              from the snapshot and springs from its grid rect to full screen while
//              the rest of the switcher fades, then dissolves into the live app.
//            * blank tap / Home / clear-all -> home: native "retreat". The whole
//              frozen frame springs down to 0.88 around its center while easing out,
//              revealing the Home Screen behind.
//            * layout back to 4.0.1 proportions (scale 0.392 / margins 27.5 / gutter 26 /
//              top 74 / bottom 90 / row gap 30 / cornerRadius 16).
//            * fixed: HUD debug UITextView was being caught by the switcher scroll-view
//              configurator (it lives under the switcher host view).
//
//  4.1.0 — Xiaomi HyperOS "waterfall" recents look (superseded):
//            * larger cards (168.5pt on SE3, ~45% screen width), 13pt outer margins,
//              12pt center gutter -> two big cards almost edge-to-edge
//            * rows flow under the status bar / bottom edge (topInset 56, bottomInset 8,
//              row gap 12) so the next row peeks in at the bottom like a waterfall
//            * softer card corners (visible ~17pt, cornerRadius 38 pre-scale)
//            * clear-all button restyled: white circle + dark xmark, 40pt, floating
//              over the bottom row (Xiaomi style)
//
//  4.0.1 — card-tap -> app exit is a pure 0.20s cross-fade (no zoom on the outgoing
//          frozen frame, which caused a visible jolt right after tapping a card).
//
//  4.0.0 — unified exit engine + natural swipe overlay
//    * Every dismissal (blank tap, Home button, card tap, clear-all, system dismiss)
//      goes through ONE engine: freeze the current switcher frame in a screenshot
//      overlay window -> tear the switcher down synchronously with the native
//      NON-animated dismiss (so SpringBoard's fly-to-icon transition never runs on
//      our custom frames and cannot strand a card) -> animate the frozen frame
//      (zoom-out+fade to Home / zoom-in+fade to the opened app).
//      The switcher's own views are NEVER left modified (no alpha=0 / transform /
//      hidden residue), so the next open is always pristine: no grey screen, no
//      flash, no leftover card.
//    * Our tap recognizers live on the switcher view AND its window so blank areas
//      between cards always reach us; native tap recognizers inside the switcher
//      are disabled so there is exactly one tap authority.
//    * Swipe-to-delete overlay is a rounded, shadowed card (not a raw rectangle
//      cutting the card and the app name out of the wallpaper); the icon/name header
//      hides while the card is lifted and returns on cancel.
//
//  Hooks summary:
//    SBAppSwitcherSettings.switcherStyle -> 2 (native iPad grid switcher)
//    SBAppSwitcherSettings scales/spacings -> tuned for 2 columns
//    UIDevice.userInterfaceIdiom -> Pad while the switcher content loads
//    SBFluidSwitcherViewController.isDevicePad -> YES
//    SBMixedGridSwitcherModifier geometry -> 2-column vertical grid
//    UIScrollView -> vertical only, contentSize = grid height
//    SBMainSwitcherControllerCoordinator -> unified exit engine
//

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <objc/message.h>
#import <objc/runtime.h>
#import <mach/mach.h>
#import <mach/vm_statistics.h>
#import <sys/sysctl.h>
#import <stdio.h>
#import <stdarg.h>
#import <math.h>
#import <unistd.h>

static NSString *const kVFPrefsPath = @"/var/mobile/Library/Preferences/com.vflow.tweak.plist";
#pragma mark - State

static BOOL gEnabled = YES;
static BOOL gShowMemory = YES;
static BOOL gShowClear = YES;
static BOOL gSpoofPadIdiom = NO;
static BOOL gClearing = NO;
static BOOL gVFExiting = NO;        // exit engine in flight (overlay showing / fading)

static NSUInteger gVFCachedCount = 0;
static CGFloat gVFNativeScale = 0.392;    // 147pt cards on a 375pt screen (original proportion)
static CGFloat gVFLastGridOffsetY = 0.0;
static BOOL gVFHasGridOffset = NO;

static double gLastDisappearTime = 0.0;
static double gVFLastPanEnd = 0.0;
static double gVFLastTapHandled = 0.0;
static double gVFLastDragLockPass = 0.0;

static NSInteger cardStyle = 2;
static NSInteger gVFPendingOpenIndex = -1;   // set by VFOpenCardAtIndex, consumed by the exit engine
static double gVFPendingOpenStamp = 0.0;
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

static BOOL VFIsHUDView(UIView *v);
static BOOL VFViewIsInCard(UIView *v, UIView *stop);
static BOOL VFAuthSwitcherVisible(UIView *host);
static void VFFinishExitOverlay(void);
static void VFRestoreDeferredViews(void);
static NSUInteger gVFHomeSeq = 0;
// 4.50 release: diagnostic logging is compiled out of public builds.
// Set VFLOW_LOGGING=1 (or -DVFLOW_LOGGING=1) to restore VFlow.log output.
#ifndef VFLOW_LOGGING
#define VFLOW_LOGGING 0
#endif
#if VFLOW_LOGGING
static void VFLogImpl(NSString *fmt, ...);
#define VFLog(...) VFLogImpl(__VA_ARGS__)
static void VFLogStack(NSString *tag, NSUInteger maxFrames) {
    NSArray *st = [NSThread callStackSymbols];
    for (NSUInteger i = 1; i < st.count && i <= maxFrames; i++) VFLog(@"%@ %@", tag, st[i]);
}
#else
#define VFLog(...) ((void)0)
#define VFLogStack(...) ((void)0)
#endif

#pragma mark - Pan scroll freeze / pan state cleanup

static void VFRestorePanScroll(void) {
    if (gVFPanScrolls) {
        NSUInteger n = gVFPanScrolls.count;
        for (NSUInteger i = 0; i < n; i++) {
            UIScrollView *sv = gVFPanScrolls[i];
            BOOL was = [gVFPanScrollWasEnabled[i] boolValue];
            sv.scrollEnabled = was;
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
        sv.scrollEnabled = NO;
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
        if (VFIsHUDView(v)) continue;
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
    UIImage *full = VFCaptureWindowImage(win);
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

#pragma mark - Preferences

static void VFLoadPrefs(void) {
    NSDictionary *d = [NSDictionary dictionaryWithContentsOfFile:kVFPrefsPath];
    if (![d isKindOfClass:[NSDictionary class]]) d = nil;
    // The dual-column layout is always on; there is no horizontal fallback switch.
    gEnabled = YES;
    gShowMemory = d[@"showMemory"] ? [d[@"showMemory"] boolValue] : YES;
    gShowClear = d[@"showClear"] ? [d[@"showClear"] boolValue] : YES;
}

static void VFSavePrefs(void) {
    NSDictionary *d = @{
        @"showMemory": @(gShowMemory),
        @"showClear": @(gShowClear)
    };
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

#pragma mark - Coordinator helpers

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
    L.gapY = 30.0;
    L.topInset = 74.0;
    L.bottomInset = 90.0;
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

static BOOL VFViewIsVisibleInHierarchy(UIView *v) {
    if (!v || v.hidden || v.alpha < 0.02) return NO;
    UIView *p = v;
    while (p) {
        if (p.hidden || p.alpha < 0.02) return NO;
        p = p.superview;
    }
    return YES;
}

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

static BOOL VFIsHUDView(UIView *v) {
    UIView *a = v; int hops = 0;
    while (a && hops < 8) {
        if (objc_getAssociatedObject(a, "VFlowHUD")) return YES;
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
static NSInteger VFCardIndexAtTapPoint(UIView *host, CGPoint p) {
    if (!host) return -1;
    UIView *hitCard = nil;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        if (VFIsHUDView(v)) continue;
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
    if (!hitCard) return -1;
    return VFCardIndexForView(hitCard, host);
}

// YES when at least one real card container is visibly on screen right now.
static BOOL VFHasVisibleCard(UIView *root) {
    if (!root) return NO;
    UIWindow *win = root.window;
    if (!win || win.hidden || win.alpha < 0.05) return NO;
    CGRect ref = win.bounds;
    NSMutableArray *st = [NSMutableArray arrayWithObject:root];
    int visited = 0;
    while (st.count > 0 && visited < 700) {
        UIView *v = st.lastObject; [st removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if ([cn containsString:@"ItemContainer"] && ![cn containsString:@"Header"] && ![cn containsString:@"Icon"] &&
            VFViewIsVisibleInHierarchy(v)) {
            CGRect r = [v convertRect:v.bounds toView:win];
            CGRect clip = CGRectIntersection(r, ref);
            if (!CGRectIsNull(clip) && clip.size.width >= 40.0 && clip.size.height >= 60.0) return YES;
        }
        for (UIView *sub in v.subviews) [st addObject:sub];
    }
    return NO;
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
    
    gVFPendingOpenIndex = idx;
    gVFPendingOpenStamp = CFAbsoluteTimeGetCurrent();
    @try {
        ((void (*)(id, SEL, id, BOOL, BOOL))objc_msgSend)(coord, ds, layout, NO, YES);
    } @catch (NSException *e) {
        
    }
    // If the exit engine did not consume it (e.g. fell through to the native dismiss), drop it.
    if (gVFPendingOpenIndex == idx) gVFPendingOpenIndex = -1;
}

// ---- 4.15.0: contextual dismiss (opened from an app -> zoom its card to the app;
//      opened from Home -> shrink/fade away like app->home) ------------------------

// Bundle id of the app currently sitting behind the switcher, or nil when the
// switcher was opened from the Home screen / SpringBoard itself.
static NSString *VFCurrentAppBundleID(void) {
    @try {
        Class sbCls = NSClassFromString(@"SpringBoard");
        id sbApp = sbCls ? ((id (*)(id, SEL))objc_msgSend)(sbCls, NSSelectorFromString(@"sharedApplication")) : nil;
        if (!sbApp) sbApp = [UIApplication sharedApplication];
        SEL fm = NSSelectorFromString(@"_accessibilityFrontMostApplication");
        if (sbApp && [sbApp respondsToSelector:fm]) {
            id front = ((id (*)(id, SEL))objc_msgSend)(sbApp, fm);
            if (front && front != sbApp) {
                NSString *bid = nil;
                @try {
                    if ([front respondsToSelector:@selector(bundleIdentifier)])
                        bid = ((id (*)(id, SEL))objc_msgSend)(front, @selector(bundleIdentifier));
                } @catch (NSException *e) {}
                if (![bid isKindOfClass:[NSString class]] || bid.length == 0) {
                    @try { id v = [front valueForKey:@"bundleIdentifier"]; if ([v isKindOfClass:[NSString class]]) bid = v; } @catch (NSException *e) {}
                }
                if ([bid isKindOfClass:[NSString class]] && bid.length > 0 &&
                    ![bid isEqualToString:@"com.apple.springboard"])
                    return bid;
            }
        }
    } @catch (NSException *e) {}
    return nil;
}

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
static NSInteger VFCurrentAppLayoutIndex(void) {
    NSString *bid = VFCurrentAppBundleID();
    if (!bid) return -1;
    id coord = VFCoordinator();
    if (!coord) return -1;
    NSArray *layouts = nil;
    SEL rsel = NSSelectorFromString(@"recentAppLayouts");
    if ([coord respondsToSelector:rsel]) {
        id l = ((id (*)(id, SEL))objc_msgSend)(coord, rsel);
        if ([l isKindOfClass:[NSArray class]]) layouts = l;
    }
    if (![layouts isKindOfClass:[NSArray class]] || layouts.count == 0) return -1;
    for (NSUInteger i = 0; i < layouts.count; i++) {
        NSString *lb = VFLayoutBundleID(layouts[i]);
        if (lb && [lb isEqualToString:bid]) return (NSInteger)i;
    }
    // bundle-id lookup failed somewhere: when opened inside an app the current
    // app is the most recent card.
    return 0;
}

// Delete the card at idx through SpringBoard's own coordinator API (native removal
// animation + native relayout of the remaining cards).
static void VFKillCardAtIndex(NSInteger idx) {
    if (idx < 0) return;
    id coord = VFCoordinator();
    if (!coord) return;
    SEL rsel = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:rsel]) return;
    NSArray *layouts = ((id (*)(id, SEL))objc_msgSend)(coord, rsel);
    if (![layouts isKindOfClass:[NSArray class]] || (NSUInteger)idx >= layouts.count) return;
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
    SEL delSel = NSSelectorFromString(@"deleteAppLayoutForDisplayItem:");
    if (!item || ![coord respondsToSelector:delSel]) return;
    
    @try { ((void (*)(id, SEL, id))objc_msgSend)(coord, delSel, item); }
    @catch (NSException *e) {  }
    NSUInteger remain = VFRecentAppCount();
    gVFCachedCount = remain > 0 ? remain : 1;
}

#pragma mark - HUD (plain UIKit controls on the switcher view)

@interface VFHUD : NSObject
@property (nonatomic, weak) UIView *hostView;
@property (nonatomic, strong) UILabel *memoryLabel;
@property (nonatomic, strong) UIButton *clearButton;
@property (nonatomic, strong) UIButton *gearButton;
@property (nonatomic, strong) UIView *settingsView;
@property (nonatomic, strong) UILabel *hintLabel;
@property (nonatomic, strong) UISwitch *memorySwitch;
@property (nonatomic, strong) UISwitch *clearSwitch;
@property (nonatomic, strong) NSTimer *timer;
@property (nonatomic, assign) BOOL settingsShown;
@property (nonatomic, assign) BOOL built;
@property (nonatomic, assign) BOOL autoVisible;
@property (nonatomic, assign) NSUInteger tickCount;
@property (nonatomic, strong) NSArray *pendingItems;
@property (nonatomic, strong) id pendingCoordinator;
@property (nonatomic, assign) NSUInteger pendingIndex;
+ (instancetype)shared;
- (void)attachToView:(UIView *)view;
- (void)setVisible:(BOOL)visible;
- (void)layoutHUD;
- (BOOL)isHUDView:(UIView *)view;
@end

@implementation VFHUD

+ (instancetype)shared {
    static VFHUD *inst = nil;
    if (!inst) inst = [[VFHUD alloc] init];
    return inst;
}

- (instancetype)init {
    self = [super init];
    if (self) {
        _timer = [NSTimer timerWithTimeInterval:0.25 target:self selector:@selector(tick) userInfo:nil repeats:YES];
        [[NSRunLoop mainRunLoop] addTimer:_timer forMode:NSRunLoopCommonModes];
    }
    return self;
}

- (void)vfMarkHUD:(UIView *)v {
    objc_setAssociatedObject(v, "VFlowHUD", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

- (void)vfBuildIfNeeded {
    if (self.built) return;
    self.built = YES;

    UILabel *label = [[UILabel alloc] initWithFrame:CGRectZero];
    label.backgroundColor = [UIColor clearColor];
    label.textColor = [UIColor whiteColor];
    label.font = [UIFont monospacedDigitSystemFontOfSize:15.0 weight:UIFontWeightSemibold];
    label.textAlignment = NSTextAlignmentRight;
    label.adjustsFontSizeToFitWidth = YES;
    label.minimumScaleFactor = 0.8;
    label.userInteractionEnabled = YES;
    label.layer.shadowColor = [UIColor blackColor].CGColor;
    label.layer.shadowOpacity = 0.7;
    label.layer.shadowRadius = 3.0;
    label.layer.shadowOffset = CGSizeMake(0.0, 1.0);
    label.text = VFMemoryString();
    self.memoryLabel = label;

    UIButton *btn = [UIButton buttonWithType:UIButtonTypeCustom];
    // Xiaomi-style clear-all: white circle with a dark xmark, floating over the bottom row.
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
    [btn addTarget:self action:@selector(clearTapped) forControlEvents:UIControlEventTouchUpInside];
    self.clearButton = btn;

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
    [gear addTarget:self action:@selector(settingsTapped) forControlEvents:UIControlEventTouchUpInside];
    self.gearButton = gear;

    UIView *sv = [[UIView alloc] initWithFrame:CGRectZero];
    sv.backgroundColor = [UIColor colorWithWhite:0.08 alpha:0.92];
    sv.layer.cornerRadius = 14.0;
    sv.layer.masksToBounds = YES;
    sv.hidden = YES;
    self.settingsView = sv;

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
        [sw addTarget:self action:@selector(settingSwitchChanged:) forControlEvents:UIControlEventValueChanged];
        [sv addSubview:sw];
        if (i == 0) self.memorySwitch = sw;
        else self.clearSwitch = sw;
    }

    UILabel *hint = [[UILabel alloc] initWithFrame:CGRectZero];
    hint.text = @"改完立即生效 · 点齿轮关闭";
    hint.textColor = [UIColor colorWithWhite:0.7 alpha:1.0];
    hint.font = [UIFont systemFontOfSize:11.0];
    hint.numberOfLines = 2;
    hint.textAlignment = NSTextAlignmentCenter;
    [sv addSubview:hint];
    self.hintLabel = hint;

    for (UIView *hv in @[self.memoryLabel, self.clearButton, self.gearButton, self.settingsView]) {
        [self vfMarkHUD:hv];
        hv.hidden = YES;
    }
    [self syncSwitches];
}

- (void)syncSwitches {
    self.memorySwitch.on = gShowMemory;
    self.clearSwitch.on = gShowClear;
}

- (void)attachToView:(UIView *)view {
    if (!view) return;
    [self vfBuildIfNeeded];
    if (self.hostView != view || self.memoryLabel.superview != view) {
        NSArray *all = @[self.memoryLabel, self.gearButton, self.clearButton, self.settingsView];
        for (UIView *v in all) [v removeFromSuperview];
        self.hostView = view;
        for (UIView *v in all) [view addSubview:v];
    }
    [self setVisible:self.autoVisible];
    [self layoutHUD];
}

- (void)setVisible:(BOOL)visible {
    if (!self.built) return;
    self.memoryLabel.hidden = !(visible && gShowMemory);
    self.clearButton.hidden = !(visible && gShowClear);
    self.clearButton.enabled = (visible && gShowClear);
    self.gearButton.hidden = !visible;
    if (!visible) {
        self.settingsShown = NO;
        self.settingsView.hidden = YES;
    } else {
        self.settingsView.hidden = !self.settingsShown;
    }
}

- (void)layoutHUD {
    UIView *v = self.hostView;
    if (!v || !self.built) return;
    CGFloat W = v.bounds.size.width;
    CGFloat H = v.bounds.size.height;
    if (W < 1.0 || H < 1.0) return;

    CGFloat gearS = 32.0;
    self.gearButton.frame = CGRectMake(W - 10.0 - gearS, 22.0, gearS, gearS);
    CGFloat labelW = 170.0;
    CGFloat labelH = 21.0;
    self.memoryLabel.frame = CGRectMake(W - 12.0 - gearS - 6.0 - labelW, 27.0, labelW, labelH);

    CGFloat d = 40.0;
    self.clearButton.frame = CGRectMake((W - d) * 0.5, H - d - 16.0, d, d);

    CGFloat swW = MIN(310.0, W - 28.0);
    CGFloat swH = 148.0;
    self.settingsView.frame = CGRectMake((W - swW) * 0.5, 52.0, swW, swH);
    for (int i = 0; i < 2; i++) {
        UIView *l = [self.settingsView viewWithTag:201 + i];
        UIView *sw = [self.settingsView viewWithTag:101 + i];
        CGFloat rowY = 16.0 + (CGFloat)i * 48.0;
        l.frame = CGRectMake(16.0, rowY, swW - 16.0 - 60.0 - 12.0, 31.0);
        sw.frame = CGRectMake(swW - 16.0 - 51.0, rowY, 51.0, 31.0);
    }
    self.hintLabel.frame = CGRectMake(8.0, 112.0, swW - 16.0, 24.0);

    [v bringSubviewToFront:self.memoryLabel];
    [v bringSubviewToFront:self.gearButton];
    [v bringSubviewToFront:self.clearButton];
    [v bringSubviewToFront:self.settingsView];
}

- (BOOL)isHUDView:(UIView *)view {
    UIView *v = view; int d = 0;
    while (v && d < 12) {
        if (objc_getAssociatedObject(v, "VFlowHUD")) return YES;
        v = v.superview; d++;
    }
    return NO;
}

- (void)tick {
    UIView *host = self.hostView;
    if (!host || !self.built) return;
    self.tickCount += 1;

    // HUD follows reality: shown only while the switcher is genuinely presented and
    // real cards are on screen (SpringBoard re-delivers viewDidAppear on a phantom /
    // empty page after exiting, where cards are not visible).
    BOOL cardsUp = NO;
    if (gEnabled && !gClearing && !gVFExiting && host.window &&
        !host.window.hidden && host.window.alpha > 0.05) {
        cardsUp = VFAuthSwitcherVisible(host) && VFHasVisibleCard(host);
    }
    if (cardsUp != self.autoVisible) {
        self.autoVisible = cardsUp;
        [self setVisible:cardsUp];
    }

    if (host.window == nil) return;
    if ((self.tickCount % 8) == 0 && self.hostView == host) [self layoutHUD];
    if ((self.tickCount % 4) == 0 && self.autoVisible && !self.memoryLabel.hidden) {
        NSString *text = VFMemoryString();
        if (![self.memoryLabel.text isEqualToString:text]) self.memoryLabel.text = text;
    }
}

- (void)settingsTapped {
    if (!self.gearButton || self.gearButton.hidden) return;
    self.settingsShown = !self.settingsShown;
    [self syncSwitches];
    [self setVisible:self.autoVisible];
}

- (void)settingSwitchChanged:(UISwitch *)sw {
    if (sw.tag == 101) gShowMemory = sw.isOn;
    else if (sw.tag == 102) gShowClear = sw.isOn;
    VFSavePrefs();
    [self setVisible:self.autoVisible];
    [self layoutHUD];
}

#pragma mark Clear-all (native coordinator deletion + unified exit)

- (void)clearTapped {
    if (gClearing) return;
    id coord = VFCoordinator();
    if (!coord) return;
    gClearing = YES;
    [self setVisible:NO];

    NSMutableArray *items = [NSMutableArray array];
    SEL rsel = NSSelectorFromString(@"recentAppLayouts");
    if ([coord respondsToSelector:rsel]) {
        NSArray *layouts = ((id (*)(id, SEL))objc_msgSend)(coord, rsel);
        if ([layouts isKindOfClass:[NSArray class]]) {
            for (id layout in layouts) {
                SEL isel = NSSelectorFromString(@"allItems");
                if (![layout respondsToSelector:isel]) continue;
                NSArray *all = ((id (*)(id, SEL))objc_msgSend)(layout, isel);
                if (![all isKindOfClass:[NSArray class]]) continue;
                for (id it in all) {
                    if (it && ![items containsObject:it]) [items addObject:it];
                }
            }
        }
    }
    
    self.pendingCoordinator = coord;
    self.pendingItems = items;
    self.pendingIndex = 0;
    [self vfDeleteNextItem];
}

- (void)vfDeleteNextItem {
    id coord = self.pendingCoordinator;
    if (!coord) { gClearing = NO; return; }
    if (self.pendingIndex >= self.pendingItems.count) {
        SEL ds = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
        if ([coord respondsToSelector:ds]) {
            
            @try { ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, ds, YES); }
            @catch (NSException *e) {  }
        }
        self.pendingItems = nil;
        self.pendingCoordinator = nil;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.8 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            gClearing = NO;
        });
        return;
    }
    id item = self.pendingItems[self.pendingIndex];
    self.pendingIndex += 1;
    SEL delSel = NSSelectorFromString(@"deleteAppLayoutForDisplayItem:");
    if ([coord respondsToSelector:delSel]) {
        @try { ((void (*)(id, SEL, id))objc_msgSend)(coord, delSel, item); }
        @catch (NSException *e) {  }
    }
    [self performSelector:@selector(vfDeleteNextItem) withObject:nil afterDelay:0.03];
}

@end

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
typedef NS_ENUM(NSInteger, VFExitTrigger) {
    VFExitTriggerMain = 0,
    VFExitTriggerToApp = 1,
    VFExitTriggerAll = 2,
};

static BOOL gVFReplaying = NO;      // our own non-animated teardown call is being sent
static BOOL gVFInNativeToApp = NO;  // 4.10: SpringBoard's OWN card->app zoom is running; suspend our interference
static dispatch_source_t gVFNativePollTimer = nil;
static BOOL gVFNativeTransEnded = NO; // viewDidDisappear seen while our native toApp zoom ran
static UIWindow *gVFExitWindow = nil;
static UIView *gVFExitSheet = nil;  // full-screen container inside the overlay (removed on finish)
static NSUInteger gVFExitToken = 0;
static UIViewPropertyAnimator *gVFExitAnimator = nil;  // retained while the exit motion runs
static dispatch_source_t gVFExitPollTimer = nil;       // watches for the native launch transition to end
static void VFReplayTeardown(id coord, VFExitTrigger trigger, id layout, BOOL floating);
static __weak id gVFExitCoordCtx = nil;
static __weak id gVFExitLayoutCtx = nil;
static VFExitTrigger gVFExitTriggerCtx = VFExitTriggerMain;
static BOOL gVFExitFloatingCtx = NO;
static BOOL gVFExitNeedsCleanup = NO;
static BOOL gVFBurstGuard = NO;
static BOOL gVFNativeHomeExit = NO;
static BOOL gVFTrollPadGrid = NO;    // 4.37: vertical continuous grid from original VFlow layout (same card size ~147pt)
#if VFLOW_LOGGING
static char gVFLogPath[256] = {0};
static int gVFLogInit = 0;
static void VFLogImpl(NSString *fmt, ...) {
    if (!gVFLogInit) {
        gVFLogInit = 1;
        const char *cands[] = {"/var/mobile/Library/Preferences/VFlow.log", "/var/tmp/VFlow.log", "/tmp/VFlow.log"};
        for (int i = 0; i < 3; i++) {
            FILE *tf = fopen(cands[i], "a");
            if (tf) { fclose(tf); strncpy(gVFLogPath, cands[i], sizeof(gVFLogPath) - 1); break; }
        }
        VFLogImpl(@"---- VFlow log start ----");
    }
    if (!gVFLogPath[0]) return;
    FILE *fp = fopen(gVFLogPath, "a");
    if (!fp) return;
    va_list ap; va_start(ap, fmt);
    NSString *m = [[NSString alloc] initWithFormat:fmt arguments:ap];
    va_end(ap);
    fprintf(fp, "%.3f [%d] %s\n", CFAbsoluteTimeGetCurrent(), (int)getpid(), [m UTF8String]);
    fclose(fp);
}
#endif

static void VFStopExitPoll(void) {
    if (gVFExitPollTimer) {
        dispatch_source_cancel(gVFExitPollTimer);
        gVFExitPollTimer = nil;
    }
}

// SpringBoard keeps the switcher window on screen (and runs its OWN card->app zoom /
// home transition inside or above it) until the launch transaction finishes. Our
// overlay must stay opaque until that window is truly gone, otherwise the native
// zoom / grid leaks through ("flash", "still zooms like before").
static BOOL VFSwitcherWindowGone(UIWindow *w) {
    if (!w) return YES;
    if (w.hidden || w.alpha < 0.05) return YES;
    @try { if (w.windowScene == nil) return YES; } @catch (NSException *e) {}
    // NOTE: do NOT test rootViewController here — SpringBoard detaches the fluid
    // switcher VC early (~0.2s) while the window / native zoom container live on.
    @try {
        NSArray *ws = [UIApplication sharedApplication].windows;
        if ([ws isKindOfClass:[NSArray class]] && ![ws containsObject:w]) return YES;
    } @catch (NSException *e) {}
    return NO;
}

// Poll every 30ms; fire onDone once the native transition is over (or deadline hit).
static void VFStartExitPoll(NSUInteger token, UIWindow *swin, NSTimeInterval deadline, void (^onDone)(void)) {
    VFStopExitPoll();
    dispatch_source_t t = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    dispatch_source_set_timer(t, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.03 * NSEC_PER_SEC)),
                              (uint64_t)(0.03 * NSEC_PER_SEC), (uint64_t)(0.01 * NSEC_PER_SEC));
    dispatch_source_set_event_handler(t, ^{
        if (token != gVFExitToken) { VFStopExitPoll(); return; }
        BOOL gone = VFSwitcherWindowGone(swin);
        if (gone || CFAbsoluteTimeGetCurrent() >= deadline) {
            VFStopExitPoll();
            
            onDone();
        }
    });
    gVFExitPollTimer = t;
    dispatch_resume(t);
}

static void VFFinishExitOverlay(void) {
    NSUInteger oldTok = gVFExitToken;
    gVFExitToken += 1;
    VFStopExitPoll();
    if (gVFExitAnimator) {
        [gVFExitAnimator stopAnimation:YES];
        gVFExitAnimator = nil;
    }
    BOOL need = gVFExitNeedsCleanup;
    gVFExitNeedsCleanup = NO;
    id ctx = gVFExitCoordCtx;
    VFExitTrigger trig = gVFExitTriggerCtx;
    id lay = gVFExitLayoutCtx;
    BOOL flt = gVFExitFloatingCtx;
    UIView *sheet = gVFExitSheet;
    gVFExitSheet = nil;
    if (sheet) {
        [sheet.layer removeAllAnimations];
        [sheet removeFromSuperview];
    }
    UIWindow *ow = gVFExitWindow;
    gVFExitWindow = nil;
    if (ow) {
        ow.hidden = YES;
        ow.rootViewController = nil;
    }
    if (need && !gVFReplaying && ctx) {
        UIView *hv = gVFHostView;
        BOOL up = (hv && hv.window && !hv.window.hidden && hv.window.alpha > 0.05);
        VFLog(@"FinishExit: token=%lu hostStillUp=%d ctx=%p", (unsigned long)oldTok, up, ctx);
        if (up) {
            VFLog(@"FinishExit: host still visible -> replay teardown trigger=%ld", (long)trig);
            VFReplayTeardown(ctx, trig, lay, flt);
        }
    }
    gVFExitCoordCtx = nil;
    gVFExitLayoutCtx = nil;
    gVFExiting = NO;
}

// Clear, non-interactive overlay window directly above the switcher window.
// outRoot receives its root view (same coordinate space as `below`).
static UIWindow *VFExitOverlayShell(UIWindow *below, UIView **outRoot) {
    UIWindow *ovw = nil;
    @try {
        if (below.windowScene) ovw = [[UIWindow alloc] initWithWindowScene:below.windowScene];
    } @catch (NSException *e) { ovw = nil; }
    if (!ovw) {
        @try { ovw = [[UIWindow alloc] initWithFrame:below.bounds]; } @catch (NSException *e) { ovw = nil; }
    }
    if (!ovw) return nil;
    ovw.frame = below.frame;
    ovw.windowLevel = below.windowLevel + 100.0;   // above SpringBoard's own launch-transition containers too
    ovw.backgroundColor = [UIColor clearColor];
    ovw.userInteractionEnabled = NO;
    UIViewController *vc = [[UIViewController alloc] init];
    vc.view.backgroundColor = [UIColor clearColor];
    vc.view.frame = ovw.bounds;
    vc.view.clipsToBounds = YES;
    ovw.rootViewController = vc;
    if (outRoot) *outRoot = vc.view;
    return ovw;
}

static UIImageView *VFExitImageView(UIImage *image, CGRect frame) {
    UIImageView *iv = [[UIImageView alloc] initWithFrame:frame];
    iv.image = image;
    iv.contentMode = UIViewContentModeScaleToFill;
    iv.userInteractionEnabled = NO;
    return iv;
}

// The tapped card cropped out of the full-window snapshot, rounded like a real card.
static UIView *VFExitCropCard(UIImage *snap, CGRect cardRect, CGFloat rad, CGFloat scale) {
    if (!snap || !snap.CGImage) return nil;
    UIImage *cropped = nil;
    @try {
        CGRect crop = CGRectMake(cardRect.origin.x * scale, cardRect.origin.y * scale,
                                 cardRect.size.width * scale, cardRect.size.height * scale);
        CGImageRef cg = CGImageCreateWithImageInRect(snap.CGImage, crop);
        if (cg) {
            cropped = [UIImage imageWithCGImage:cg scale:scale orientation:UIImageOrientationUp];
            CGImageRelease(cg);
        }
    } @catch (NSException *e) { cropped = nil; }
    if (!cropped) return nil;
    UIView *card = [[UIView alloc] initWithFrame:cardRect];
    card.backgroundColor = [UIColor clearColor];
    card.userInteractionEnabled = NO;
    card.layer.cornerRadius = rad;
    card.layer.masksToBounds = YES;
    UIImageView *iv = VFExitImageView(cropped, card.bounds);
    iv.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [card addSubview:iv];
    return card;
}

// On-screen rect of the tapped card, from the SAME layout function the modifier uses.
static CGRect VFExitCardRect(UIWindow *win, NSInteger idx) {
    if (!win || idx < 0) return CGRectNull;
    NSUInteger count = VFRecentAppCount();
    if (count == 0) count = gVFCachedCount;
    if (count == 0 || (NSUInteger)idx >= count) return CGRectNull;
    CGFloat oy = gVFHasGridOffset ? gVFLastGridOffsetY : 0.0;
    VFLayout L = VFLayoutMake(count, win.bounds, 26.0, gVFNativeScale);
    CGRect r = VFCellFrame(L, (NSUInteger)idx, oy);
    CGRect vis = CGRectIntersection(r, win.bounds);
    if (CGRectIsNull(vis) || vis.size.width < 40.0 || vis.size.height < 60.0) return CGRectNull;
    if (vis.size.height < r.size.height * 0.55) return CGRectNull;   // peeking row: use retreat style
    return r;
}

// Send the SAME coordinator selector that triggered the exit, but non-animated.
// Our coordinator hooks see gVFReplaying and forward straight to the original.
static void VFReplayTeardown(id coord, VFExitTrigger trigger, id layout, BOOL floating) {
    if (!coord) return;
    gVFReplaying = YES;
    @try {
        if (trigger == VFExitTriggerToApp) {
            SEL sel = NSSelectorFromString(@"_dismissSwitcherNoninteractivelyToAppLayout:dismissFloatingSwitcher:animated:");
            if ([coord respondsToSelector:sel])
                ((void (*)(id, SEL, id, BOOL, BOOL))objc_msgSend)(coord, sel, layout, floating, NO);
        } else if (trigger == VFExitTriggerAll) {
            SEL sel = NSSelectorFromString(@"dismissAllSwitchersNoninteractivelyAnimated:");
            if ([coord respondsToSelector:sel]) {
                ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, sel, NO);
            } else {
                SEL s2 = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
                if ([coord respondsToSelector:s2]) ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, s2, NO);
            }
        } else {
            SEL sel = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
            if ([coord respondsToSelector:sel])
                ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, sel, NO);
        }
    } @catch (NSException *e) {
        
    }
    gVFReplaying = NO;
}

// 4.15.0: opened from Home / other -> freeze the switcher, tear it down instantly
// underneath, then play an app->home style zoom-out (shrink to the centre and fade
// until completely gone) on the frozen frame.
static BOOL VFPlayHomeZoomOutDismiss(id coord, VFExitTrigger trigger, id layout, BOOL floating) {
    VFLog(@"VFPlayHome: enter coord=%p trigger=%ld exiting=%d native=%d clearing=%d", coord, (long)trigger, gVFExiting, gVFInNativeToApp, gClearing);
    if (!coord || gVFExiting) { VFLog(@"VFPlayHome: early return coord=%p exiting=%d", coord, gVFExiting); return NO; }
    UIView *host = gVFHostView;
    UIWindow *swin = host.window;
    if (!swin || swin.hidden || swin.alpha < 0.05) {
        VFLog(@"VFPlayHome: host window unavailable host=%p win=%p hidden=%d alpha=%.2f", host, swin, swin ? swin.hidden : -1, swin ? swin.alpha : -1.0);
        return NO;
    }
    VFCancelPanOverlay();
    gVFExiting = YES;
    CGFloat snapScale = swin.screen ? swin.screen.scale : [UIScreen mainScreen].scale;
    if (snapScale < 1.0) snapScale = 1.0;
    UIView *gearV = nil; UIView *settingsV = nil;
    @try { gearV = [host valueForKey:@"gearButton"]; settingsV = [host valueForKey:@"settingsView"]; } @catch (NSException *e) { gearV = nil; settingsV = nil; }
    BOOL gearWasHidden = gearV ? gearV.hidden : YES;
    BOOL settingsWasHidden = settingsV ? settingsV.hidden : YES;
    if (gearV) gearV.hidden = YES;
    if (settingsV) settingsV.hidden = YES;
    UIImage *snap = VFCaptureWindowImage(swin);
    if (!snap || !snap.CGImage) {
        if (gearV) gearV.hidden = gearWasHidden;
        if (settingsV) settingsV.hidden = settingsWasHidden;
        gVFExiting = NO;
        VFLog(@"VFPlayHome: snapshot failed -> abort");
        return NO;
    }
    UIView *root = nil;
    UIWindow *ovw = VFExitOverlayShell(swin, &root);
    if (!ovw || !root) {
        if (gearV) gearV.hidden = gearWasHidden;
        if (settingsV) settingsV.hidden = settingsWasHidden;
        gVFExiting = NO;
        VFLog(@"VFPlayHome: overlay shell failed -> abort");
        return NO;
    }

    gVFExitToken += 1;
    NSUInteger token = gVFExitToken;
    VFStopExitPoll();
    if (gVFExitAnimator) { [gVFExitAnimator stopAnimation:YES]; gVFExitAnimator = nil; }

    CGFloat W = root.bounds.size.width, H = root.bounds.size.height;
    if (W < 1.0 || H < 1.0) {
        ovw.hidden = YES; ovw.rootViewController = nil;
        gVFExiting = NO;
        VFLog(@"VFPlayHome: bad bounds %.1fx%.1f -> abort", W, H);
        return NO;
    }

    UIView *container = [[UIView alloc] initWithFrame:root.bounds];
    container.backgroundColor = [UIColor clearColor];
    container.userInteractionEnabled = NO;
    container.clipsToBounds = YES;
    [root addSubview:container];
    gVFExitWindow = ovw;
    gVFExitSheet = container;
    ovw.hidden = NO;
    gVFExitCoordCtx = coord;
    gVFExitLayoutCtx = layout;
    gVFExitTriggerCtx = trigger;
    gVFExitFloatingCtx = floating;
    gVFExitNeedsCleanup = YES;
    VFLog(@"VFPlayHome: token=%lu snapshot=%.0fx%.0f scale=%.1f overlay=%.0fx%.0f -> teardown", (unsigned long)token, snap.size.width, snap.size.height, snapScale, W, H);
    VFReplayTeardown(coord, trigger, layout, floating);
    UIView *hvAfter = gVFHostView;
    VFLog(@"VFPlayHome: teardown done hostWin=%p hidden=%d alpha=%.2f", hvAfter ? hvAfter.window : nil, (hvAfter && hvAfter.window) ? hvAfter.window.hidden : -1, (hvAfter && hvAfter.window) ? hvAfter.window.alpha : -1.0);
    if (gearV) gearV.hidden = gearWasHidden;
    if (settingsV) settingsV.hidden = settingsWasHidden;

    // 4.24.0: break the frozen switcher frame into small particles that scatter outward and vanish (immediate teardown done above).
    CGImageRef full = snap.CGImage;
    size_t imgW = CGImageGetWidth(full), imgH = CGImageGetHeight(full);
    CGFloat imgScale = snap.scale > 0.5 ? snap.scale : snapScale;
    const CGFloat cellPt = 10.0;
    NSUInteger cols = (NSUInteger)ceil(W / cellPt), rows = (NSUInteger)ceil(H / cellPt);
    NSMutableArray<CALayer *> *parts = [NSMutableArray arrayWithCapacity:cols * rows];
    NSUInteger maxCols = 44; // cap for safety on big screens
    if (cols > maxCols) { cols = maxCols; }
    NSUInteger maxRows = 76;
    if (rows > maxRows) { rows = maxRows; }
    CGFloat cw = W / (CGFloat)cols, ch = H / (CGFloat)rows;
    for (NSUInteger r = 0; r < rows; r++) {
        for (NSUInteger c = 0; c < cols; c++) {
            CGFloat x0 = (CGFloat)c * cw, y0 = (CGFloat)r * ch;
            CGFloat pw = MIN(cw, W - x0), ph = MIN(ch, H - y0);
            if (pw < 0.5 || ph < 0.5) continue;
            size_t px0 = (size_t)floor(x0 * imgScale), py0 = (size_t)floor(y0 * imgScale);
            size_t px1 = (size_t)MIN((double)imgW, ceil((x0 + pw) * imgScale));
            size_t py1 = (size_t)MIN((double)imgH, ceil((y0 + ph) * imgScale));
            if (px1 <= px0 + 1 || py1 <= py0 + 1) continue;
            CGRect px = CGRectMake((CGFloat)px0, (CGFloat)py0, (CGFloat)(px1 - px0), (CGFloat)(py1 - py0));
            CGImageRef cg = CGImageCreateWithImageInRect(full, px);
            if (!cg) continue;
            CALayer *part = [CALayer layer];
            part.bounds = CGRectMake(0, 0, pw, ph);
            part.position = CGPointMake(x0 + pw * 0.5, y0 + ph * 0.5);
            part.contents = (__bridge id)cg;
            part.contentsScale = imgScale;
            part.contentsGravity = kCAGravityResize;
            part.cornerRadius = 1.4;
            part.masksToBounds = YES;
            [container.layer addSublayer:part];
            [parts addObject:part];
            CGImageRelease(cg);
        }
    }
    if (parts.count == 0) { VFLog(@"VFPlayHome: no particles -> finish"); VFFinishExitOverlay(); return YES; }

    CFTimeInterval now = CACurrentMediaTime();
    const CFTimeInterval baseDur = 0.50, varDur = 0.18, maxDelay = 0.06;
    CGFloat cx0 = W * 0.5, cy0 = H * 0.5;
    for (CALayer *part in parts) {
        CGPoint p0 = part.position;
        CGFloat dx = p0.x - cx0, dy = p0.y - cy0;
        CGFloat len = sqrt(dx * dx + dy * dy);
        if (len < 24.0) {
            CGFloat ang = ((CGFloat)arc4random_uniform(3600)) / 10.0 * (CGFloat)M_PI / 180.0;
            dx = cos(ang); dy = sin(ang); len = 1.0;
        }
        dx /= len; dy /= len;
        CGFloat jitter = (((CGFloat)arc4random_uniform(2000)) / 1000.0 - 1.0) * 0.35; // -0.35..0.35 rad
        CGFloat ca = cos(jitter), sa = sin(jitter);
        CGFloat ux = dx * ca - dy * sa, uy = dx * sa + dy * ca;
        CGFloat dist = 34.0 + (CGFloat)arc4random_uniform(90); // 34..123 pt drift
        CGPoint p1 = CGPointMake(p0.x + ux * dist, p0.y + uy * dist - 8.0);
        CGFloat bend = (((CGFloat)arc4random_uniform(2000)) / 1000.0 - 1.0) * dist * 0.22;
        CGPoint ctrl = CGPointMake(p0.x + ux * dist * 0.5 - uy * bend, p0.y + uy * dist * 0.5 + ux * bend - 4.0);
        UIBezierPath *path = [UIBezierPath bezierPath];
        [path moveToPoint:p0];
        [path addQuadCurveToPoint:p1 controlPoint:ctrl];

        CFTimeInterval dur = baseDur + ((CGFloat)arc4random_uniform(180) / 1000.0);
        CFTimeInterval delay = ((CGFloat)arc4random_uniform(60) / 1000.0);

        CAKeyframeAnimation *pos = [CAKeyframeAnimation animationWithKeyPath:@"position"];
        pos.path = path.CGPath;
        pos.calculationMode = kCAAnimationPaced;
        pos.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];

        CAKeyframeAnimation *op = [CAKeyframeAnimation animationWithKeyPath:@"opacity"];
        op.values = @[@1.0, @1.0, @0.0];
        op.keyTimes = @[@0.0, @0.30, @1.0];
        op.timingFunctions = @[[CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionLinear],
                               [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseIn]];

        CAKeyframeAnimation *sc = [CAKeyframeAnimation animationWithKeyPath:@"transform"];
        CGFloat endScale = 0.16 + ((CGFloat)arc4random_uniform(220) / 1000.0);
        CGFloat rot = (((CGFloat)arc4random_uniform(2000)) / 1000.0 - 1.0) * 1.0;
        CATransform3D endTf = CATransform3DConcat(CATransform3DMakeRotation(rot, 0, 0, 1),
                                                  CATransform3DMakeScale(endScale, endScale, 1.0));
        sc.values = @[[NSValue valueWithCATransform3D:CATransform3DIdentity],
                      [NSValue valueWithCATransform3D:endTf]];
        sc.keyTimes = @[@0.0, @1.0];
        sc.timingFunctions = @[[CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseIn]];

        CAAnimationGroup *grp = [CAAnimationGroup animation];
        grp.animations = @[pos, op, sc];
        grp.duration = dur;
        grp.beginTime = now + delay;
        grp.fillMode = kCAFillModeBoth;
        grp.removedOnCompletion = NO;
        [part addAnimation:grp forKey:@"vfg.particle"];
    }
    VFLog(@"VFPlayHome: particle burst started parts=%lu dur~%.2f", (unsigned long)parts.count, maxDelay + baseDur + varDur);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)((maxDelay + baseDur + varDur + 0.06) * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (token == gVFExitToken) VFFinishExitOverlay();
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)((maxDelay + baseDur + varDur + 0.30) * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (token == gVFExitToken) VFFinishExitOverlay();
    });
    return YES;
}

static __attribute__((unused)) BOOL VFStartExit(VFExitTrigger trigger, id layout, BOOL floating, BOOL zoomCard) {
    if (gVFExiting) return YES;
    UIView *host = gVFHostView;
    UIWindow *swin = host.window;
    if (!swin || swin.hidden || swin.alpha < 0.05) return NO;
    id coord = VFCoordinator();
    if (!coord) return NO;

    NSInteger openIdx = gVFPendingOpenIndex;     // consumed here (one exit = one tap)
    gVFPendingOpenIndex = -1;

    gVFExiting = YES;
    gVFExitToken += 1;
    NSUInteger token = gVFExitToken;
    VFCancelPanOverlay();   // restore a dragged card / drop the drag overlay before freezing

    // ---- decide the transition style BEFORE teardown (layout data is gone afterwards)
    BOOL doZoom = zoomCard && (openIdx >= 0);
    CGRect cardRect = doZoom ? VFExitCardRect(swin, openIdx) : CGRectNull;
    if (CGRectIsNull(cardRect)) doZoom = NO;

    CGFloat snapScale = swin.screen ? swin.screen.scale : [UIScreen mainScreen].scale;
    if (snapScale < 1.0) snapScale = 1.0;
    UIImage *snap = VFCaptureWindowImage(swin);

    UIView *root = nil;
    UIView *sheet = nil;
    UIView *backdrop = nil;
    UIView *cardView = nil;
    if (snap) {
        UIWindow *ovw = VFExitOverlayShell(swin, &root);
        if (ovw && root) {
            gVFExitWindow = ovw;
            sheet = [[UIView alloc] initWithFrame:root.bounds];
            sheet.backgroundColor = [UIColor clearColor];
            sheet.userInteractionEnabled = NO;
            [root addSubview:sheet];
            backdrop = [[UIView alloc] initWithFrame:sheet.bounds];
            backdrop.backgroundColor = [UIColor clearColor];
            backdrop.userInteractionEnabled = NO;
            [backdrop addSubview:VFExitImageView(snap, backdrop.bounds)];
            [sheet addSubview:backdrop];
            if (doZoom) {
                CGFloat rad = cornerRadius * (cardRect.size.width / swin.bounds.size.width);
                cardView = VFExitCropCard(snap, cardRect, rad, snapScale);
                if (cardView) [sheet addSubview:cardView];
                else doZoom = NO;
            }
            gVFExitSheet = sheet;
            ovw.hidden = NO;
        } else {
            gVFExitWindow = nil;
            gVFExitSheet = nil;
            sheet = nil;
        }
    }
    

    // 1) synchronous native teardown (non-animated) under the frozen frame
    VFReplayTeardown(coord, trigger, layout, floating);

    // 2) play a smooth, bounce-free transition on the frozen frame
    if (sheet) {
        if (doZoom && cardView) {
            // ---- Card tap -> App (4.9.0): NO zoom of our own. The tapped card becomes
            //      the full screen in the SAME frame the overlay appears. The overlay
            //      (now ABOVE SpringBoard's own launch-transition containers) stays
            //      opaque until the switcher window is truly gone — i.e. until the
            //      native card->app zoom underneath has fully finished — then one soft
            //      0.22s dissolve into the live app. No flash, no second zoom.
            gVFExitAnimator = nil;
            cardView.frame = swin.bounds;
            cardView.layer.cornerRadius = 0.0;
            VFStartExitPoll(token, swin, CFAbsoluteTimeGetCurrent() + 2.0, ^{
                if (token != gVFExitToken) return;
                [UIView animateWithDuration:0.22 delay:0.0
                                    options:(UIViewAnimationOptionCurveEaseInOut | UIViewAnimationOptionBeginFromCurrentState)
                                 animations:^{
                    cardView.alpha = 0.0;
                } completion:^(BOOL finished) {
                    if (token == gVFExitToken) VFFinishExitOverlay();
                }];
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.6 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    if (token != gVFExitToken) return;
                    VFFinishExitOverlay();
                    
                });
            });
        } else {
            // ---- Blank tap / Home / clear-all (4.9.0): hold the frozen grid opaque
            //      until the native home transition is over, THEN play the silky
            //      S-curve retreat + fade. Nothing native can leak through the edges.
            VFStartExitPoll(token, swin, CFAbsoluteTimeGetCurrent() + 2.0, ^{
                if (token != gVFExitToken) return;
                gVFExitAnimator = [[UIViewPropertyAnimator alloc]
                    initWithDuration:0.42
                       controlPoint1:CGPointMake(0.30, 0.0)
                       controlPoint2:CGPointMake(0.20, 1.0)
                          animations:^{
                    sheet.transform = CGAffineTransformMakeScale(0.92, 0.92);
                    sheet.alpha = 0.0;
                }];
                [gVFExitAnimator addCompletion:^(UIViewAnimatingPosition pos) {
                    if (token != gVFExitToken) return;
                    VFFinishExitOverlay();
                    
                }];
                [gVFExitAnimator startAnimation];
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.0 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    if (token != gVFExitToken) return;
                    VFFinishExitOverlay();
                    
                });
            });
        }
    } else {
        VFFinishExitOverlay();
    }
    return YES;
}

#pragma mark - Tap / swipe gesture proxy

@interface VFTapProxy : NSObject <UIGestureRecognizerDelegate>
+ (instancetype)shared;
- (void)handleTap:(UITapGestureRecognizer *)g;
- (void)handleCardPan:(UIPanGestureRecognizer *)pan;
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
    return gEnabled && !gClearing && !gVFExiting && !gVFInNativeToApp;
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gestureRecognizer
shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer *)otherGestureRecognizer {
    // Our host-level and window-level taps (and the card pan) may all run together;
    // handleTap dedupes and ignores taps right after a pan.
    return YES;
}

- (void)handleTap:(UITapGestureRecognizer *)g {
    UIView *host = gVFHostView;
    if (!host || !host.window) return;
    if (!gEnabled || gClearing || gVFExiting || gVFInNativeToApp) return;
    double nowTap = CFAbsoluteTimeGetCurrent();
    if (nowTap - gVFLastTapHandled < 0.05) return;   // same tap seen by two recognizers
    CGPoint p = [g locationInView:host];
    if (!CGRectContainsPoint(host.bounds, p)) return;
    UIView *hit = [host hitTest:p withEvent:nil];
    if (hit && [[VFHUD shared] isHUDView:hit]) return;
    if (gVFPanActive || (nowTap - gVFLastPanEnd) < 0.30) {
        
        return;
    }
    if (!VFSwitcherCanExit()) return;
    gVFLastTapHandled = nowTap;

    // Only a real visible card container opens an app. Blank space (including the gaps
    // between cards and the icon/name band) returns to Home.
    NSInteger idx = VFCardIndexAtTapPoint(host, p);
    if (idx >= 0) {
        VFOpenCardAtIndex(idx);
        return;
    }
    id coord = VFCoordinator();
    SEL ds = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
    if (coord && [coord respondsToSelector:ds]) {
        
        @try { ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, ds, YES); }
        @catch (NSException *e) {  }
    }
}

- (void)handleCardPan:(UIPanGestureRecognizer *)pan {
    UIView *v = pan.view;
    if (!v || gClearing) return;
    if (gVFExiting || gVFInNativeToApp || !VFAuthSwitcherVisible(v)) { VFCancelPanOverlay(); return; }

    UIWindow *win = v.window;
    CGPoint t = [pan translationInView:win ?: v];
    CGFloat dx = t.x;
    CGFloat dy = t.y;
    UIGestureRecognizerState st = pan.state;

    if (st == UIGestureRecognizerStateBegan) {
        VFCancelPanOverlay();               // also finishes a pending snap-back overlay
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
        return;
    }

    if (st == UIGestureRecognizerStateChanged) {
        if (gVFPanMode == 0) {
            // Direction lock: the first unambiguous axis decides the whole gesture.
            if (fabs(dy) > 12.0 && fabs(dy) > fabs(dx)) {
                gVFPanMode = 2;               // vertical scroll -> leave it to the system
                gVFPanActive = NO;
                return;
            }
            if (fabs(dx) > 10.0 && fabs(dx) >= fabs(dy)) {
                gVFPanMode = 1;               // horizontal delete gesture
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
            CGFloat prog = MIN(1.0, fabs(dx) / 140.0);
            CGFloat sc = 1.0 + 0.02 * prog;
            gVFPanOverlay.transform = CGAffineTransformMakeScale(sc, sc);
        }
        return;
    }

    if (st == UIGestureRecognizerStateEnded || st == UIGestureRecognizerStateCancelled) {
        int mode = gVFPanMode;
        NSInteger target = gVFPanIdx;
        CGFloat finalDX = dx;

        BOOL commit = NO;
        if (mode == 1 && st == UIGestureRecognizerStateEnded && target >= 0) {
            commit = (fabs(finalDX) >= 40.0);
            if (!commit && fabs(finalDX) > 18.0) {
                CGPoint vel = [pan velocityInView:win ?: v];
                commit = (fabs(vel.x) > 250.0);
            }
        }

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
            // Drop the overlay, unhide the real card + header, then SpringBoard's native
            // delete animation runs from the card's real position.
            [ov removeFromSuperview];
            if (card) {
                card.alpha = (cardAlpha > 0.01) ? cardAlpha : 1.0;
                card.layer.opacity = 1.0f;
            }
            if (hdr) {
                hdr.alpha = (hdrAlpha > 0.01) ? hdrAlpha : 1.0;
                hdr.layer.opacity = 1.0f;
            }
            
            VFKillCardAtIndex(target);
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
                [UIView animateWithDuration:0.18 delay:0.0
                                    options:(UIViewAnimationOptionCurveEaseOut | UIViewAnimationOptionBeginFromCurrentState)
                                 animations:^{
                    wov.center = home;
                    wov.transform = CGAffineTransformIdentity;
                    wov.alpha = 1.0;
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
        VFCancelPanOverlay();
    }
}
@end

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

static CGFloat VFCurrentOffsetY(SBMixedGridSwitcherModifier *m) {
    if ([m respondsToSelector:@selector(scrollViewContentOffset)]) {
        return [m scrollViewContentOffset].y;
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
    if (gVFTrollPadGrid || gVFInNativeToApp || gVFNativeHomeExit) return NO;
    if (VFIsHUDView(sv)) return NO;            // HUD's own debug UITextView lives under the switcher host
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

static void VFConfigureSwitcherScrollView(UIScrollView *sv) {
    if (gVFTrollPadGrid) return;
    if (!sv || gVFExiting) return;
    if (sv.pagingEnabled != NO) sv.pagingEnabled = NO;
    if (sv.alwaysBounceVertical != YES) sv.alwaysBounceVertical = YES;
    if (sv.alwaysBounceHorizontal != NO) sv.alwaysBounceHorizontal = NO;
    if (sv.showsVerticalScrollIndicator != NO) sv.showsVerticalScrollIndicator = NO;
    if (sv.showsHorizontalScrollIndicator != NO) sv.showsHorizontalScrollIndicator = NO;
    if (sv.scrollEnabled != YES) sv.scrollEnabled = YES;
    if (sv.directionalLockEnabled != YES) sv.directionalLockEnabled = YES;
    if (!UIEdgeInsetsEqualToEdgeInsets(sv.contentInset, UIEdgeInsetsZero)) {
        sv.contentInset = UIEdgeInsetsZero;
    }

    CGRect b = [UIScreen mainScreen].bounds;
    NSUInteger count = gVFCachedCount;
    if (count == 0) return;
    VFLayout L = VFLayoutMake(count, b, 26.0, gVFNativeScale);
    CGSize want = CGSizeMake(L.bounds.size.width, L.contentH);
    if (fabs(sv.contentSize.width - want.width) > 0.5 || fabs(sv.contentSize.height - want.height) > 0.5) {
        sv.contentSize = want;
        
    }
    if (fabs(sv.contentOffset.x) > 0.5) {
        CGPoint p = sv.contentOffset;
        p.x = 0.0;
        sv.contentOffset = p;
    }
}

static void VFConfigureScrollViewsInView(UIView *v, int depth) {
    if (!v || depth > 8) return;
    if (VFIsHUDView(v)) return;
    if ([v isKindOfClass:[UIScrollView class]]) {
        UIScrollView *sv = (UIScrollView *)v;
        if (VFIsSwitcherScrollView(sv)) VFConfigureSwitcherScrollView(sv);
    }
    for (UIView *sub in v.subviews) {
        VFConfigureScrollViewsInView(sub, depth + 1);
    }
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
    if (gVFTrollPadGrid) return 0.35;
    return %orig;
}
- (double)appExposeNonFloatingSingleRowScale { return SettingsScaledAppExposeValue(%orig); }
- (double)appExposeNonFloatingDoubleRowScale { return SettingsScaledAppExposeValue(%orig); }
- (double)appExposeFloatingDoubleRowScale { return SettingsScaledAppExposeValue(%orig); }
- (double)gridSwitcherHorizontalInterpageSpacingPortrait {
    if (gVFTrollPadGrid) return 26.0;
    double value = %orig; if (gEnabled) value *= SpacingMultiplier(NO); return value;
}
- (double)gridSwitcherVerticalNaturalSpacingPortrait {
    if (gVFTrollPadGrid) return 42.0;
    double value = %orig; if (gEnabled) value *= SpacingMultiplier(YES); return value;
}
- (double)gridSwitcherHorizontalInterpageSpacingLandscape {
    if (gVFTrollPadGrid) return 10.0;
    double value = %orig; if (gEnabled) value *= SpacingMultiplier(NO); return value;
}
- (double)gridSwitcherVerticalNaturalSpacingLandscape {
    if (gVFTrollPadGrid) return 40.0;
    double value = %orig; if (gEnabled) value *= SpacingMultiplier(YES); return value;
}
- (double)spacingBetweenLeadingEdgeAndIcon {
    if (gVFTrollPadGrid) return 8.0;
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
%hook SBMixedGridSwitcherModifier

- (double)_cardCornerRadiusInSwitcher {
    if (gEnabled) return cornerRadius;
    return %orig;
}

- (double)scaleForIndex:(unsigned long long)index {
    if (gEnabled && !gVFTrollPadGrid) return gVFNativeScale;
    return %orig(index);
}

- (CGRect)frameForIndex:(unsigned long long)index {
    if (!gEnabled || gVFTrollPadGrid) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return CGRectZero;
    CGFloat oy = VFCurrentOffsetY(self);
    gVFLastGridOffsetY = oy;
    gVFHasGridOffset = YES;
    CGRect f = VFCardFrame(L, (NSUInteger)index, oy);
    
    return f;
}

- (CGRect)scaledFrameForIndex:(unsigned long long)index {
    if (!gEnabled || gVFTrollPadGrid) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return CGRectZero;
    return VFCellFrame(L, (NSUInteger)index, VFCurrentOffsetY(self));
}

- (CGRect)_frameForIndex:(unsigned long long)index applyScrollViewContentOffset:(BOOL)apply {
    if (!gEnabled || gVFTrollPadGrid) return %orig(index, apply);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return CGRectZero;
    CGFloat oy = apply ? VFCurrentOffsetY(self) : 0.0;
    return VFCardFrame(L, (NSUInteger)index, oy);
}

- (NSRange)_visibleAppLayoutRangeForContentOffset:(CGPoint)offset {
    if (!gEnabled || gVFTrollPadGrid) return %orig(offset);
    return VFVisibleRangeForOffset(self, offset);
}

- (NSRange)_visibleAppLayoutRangeForContentOffset:(CGPoint)offset lastVisibleIndex:(unsigned long long)last {
    if (!gEnabled || gVFTrollPadGrid) return %orig(offset, last);
    return VFVisibleRangeForOffset(self, offset);
}

- (NSRange)rangeOfVisibleAppLayouts {
    if (!gEnabled || gVFTrollPadGrid) return %orig;
    return VFVisibleRangeForOffset(self, CGPointMake(0.0, VFCurrentOffsetY(self)));
}

- (BOOL)isIndexVisible:(unsigned long long)index {
    if (!gEnabled || gVFTrollPadGrid) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return NO;
    return CGRectIntersectsRect(VFCellFrame(L, (NSUInteger)index, VFCurrentOffsetY(self)), L.bounds);
}

- (BOOL)isIndexFullyVisible:(unsigned long long)index {
    if (!gEnabled || gVFTrollPadGrid) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return NO;
    return CGRectContainsRect(L.bounds, VFCellFrame(L, (NSUInteger)index, VFCurrentOffsetY(self)));
}

- (unsigned long long)_indexOfLeadingCard {
    if (!gEnabled || gVFTrollPadGrid) return %orig;
    NSRange r = VFVisibleRangeForOffset(self, CGPointMake(0.0, VFCurrentOffsetY(self)));
    if (r.length == 0) return 0;
    return (unsigned long long)r.location;
}

- (unsigned long long)_numberOfOffScreenTrailingFullScreenCardsForContentOffset:(CGPoint)offset {
    if (!gEnabled || gVFTrollPadGrid) return %orig(offset);
    NSUInteger count = VFModifierCount(self);
    NSRange r = VFVisibleRangeForOffset(self, offset);
    if (r.length == 0) return 0;
    NSUInteger end = r.location + r.length;
    return end < count ? (count - end) : 0;
}

- (CGPoint)contentOffsetForIndex:(unsigned long long)index alignment:(long long)alignment {
    if (!gEnabled || gVFTrollPadGrid) return %orig(index, alignment);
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

%end

// ---- Scroll view hooks (vertical continuous scrolling) ----
static BOOL VFIsSwitcherScroll(UIScrollView *sv) {
    if (!sv) return NO;
    if (gVFTrollPadGrid || gVFInNativeToApp || gVFNativeHomeExit) return NO;
    NSString *cn = NSStringFromClass([sv class]);
    return [cn containsString:@"Switcher"] && [cn containsString:@"ScrollView"];
}

%hook UIScrollView

- (void)setContentSize:(CGSize)contentSize {
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self) && gVFCachedCount > 0) {
        VFLayout L = VFLayoutMake(gVFCachedCount, [UIScreen mainScreen].bounds, 26.0, gVFNativeScale);
        contentSize = CGSizeMake(L.bounds.size.width, L.contentH);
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
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) b = YES;
    %orig(b);
}

- (void)setScrollEnabled:(BOOL)enabled {
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) enabled = YES;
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
        if (!self.alwaysBounceVertical) self.alwaysBounceVertical = YES;
        if (self.alwaysBounceHorizontal) self.alwaysBounceHorizontal = NO;
        if (!UIEdgeInsetsEqualToEdgeInsets(self.contentInset, UIEdgeInsetsZero)) self.contentInset = UIEdgeInsetsZero;
        if (fabs(self.contentOffset.x) > 0.5) {
            CGPoint p = self.contentOffset;
            p.x = 0.0;
            self.contentOffset = p;
        }
        if (gVFCachedCount > 0) {
            VFLayout L = VFLayoutMake(gVFCachedCount, [UIScreen mainScreen].bounds, 26.0, gVFNativeScale);
            CGSize want = CGSizeMake(L.bounds.size.width, L.contentH);
            if (fabs(self.contentSize.width - want.width) > 0.5 || fabs(self.contentSize.height - want.height) > 0.5) {
                self.contentSize = want;
            }
        }
    }
}

%end

// Card containers stay inert to SpringBoard's own gestures (no lift / reorder); the only
// pan they accept is VFlow's horizontal swipe-to-delete. Native tap recognizers inside
// the switcher are disabled as well so our tap recognizer is the single tap authority.
static void VFApplyVerticalDragLock(UIView *root) {
    if (gVFTrollPadGrid) return;
    if (!root || !gEnabled || gVFExiting) return;

    NSMutableSet *protectedPans = [NSMutableSet set];
    NSMutableArray *queue = [NSMutableArray arrayWithObject:root];
    int visited = 0;
    while (queue.count > 0 && visited < 1000) {
        UIView *v = queue.lastObject; [queue removeLastObject]; visited++;
        if (VFIsHUDView(v)) continue;
        if ([v isKindOfClass:[UIScrollView class]] && !VFViewIsInCard(v, root)) {
            UIGestureRecognizer *sp = ((UIScrollView *)v).panGestureRecognizer;
            if (sp) [protectedPans addObject:[NSValue valueWithNonretainedObject:sp]];
        }
        for (UIView *sub in v.subviews) [queue addObject:sub];
    }

    queue = [NSMutableArray arrayWithObject:root];
    visited = 0;
    int addedPans = 0, disabled = 0, disabledTaps = 0;
    while (queue.count > 0 && visited < 1000) {
        UIView *v = queue.lastObject; [queue removeLastObject]; visited++;
        if (VFIsHUDView(v)) continue;
        NSString *cn = NSStringFromClass([v class]);
        BOOL inCard = VFViewIsInCard(v, root);
        if (VFIsCardContainerClass(cn) && !objc_getAssociatedObject(v, "VFlowPan")) {
            objc_setAssociatedObject(v, "VFlowPan", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            UIPanGestureRecognizer *pan = [[UIPanGestureRecognizer alloc] initWithTarget:[VFTapProxy shared] action:@selector(handleCardPan:)];
            pan.delegate = [VFTapProxy shared];
            pan.cancelsTouchesInView = NO;
            objc_setAssociatedObject(pan, "VFlowOwned", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            [v addGestureRecognizer:pan];
            addedPans++;
        }
        if (inCard && [v isKindOfClass:[UIScrollView class]]) {
            UIScrollView *sv = (UIScrollView *)v;
            if (sv.scrollEnabled) { sv.scrollEnabled = NO; disabled++; }
        }
        for (UIGestureRecognizer *gr in v.gestureRecognizers) {
            if ([protectedPans containsObject:[NSValue valueWithNonretainedObject:gr]]) continue;
            if (objc_getAssociatedObject(gr, "VFlowOwned")) continue;
            if (!gr.enabled) continue;
            if (inCard) {
                gr.enabled = NO;
                disabled++;
            } else if ([gr isKindOfClass:[UITapGestureRecognizer class]]) {
                // native blank/card tap recognizers (e.g. on SBFluidSwitcherContentView)
                gr.enabled = NO;
                disabledTaps++;
            }
        }
        for (UIView *sub in v.subviews) [queue addObject:sub];
    }
    if (addedPans || disabled || disabledTaps) {
        
    }
}

// SpringBoard re-applies alpha on card containers during its layout passes; intercept
// the assignment while the card / header is hidden by our swipe overlay (otherwise the
// real card would flash under the overlay).
%hook SBReusableSnapshotItemContainer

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

// Attach our tap recognizers: one on the switcher host view and one on the switcher
// window, so a tap on any blank area (including the gaps between cards) always reaches
// handleTap. Both are deduped in handleTap.
static void VFEnsureTapRecognizers(UIView *host) {
    if (!host) return;
    if (!objc_getAssociatedObject(host, "VFlowTap")) {
        objc_setAssociatedObject(host, "VFlowTap", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        UITapGestureRecognizer *tap = [[UITapGestureRecognizer alloc] initWithTarget:[VFTapProxy shared] action:@selector(handleTap:)];
        tap.numberOfTapsRequired = 1;
        tap.numberOfTouchesRequired = 1;
        tap.delegate = [VFTapProxy shared];
        tap.cancelsTouchesInView = NO;
        objc_setAssociatedObject(tap, "VFlowOwned", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [host addGestureRecognizer:tap];
    }
    UIWindow *win = host.window;
    if (win && !objc_getAssociatedObject(win, "VFlowWinTap")) {
        objc_setAssociatedObject(win, "VFlowWinTap", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        UITapGestureRecognizer *tap = [[UITapGestureRecognizer alloc] initWithTarget:[VFTapProxy shared] action:@selector(handleTap:)];
        tap.numberOfTapsRequired = 1;
        tap.numberOfTouchesRequired = 1;
        tap.delegate = [VFTapProxy shared];
        tap.cancelsTouchesInView = NO;
        objc_setAssociatedObject(tap, "VFlowOwned", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [win addGestureRecognizer:tap];
    }
}

static void VFTuneTrollPadGrid(UIView *root) {
    if (!root || !gVFTrollPadGrid) return;
    NSMutableArray *q = [NSMutableArray arrayWithObject:root];
    int n = 0, logged = 0;
    while (q.count && n < 2500) {
        UIView *v = q.firstObject; [q removeObjectAtIndex:0]; n++;
        NSString *cn = NSStringFromClass([v class]);
        BOOL interesting = ([cn containsString:@"ItemContainer"] || [cn containsString:@"Header"] || [cn isEqualToString:@"SBAppSwitcherScrollView"]);
        if (interesting && logged < 24 && !v.hidden) {
            CGRect wr = [v convertRect:v.bounds toView:root.window];
            if (wr.size.width > 1 && wr.size.height > 1 && CGRectIntersectsRect(wr, root.bounds)) {
                logged++;
                if ([v isKindOfClass:[UIScrollView class]]) {
                    UIScrollView *sv = (UIScrollView *)v;
                    VFLog(@"  GRID-V %@ f=(%.0f,%.0f %.0fx%.0f) off=%.0f size=%.0f", cn,
                          wr.origin.x, wr.origin.y, wr.size.width, wr.size.height, sv.contentOffset.x, sv.contentSize.width);
                } else {
                    VFLog(@"  GRID-V %@ f=(%.0f,%.0f %.0fx%.0f) a=%.2f", cn,
                          wr.origin.x, wr.origin.y, wr.size.width, wr.size.height, v.alpha);
                }
            }
        }
        for (UIView *sub in v.subviews) [q addObject:sub];
    }
}

// 4.44 diagnostic: entity Home button event sequence (no behavior change).
%hook SBUIController
- (BOOL)clickedMenuButton {
    gVFHomeSeq++;
    VFLog(@"HOME #%lu clickedMenuButton self=%p", (unsigned long)gVFHomeSeq, self);
    VFLogStack(@"HOME-STACK", 8);
    return %orig;
}
- (BOOL)handleHomeButtonSinglePressUp {
    gVFHomeSeq++;
    VFLog(@"HOME #%lu handleHomeButtonSinglePressUp self=%p", (unsigned long)gVFHomeSeq, self);
    VFLogStack(@"HOME-STACK", 8);
    return %orig;
}
- (BOOL)handleHomeButtonDoublePressDown {
    gVFHomeSeq++;
    VFLog(@"HOME #%lu handleHomeButtonDoublePressDown (down) self=%p", (unsigned long)gVFHomeSeq, self);
    return %orig;
}
- (BOOL)handleHomeButtonSinglePressUpWithSourceType:(long long)type {
    VFLog(@"HOME-UP seq=%lu handleHomeButtonSinglePressUpWithSourceType type=%lld self=%p", (unsigned long)gVFHomeSeq, type, self);
    return %orig;
}
- (BOOL)handleMenuDoubleTap {
    gVFHomeSeq++;
    VFLog(@"HOME #%lu handleMenuDoubleTap self=%p", (unsigned long)gVFHomeSeq, self);
    return %orig;
}
%end

%hook SpringBoard
- (void)_simulateHomeButtonPress {
    gVFHomeSeq++;
    VFLog(@"HOME #%lu _simulateHomeButtonPress self=%p", (unsigned long)gVFHomeSeq, self);
    %orig;
}
%end

%hook SBFluidSwitcherViewController

- (BOOL)isDevicePad {
    if (gEnabled) return YES;
    return %orig;
}

- (void)viewWillAppear:(BOOL)animated {
    VFLog(@"LIFE viewWillAppear homeSeq=%lu exiting=%d replaying=%d native=%d burstGuard=%d", (unsigned long)gVFHomeSeq, gVFExiting, gVFReplaying, gVFInNativeToApp, gVFBurstGuard);
    if (gEnabled && !gVFExiting) VFRestoreDeferredViews();
    if (gEnabled && gVFTrollPadGrid) {
        gVFTrollPadGrid = NO;
        VFLog(@"LIFE restore vertical layout for fresh appearance");
    }
    if (gEnabled && gVFExiting && !gVFReplaying) {
        gVFBurstGuard = YES;
        VFLog(@"LIFE viewWillAppear during exit -> burst phantom detected");
    }
    if (gEnabled) gVFHostView = self.view;
    [[VFHUD shared] setVisible:NO];
    %orig;
}

- (void)viewDidAppear:(BOOL)animated {
    %orig;
    if (!gEnabled) return;
    VFLog(@"LIFE viewDidAppear homeSeq=%lu exiting=%d replaying=%d native=%d burstGuard=%d", (unsigned long)gVFHomeSeq, gVFExiting, gVFReplaying, gVFInNativeToApp, gVFBurstGuard);
    if (gEnabled && gVFTrollPadGrid && !gVFExiting) { gVFTrollPadGrid = NO; VFLog(@"LIFE force vertical layout at viewDidAppear"); }
    if (!gVFReplaying && (gVFExiting || gVFBurstGuard)) {
        if (gVFExiting) gVFBurstGuard = YES;
        else gVFBurstGuard = NO;
        VFLog(@"LIFE viewDidAppear suppressed (rapid Home burst): exiting=%d", gVFExiting);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.015 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            VFLog(@"LIFE burst force-close firing original nonanimated dismiss");
            gVFReplaying = YES;
            @try {
                id coord = VFCoordinator();
                SEL s1 = NSSelectorFromString(@"dismissAllSwitchersNoninteractivelyAnimated:");
                if (coord && [coord respondsToSelector:s1])
                    ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, s1, NO);
            } @catch (NSException *e) {}
            gVFReplaying = NO;
        });
        return;
    }
    // 4.11: a fresh switcher appearance always starts from a clean slate — drop any
    // leftover overlay / transition flags from an interrupted exit (fixes the rare
    // "card stuck on top of the app" and quick re-open being dismissed again).
    gVFNativeTransEnded = NO;
    if (gVFNativeHomeExit) { VFLog(@"LIFE reset nativeHomeExit at fresh appear"); gVFNativeHomeExit = NO; gSpoofPadIdiom = NO; }
    if (gVFInNativeToApp) {
        // user re-opened the switcher while SpringBoard's native toApp transition was
        // still in flight — drop its watchdog so it cannot tear down this fresh switcher.
        
    }
    gVFInNativeToApp = NO;
    if (gVFNativePollTimer) { dispatch_source_cancel(gVFNativePollTimer); gVFNativePollTimer = nil; }
    if (!gVFExiting && (gVFExitWindow || gVFExitSheet)) VFFinishExitOverlay();
    gVFHostView = self.view;
    VFLoadPrefs();
    double now = CFAbsoluteTimeGetCurrent();
    double dt = now - gLastDisappearTime;

    VFCancelPanOverlay();
    
    if (gVFTrollPadGrid) {
        [[VFHUD shared] setVisible:NO];
        VFLog(@"LIFE vertical grid mode 4.50 (toggleMain intercept + eased collapse)");
        VFTuneTrollPadGrid(self.view);
        return;
    }
    VFEnsureTapRecognizers(self.view);
    VFConfigureScrollViewsInView(self.view, 0);
    [[VFHUD shared] setVisible:NO];
    [[VFHUD shared] attachToView:self.view];
    VFApplyVerticalDragLock(self.view);
    __weak UIView *wv = self.view;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.25 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        UIView *hv = wv;
        if (gEnabled && !gVFExiting && hv) VFApplyVerticalDragLock(hv);
    });
}

- (void)viewDidLayoutSubviews {
    %orig;
    if ([VFHUD shared].hostView == self.view) [[VFHUD shared] layoutHUD];
    if (gEnabled && !gVFExiting && !gVFNativeHomeExit) {
        double now = CFAbsoluteTimeGetCurrent();
        if (now - gVFLastDragLockPass >= 0.25) {
            gVFLastDragLockPass = now;
            VFApplyVerticalDragLock(self.view);
        }
    }
}

- (void)viewWillDisappear:(BOOL)animated {
    VFLog(@"LIFE viewWillDisappear homeSeq=%lu exiting=%d replaying=%d native=%d", (unsigned long)gVFHomeSeq, gVFExiting, gVFReplaying, gVFInNativeToApp);
    VFLog(@"LIFE viewWillDisappear flags: nativeHomeExit=%d", gVFNativeHomeExit);
    if (!gVFExiting && !gVFReplaying) VFLogStack(@"VANISH-STACK", 12);
    gLastDisappearTime = CFAbsoluteTimeGetCurrent();
    [[VFHUD shared] setVisible:NO];
    %orig;
}

- (void)viewDidDisappear:(BOOL)animated {
    %orig;
    VFLog(@"LIFE viewDidDisappear homeSeq=%lu exiting=%d replaying=%d native=%d", (unsigned long)gVFHomeSeq, gVFExiting, gVFReplaying, gVFInNativeToApp);
    if (gVFNativeHomeExit) { VFLog(@"LIFE reset nativeHomeExit at didDisappear"); gVFNativeHomeExit = NO; gSpoofPadIdiom = NO; }
    if (gVFInNativeToApp) gVFNativeTransEnded = YES;
    VFCancelPanOverlay();
    gLastDisappearTime = CFAbsoluteTimeGetCurrent();
    [[VFHUD shared] setVisible:NO];
}

%end


@interface VFRestoreEntry : NSObject
@property (nonatomic, weak) UIView *view;
@property (nonatomic) CGAffineTransform transform;
@property (nonatomic) CGFloat alpha;
@end
@implementation VFRestoreEntry
@end
static NSMutableArray *gVFDeferredRestore = nil;
static void VFCenterExitReplay(id coord) {
    gVFReplaying = YES;
    @try {
        SEL s = NSSelectorFromString(@"dismissAllSwitchersNoninteractivelyAnimated:");
        if (coord && [coord respondsToSelector:s])
            ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, s, NO);
    } @catch (NSException *e) {}
    gVFReplaying = NO;
}
static void VFRestoreDeferredViews(void) {
    if (!gVFDeferredRestore.count) return;
    NSUInteger n = 0;
    for (VFRestoreEntry *e in gVFDeferredRestore) {
        UIView *v = e.view;
        if (!v) { VFLog(@"CENTER-EXIT restore entry deallocated"); continue; }
        BOOL inHost = (gVFHostView && [v isDescendantOfView:gVFHostView]);
        VFLog(@"CENTER-EXIT restore %@ addr=%p inHost=%d sup=%s alpha=%.2f homeSeq=%lu",
              NSStringFromClass([v class]), v, inHost,
              v.superview ? class_getName([v.superview class]) : "nil",
              v.alpha, (unsigned long)gVFHomeSeq);
        v.transform = e.transform;
        v.alpha = e.alpha;
        n++;
    }
    VFLog(@"CENTER-EXIT deferred restore views=%lu homeSeq=%lu", (unsigned long)n, (unsigned long)gVFHomeSeq);
    (void)n;
    [gVFDeferredRestore removeAllObjects];
}

// 4.41: layout-agnostic Home exit. Animate the visible native card views (no snapshot)
// toward screen center, then replay SpringBoard's own non-animated teardown. This avoids
// the vertical-layout vs native-page mismatch and ignores repeated Home presses mid-exit.
static BOOL VFCollapseExitAndDismiss(id coord) {
    if (gVFExiting) return YES;
    UIView *host = gVFHostView;
    if (!host || !host.window) {
        VFLog(@"CENTER-EXIT no host -> nonanimated cleanup");
        gVFExiting = YES;
        VFCenterExitReplay(coord);
        gVFExiting = NO;
        return YES;
    }
    CGRect winB = host.window.bounds;
    NSMutableArray *cards = [NSMutableArray array];
    NSMutableArray *headers = [NSMutableArray array];
    NSMutableArray *q = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (q.count && visited < 1600) {
        UIView *v = q.lastObject; [q removeLastObject]; visited++;
        if (VFIsHUDView(v)) continue;
        NSString *cn = NSStringFromClass([v class]);
        if ([cn containsString:@"ItemContainerHeaderView"]) {
            CGRect r = [v convertRect:v.bounds toView:host.window];
            if (!v.hidden && v.alpha > 0.05 && r.size.width > 4 && r.size.height > 2 && CGRectIntersectsRect(r, winB))
                [headers addObject:v];
        } else if (VFIsCardContainerClass(cn)) {
            CGRect r = [v convertRect:v.bounds toView:host.window];
            if (!v.hidden && v.alpha > 0.05 && r.size.width > 20 && r.size.height > 20 && CGRectIntersectsRect(r, winB)) {
                BOOL nested = NO;
                UIView *a = v.superview; int h = 0;
                while (a && h < 6) {
                    if (VFIsCardContainerClass(NSStringFromClass([a class]))) { nested = YES; break; }
                    a = a.superview; h++;
                }
                if (!nested) [cards addObject:v];
            }
        }
        for (UIView *sub in v.subviews) [q addObject:sub];
    }
    if (cards.count == 0) {
        // 4.42: rapid repeated Home after a completed exit: cards are already collapsed
        // (alpha 0, restore deferred). Never fall back to the native animated path.
        VFLog(@"CENTER-EXIT no visible cards (pendingRestore=%lu) homeSeq=%lu -> nonanimated cleanup", (unsigned long)gVFDeferredRestore.count, (unsigned long)gVFHomeSeq);
        gVFExiting = YES;
        VFCenterExitReplay(coord);
        gVFExiting = NO;
        return YES;
    }
    VFLog(@"CENTER-EXIT start cards=%lu headers=%lu homeSeq=%lu", (unsigned long)cards.count, (unsigned long)headers.count, (unsigned long)gVFHomeSeq);
    gVFExiting = YES;
    CGPoint center = CGPointMake(CGRectGetMidX(host.bounds), CGRectGetMidY(host.bounds));
    if (!gVFDeferredRestore) gVFDeferredRestore = [NSMutableArray array];
    for (UIView *v in cards) {
        VFRestoreEntry *e = [VFRestoreEntry new]; e.view = v; e.transform = v.transform; e.alpha = v.alpha;
        [gVFDeferredRestore addObject:e];
        VFLog(@"CENTER-EXIT card %@", NSStringFromClass([v class]));
    }
    for (UIView *hv in headers) {
        VFRestoreEntry *e = [VFRestoreEntry new]; e.view = hv; e.transform = hv.transform; e.alpha = hv.alpha;
        [gVFDeferredRestore addObject:e];
    }
    for (UIView *v in cards) {
        UIView *sup = v.superview;
        CGPoint target = sup ? [host convertPoint:center toView:sup] : v.center;
        CGFloat dx = target.x - v.center.x;
        CGFloat dy = target.y - v.center.y;
        CGAffineTransform t0 = v.transform;
        CGAffineTransform t1 = CGAffineTransformConcat(CGAffineTransformMakeTranslation(dx, dy),
                                                      CGAffineTransformConcat(CGAffineTransformMakeScale(0.18, 0.18), t0));
        // 4.46: accelerate toward center (native dismiss feel) and fade near the end,
        // so cards stay readable during most of the converge instead of ghosting early.
        [UIView animateWithDuration:0.28 delay:0 options:UIViewAnimationOptionCurveEaseIn | UIViewAnimationOptionBeginFromCurrentState | UIViewAnimationOptionAllowUserInteraction animations:^{
            v.transform = t1;
        } completion:nil];
        [UIView animateWithDuration:0.15 delay:0.11 options:UIViewAnimationOptionCurveEaseIn | UIViewAnimationOptionBeginFromCurrentState | UIViewAnimationOptionAllowUserInteraction animations:^{
            v.alpha = 0.0;
        } completion:nil];
    }
    for (UIView *hv in headers) {
        [UIView animateWithDuration:0.16 delay:0.02 options:UIViewAnimationOptionCurveEaseIn | UIViewAnimationOptionBeginFromCurrentState | UIViewAnimationOptionAllowUserInteraction animations:^{
            hv.alpha = 0.0;
        } completion:nil];
    }
    __weak UIView *wh = host;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.29 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        (void)wh;
        VFCenterExitReplay(coord);
        // Do NOT restore alpha/transform here: SpringBoard may still keep one focused
        // container alive briefly and restoring would resurrect it on Home. Restore is
        // deferred to the next viewWillAppear instead.
        gVFExiting = NO;
        VFLog(@"CENTER-EXIT finished (restore deferred) homeSeq=%lu", (unsigned long)gVFHomeSeq);
    });
    return YES;
}

%hook SBMainSwitcherControllerCoordinator

// Every switcher->app / Home-button dismiss funnels through these three selectors.
// When the switcher is on screen we take over: VFStartExit freezes the frame, replays
// the SAME selector non-animated (gVFReplaying -> straight to the original) and plays
// our own exit.
- (BOOL)_dismissSwitcherNoninteractivelyToAppLayout:(id)layout dismissFloatingSwitcher:(BOOL)floating animated:(BOOL)animated {
    VFLog(@"HOOK dismissToApp: homeSeq=%lu anim=%d replaying=%d exiting=%d native=%d clearing=%d canExit=%d", (unsigned long)gVFHomeSeq, animated, gVFReplaying, gVFExiting, gVFInNativeToApp, gClearing, VFSwitcherCanExit());
    if (gVFReplaying) return %orig(layout, floating, animated);
    if (gEnabled && !gVFExiting && !gVFInNativeToApp && VFSwitcherCanExit()) {
        BOOL fromCardTap = (gVFPendingOpenIndex >= 0 &&
                            (CFAbsoluteTimeGetCurrent() - gVFPendingOpenStamp) < 1.2);

        // 4.15.0: non-card invocation (blank tap / Home button / clear-all).
        if (!fromCardTap && !gClearing) {
            // Switcher opened inside an app: exit into THAT app with the exact same
            // native card->app zoom as tapping its card.
            NSInteger curIdx = VFCurrentAppLayoutIndex();
            id curLayout = nil;
            if (curIdx >= 0) {
                id selfId = (id)self;
                SEL rsel = NSSelectorFromString(@"recentAppLayouts");
                if ([selfId respondsToSelector:rsel]) {
                    id arr = ((id (*)(id, SEL))objc_msgSend)(selfId, rsel);
                    if ([arr isKindOfClass:[NSArray class]] && (NSUInteger)curIdx < [arr count])
                        curLayout = arr[(NSUInteger)curIdx];
                }
            }
            if (curLayout) {
                layout = curLayout;
                gVFPendingOpenIndex = curIdx;
                gVFPendingOpenStamp = CFAbsoluteTimeGetCurrent();
                fromCardTap = YES;
            } else {
                // Opened from Home / anywhere else: app->home style shrink + fade
                // on a frozen frame until the switcher is completely gone.
                VFLog(@"VFPlayHome: 4.40 center collapse exit (toApp home)");
                if (VFCollapseExitAndDismiss(self)) return YES;
                gVFNativeHomeExit = YES;
                gSpoofPadIdiom = YES;
                return %orig(layout, floating, NO);
            }
        }

        if (fromCardTap) {
            // ---- 4.10.0: use SpringBoard's OWN crisp card->app zoom (live snapshot,
            //      native easing). No overlay, no stretched screenshot, no stuck front
            //      layer. Our scroll / gesture hooks are suspended while it runs so the
            //      native transition can actually complete. A watchdog forces the
            //      reliable non-animated teardown if it ever hangs (no lock-up).
            gVFInNativeToApp = YES;
            if (gVFNativePollTimer) { dispatch_source_cancel(gVFNativePollTimer); gVFNativePollTimer = nil; }
            id coord = self;
            dispatch_source_t t = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
            dispatch_source_set_timer(t, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.05 * NSEC_PER_SEC)),
                                      (uint64_t)(0.05 * NSEC_PER_SEC), (uint64_t)(0.02 * NSEC_PER_SEC));
            __block int ticks = 0;
            dispatch_source_set_event_handler(t, ^{
                if (!gVFInNativeToApp) {   // re-opened switcher / superseded: drop stale watchdog
                    if (gVFNativePollTimer == t) { dispatch_source_cancel(t); gVFNativePollTimer = nil; }
                    return;
                }
                ticks++;
                UIView *h = gVFHostView;
                BOOL up = h && h.window && !h.window.hidden && h.window.alpha > 0.05;
                if (gVFNativeTransEnded || !up) {
                    gVFInNativeToApp = NO;
                    gVFNativeTransEnded = NO;
                    gVFPendingOpenIndex = -1;
                    if (gVFNativePollTimer) { dispatch_source_cancel(gVFNativePollTimer); gVFNativePollTimer = nil; }
                    return;
                }
                if (ticks >= 11) {   // ~0.55s watchdog: end the in-flight native transaction ASAP
                    gVFInNativeToApp = NO;
                    gVFPendingOpenIndex = -1;
                    if (gVFNativePollTimer) { dispatch_source_cancel(gVFNativePollTimer); gVFNativePollTimer = nil; }
                    VFReplayTeardown(coord, VFExitTriggerToApp, layout, floating);
                }
            });
            gVFNativePollTimer = t;
            dispatch_resume(t);
            return %orig(layout, floating, YES);
        }

        // clear-all or unsupported context: tear down non-animated, no overlay.
        if (gVFExiting || gVFExitWindow || gVFExitSheet) VFFinishExitOverlay();
        gVFInNativeToApp = NO;
        gVFNativeTransEnded = NO;
        gVFExiting = NO;
        gVFPendingOpenIndex = -1;
        return %orig(layout, floating, NO);
    } else if (gVFExiting || gVFInNativeToApp) {
        return YES;
    }
    return %orig(layout, floating, gEnabled ? NO : animated);
}

- (void)dismissMainSwitcherNoninteractivelyAnimated:(BOOL)animated {
    VFLog(@"HOOK dismissMain: homeSeq=%lu anim=%d replaying=%d exiting=%d native=%d clearing=%d canExit=%d", (unsigned long)gVFHomeSeq, animated, gVFReplaying, gVFExiting, gVFInNativeToApp, gClearing, VFSwitcherCanExit());
    if (!gVFReplaying && gVFExiting) { VFLog(@"HOOK dismissMain: swallowed while exit overlay running"); return; }
    if (!gVFReplaying && gEnabled) {
        if (!gClearing && !gVFExiting && !gVFInNativeToApp && VFSwitcherCanExit()) {
            // 4.15.0:
            //  - blank tap / Home while an app is behind the switcher -> play the
            //    SAME native card->app zoom as tapping that app's card.
            //  - blank tap / Home while on Home (or anything else) -> app->home
            //    style shrink + fade until the switcher is completely gone.
            NSInteger curIdx = VFCurrentAppLayoutIndex();
            if (curIdx >= 0) {
                VFOpenCardAtIndex(curIdx);
                return;
            }
            VFLog(@"VFPlayHome: 4.40 center collapse exit (dismissMain home)");
            if (VFCollapseExitAndDismiss(self)) return;
            gVFNativeHomeExit = YES;
            gSpoofPadIdiom = YES;
            %orig(NO);
            return;
        }
        VFLog(@"HOOK dismissMain: fallback instant cleanup exiting=%d win=%p sheet=%p", gVFExiting, gVFExitWindow, gVFExitSheet);
        if (gVFExiting || gVFExitWindow || gVFExitSheet) VFFinishExitOverlay();
        gVFInNativeToApp = NO;
        gVFNativeTransEnded = NO;
        gVFExiting = NO;
        %orig(NO);
        return;
    }
    %orig(gEnabled ? NO : animated);
}

- (void)dismissAllSwitchersNoninteractivelyAnimated:(BOOL)animated {
    VFLog(@"HOOK dismissAll: homeSeq=%lu anim=%d replaying=%d exiting=%d native=%d clearing=%d canExit=%d", (unsigned long)gVFHomeSeq, animated, gVFReplaying, gVFExiting, gVFInNativeToApp, gClearing, VFSwitcherCanExit());
    if (!gVFReplaying && gVFExiting) { VFLog(@"HOOK dismissAll: swallowed while exit overlay running"); return; }
    if (!gVFReplaying && gEnabled) {
        if (!gClearing && !gVFExiting && !gVFInNativeToApp && VFSwitcherCanExit()) {
            NSInteger curIdx = VFCurrentAppLayoutIndex();
            if (curIdx >= 0) { VFOpenCardAtIndex(curIdx); return; }
            VFLog(@"VFPlayHome: 4.40 center collapse exit (dismissAll home)");
            if (VFCollapseExitAndDismiss(self)) return;
            gVFNativeHomeExit = YES;
            gSpoofPadIdiom = YES;
            %orig(NO);
            return;
        }
        if (gVFExiting || gVFExitWindow || gVFExitSheet) VFFinishExitOverlay();
        gVFInNativeToApp = NO;
        gVFNativeTransEnded = NO;
        gVFExiting = NO;
        %orig(NO);
        return;
    }
    %orig(gEnabled ? NO : animated);
}

// 4.45: SE3 Home button toggles the main switcher directly through this method;
// it bypasses dismissMain/dismissAll/dismissToApp completely. Intercept only when the
// switcher is visible and we are closing it from Home.
- (void)toggleMainSwitcherNoninteractivelyWithSource:(long long)source animated:(BOOL)animated windowScene:(id)windowScene {
    id sid = (id)self;
    BOOL vis = NO;
    SEL vs = NSSelectorFromString(@"isMainSwitcherVisible");
    if ([sid respondsToSelector:vs]) vis = ((BOOL (*)(id, SEL))objc_msgSend)(sid, vs);
    NSInteger curIdx = VFCurrentAppLayoutIndex();
    VFLog(@"HOOK toggleMain: homeSeq=%lu source=%lld anim=%d vis=%d canExit=%d curIdx=%ld exiting=%d replaying=%d",
          (unsigned long)gVFHomeSeq, source, animated, vis, VFSwitcherCanExit(), (long)curIdx, gVFExiting, gVFReplaying);
    if (gVFReplaying) { %orig; return; }
    if (gEnabled && gVFExiting) {
        // 4.46: repeated Home while our collapse animation is running must not start
        // SpringBoard's own toggle/dismiss transition in parallel.
        VFLog(@"HOOK toggleMain: swallowed during exit animation");
        return;
    }
    if (gEnabled && vis && !gVFInNativeToApp && !gClearing && VFSwitcherCanExit()) {
        if (curIdx >= 0) { VFOpenCardAtIndex(curIdx); return; }
        if (VFCollapseExitAndDismiss(self)) return;
    }
    %orig;
}
- (void)_toggleSwitcherTransitionValidatorAnimated:(BOOL)animated windowScene:(id)windowScene {
    VFLog(@"HOOK toggleValidator: homeSeq=%lu anim=%d exiting=%d replaying=%d", (unsigned long)gVFHomeSeq, animated, gVFExiting, gVFReplaying);
    if (!gVFReplaying && gEnabled && gVFExiting) {
        VFLog(@"HOOK toggleValidator: swallowed during exit animation");
        return;
    }
    %orig;
}
- (void)_loadContentViewControllerIfNecessaryForWindowScene:(id)windowScene {
    if (!gEnabled) {
        %orig(windowScene);
        return;
    }
    VFLoadPrefs();
    VFLog(@"HOOK loadContent: scene=%p exiting=%d win=%p sheet=%p", windowScene, gVFExiting, gVFExitWindow, gVFExitSheet);
    // _loadContent runs ONLY on a genuine open (a phantom re-presentation never reloads
    // the content view), so clear any still-fading exit overlay here.
    if (gVFExiting) VFFinishExitOverlay();
    
    gSpoofPadIdiom = YES;
    %orig(windowScene);
    gSpoofPadIdiom = NO;
    
}

%end


#if VFLOW_LOGGING
static void VFDumpMethods(const char *clsName, const char *filter1, const char *filter2) {
    Class c = objc_getClass(clsName);
    if (!c) { VFLog(@"METH %s MISSING", clsName); return; }
    unsigned int n = 0;
    Method *ms = class_copyMethodList(c, &n);
    for (unsigned int i = 0; i < n; i++) {
        const char *nm = sel_getName(method_getName(ms[i]));
        BOOL hit = (filter1 && strstr(nm, filter1)) || (filter2 && strstr(nm, filter2));
        if (hit) VFLog(@"METH %s %s", clsName, nm);
    }
    free(ms);
}
#endif
%ctor {
    @autoreleasepool {
        VFLoadPrefs();
#if VFLOW_LOGGING
        VFLog(@"==== VFlow 4.50.0 loaded pid=%d ====", (int)getpid());
        VFDumpMethods("SBHomeHardwareButton", "ome", "ress");
        VFDumpMethods("SBHomeHardwareButtonGestureRecognizerConfiguration", "ome", "ress");
        VFDumpMethods("SBUIController", "ome", "enu");
        VFDumpMethods("SBMainWorkspace", "ome", "witcher");
        VFDumpMethods("SBMainSwitcherControllerCoordinator", "ismiss", "witcher");
        VFDumpMethods("SBFluidSwitcherViewController", "ismiss", "ppear");
#endif
    }
}