// VFlow 7.0 module: capsule_chrome.inc

// VFlow 6.4.0: capsule chrome/background helpers (split from VFCapsule.inc)
static void VFCapsuleEmptyFadeResetVisuals(void) {
    gVFCapsuleEmptyFadeGen++;
    UIView *views[] = { gVFCapsuleBar, gVFCapsuleHint, gVFCapsuleArrow, gVFCapsuleClearButton,
                        gVFCapsuleMemoryLabel, gVFGearButton };
    for (unsigned i = 0; i < sizeof(views) / sizeof(views[0]); i++) {
        UIView *v = views[i];
        if (!v) continue;
        [v.layer removeAllAnimations];
        v.alpha = 1.0;
    }
    if (gVFCapsuleBar) gVFCapsuleBar.userInteractionEnabled = YES;
    if (gVFCapsuleClearButton) gVFCapsuleClearButton.userInteractionEnabled = YES;
    if (gVFGearButton) gVFGearButton.userInteractionEnabled = YES;
}

static BOOL VFCapsuleFadeOutEmptyChrome(void) {
    UIView *bar = gVFCapsuleBar;
    if (!gVFCapsuleVisible || !gVFCapsuleChromeShown || !bar || !bar.window || bar.hidden || bar.alpha <= 0.05) return NO;
    if (UIAccessibilityIsReduceMotionEnabled()) return NO;
    VFCapsuleCancelDeleteSettle();
    VFCapsuleSideAnimReset();
    VFCapsuleEmptyFadeResetVisuals();
    NSInteger gen = gVFCapsuleEmptyFadeGen;
    bar.userInteractionEnabled = NO;
    if (gVFCapsuleClearButton) gVFCapsuleClearButton.userInteractionEnabled = NO;
    if (gVFGearButton) gVFGearButton.userInteractionEnabled = NO;
    VFDiagLogf(@"CAP-EMPTY-FADE");
    __weak UIView *wbar = bar;
    __weak UIView *whint = gVFCapsuleHint;
    __weak UIView *warrow = gVFCapsuleArrow;
    __weak UIButton *wclear = gVFCapsuleClearButton;
    __weak UILabel *wmem = gVFCapsuleMemoryLabel;
    __weak UIButton *wgear = gVFGearButton;
    [UIView animateWithDuration:0.20 delay:0.0
                        options:(UIViewAnimationOptionCurveEaseOut |
                                 UIViewAnimationOptionBeginFromCurrentState |
                                 UIViewAnimationOptionAllowUserInteraction)
                     animations:^{
        wbar.alpha = 0.0;
        whint.alpha = 0.0;
        warrow.alpha = 0.0;
        wclear.alpha = 0.0;
        wmem.alpha = 0.0;
        wgear.alpha = 0.0;
    } completion:^(BOOL finished) {
        if (gen != gVFCapsuleEmptyFadeGen) return;
        if (wgear) wgear.hidden = YES;
        VFHideHUD();
    }];
    return YES;
}

// 不截图、不建浮层、不改卡片几何与显隐状态机。
static void VFCapsuleSideAnimReset(void) {
    gVFCapsuleSideAnimGen++;
    gVFCapsuleSideAnimating = NO;
    UIView *views[] = { gVFCapsuleBar, gVFCapsuleClearButton, gVFCapsuleMemoryLabel, gVFCapsuleSideToggle };
    for (unsigned i = 0; i < sizeof(views) / sizeof(views[0]); i++) {
        UIView *v = views[i];
        if (!v) continue;
        [v.layer removeAllAnimations];
        if (!CGAffineTransformIsIdentity(v.transform)) v.transform = CGAffineTransformIdentity;
    }
}

// 拖动/惯性过程中最多约 12Hz 合并刷新，停下时由 finishBarScroll 做最终精确刷新。
static void VFCapsuleScheduleLiveRelayout(UIView *host) {
    if (!host || gVFCapsuleLiveRelayoutPending) return;
    gVFCapsuleLiveRelayoutPending = YES;
    NSInteger gen = ++gVFCapsuleLiveRelayoutGen;
    uint32_t sess = gVFVisState.session;
    __weak UIView *wh = host;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.16 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (gen != gVFCapsuleLiveRelayoutGen) return;
        gVFCapsuleLiveRelayoutPending = NO;
        UIView *h = wh;
        if (!VF7SessionValidForMode(sess, h, VF_MODE_CAPSULE)) return;
        if (!gVFCapsuleVisible || !gVFCapsuleBarDragging) return;
        NSInteger want = gVFSelectedIndex;
        VFCapsuleRequestLiveRelayout(h);
        if (gVFSelectedIndex == want) gVFCapsuleSelectionLayoutDirty = NO;
    });
}

static NSMutableDictionary *gVFCapsuleNameCache = nil;
static NSCache *gVFCapsuleIconCache = nil;
static NSString *VFCapsuleAppName(NSString *bid) {
    if (!bid.length) return @"应用";
    if (!gVFCapsuleNameCache) gVFCapsuleNameCache = [NSMutableDictionary dictionary];
    NSString *cached = gVFCapsuleNameCache[bid];
    if (cached) return cached;
    NSString *resolved = nil;
    static Class proxyCls = Nil;
    static SEL proxySel = NULL;
    static SEL nameSels[3] = { NULL, NULL, NULL };
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        proxyCls = NSClassFromString(@"LSApplicationProxy");
        proxySel = NSSelectorFromString(@"applicationProxyForIdentifier:");
        nameSels[0] = NSSelectorFromString(@"localizedShortName");
        nameSels[1] = NSSelectorFromString(@"localizedName");
        nameSels[2] = NSSelectorFromString(@"itemName");
    });
    @try {
        if (proxyCls && proxySel && [proxyCls respondsToSelector:proxySel]) {
            id proxy = ((id (*)(id, SEL, id))objc_msgSend)(proxyCls, proxySel, bid);
            if (proxy) {
                for (int i = 0; i < 3 && !resolved; i++) {
                    SEL ks = nameSels[i];
                    if (ks && [proxy respondsToSelector:ks]) {
                        id n = ((id (*)(id, SEL))objc_msgSend)(proxy, ks);
                        if ([n isKindOfClass:[NSString class]] && [n length]) resolved = n;
                    }
                }
            }
        }
    } @catch (__unused NSException *e) {}
    if (!resolved) {
        NSString *last = [bid componentsSeparatedByString:@"."].lastObject;
        resolved = last.length ? last : @"应用";
    }
    if (gVFCapsuleNameCache.count > 128) [gVFCapsuleNameCache removeAllObjects];
    gVFCapsuleNameCache[bid] = resolved;
    return resolved;
}

static UIImage *VFCapsuleAppIcon(NSString *bid) {
    if (!bid.length) return nil;
    if (!gVFCapsuleIconCache) {
        gVFCapsuleIconCache = [[NSCache alloc] init];
        gVFCapsuleIconCache.countLimit = 64;
    }
    UIImage *cached = [gVFCapsuleIconCache objectForKey:bid];
    if (cached) return cached;
    UIImage *resolved = nil;
    @try {
        Class cls = [UIImage class];
        static SEL sel = NULL;
        static dispatch_once_t once;
        dispatch_once(&once, ^{ sel = NSSelectorFromString(@"_applicationIconImageForBundleIdentifier:format:scale:"); });
        if (sel && [cls respondsToSelector:sel]) {
            double sc = [UIScreen mainScreen].scale;
            if (sc < 1.0) sc = 2.0;
            id img = ((id (*)(id, SEL, id, int, double))objc_msgSend)(cls, sel, bid, 0, sc);
            if ([img isKindOfClass:[UIImage class]]) resolved = img;
        }
    } @catch (__unused NSException *e) {}
    if (resolved) [gVFCapsuleIconCache setObject:resolved forKey:bid];
    return resolved;
}

static UIImage *gVFCapsuleBgImage = nil;
static BOOL gVFCapsuleBgLoaded = NO;
static void VFCapsuleInvalidateBgCache(void) {
    gVFCapsuleBgImage = nil;
    gVFCapsuleBgLoaded = NO;
}
static UIImage *VFCapsuleLoadBg(void) {
    if (gVFCapsuleBgLoaded) return gVFCapsuleBgImage;
    gVFCapsuleBgLoaded = YES;
    for (NSString *p in @[VF_CAPSULE_BG_JPG, VF_CAPSULE_BG_PNG, VF_CAPSULE_BG_JPG2, VF_CAPSULE_BG_PNG2]) {
        if ([[NSFileManager defaultManager] fileExistsAtPath:p]) {
            UIImage *img = [UIImage imageWithContentsOfFile:p];
            if (img) { gVFCapsuleBgImage = img; return img; }
        }
    }
    return nil;
}



static void VFCapsuleSetChromeAlpha(CGFloat a) {
    if (gVFCapsuleBar) gVFCapsuleBar.alpha = a;
    if (gVFCapsuleHint) gVFCapsuleHint.alpha = a;
    if (gVFCapsuleArrow) gVFCapsuleArrow.alpha = a;
    if (gVFCapsuleClearButton) gVFCapsuleClearButton.alpha = a;
    if (gVFCapsuleMemoryLabel) gVFCapsuleMemoryLabel.alpha = a;
    if (gVFGearButton) gVFGearButton.alpha = a;
}

static void VFCapsuleCancelChromeAnimations(void) {
    UIView *views[] = { gVFCapsuleBar, gVFCapsuleHint, gVFCapsuleArrow, gVFCapsuleClearButton, gVFCapsuleMemoryLabel, gVFCapsuleBg, gVFGearButton };
    for (unsigned i = 0; i < sizeof(views) / sizeof(views[0]); i++) {
        if (views[i]) [views[i].layer removeAllAnimations];
    }
}

static BOOL VFCapsuleAnyCardVisible(UIView *host) {
    if (!host || !host.window) return NO;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 1600) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn) && v.window) {
            BOOL chainVisible = YES;
            UIView *a = v;
            int hops = 0;
            while (a && hops < 24) {
                if (a.hidden || a.alpha <= 0.05) { chainVisible = NO; break; }
                if (a == host) break;
                a = a.superview; hops++;
            }
            if (!chainVisible) {
                for (UIView *sub in v.subviews) [stack addObject:sub];
                continue;
            }
            CGRect r = [v convertRect:v.bounds toView:host];
            CGRect inter = CGRectIntersection(r, host.bounds);
            CGFloat cx = CGRectGetMidX(r), cy = CGRectGetMidY(r);
            if (r.size.width > 30.0 && r.size.height > 30.0 &&
                inter.size.width > 8.0 && inter.size.height > 8.0 &&
                cx > 0.0 && cx < host.bounds.size.width &&
                cy > 0.0 && cy < host.bounds.size.height) return YES;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return NO;
}

static void VFCapsuleRevealChrome(UIView *host, int gen, double startTime, uint32_t session) {
    if (!VF7SessionValidForMode(session, host, VF_MODE_CAPSULE)) return;
    if (!gVFCapsuleVisible || gen != gVFCapsuleRevealGen) return;
    double elapsed = CFAbsoluteTimeGetCurrent() - startTime;
    BOOL anyCard = VFCapsuleAnyCardVisible(host);
    // 7.1.7: 卡片检测在模式切换/原生复用瞬态可能短暂失败。保留原重试节奏，
    // 但设置 0.60s 上限；超时仍找不到卡片时强制进入揭示，避免控件/背景永远隐藏。
    const double kRevealCardWaitMax = 0.60;
    if (!anyCard && !gClearing && elapsed < kRevealCardWaitMax) {
        // 退场后 gen/capsuleVisible 守卫自动失效，不会继续发新定时器。
        double retry;
        if (elapsed < 0.15) retry = VFCapsuleSideMode() ? 0.03 : 0.04;
        else retry = 0.08;
        __weak UIView *wh = host;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(retry * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            VFCapsuleRevealChrome(wh, gen, startTime, session);
        });
        return;
    }
    if (!anyCard && !gClearing && VFDiagActive()) {
        VFDiagLogf(@"CAP-REVEAL force side elapsed=%.2f any=0", elapsed);
    }
    if (VFCapsuleSideMode() && VFDiagActive()) {
        VFDiagLogf(@"CAP-REVEAL side elapsed=%.2f any=%d", elapsed, VFCapsuleAnyCardVisible(host) ? 1 : 0);
    }
    gVFCapsuleChromeShown = YES;
    gVFModeSwitchBgHold = NO;
    if (host == gVFHostView) VFClearSyncVisibility(host, @"capsule-reveal");
    if (UIAccessibilityIsReduceMotionEnabled()) {
        VFCapsuleSetChromeAlpha(1.0);
        if (gVFCapsuleBg) gVFCapsuleBg.alpha = 1.0;
        if (gVFCapsuleVisible) VFCapsuleScheduleSnapshotRefresh(gVFHostView);
        return;
    }
    [UIView animateWithDuration:0.25 delay:0.0
         usingSpringWithDamping:0.92 initialSpringVelocity:0.30
                        options:(UIViewAnimationOptionCurveEaseOut |
                                 UIViewAnimationOptionBeginFromCurrentState |
                                 UIViewAnimationOptionAllowUserInteraction)
                     animations:^{
        VFCapsuleSetChromeAlpha(1.0);
        if (gVFCapsuleBg) gVFCapsuleBg.alpha = 1.0;
    }
                     completion:^(BOOL finished) {
        if (gVFCapsuleVisible && gen == gVFCapsuleRevealGen &&
            VF7SessionValidForMode(session, gVFHostView, VF_MODE_CAPSULE)) {
            VFCapsuleSetChromeAlpha(1.0);
            if (gVFCapsuleBg) gVFCapsuleBg.alpha = 1.0;
            VFCapsuleScheduleSnapshotRefresh(gVFHostView);
        }
    }];
}

static void VFCapsuleScheduleSnapshotRefresh(UIView *host) {
    if (!host || gVFCapsuleSnapRefreshPending || gVFCapsuleBarDragging || !gVFCapsuleVisible || !gVFCapsuleChromeShown) return;
    gVFCapsuleSnapRefreshPending = YES;
    NSInteger gen = ++gVFCapsuleSnapRefreshGen;
    uint32_t sess = gVFVisState.session;
    __weak UIView *wh = host;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.35 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (gen != gVFCapsuleSnapRefreshGen) return;
        gVFCapsuleSnapRefreshPending = NO;
        UIView *h = wh;
        if (!VF7SessionValidForMode(sess, h, VF_MODE_CAPSULE)) return;
        if (!gVFCapsuleVisible || !gVFCapsuleChromeShown || gVFCapsuleBarDragging) return;
        VFCapsuleRefreshSnapshots(h);
    });
}

@interface VFCapsuleTarget : NSObject <UIScrollViewDelegate>
- (void)iconTapped:(UIButton *)b;
- (void)clearTapped:(UIButton *)b;
- (void)sideToggled:(UIButton *)b;
- (void)finishBarScroll:(UIScrollView *)sv;
- (void)scrollViewWillEndDragging:(UIScrollView *)sv
                     withVelocity:(CGPoint)velocity
              targetContentOffset:(inout CGPoint *)targetContentOffset;
@end

@implementation VFCapsuleTarget
- (void)iconTapped:(UIButton *)b {
    NSInteger idx = (NSInteger)b.tag;
    if (idx >= 0 && idx < (NSInteger)VFRecentAppCount()) {
        VFOpenCardAtIndex(idx);
    }
}
- (void)clearTapped:(UIButton *)b {
    VFCancelPanOverlay();
    VFClearAllApps();
}
- (void)sideToggled:(UIButton *)b {
    if (!VFCapsuleSideMode()) return;
    VFHapticTick();
    NSInteger oldDock = gVFCapsuleDock;
    UIView *host = gVFHostView;
    VFCapsuleSideAnimReset();
    BOOL canAnim = (host && gVFMode == VF_MODE_CAPSULE && gVFCapsuleVisible &&
                    !UIAccessibilityIsReduceMotionEnabled() &&
                    gVFCapsuleBar && gVFCapsuleBar.window && gVFCapsuleBar.alpha > 0.05);
    CGPoint oldBarC = gVFCapsuleBar ? gVFCapsuleBar.center : CGPointZero;
    CGPoint oldClearC = gVFCapsuleClearButton ? gVFCapsuleClearButton.center : CGPointZero;
    CGPoint oldMemC = gVFCapsuleMemoryLabel ? gVFCapsuleMemoryLabel.center : CGPointZero;
    BOOL hadClear = (gVFCapsuleClearButton && gVFCapsuleClearButton.window && !gVFCapsuleClearButton.hidden &&
                     gVFCapsuleClearButton.bounds.size.width > 1.0);
    BOOL hadMem = (gVFCapsuleMemoryLabel && gVFCapsuleMemoryLabel.window && !gVFCapsuleMemoryLabel.hidden &&
                   gVFCapsuleMemoryLabel.bounds.size.width > 1.0 && gVFCapsuleMemoryLabel.bounds.size.height > 1.0);
    gVFCapsuleDock = (gVFCapsuleDock == 1) ? 2 : 1;
    gVFCapsuleSideRight = (gVFCapsuleDock == 1);
    VFSavePrefs();
    VFCapsuleDockChanged(host);
    if (!canAnim || !host || !gVFCapsuleBar || !gVFCapsuleBar.window || VFCapsuleSideMode() == NO) return;
    CGPoint newBarC = gVFCapsuleBar.center;
    CGFloat barDX = oldBarC.x - newBarC.x;
    CGFloat barDY = oldBarC.y - newBarC.y;
    if (fabs(barDX) < 1.0 && fabs(barDY) < 1.0) return;
    NSInteger gen = ++gVFCapsuleSideAnimGen;
    gVFCapsuleSideAnimating = YES;
    CGFloat clearDX = 0.0, clearDY = 0.0, memDX = 0.0, memDY = 0.0;
    if (hadClear && gVFCapsuleClearButton && gVFCapsuleClearButton.window) {
        clearDX = oldClearC.x - gVFCapsuleClearButton.center.x;
        clearDY = oldClearC.y - gVFCapsuleClearButton.center.y;
    }
    if (hadMem && gVFCapsuleMemoryLabel && gVFCapsuleMemoryLabel.window) {
        memDX = oldMemC.x - gVFCapsuleMemoryLabel.center.x;
        memDY = oldMemC.y - gVFCapsuleMemoryLabel.center.y;
    }
    gVFCapsuleBar.transform = CGAffineTransformMakeTranslation(barDX, barDY);
    if (hadClear && gVFCapsuleClearButton) {
        gVFCapsuleClearButton.transform = CGAffineTransformConcat(
            CGAffineTransformMakeTranslation(clearDX, clearDY),
            CGAffineTransformMakeScale(0.90, 0.90));
    }
    if (hadMem && gVFCapsuleMemoryLabel) {
        gVFCapsuleMemoryLabel.transform = CGAffineTransformConcat(
            CGAffineTransformMakeTranslation(memDX, memDY),
            CGAffineTransformMakeScale(0.90, 0.90));
    }
    if (gVFCapsuleSideToggle) gVFCapsuleSideToggle.transform = CGAffineTransformMakeScale(0.80, 0.80);
    VFDiagLogf(@"CAP-DOCK-ANIM from=%ld to=%ld dx=%.1f", (long)oldDock, (long)gVFCapsuleDock, barDX);
    NSUInteger opts = (UIViewAnimationOptionCurveEaseOut |
                      UIViewAnimationOptionBeginFromCurrentState |
                      UIViewAnimationOptionAllowUserInteraction);
    __weak UIView *wbar = gVFCapsuleBar;
    __weak UIView *wclear = gVFCapsuleClearButton;
    __weak UILabel *wmem = gVFCapsuleMemoryLabel;
    __weak UIButton *wtoggle = gVFCapsuleSideToggle;
    [UIView animateWithDuration:0.26 delay:0.0 usingSpringWithDamping:0.90 initialSpringVelocity:0.30
                        options:opts animations:^{
        if (wbar) wbar.transform = CGAffineTransformIdentity;
        if (wclear && hadClear) wclear.transform = CGAffineTransformIdentity;
        if (wmem && hadMem) wmem.transform = CGAffineTransformIdentity;
        if (wtoggle) wtoggle.transform = CGAffineTransformIdentity;
    } completion:^(BOOL finished) {
        if (gen != gVFCapsuleSideAnimGen) return;
        gVFCapsuleSideAnimating = NO;
        if (wbar) wbar.transform = CGAffineTransformIdentity;
        if (wclear) wclear.transform = CGAffineTransformIdentity;
        if (wmem) wmem.transform = CGAffineTransformIdentity;
        if (wtoggle) wtoggle.transform = CGAffineTransformIdentity;
    }];
}
- (void)scrollViewWillBeginDragging:(UIScrollView *)sv {
    if (sv == gVFCapsuleBarScroll) {
        VFCapsuleCancelDeleteSettle();
        gVFCapsuleBarDragging = YES;
    }
}
- (void)scrollViewDidScroll:(UIScrollView *)sv {
    if (sv != gVFCapsuleBarScroll || !gVFCapsuleBarDragging) return;
    NSInteger idx = VFCapsuleNearestIndex(sv);
    VFCapsuleHighlightOnly(idx);
    if (idx != gVFSelectedIndex) {
        // 避免一次滑动连震十几次导致 Taptic Engine 持续工作和明显发热。
        if (sv.dragging || sv.tracking) VFHapticTick();
        gVFSelectedIndex = idx;
        gVFCapsuleSelectionLayoutDirty = YES;
        VFCapsuleScheduleLiveRelayout(gVFHostView);
    }
}

static NSInteger VFCapsuleSnapTargetIndex(UIScrollView *sv, CGFloat targetOffset, CGPoint velocity, BOOL vertical) {
    NSInteger n = (NSInteger)VFRecentAppCount();
    if (!sv || n <= 0) return -1;
    NSInteger cur = gVFSelectedIndex;
    if (cur < 0) cur = 0;
    if (cur >= n) cur = n - 1;
    NSInteger nearest = vertical ? VFCapsuleNearestIndexAtOffsetY(sv, targetOffset)
                                 : VFCapsuleNearestIndexAtOffset(sv, targetOffset);
    if (nearest < 0) nearest = cur;
    NSInteger jump = nearest - cur;
    CGFloat speed = vertical ? fabs(velocity.y) : fabs(velocity.x);
    NSInteger minJump = (speed > 900.0) ? 4 : ((speed > 180.0) ? 3 : 0);
    if (minJump > 0 && labs(jump) < minJump) {
        NSInteger dir = 0;
        if (jump > 0) dir = 1;
        else if (jump < 0) dir = -1;
        else {
            CGFloat curOff = vertical ? sv.contentOffset.y : sv.contentOffset.x;
            if (targetOffset > curOff + 0.5) dir = 1;
            else if (targetOffset < curOff - 0.5) dir = -1;
        }
        // 已到首/尾且没有剩余滚动方向时 dir=0，保持当前选中项，绝不反向补跳。
        if (dir != 0) jump = dir * minJump;
    }
    NSInteger target = cur + jump;
    if (target < 0) target = 0;
    if (target >= n) target = n - 1;
    return target;
}

- (void)scrollViewWillEndDragging:(UIScrollView *)sv
                     withVelocity:(CGPoint)velocity
              targetContentOffset:(inout CGPoint *)targetContentOffset {
    if (sv != gVFCapsuleBarScroll || !targetContentOffset) return;
    if (VFRecentAppCount() == 0) return;
    BOOL vertical = VFCapsuleSideMode();
    if (vertical) {
        if (sv.bounds.size.height < 1.0) return;
        NSInteger target = VFCapsuleSnapTargetIndex(sv, targetContentOffset->y, velocity, YES);
        if (target < 0) return;
        CGFloat cy = VFCapsuleCenterYForIndex(sv, target);
        CGFloat y = cy - sv.bounds.size.height * 0.5;
        CGFloat maxY = MAX(0.0, sv.contentSize.height - sv.bounds.size.height);
        targetContentOffset->y = MIN(MAX(0.0, y), maxY);
        VFDiagLogf(@"CAP-BAR-SNAP vy=%.0f cur=%ld target=%ld y=%.1f",
                  fabs(velocity.y), (long)gVFSelectedIndex, (long)target, targetContentOffset->y);
        return;
    }
    if (sv.bounds.size.width < 1.0) return;
    NSInteger target = VFCapsuleSnapTargetIndex(sv, targetContentOffset->x, velocity, NO);
    if (target < 0) return;
    CGFloat cx = VFCapsuleCenterXForIndex(sv, target);
    CGFloat x = cx - sv.bounds.size.width * 0.5;
    CGFloat maxX = MAX(0.0, sv.contentSize.width - sv.bounds.size.width);
    targetContentOffset->x = MIN(MAX(0.0, x), maxX);
    VFDiagLogf(@"CAP-BAR-SNAP vx=%.0f cur=%ld target=%ld x=%.1f",
              fabs(velocity.x), (long)gVFSelectedIndex, (long)target, targetContentOffset->x);
}
- (void)scrollViewDidEndDragging:(UIScrollView *)sv willDecelerate:(BOOL)decelerate {
    if (sv != gVFCapsuleBarScroll || decelerate) return;
    [self finishBarScroll:sv];
}
- (void)scrollViewDidEndDecelerating:(UIScrollView *)sv {
    if (sv != gVFCapsuleBarScroll) return;
    [self finishBarScroll:sv];
}
- (void)finishBarScroll:(UIScrollView *)sv {
    gVFCapsuleBarDragging = NO;
    NSInteger idx = VFCapsuleNearestIndex(sv);
    if (idx != gVFSelectedIndex || gVFCapsuleSelectionLayoutDirty) {
        gVFSelectedIndex = idx;
        gVFCapsuleSelectionLayoutDirty = NO;
        VFCapsuleRequestRelayout(gVFHostView);
    } else {
        VFCapsuleUpdateHighlight();
    }
    VFCapsuleApplyKnownFallbacks(gVFHostView);
    VFCapsuleScheduleSnapshotRefresh(gVFHostView);
}
@end

static VFCapsuleTarget *VFCapsuleTargetShared(void) {
