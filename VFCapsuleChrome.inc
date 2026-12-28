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
    [UIView animateWithDuration:0.22 delay:0.0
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

// 6.3.30: ⇄ 切换左右图标栏时的展示层过渡：只移动/轻缩现有的图标栏与走廊控件，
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

// 6.3.9: 图标栏快速滑动时，每经过一个图标都做整套卡片重布局会卡主线程。
// 拖动/惯性过程中最多约 12Hz 合并刷新，停下时由 finishBarScroll 做最终精确刷新。
static void VFCapsuleScheduleLiveRelayout(UIView *host) {
    if (!host || gVFCapsuleLiveRelayoutPending) return;
    gVFCapsuleLiveRelayoutPending = YES;
    __weak UIView *wh = host;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.08 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        gVFCapsuleLiveRelayoutPending = NO;
        UIView *h = wh;
        if (!h || !gVFCapsuleVisible || !gVFCapsuleBarDragging) return;
        VFCapsuleRequestRelayout(h);
    });
}

static NSString *VFCapsuleAppName(NSString *bid) {
    if (!bid.length) return @"应用";
    @try {
        Class cls = NSClassFromString(@"LSApplicationProxy");
        SEL sel = NSSelectorFromString(@"applicationProxyForIdentifier:");
        if (cls && [cls respondsToSelector:sel]) {
            id proxy = ((id (*)(id, SEL, id))objc_msgSend)(cls, sel, bid);
            if (proxy) {
                for (NSString *k in @[@"localizedShortName", @"localizedName", @"itemName"]) {
                    SEL ks = NSSelectorFromString(k);
                    if ([proxy respondsToSelector:ks]) {
                        id n = ((id (*)(id, SEL))objc_msgSend)(proxy, ks);
                        if ([n isKindOfClass:[NSString class]] && [n length]) return n;
                    }
                }
            }
        }
    } @catch (__unused NSException *e) {}
    NSString *last = [bid componentsSeparatedByString:@"."].lastObject;
    return last.length ? last : @"应用";
}

static UIImage *VFCapsuleAppIcon(NSString *bid) {
    if (!bid.length) return nil;
    @try {
        Class cls = [UIImage class];
        SEL sel = NSSelectorFromString(@"_applicationIconImageForBundleIdentifier:format:scale:");
        if ([cls respondsToSelector:sel]) {
            double sc = [UIScreen mainScreen].scale;
            if (sc < 1.0) sc = 2.0;
            id img = ((id (*)(id, SEL, id, int, double))objc_msgSend)(cls, sel, bid, 0, sc);
            if ([img isKindOfClass:[UIImage class]]) return img;
        }
    } @catch (__unused NSException *e) {}
    return nil;
}

// 6.3.45: 背景图只读盘一次；选图/外部更新后由 VFCapsuleInvalidateBgCache 失效。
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
}

static void VFCapsuleCancelChromeAnimations(void) {
    UIView *views[] = { gVFCapsuleBar, gVFCapsuleHint, gVFCapsuleArrow, gVFCapsuleClearButton, gVFCapsuleMemoryLabel };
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

static void VFCapsuleRevealChrome(UIView *host, int gen, double startTime) {
    if (!host || !gVFCapsuleVisible || gen != gVFCapsuleRevealGen) return;
    double elapsed = CFAbsoluteTimeGetCurrent() - startTime;
    BOOL anyCard = VFCapsuleAnyCardVisible(host);
    if (!anyCard && !gClearing) {
        // 6.4.5: 只有真实卡片可见才揭示控件组，避免上滑回桌面时控件残留。
        // 6.4.7: 分阶段退避但不再设置硬上限；卡片晚于 1.5s 出现时仍会在后续重试中揭示。
        // 退场后 gen/capsuleVisible 守卫自动失效，不会继续发新定时器。
        double retry;
        if (elapsed < 0.15) retry = VFCapsuleSideMode() ? 0.03 : 0.04;
        else if (elapsed < 1.5) retry = 0.08;
        else retry = 0.25;
        __weak UIView *wh = host;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(retry * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            VFCapsuleRevealChrome(wh, gen, startTime);
        });
        return;
    }
    if (VFCapsuleSideMode() && VFDiagActive()) {
        VFDiagLogf(@"CAP-REVEAL side elapsed=%.2f any=%d", elapsed, VFCapsuleAnyCardVisible(host) ? 1 : 0);
    }
    gVFCapsuleChromeShown = YES;
    // 6.4.5: 控件组揭示时同步共享齿轮按钮可见性（齿轮此前也按卡片就绪门控）。
    if (host == gVFHostView) VFClearSyncVisibility(host, @"capsule-reveal");
    if (UIAccessibilityIsReduceMotionEnabled()) {
        VFCapsuleSetChromeAlpha(1.0);
        if (gVFCapsuleVisible) VFCapsuleScheduleSnapshotRefresh(gVFHostView);
        return;
    }
    // 6.3.16: 控件组用短弹簧淡入，和原生卡片出现节奏更接近，避免 0.14s 硬切。
    [UIView animateWithDuration:0.28 delay:0.0
         usingSpringWithDamping:0.90 initialSpringVelocity:0.25
                        options:(UIViewAnimationOptionCurveEaseOut |
                                 UIViewAnimationOptionBeginFromCurrentState |
                                 UIViewAnimationOptionAllowUserInteraction)
                     animations:^{ VFCapsuleSetChromeAlpha(1.0); }
                     completion:^(BOOL finished) {
        if (gVFCapsuleVisible && gen == gVFCapsuleRevealGen) {
            VFCapsuleSetChromeAlpha(1.0);
            VFCapsuleScheduleSnapshotRefresh(gVFHostView);
        }
    }];
}

static void VFCapsuleScheduleSnapshotRefresh(UIView *host) {
    if (!host || gVFCapsuleSnapRefreshPending || gVFCapsuleBarDragging || !gVFCapsuleVisible || !gVFCapsuleChromeShown) return;
    gVFCapsuleSnapRefreshPending = YES;
    __weak UIView *wh = host;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.35 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        gVFCapsuleSnapRefreshPending = NO;
        UIView *h = wh;
        if (!h || !gVFCapsuleVisible || gVFCapsuleBarDragging) return;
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
    [UIView animateWithDuration:0.28 delay:0.0 usingSpringWithDamping:0.88 initialSpringVelocity:0.35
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
        // Live-follow while the icon strip is dragged/decelerating, but coalesce the
        // heavy card relayout so fast flicks stay smooth.
        VFHapticTick();
        gVFSelectedIndex = idx;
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
    if (idx != gVFSelectedIndex) VFSelectIndex(idx, YES);
    else VFCapsuleUpdateHighlight();
    VFCapsuleApplyKnownFallbacks(gVFHostView);
    VFCapsuleScheduleSnapshotRefresh(gVFHostView);
}
@end

static VFCapsuleTarget *VFCapsuleTargetShared(void) {
