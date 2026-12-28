// VFlow 5.0 module: VFGestures.inc
// 职责：手势层：VFTapProxy —— 单击打开、横向拖拽删除、识别器仲裁
// 注意：本文件由 Tweak.x 按依赖顺序包含，只通过共享契约与其它层交互。

#pragma mark - Tap / swipe gesture proxy

@interface VFTapProxy : NSObject <UIGestureRecognizerDelegate>
+ (instancetype)shared;
- (void)handleCardPan:(UIPanGestureRecognizer *)pan;
- (void)handleCardTap:(UITapGestureRecognizer *)tap;
- (void)handleBlankTap:(UITapGestureRecognizer *)tap;
- (void)handleCapsulePan:(UIPanGestureRecognizer *)pan;
- (void)handleTimelinePan:(UIPanGestureRecognizer *)pan;
- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer *)gestureRecognizer;
@end

@implementation VFTapProxy

+ (instancetype)shared {
    static VFTapProxy *inst = nil;
    if (!inst) inst = [[VFTapProxy alloc] init];
    return inst;
}

// 6.2.29: overlay lives in window coordinates; in landscape the window translation
// vector can be rotated 90 degrees relative to host/screen axes. Fly the exit overlay
// along the real window-space vector (captured from the same pan gesture).
static CGPoint VFExitCenterAlongVector(CGPoint home, CGSize overlaySize, CGPoint winVec, UIWindow *win, CGPoint fallbackDir) {
    CGPoint v = winVec;
    if (hypot(v.x, v.y) < 1.0) v = fallbackDir;
    if (hypot(v.x, v.y) < 0.001) return home;
    CGFloat len = hypot(v.x, v.y);
    CGFloat ux = v.x / len, uy = v.y / len;
    CGFloat w = win ? win.bounds.size.width : 667.0;
    CGFloat h = win ? win.bounds.size.height : 375.0;
    CGFloat dist = hypot(w, h) + hypot(overlaySize.width, overlaySize.height) + 80.0;
    return CGPointMake(home.x + ux * dist, home.y + uy * dist);
}

// 6.3.45: 统一时间线与胶囊的删卡飞出动画。style: 0=grid/timeline, 1=capsule, 2=capsule fast-exit。
static void VFAnimateOverlayFlyOut(UIView *ov, UIWindow *win, CGPoint endWinVec, CGPoint endWinVel,
                                  CGPoint fallbackDir, int style, BOOL fast) {
    if (!ov || !win) return;
    BOOL capsule = (style != 0);
    CGFloat vecScale = capsule ? 0.055 : 0.04;
    CGFloat baseDur = capsule ? 0.26 : 0.25;
    CGFloat speedMin = capsule ? 150.0 : 120.0;
    CGFloat durMin = capsule ? 0.23 : 0.22;
    CGFloat durMax = capsule ? 0.33 : 0.32;
    CGFloat rotAmp = capsule ? 0.035 : 0.040;
    CGFloat rotMax = capsule ? 0.05 : 0.055;
    objc_setAssociatedObject(ov, "VFlowExitOverlay", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    __weak UIView *wov = ov;
    CGPoint exitVec = CGPointMake(endWinVec.x + endWinVel.x * vecScale,
                                  endWinVec.y + endWinVel.y * vecScale);
    CGPoint outC = VFExitCenterAlongVector(ov.center, ov.bounds.size, exitVec, win, fallbackDir);
    CGFloat flySpeed = hypot(endWinVel.x, endWinVel.y);
    CGFloat flyDist = hypot(outC.x - ov.center.x, outC.y - ov.center.y);
    CGFloat flyDur = baseDur;
    if (flySpeed > speedMin) {
        CGFloat vDur = flyDist / (flySpeed * 2.35);
        if (vDur < durMin) vDur = durMin;
        if (vDur > durMax) vDur = durMax;
        flyDur = vDur;
    }
    CGFloat rot = (endWinVec.x / MAX(1.0, ov.bounds.size.width)) * rotAmp + (endWinVel.x / 26000.0);
    if (rot > rotMax) rot = rotMax;
    if (rot < -rotMax) rot = -rotMax;
    CGAffineTransform endT = CGAffineTransformConcat(CGAffineTransformMakeRotation(rot),
                                                     CGAffineTransformMakeScale(0.95, 0.95));
    if (UIAccessibilityIsReduceMotionEnabled()) {
        wov.center = outC;
        wov.transform = endT;
        wov.alpha = 0.0;
        [wov removeFromSuperview];
        return;
    }
    CGFloat iv = MIN(1.1, flySpeed / 1700.0);
    VFDiagLogf(@"PAN-FLY cap=%d fast=%d dur=%.2f speed=%.0f vec=(%.0f,%.0f) rot=%.3f",
              (int)capsule, (int)fast, flyDur, flySpeed, exitVec.x, exitVec.y, rot);
    CGFloat fadeDelay = flyDur * 0.42;
    [UIView animateWithDuration:(flyDur - fadeDelay) delay:fadeDelay
                        options:(UIViewAnimationOptionCurveEaseIn |
                                 UIViewAnimationOptionBeginFromCurrentState |
                                 UIViewAnimationOptionAllowUserInteraction)
                     animations:^{ wov.alpha = 0.0; } completion:nil];
    [UIView animateWithDuration:flyDur delay:0.0
         usingSpringWithDamping:0.94 initialSpringVelocity:iv
                        options:(UIViewAnimationOptionCurveEaseOut |
                                 UIViewAnimationOptionBeginFromCurrentState |
                                 UIViewAnimationOptionAllowUserInteraction)
                     animations:^{
        wov.center = outC;
        wov.transform = endT;
        wov.layer.shadowOpacity = 0.18f;
    } completion:^(BOOL finished) { [wov removeFromSuperview]; }];
}

static void VFFlyOutCapsuleFastExit(UIView *ov, UIWindow *win, CGPoint endWinVec, CGPoint endWinVel, CGFloat finalDY) {
    VFAnimateOverlayFlyOut(ov, win, endWinVec, endWinVel,
                           CGPointMake(0.0, finalDY <= 0.0 ? -1.0 : 1.0), 2, YES);
}

// 6.3.45: 统一取消拖动时的回弹动画；胶囊=0.30s/0.84，时间线=0.26s/0.88。
static void VFAnimateOverlayReturn(UIView *ov, UIView *card, CGFloat cardAlpha,
                                   UIView *hdr, CGFloat hdrAlpha, CGFloat iv, BOOL capsule) {
    if (!ov) {
        if (card) { card.alpha = (cardAlpha > 0.01) ? cardAlpha : 1.0; card.layer.opacity = 1.0f; }
        if (hdr) { hdr.alpha = (hdrAlpha > 0.01) ? hdrAlpha : 1.0; hdr.layer.opacity = 1.0f; }
        return;
    }
    CGPoint home = gVFPanHomeCenter;
    gVFPanReturnOverlay = ov;
    gVFPanReturnCard = card;
    gVFPanReturnAlpha = cardAlpha;
    gVFPanReturnHeader = hdr;
    gVFPanReturnHeaderAlpha = hdrAlpha;
    __weak UIView *wov = ov;
    __weak UIView *wcard = card;
    __weak UIView *whdr = hdr;
    [UIView animateWithDuration:(capsule ? 0.30 : 0.26) delay:0.0
         usingSpringWithDamping:(capsule ? 0.84 : 0.88) initialSpringVelocity:iv
                        options:(UIViewAnimationOptionCurveEaseOut |
                                 UIViewAnimationOptionBeginFromCurrentState |
                                 UIViewAnimationOptionAllowUserInteraction)
                     animations:^{
        wov.center = home;
        wov.transform = CGAffineTransformIdentity;
        wov.alpha = 1.0;
        wov.layer.shadowOpacity = 0.32f;
    } completion:^(BOOL finished) {
        // 只有仍持有该 overlay 的回弹可以收尾：新手势可能已接管。
        if (gVFPanReturnOverlay != wov) return;
        [wov removeFromSuperview];
        gVFPanReturnOverlay = nil;
        if (gVFPanReturnHeader == whdr) {
            UIView *rh = whdr;
            gVFPanReturnHeader = nil;
            gVFPanReturnHeaderAlpha = 1.0;
            if (rh) { rh.alpha = (hdrAlpha > 0.01) ? hdrAlpha : 1.0; rh.layer.opacity = 1.0f; }
        }
        if (gVFPanReturnCard == wcard) {
            UIView *rc = wcard;
            gVFPanReturnCard = nil;
            gVFPanReturnAlpha = 1.0;
            if (rc) { rc.alpha = (cardAlpha > 0.01) ? cardAlpha : 1.0; rc.layer.opacity = 1.0f; }
        }
    }];
}

static void VFHapticCommit(void) {
    // 6.3.37: 删卡提交改用与胶囊图标栏滑动相同的清脆“哒”声 + 短促轻触感，不再触发强系统震动。
    VFHapticTick();
}

// 6.2: a fling/deceleration in grid/timeline mode is a scroll stop, not a card open.
static BOOL VFSwitcherScrollBusy(UIView *host) {
    if (!host) return NO;
    for (UIScrollView *sv in VFFindOuterScrolls(host)) {
        if (sv.dragging || sv.decelerating || sv.tracking) return YES;
    }
    return NO;
}

- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer *)gestureRecognizer {
    if (!objc_getAssociatedObject(gestureRecognizer, "VFlowOwned")) return YES;
    if (![gestureRecognizer isKindOfClass:[UIPanGestureRecognizer class]]) return YES;
    if (!gEnabled || gClearing || gVFExiting) return NO;
    {
        UIPanGestureRecognizer *pan = (UIPanGestureRecognizer *)gestureRecognizer;
        UIView *pv = pan.view;
        if (!pv) return NO;
        UIView *diagHost = gVFHostView ?: pv;
        // 6.2.29: always classify the swipe in the switcher HOST coordinate space.
        // In landscape the host sits inside _SBOrientationTransformedContentView, so
        // window-space translation is rotated 90 degrees relative to the touch/hit space.
        CGPoint t = [pan translationInView:diagHost];
        CGPoint vel = [pan velocityInView:diagHost];
        CGPoint diagP = [pan locationInView:diagHost];
        UIView *diagHit = VFPanCardAtPoint(diagHost, diagP);
        VFDiagLogf(@"PAN-SHOULD-BEGIN mode=%ld host=%@ bounds=(%.1f,%.1f) loc=(%.1f,%.1f) translation=(%.1f,%.1f) velocity=(%.1f,%.1f) hit=%@",
                  (long)gVFMode, NSStringFromClass([diagHost class]), diagHost.bounds.size.width, diagHost.bounds.size.height,
                  diagP.x, diagP.y, t.x, t.y, vel.x, vel.y, diagHit ? NSStringFromClass([diagHit class]) : @"(none)");
        if (gVFMode == VF_MODE_CAPSULE) {
            if (objc_getAssociatedObject(gestureRecognizer, "VFlowHostPan")) {
                UIView *host = diagHost;
                CGPoint p = diagP;
                if (VFPointInHUD(host, p)) { VFDiagLogf(@"PAN-REJECT reason=HUD"); return NO; }
                if (VFCapsulePointInBar(host, p)) { VFDiagLogf(@"PAN-REJECT reason=capsule-bar"); return NO; }
                if (VFPointInModuleExclusion(p)) { VFDiagLogf(@"PAN-REJECT reason=module-exclusion"); return NO; }
                // 6.2.1: light upward lift only; horizontal drift does not start a drag.
                BOOL upward = (t.y <= -4.0 && fabs(t.y) > fabs(t.x) * 0.85) ||
                              (vel.y <= -120.0 && fabs(vel.y) > fabs(vel.x) * 1.10);
                if (upward && diagHit) { VFDiagLogf(@"PAN-ACCEPT capsule"); return YES; }
                VFDiagLogf(@"PAN-REJECT reason=upward-or-hit upward=%d hit=%d", (int)upward, (int)(diagHit != nil));
                return NO;
            }
            return YES;
        }
        // Grid / timeline: swipe-to-delete on cards only; vertical scrolling stays
        // with the outer switcher scroll view. 6.2.27: accept diagonal swipes and
        // let handleTimelinePan require 14pt of lateral movement before activating,
        // instead of rejecting the whole recognizer on a strict horizontal angle.
        BOOL horizontal = (fabs(t.x) >= 5.0 && fabs(t.x) > fabs(t.y) * 0.40) ||
                          (fabs(vel.x) >= 110.0 && fabs(vel.x) > fabs(vel.y) * 0.60);
        if (!horizontal) { VFDiagLogf(@"PAN-REJECT reason=horizontal"); return NO; }
        if (objc_getAssociatedObject(gestureRecognizer, "VFlowHostPan")) {
            UIView *host = diagHost;
            CGPoint p = diagP;
            if (VFPointInHUD(host, p)) { VFDiagLogf(@"PAN-REJECT reason=HUD"); return NO; }
            if (!diagHit) { VFDiagLogf(@"PAN-REJECT reason=card-miss"); return NO; }
        }
    }
    return YES;
}

static void VFDismissSwitcherFromBlank(UIView *host, CGPoint p, NSString *tag) {
    if (!host || !VFSwitcherCanExit() || !VFAuthSwitcherVisible(host)) return;
    gVFBlankExitStamp = CFAbsoluteTimeGetCurrent();
    VFDiagLogf(@"TAP-BLANK-DISMISS mode=%ld p=(%.1f,%.1f) tag=%@", (long)gVFMode, p.x, p.y, tag);
    VFClearHideForLeave();
    id coord = VFCoordinator();
    SEL ds = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
    if (coord && [coord respondsToSelector:ds]) {
        @try { ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, ds, YES); }
        @catch (__unused NSException *e) {}
    }
}

- (void)handleBlankTap:(UITapGestureRecognizer *)tap {
    if (!gEnabled || gClearing || gVFExiting) return;
    if (gVFPanActive || gVFPanMode == 1) return;
    double now = CFAbsoluteTimeGetCurrent();
    if ((now - gVFLastPanEnd) < 0.20) return;
    if ((now - gVFBlankExitStamp) < 0.35) return;
    UIView *host = tap.view ?: gVFHostView;
    if (!host) return;
    CGPoint p = [tap locationInView:host];
    if (p.y < gVFSafeTopInset + 8.0) return;      // 状态栏区域不抢
    if (VFPointInHUD(host, p)) return;            // 齿轮 / ✕ / 设置面板
    if (VFPointInModuleExclusion(p)) return;      // 6.3.9: 外部侧栏模块区域留给模块自己处理
    if (gVFMode == VF_MODE_CAPSULE && VFCapsulePointInBar(host, p)) return;
    if (gVFMode == VF_MODE_CAPSULE && gVFCapsuleMemoryLabel &&
        !gVFCapsuleMemoryLabel.hidden && gVFCapsuleMemoryLabel.window &&
        [gVFCapsuleMemoryLabel isDescendantOfView:host]) {
        CGRect mr = [gVFCapsuleMemoryLabel convertRect:gVFCapsuleMemoryLabel.bounds toView:host];
        if (CGRectContainsPoint(CGRectInset(mr, -4.0, -4.0), p)) return;
    }
    // 6.3.8: 点击判定完全以屏幕上真实可见的卡片视图为准：
    //   1) 头部图标本体单独可点（不与卡片矩形融为一体）；
    //   2) 头部其余区域一律按背景空白；
    //   3) 卡片本体只认真实卡片容器矩形，卡片之外所有点击都是背景空白。
    // 删卡等手势仍按整张卡片处理，不受这里影响。
    UIView *hdrRow = VFCardHeaderAtPointExact(host, p);
    if (hdrRow) {
        NSInteger hidx = VFIndexForAppLayout(VFCardAppLayout(hdrRow));
        if (hidx < 0) hidx = VFCardIndexForView(hdrRow, host);
        CGRect hr = [hdrRow convertRect:hdrRow.bounds toView:host];
        BOOL sane = (hr.size.width >= 8.0 && hr.size.height >= 4.0 &&
                     hr.size.width <= host.bounds.size.width * 0.86 &&
                     hr.size.height <= 90.0 &&
                     CGRectIntersectsRect(hr, host.bounds));
        UIView *iconView = VFCardHeaderIconView(hdrRow);
        BOOL iconFound = NO;
        CGRect iconRect = CGRectZero;
        if (iconView) {
            iconRect = [iconView convertRect:iconView.bounds toView:host];
            iconFound = (iconRect.size.width >= 6.0 && iconRect.size.height >= 6.0);
        }
        BOOL iconHit = (sane && iconFound && hidx >= 0 &&
                        CGRectContainsPoint(CGRectInset(iconRect, -1.0, -1.0), p));
        VFDiagLogf(@"TAP-HEADER mode=%ld p=(%.1f,%.1f) idx=%ld hdr=(%.1f,%.1f %.1fx%.1f) icon=%@ iconRect=(%.1f,%.1f %.1fx%.1f) hit=%d",
                  (long)gVFMode, p.x, p.y, (long)hidx, hr.origin.x, hr.origin.y, hr.size.width, hr.size.height,
                  iconView ? NSStringFromClass([iconView class]) : @"(none)",
                  iconRect.origin.x, iconRect.origin.y, iconRect.size.width, iconRect.size.height,
                  (int)iconHit);
        if (iconHit) {
            gVFBlankExitStamp = now;
            VFOpenCardAtIndex(hidx);
            return;
        }
        VFDismissSwitcherFromBlank(host, p, @"header-blank");
        return;
    }
    UIView *tapCard = VFCardContainerAtVisiblePoint(host, p);
    if (tapCard) {
        NSInteger cardIdx = VFIndexForAppLayout(VFCardAppLayout(tapCard));
        if (cardIdx < 0) cardIdx = VFCardIndexForView(tapCard, host);
        CGRect cr = [tapCard convertRect:tapCard.bounds toView:host];
        VFDiagLogf(@"TAP-OPEN mode=%ld p=(%.1f,%.1f) idx=%ld src=card frame=(%.1f,%.1f %.1fx%.1f) cls=%@",
                  (long)gVFMode, p.x, p.y, (long)cardIdx,
                  cr.origin.x, cr.origin.y, cr.size.width, cr.size.height,
                  NSStringFromClass([tapCard class]));
        if (cardIdx >= 0) {
            gVFBlankExitStamp = now;
            VFOpenCardAtIndex(cardIdx);
            return;
        }
    }
    VFDismissSwitcherFromBlank(host, p, @"blank");
}

- (void)handleCardTap:(UITapGestureRecognizer *)tap {
    UIView *v = tap.view;
    if (!v || !gEnabled || gClearing || gVFExiting) return;
    double nowTap = CFAbsoluteTimeGetCurrent();
    if ((nowTap - gVFBlankExitStamp) < 0.35) {
        VFDiagLogf(@"TAP-CARD skip=host-handled");
        return;
    }
    if (gVFMode == VF_MODE_CAPSULE) {
        if (gVFPanMode != 0 || (nowTap - gVFLastPanEnd) < 0.24) return;
    } else {
        if (gVFPanMode == 1 || (nowTap - gVFLastPanEnd) < 0.28) return;
    }
    if (!VFSwitcherCanExit() || !VFAuthSwitcherVisible(v)) return;
    UIView *host = VFHostForGestureView(v);
    if (gVFMode != VF_MODE_CAPSULE && VFSwitcherScrollBusy(host)) return;
    CGPoint p = [tap locationInView:host];
    NSInteger viewIdx = VFCardIndexForView(v, host);
    NSInteger idx = VFCardIndexAtVisiblePoint(host, p, 2.0);
    VFDiagLogf(@"TAP-CARD p=(%.1f,%.1f) viewIdx=%ld tapIdx=%ld", p.x, p.y, (long)viewIdx, (long)idx);
    if (idx >= 0) {
        gVFBlankExitStamp = nowTap;
        VFOpenCardAtIndex(idx);
    }
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gestureRecognizer
shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer *)otherGestureRecognizer {
    // vgrid11: restore vgrid4 behavior (return YES). Tightening this to VFlowOwned-only
    // in vgrid10 blocked the grid's outer UIScrollView pan, freezing vertical scrolling.
    return YES;
}


- (void)handleCardPan:(UIPanGestureRecognizer *)pan {
    if (gVFMode == VF_MODE_CAPSULE) [self handleCapsulePan:pan];
    else [self handleTimelinePan:pan];
}

- (void)handleTimelinePan:(UIPanGestureRecognizer *)pan {
    UIView *gestureView = pan.view;
    if (!gestureView || gClearing) return;
    UIGestureRecognizerState st = pan.state;
    BOOL hostPan = (objc_getAssociatedObject(pan, "VFlowHostPan") != nil);
    UIView *v = hostPan ? gVFPanTargetCard : gestureView;
    // 6.3.3: host pan and card pan can both recognize the same landscape swipe.
    // Only the recognizer that won Began owns this gesture; stray Changed/Ended
    // callbacks from the other recognizer must not commit or delete another card.
    if (st == UIGestureRecognizerStateBegan) {
        if (gVFPanActive && gVFPanOwner && gVFPanOwner != pan) return;
        if (gVFPanActive) return;
    } else if (gVFPanOwner != pan) {
        return;
    }

    if (st == UIGestureRecognizerStateBegan) {
        VFCapsuleCancelDeleteSettle();
        if (hostPan) {
            UIView *host = gVFHostView ?: gestureView;
            CGPoint p = [pan locationInView:host];
            v = VFPanCardAtPoint(host, p);
        } else {
            v = gestureView;
        }
        gVFPanTargetCard = v;
        // 6.2.28: same gate as capsule - a visible card and an on-screen window are
        // enough. The old VFAuthSwitcherVisible() check differed from capsule and
        // silently swallowed grid/timeline pan events (PAN-START with no ACTIVATE/END).
        if (!v || !v.window || gVFExiting) {
            VFDiagLogf(@"PAN-MISS mode=%ld hostPan=%d card=%@ win=%d exiting=%d", (long)gVFMode, (int)hostPan, NSStringFromClass([v class]), (int)(v.window != nil), (int)gVFExiting);
            gVFPanTargetCard = nil; VFCancelPanOverlay(); return;
        }
        VFLockSingleCard(v);
        VFCancelPanOverlay();               // also finishes a pending snap-back overlay
        VFDropOrphanExitOverlays(v.window); // remove any prior delete overlay still flying
        gVFPanTargetCard = v;               // VFCancelPanOverlay cleared it; re-anchor this drag
        gVFPanActive = YES;                 // suppress the tap that follows a swipe
        gVFPanOwner = pan;
        gVFPanStartDX = 0.0;
        gVFPanStartDY = 0.0;
        UIView *idxHost = VFHostForGestureView(v);
        gVFPanIdx = VFPreferredCardIndex(v, idxHost);
        gVFPanLayoutItem = VFCardDisplayItemAtIndex(gVFPanIdx);
        VFDiagLogf(@"PAN-START mode=%ld hostPan=%d target=%ld card=%@", (long)gVFMode, (int)hostPan, (long)gVFPanIdx, NSStringFromClass([v class]));
        NSArray *cands = VFFindOuterScrolls(v);
        gVFPanScrolls = [NSMutableArray array];
        gVFPanScrollWasEnabled = [NSMutableArray array];
        gVFPanScrollStarts = [NSMutableArray array];
        for (UIScrollView *sv in cands) {
            [gVFPanScrolls addObject:sv];
            [gVFPanScrollWasEnabled addObject:@(sv.scrollEnabled)];
            [gVFPanScrollStarts addObject:[NSValue valueWithCGPoint:sv.contentOffset]];
        }
        // 6.2: do NOT freeze outer scroll here. Only freeze after a clear horizontal
        // intent is confirmed; otherwise vertical scrolling gets stuck / stutters.
        return;
    }

    if (!v) { gVFPanTargetCard = nil; VFCancelPanOverlay(); return; }
    if (gVFExiting) { gVFPanTargetCard = nil; VFCancelPanOverlay(); return; }
    UIWindow *win = v.window;
    UIView *coordHost = hostPan ? (gVFHostView ?: gestureView) : VFHostForGestureView(gestureView);
    CGPoint ht = [pan translationInView:coordHost];
    CGFloat dx = ht.x;                       // host/screen space: used for all decisions
    CGFloat dy = ht.y;
    CGPoint wt = (win && win != coordHost) ? [pan translationInView:win] : ht;
    CGFloat wdx = wt.x;                      // window space: used only to move overlay
    CGFloat wdy = wt.y;

    if (st == UIGestureRecognizerStateChanged) {
        if (gVFPanMode == 0) {
            CGFloat ax = fabs(dx), ay = fabs(dy);
            // 6.2.28: activation threshold only controls when the lift overlay appears.
            // A fast flick may jump from Began straight to Ended; that is committed at
            // Ended from the total translation/velocity (see below).
            if (ax >= 14.0 && ay < ax * 1.05) {
                gVFPanMode = 1;               // single-card horizontal delete gesture
                NSInteger idx = gVFPanIdx;
                if (idx < 0) idx = VFPreferredCardIndex(v, VFHostForGestureView(v));
                // Horizontal drag: freeze EVERY outer grid scroll and restore the
                // gesture-start offset (the deck must not move up/down while swiping).
                VFFreezePanScrolls();
                gVFPanIdx = idx;
                if (!gVFPanLayoutItem) gVFPanLayoutItem = VFCardDisplayItemAtIndex(idx);
                gVFPanStartDX = wdx;
                gVFPanStartDY = wdy;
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
            // 6.2.29: move the overlay in its own window space while progress/commit
            // stay in host space. Subtract activation vector so the card does not jump.
            CGFloat effWX = wdx - gVFPanStartDX;
            CGFloat effWY = wdy - gVFPanStartDY;
            gVFPanOverlay.center = CGPointMake(c.x + effWX, c.y + effWY);
            CGFloat prog = MIN(1.0, fabs(dx) / 160.0);
            CGFloat sc = 1.0 - 0.035 * prog;
            // 6.3.21: 拖动中随横向位移轻微倾斜，让卡片有被手指带起的手感；不改命中/判定。
            CGFloat rotDrag = (effWX / MAX(1.0, gVFPanOverlay.bounds.size.width)) * 0.040;
            if (rotDrag > 0.050) rotDrag = 0.050;
            if (rotDrag < -0.050) rotDrag = -0.050;
            gVFPanOverlay.transform = CGAffineTransformConcat(CGAffineTransformMakeRotation(rotDrag),
                                                              CGAffineTransformMakeScale(sc, sc));
            gVFPanOverlay.layer.shadowOpacity = 0.32f * (0.55f + 0.45f * (float)prog);
        }
        {
            CGFloat scrimProg = MIN(1.0, fabs(dx) / 120.0);
            VFDragScrimSetProgress(gVFHostView ?: coordHost, scrimProg);
        }
        return;
    }

    if (st == UIGestureRecognizerStateEnded || st == UIGestureRecognizerStateCancelled) {
        if (gVFPanActive && gVFPanOwner && gVFPanOwner != pan) return;
        int mode = gVFPanMode;
        NSInteger target = gVFPanIdx;
        if (target < 0 && v) target = VFPreferredCardIndex(v, VFHostForGestureView(v));
        CGFloat finalDX = dx;
        CGPoint endVel = [pan velocityInView:coordHost];
        CGPoint endWinVec = (win && win != coordHost) ? [pan translationInView:win] : CGPointMake(dx, dy);
        CGPoint endWinVel = (win && win != coordHost) ? [pan velocityInView:win] : endVel;

        BOOL commit = NO;
        BOOL fastFlick = NO;
        CGFloat adx = fabs(finalDX);
        BOOL horizontalOverall = (adx > 0.0 && fabs(dy) < adx * 1.15);
        CGFloat cardW = v ? v.bounds.size.width : 160.0;
        // 6.3.22: 防止“轻轻滑一下也删”。先要求明确的最小位移，
        // 快甩规则再用 80ms 速度投影判断落点；距离门槛提高到约 1/3 卡宽。
        CGFloat distThr = MIN(96.0, MAX(48.0, cardW * 0.34));
        CGFloat minTravel = MIN(44.0, MAX(28.0, cardW * 0.20));
        CGFloat vdir = (finalDX < 0.0) ? -endVel.x : endVel.x;
        CGFloat projDX = finalDX + endVel.x * 0.08;
        BOOL sameDir = (projDX < 0.0) == (finalDX < 0.0);
        BOOL projectedOut = (sameDir && fabs(projDX) >= distThr);
        if (st == UIGestureRecognizerStateEnded && target >= 0 && horizontalOverall) {
            BOOL flick = (adx >= minTravel && vdir >= 600.0 &&
                          fabs(endVel.x) > fabs(endVel.y) * 0.90 && projectedOut);
            if (mode == 1) {
                commit = (adx >= distThr) || flick;
            } else {
                // Began -> Ended without a Changed activation: 同样必须满足最小位移，
                // 避免快速轻点/抬手抖动被当成删除。
                commit = (adx >= distThr) ||
                         (adx >= minTravel && vdir >= 620.0 &&
                          fabs(endVel.x) > fabs(endVel.y) * 0.95 && projectedOut);
                fastFlick = commit;
            }
        }
        VFDiagLogf(@"PAN-END mode=%ld target=%ld dx=%.1f dy=%.1f vx=%.1f vy=%.1f w=(%.1f,%.1f) thr=%.1f min=%.1f commit=%d fast=%d", (long)gVFMode, (long)target, finalDX, dy, endVel.x, endVel.y, endWinVec.x, endWinVec.y, distThr, minTravel, (int)commit, (int)fastFlick);

        gVFPanTargetCard = nil;
        gVFPanActive = NO;
        gVFLastPanEnd = CFAbsoluteTimeGetCurrent();
        VFRestorePanScroll();                 // unfreeze the grid scroll

        UIView *ov = gVFPanOverlay;
        UIView *card = gVFPanCard;
        UIView *hdr = gVFPanHeader;
        CGFloat cardAlpha = gVFPanCardAlpha;
        CGFloat hdrAlpha = gVFPanHeaderAlpha;
        id killItem = gVFPanLayoutItem;
        gVFPanOverlay = nil; gVFPanCard = nil; gVFPanHeader = nil;
        gVFPanHeaderAlpha = 1.0;
        gVFPanIdx = -1; gVFPanMode = 0;
        gVFPanOwner = nil;
        gVFPanLayoutItem = nil;
        gVFPanStartDX = 0.0;
        gVFPanStartDY = 0.0;

        if (commit) {
            VFHapticCommit();
            VFDragScrimFadeOut();
            // 6.3.23: 极快轻甩可能没有经过 Changed 激活，此时补抓 overlay，
            // 让快甩也走同一套飞出动画；删除顺序和失败恢复保持原样。
            UIView *fastOv = nil;
            UIView *fastHdr = nil;
            if (!ov && v && win) {
                CGRect wr = CGRectZero;
                fastOv = VFCaptureCardOverlay(v, &fastHdr, &wr);
                if (fastOv) {
                    [win addSubview:fastOv];
                    v.alpha = 0.0;
                    v.layer.opacity = 0.0f;
                    if (fastHdr) {
                        fastHdr.alpha = 0.0;
                        fastHdr.layer.opacity = 0.0f;
                    }
                    ov = fastOv;
                }
            }
            // vgrid10: restore the real card/header and delete its captured display
            // item IMMEDIATELY in this same runloop (so the grid relayouts at once and
            // the next swipe can start without waiting). The captured overlay then
            // flies offscreen independently; its completion only removes itself and
            // never touches recycled card/header views.
            if (!killItem) killItem = VFCardDisplayItemAtIndex(target);
            if (card) {
                card.alpha = (cardAlpha > 0.01) ? cardAlpha : 1.0;
                card.layer.opacity = 1.0f;
            }
            if (hdr) {
                hdr.alpha = (hdrAlpha > 0.01) ? hdrAlpha : 1.0;
                hdr.layer.opacity = 1.0f;
            }
            BOOL didKill = VFKillCardItem(killItem);
            VFDiagLogf(@"PAN-KILL mode=%ld target=%ld bid=%@ did=%d", (long)gVFMode, (long)target, VFLayoutBundleID(killItem), (int)didKill);
            if (!didKill && fastOv) {
                if (v) { v.alpha = 1.0; v.layer.opacity = 1.0f; }
                if (fastHdr) { fastHdr.alpha = 1.0; fastHdr.layer.opacity = 1.0f; }
                [fastOv removeFromSuperview];
                ov = nil;
            }
            if (ov) {
                if (win) VFAnimateOverlayFlyOut(ov, win, endWinVec, endWinVel,
                                                CGPointMake(finalDX < 0.0 ? -1.0 : 1.0, 0.0), 0, NO);
                else [ov removeFromSuperview];
            }
            return;
        }
        if (mode == 1) {
            VFDragScrimFadeOut();
            VFAnimateOverlayReturn(ov, card, cardAlpha, hdr, hdrAlpha,
                                   MIN(1.0, hypot(endWinVel.x, endWinVel.y) / 900.0), NO);
        }
        return;
    }

    if (st == UIGestureRecognizerStateFailed) {
        gVFPanTargetCard = nil;
        VFCancelPanOverlay();
    }
}

- (void)handleCapsulePan:(UIPanGestureRecognizer *)pan {
    UIView *gestureView = pan.view;
    if (!gestureView || gClearing) return;
    UIGestureRecognizerState st = pan.state;
    BOOL hostPan = (objc_getAssociatedObject(pan, "VFlowHostPan") != nil);
    UIView *host = gVFHostView ?: gestureView;
    UIView *v = hostPan ? gVFPanTargetCard : gestureView;
    // 6.3.3: same ownership guard as grid/timeline; prevents a second recognizer's
    // Ended callback from deleting the next capsule card after the owner finished.
    if (st == UIGestureRecognizerStateBegan) {
        if (gVFPanActive && gVFPanOwner && gVFPanOwner != pan) return;
        if (gVFPanActive) return;
    } else if (gVFPanOwner != pan) {
        return;
    }

    if (st == UIGestureRecognizerStateBegan) {
        VFCapsuleCancelDeleteSettle();
        VFCancelPanOverlay();
        VFDropOrphanExitOverlays(v.window ?: host.window);
        if (hostPan) {
            CGPoint p = [pan locationInView:host];
            v = VFPanCardAtPoint(host, p);
        } else {
            v = gestureView;
        }
        gVFPanTargetCard = v;
        gVFLastPanEnd = 0.0;
        gVFPanMode = 0;
        gVFPanStartDX = 0.0;
        gVFPanStartDY = 0.0;
        gVFPanIdx = v ? VFPreferredCardIndex(v, host) : -1;
        gVFPanLayoutItem = VFCardDisplayItemAtIndex(gVFPanIdx);
        gVFPanActive = YES;
        gVFPanOwner = pan;
        VFDiagLogf(@"PAN-START mode=2 hostPan=%d target=%ld card=%@", (int)hostPan, (long)gVFPanIdx, NSStringFromClass([v class]));
        if (v) VFLockSingleCard(v);
        return;
    }

    if (!hostPan && !v) { VFCancelPanOverlay(); return; }

    UIWindow *win = v.window ?: host.window;
    UIView *coordHost = hostPan ? host : VFHostForGestureView(gestureView);
    CGPoint ht = [pan translationInView:coordHost];
    CGFloat dx = ht.x;                       // host/screen space: used for all decisions
    CGFloat dy = ht.y;
    CGPoint wt = (win && win != coordHost) ? [pan translationInView:win] : ht;
    CGFloat wdx = wt.x;                      // window space: used only to move overlay
    CGFloat wdy = wt.y;

    if (st == UIGestureRecognizerStateChanged) {
        if (gVFPanMode == 0) {
            if (fabs(dx) >= 12.0 && fabs(dx) > fabs(dy) * 1.05) {
                // Capsule cards only support vertical swipe-up delete; ignore sideways.
                gVFLastPanEnd = CFAbsoluteTimeGetCurrent();
                VFCancelPanOverlay();
                gVFLastPanEnd = CFAbsoluteTimeGetCurrent();
                return;
            }
            if (dy <= -12.0 && fabs(dy) > fabs(dx) * 1.05 && v) {
                gVFPanMode = 3;
                VFDiagLogf(@"PAN-ACTIVATE mode=2 target=%ld dy=%.1f", (long)gVFPanIdx, dy);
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
                gVFPanStartDY = wdy;
                gVFPanStartDX = wdx;
                if (win) {
                    CGRect wr = CGRectZero;
                    UIView *header = nil;
                    UIView *ov = VFCapsuleCaptureOverlay(v, &header, &wr);
                    if (ov) {
                        gVFPanOverlay = ov;
                        gVFPanHomeCenter = ov.center;
                        gVFPanCard = v;
                        gVFPanCardAlpha = (v.alpha > 0.01) ? v.alpha : 1.0;
                        [win addSubview:ov];
                        v.alpha = 0.0;
                        v.layer.opacity = 0.0f;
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
        if (gVFPanMode != 3) return;
        VFFreezePanScrolls();
        if (gVFPanCard) { gVFPanCard.alpha = 0.0; gVFPanCard.layer.opacity = 0.0f; }
        if (gVFPanHeader) { gVFPanHeader.alpha = 0.0; gVFPanHeader.layer.opacity = 0.0f; }
        if (gVFPanOverlay) {
            // 6.2.29: one overlay; move it along the window-space drag vector so a
            // landscape upward swipe lifts upward on screen rather than sideways.
            CGFloat effWX = wdx - gVFPanStartDX;
            CGFloat effWY = wdy - gVFPanStartDY;
            CGPoint home = gVFPanHomeCenter;
            gVFPanOverlay.center = CGPointMake(home.x + effWX, home.y + effWY);
            CGFloat prog = MIN(1.0, fabs(dy) / 110.0);
            CGFloat sc = 1.0 + 0.022 * prog;
            // 6.3.21: 上滑时随横向偏移加入极轻微倾斜，保持上滑方向不偏。
            CGFloat rotDrag = (effWX / MAX(1.0, gVFPanOverlay.bounds.size.width)) * 0.016;
            if (rotDrag > 0.022) rotDrag = 0.022;
            if (rotDrag < -0.022) rotDrag = -0.022;
            gVFPanOverlay.transform = CGAffineTransformConcat(CGAffineTransformMakeRotation(rotDrag),
                                                              CGAffineTransformMakeScale(sc, sc));
            gVFPanOverlay.layer.shadowOpacity = 0.32f * (0.60f + 0.40f * (float)prog);
        }
        {
            CGFloat scrimProg = MIN(1.0, fabs(dy) / 150.0);
            VFDragScrimSetProgress(host, scrimProg);
        }
        return;
    }

    if (st == UIGestureRecognizerStateEnded || st == UIGestureRecognizerStateCancelled) {
        if (gVFPanActive && gVFPanOwner && gVFPanOwner != pan) return;
        int mode = gVFPanMode;
        NSInteger target = gVFPanIdx;
        if (target < 0 && v) target = VFPreferredCardIndex(v, host);
        CGFloat finalDX = dx;
        CGFloat finalDY = dy;
        CGPoint vel = [pan velocityInView:coordHost];
        CGPoint endWinVec = (win && win != coordHost) ? [pan translationInView:win] : CGPointMake(dx, dy);
        CGPoint endWinVel = (win && win != coordHost) ? [pan velocityInView:win] : vel;

        // 6.2.28: commit decision is made on the Ended sample itself using total
        // translation + release velocity (same shape as Ultra Switcher handleSwipe:
        // travel past 0.26 * card length OR a decisive upward fling). The old code
        // required a Changed event to reach -12pt, then used effFinal (translation
        // AFTER activation, making the real threshold ~102pt); fast flicks that skip
        // Changed were dropped completely in mode 0.
        CGRect vr = (v && win) ? [v convertRect:v.bounds toView:win] : CGRectZero;
        CGFloat cardH = (vr.size.width > 4.0 && vr.size.height > 4.0) ? MIN(vr.size.width, vr.size.height) : 127.5;
        // 6.3.22: 上滑删卡同样先要求明确位移；短距离轻滑/抬手抖动不再按快甩删除。
        CGFloat distThr = MIN(96.0, MAX(48.0, cardH * 0.34));
        CGFloat minTravel = MIN(44.0, MAX(28.0, cardH * 0.20));
        BOOL verticalTravel = (finalDY < 0.0 && fabs(finalDY) >= fabs(finalDX) * 0.60);
        BOOL capCommit = NO;
        CGFloat projDY = finalDY + vel.y * 0.08;
        BOOL projectedOut = (verticalTravel && projDY <= -distThr);
        if (st == UIGestureRecognizerStateEnded && target >= 0) {
            capCommit = (verticalTravel && finalDY <= -distThr) ||
                        (verticalTravel && finalDY <= -minTravel && vel.y <= -600.0 &&
                         fabs(vel.y) > fabs(vel.x) * 0.75 && projectedOut);
        }

        gVFPanTargetCard = nil;
        gVFPanActive = NO;
        gVFPanOwner = nil;

        if (mode != 3) {
            VFDiagLogf(@"PAN-END mode=2 target=%ld dy=%.1f dx=%.1f vy=%.1f w=(%.1f,%.1f) thr=%.1f min=%.1f commit=%d fast=1", (long)target, finalDY, finalDX, vel.y, endWinVec.x, endWinVec.y, distThr, minTravel, (int)capCommit);
            gVFLastPanEnd = CFAbsoluteTimeGetCurrent();
            if (capCommit) {
                VFDragScrimFadeOut();
                id killItem = gVFPanLayoutItem ?: VFCardDisplayItemAtIndex(target);
                VFCancelPanOverlay();
                gVFPanLayoutItem = nil;
                // 6.3.23: 极快上滑跳过 Changed 时补抓 overlay，避免“突然消失”。
                UIView *fastOv = nil;
                UIView *fastHdr = nil;
                UIWindow *fastWin = (v && v.window) ? v.window : (host.window ?: win);
                if (v && fastWin) {
                    CGRect wr = CGRectZero;
                    fastOv = VFCapsuleCaptureOverlay(v, &fastHdr, &wr);
                    if (fastOv) {
                        [fastWin addSubview:fastOv];
                        v.alpha = 0.0;
                        v.layer.opacity = 0.0f;
                        if (fastHdr) {
                            fastHdr.alpha = 0.0;
                            fastHdr.layer.opacity = 0.0f;
                        }
                    }
                }
                BOOL didKill = killItem ? VFKillCardItem(killItem) : NO;
                VFDiagLogf(@"PAN-KILL mode=2 target=%ld bid=%@ did=%d fast=1", (long)target, VFLayoutBundleID(killItem), (int)didKill);
                if (fastOv) {
                    if (didKill) {
                        VFFlyOutCapsuleFastExit(fastOv, fastWin, endWinVec, endWinVel, finalDY);
                    } else {
                        if (v) { v.alpha = 1.0; v.layer.opacity = 1.0f; }
                        if (fastHdr) { fastHdr.alpha = 1.0; fastHdr.layer.opacity = 1.0f; }
                        [fastOv removeFromSuperview];
                    }
                }
            } else {
                VFCancelPanOverlay();
            }
            return;
        }

        {
            CGFloat liftStartDY = gVFPanStartDY;
            CGFloat effFinal = finalDY - liftStartDY;
            BOOL commit = capCommit;
            VFDiagLogf(@"PAN-END mode=2 target=%ld dy=%.1f eff=%.1f vy=%.1f w=(%.1f,%.1f) thr=%.1f min=%.1f commit=%d", (long)target, finalDY, effFinal, vel.y, endWinVec.x, endWinVec.y, distThr, minTravel, (int)commit);
            gVFLastPanEnd = CFAbsoluteTimeGetCurrent();
            VFRestorePanScroll();

            UIView *ov = gVFPanOverlay;
            UIView *card = gVFPanCard;
            UIView *hdr = gVFPanHeader;
            CGFloat cardAlpha = gVFPanCardAlpha;
            CGFloat hdrAlpha = gVFPanHeaderAlpha;
            CGPoint home = gVFPanHomeCenter;
            id killItem = gVFPanLayoutItem;
            gVFPanOverlay = nil; gVFPanCard = nil; gVFPanHeader = nil;
            gVFPanHeaderAlpha = 1.0;
            gVFPanIdx = -1; gVFPanMode = 0;
            gVFPanLayoutItem = nil;
            gVFPanStartDX = 0.0;
            gVFPanStartDY = 0.0;

            if (commit) {
                VFHapticCommit();
                VFDragScrimFadeOut();
                // Match the 6.1.5 stable path: restore the real card/header first, then
                // delete the captured display item immediately. The overlay flies offscreen
                // by itself; its completion only removes the overlay and must not touch the
                // recycled real card/header.
                if (!killItem) killItem = VFCardDisplayItemAtIndex(target);
                if (card) {
                    card.alpha = (cardAlpha > 0.01) ? cardAlpha : 1.0;
                    card.layer.opacity = 1.0f;
                }
                if (hdr) {
                    hdr.alpha = (hdrAlpha > 0.01) ? hdrAlpha : 1.0;
                    hdr.layer.opacity = 1.0f;
                }
                BOOL didKill = killItem ? VFKillCardItem(killItem) : NO;
                VFDiagLogf(@"PAN-KILL mode=2 target=%ld bid=%@ did=%d", (long)target, VFLayoutBundleID(killItem), (int)didKill);
                if (ov) {
                    if (win) VFAnimateOverlayFlyOut(ov, win, endWinVec, endWinVel,
                                                    CGPointMake(0.0, finalDY <= 0.0 ? -1.0 : 1.0), 1, NO);
                    else [ov removeFromSuperview];
                }
                return;
            }

            VFDragScrimFadeOut();
            VFAnimateOverlayReturn(ov, card, cardAlpha, hdr, hdrAlpha,
                                   MIN(1.5, fabs(vel.y) / 900.0), YES);
            return;
        }

        VFCancelPanOverlay();
        return;
    }

    if (st == UIGestureRecognizerStateFailed) {
        gVFPanTargetCard = nil;
        VFCancelPanOverlay();
    }
}

@end
