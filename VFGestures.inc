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
    if (gVFNativeGrid && gVFVerticalGrid) {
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
        VFDiagLog(@"PAN-SHOULD-BEGIN mode=%ld host=%@ bounds=(%.1f,%.1f) loc=(%.1f,%.1f) translation=(%.1f,%.1f) velocity=(%.1f,%.1f) hit=%@",
                  (long)gVFMode, NSStringFromClass([diagHost class]), diagHost.bounds.size.width, diagHost.bounds.size.height,
                  diagP.x, diagP.y, t.x, t.y, vel.x, vel.y, diagHit ? NSStringFromClass([diagHit class]) : @"(none)");
        if (gVFMode == VF_MODE_CAPSULE) {
            if (objc_getAssociatedObject(gestureRecognizer, "VFlowHostPan")) {
                UIView *host = diagHost;
                CGPoint p = diagP;
                if (VFPointInHUD(host, p)) { VFDiagLog(@"PAN-REJECT reason=HUD"); return NO; }
                if (VFCapsulePointInBar(host, p)) { VFDiagLog(@"PAN-REJECT reason=capsule-bar"); return NO; }
                // 6.2.1: light upward lift only; horizontal drift does not start a drag.
                BOOL upward = (t.y <= -4.0 && fabs(t.y) > fabs(t.x) * 0.85) ||
                              (vel.y <= -120.0 && fabs(vel.y) > fabs(vel.x) * 1.10);
                if (upward && diagHit) { VFDiagLog(@"PAN-ACCEPT capsule"); return YES; }
                VFDiagLog(@"PAN-REJECT reason=upward-or-hit upward=%d hit=%d", (int)upward, (int)(diagHit != nil));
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
        if (!horizontal) { VFDiagLog(@"PAN-REJECT reason=horizontal"); return NO; }
        if (objc_getAssociatedObject(gestureRecognizer, "VFlowHostPan")) {
            UIView *host = diagHost;
            CGPoint p = diagP;
            if (VFPointInHUD(host, p)) { VFDiagLog(@"PAN-REJECT reason=HUD"); return NO; }
            if (!diagHit) { VFDiagLog(@"PAN-REJECT reason=card-miss"); return NO; }
        }
    }
    return YES;
}

- (void)handleBlankTap:(UITapGestureRecognizer *)tap {
    if (gVFMode == VF_MODE_CAPSULE) return;
    if (!gEnabled || gClearing || gVFExiting) return;
    if (gVFPanActive || gVFPanMode == 1) return;
    double now = CFAbsoluteTimeGetCurrent();
    if ((now - gVFLastPanEnd) < 0.20) return;
    if ((now - gVFBlankExitStamp) < 0.45) return;
    UIView *host = tap.view ?: gVFHostView;
    if (!host) return;
    CGPoint p = [tap locationInView:host];
    if (p.y < gVFSafeTopInset + 8.0) return;      // 状态栏区域不抢
    if (VFPointInHUD(host, p)) return;            // 齿轮 / ✕ / 设置面板
    if (VFCardContainerAtPoint(host, p)) return;  // 卡片交给卡片 tap 处理
    // 6.2: tapping the app icon/name header opens that app; taps just beside a card
    // are ignored instead of accidentally dismissing the switcher.
    UIView *hdr = VFCardHeaderAtPoint(host, p);
    if (hdr) {
        NSInteger hidx = VFCardIndexForView(hdr, host);
        if (hidx >= 0) {
            gVFBlankExitStamp = now;
            VFOpenCardAtIndex(hidx);
        }
        return;
    }
    if (VFPointNearCard(host, p, 14.0)) return;
    if (!VFSwitcherCanExit() || !VFAuthSwitcherVisible(host)) return;
    gVFBlankExitStamp = now;
    VFClearHideForLeave();
    id coord = VFCoordinator();
    SEL ds = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
    if (coord && [coord respondsToSelector:ds]) {
        @try { ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, ds, YES); }
        @catch (__unused NSException *e) {}
    }
}

- (void)handleCardTap:(UITapGestureRecognizer *)tap {
    UIView *v = tap.view;
    if (!v || !gEnabled || gClearing || gVFExiting) return;
    double nowTap = CFAbsoluteTimeGetCurrent();
    if (gVFMode == VF_MODE_CAPSULE) {
        if (gVFPanMode != 0 || (nowTap - gVFLastPanEnd) < 0.24) return;
    } else {
        if (gVFPanMode == 1 || (nowTap - gVFLastPanEnd) < 0.28) return;
    }
    if (!VFSwitcherCanExit() || !VFAuthSwitcherVisible(v)) return;
    UIView *host = VFHostForGestureView(v);
    if (gVFMode != VF_MODE_CAPSULE && VFSwitcherScrollBusy(host)) return;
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
            VFDiagLog(@"PAN-MISS mode=%ld hostPan=%d card=%@ win=%d exiting=%d", (long)gVFMode, (int)hostPan, NSStringFromClass([v class]), (int)(v.window != nil), (int)gVFExiting);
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
        gVFPanIdx = VFCardIndexForView(v, idxHost);
        gVFPanLayoutItem = VFCardDisplayItemAtIndex(gVFPanIdx);
        VFDiagLog(@"PAN-START mode=%ld hostPan=%d target=%ld card=%@", (long)gVFMode, (int)hostPan, (long)gVFPanIdx, NSStringFromClass([v class]));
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
                if (idx < 0) idx = VFCardIndexForView(v, VFHostForGestureView(v));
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
            gVFPanOverlay.transform = CGAffineTransformMakeScale(sc, sc);
            gVFPanOverlay.layer.shadowOpacity = 0.32f * (0.55f + 0.45f * (float)prog);
        }
        return;
    }

    if (st == UIGestureRecognizerStateEnded || st == UIGestureRecognizerStateCancelled) {
        if (gVFPanActive && gVFPanOwner && gVFPanOwner != pan) return;
        int mode = gVFPanMode;
        NSInteger target = gVFPanIdx;
        if (target < 0 && v) target = VFCardIndexForView(v, VFHostForGestureView(v));
        CGFloat finalDX = dx;
        CGPoint endVel = [pan velocityInView:coordHost];
        CGPoint endWinVec = (win && win != coordHost) ? [pan translationInView:win] : CGPointMake(dx, dy);

        BOOL commit = NO;
        BOOL fastFlick = NO;
        CGFloat adx = fabs(finalDX);
        BOOL horizontalOverall = (adx > 0.0 && fabs(dy) < adx * 1.15);
        CGFloat cardW = v ? v.bounds.size.width : 160.0;
        // 6.2.28: adaptive distance like Ultra Switcher's 0.26 * card length;
        // a horizontal fling commits even when no Changed event crossed 14pt.
        CGFloat distThr = MIN(72.0, MAX(36.0, cardW * 0.26));
        CGFloat vdir = (finalDX < 0.0) ? -endVel.x : endVel.x;
        if (st == UIGestureRecognizerStateEnded && target >= 0 && horizontalOverall) {
            BOOL flick = (adx >= 16.0 && vdir > 450.0 && fabs(endVel.x) > fabs(endVel.y) * 0.90);
            if (mode == 1) {
                commit = (adx >= distThr) || flick;
            } else {
                // Began -> Ended without a Changed activation: commit directly here.
                commit = (adx >= distThr) || (adx >= 16.0 && vdir > 520.0 && fabs(endVel.x) > fabs(endVel.y) * 0.95);
                fastFlick = commit;
            }
        }
        VFDiagLog(@"PAN-END mode=%ld target=%ld dx=%.1f dy=%.1f vx=%.1f vy=%.1f w=(%.1f,%.1f) thr=%.1f commit=%d fast=%d", (long)gVFMode, (long)target, finalDX, dy, endVel.x, endVel.y, endWinVec.x, endWinVec.y, distThr, (int)commit, (int)fastFlick);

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
            VFDiagLog(@"PAN-KILL mode=%ld target=%ld bid=%@ did=%d", (long)gVFMode, (long)target, VFLayoutBundleID(killItem), (int)didKill);
            if (ov && win) {
                objc_setAssociatedObject(ov, "VFlowExitOverlay", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                __weak UIView *wov = ov;
                // vgrid13 + 6.2.29: fly fully off-screen along the gesture's real
                // window-space vector (orientation-safe in landscape).
                CGPoint wv = endWinVec;
                CGPoint fb = CGPointMake(finalDX < 0.0 ? -1.0 : 1.0, 0.0);
                CGPoint outC = VFExitCenterAlongVector(gVFPanHomeCenter, ov.bounds.size, wv, win, fb);
                [UIView animateWithDuration:0.22 delay:0.0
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
        gVFPanIdx = v ? VFCardIndexForView(v, host) : -1;
        gVFPanLayoutItem = VFCardDisplayItemAtIndex(gVFPanIdx);
        gVFPanActive = YES;
        gVFPanOwner = pan;
        VFDiagLog(@"PAN-START mode=2 hostPan=%d target=%ld card=%@", (int)hostPan, (long)gVFPanIdx, NSStringFromClass([v class]));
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
                VFDiagLog(@"PAN-ACTIVATE mode=2 target=%ld dy=%.1f", (long)gVFPanIdx, dy);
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
            gVFPanOverlay.transform = CGAffineTransformMakeScale(sc, sc);
            gVFPanOverlay.layer.shadowOpacity = 0.32f * (0.60f + 0.40f * (float)prog);
        }
        return;
    }

    if (st == UIGestureRecognizerStateEnded || st == UIGestureRecognizerStateCancelled) {
        if (gVFPanActive && gVFPanOwner && gVFPanOwner != pan) return;
        int mode = gVFPanMode;
        NSInteger target = gVFPanIdx;
        if (target < 0 && v) target = VFCardIndexForView(v, host);
        CGFloat finalDX = dx;
        CGFloat finalDY = dy;
        CGPoint vel = [pan velocityInView:coordHost];
        CGPoint endWinVec = (win && win != coordHost) ? [pan translationInView:win] : CGPointMake(dx, dy);

        // 6.2.28: commit decision is made on the Ended sample itself using total
        // translation + release velocity (same shape as Ultra Switcher handleSwipe:
        // travel past 0.26 * card length OR a decisive upward fling). The old code
        // required a Changed event to reach -12pt, then used effFinal (translation
        // AFTER activation, making the real threshold ~102pt); fast flicks that skip
        // Changed were dropped completely in mode 0.
        CGRect vr = (v && win) ? [v convertRect:v.bounds toView:win] : CGRectZero;
        CGFloat cardH = (vr.size.width > 4.0 && vr.size.height > 4.0) ? MIN(vr.size.width, vr.size.height) : 127.5;
        CGFloat distThr = MIN(72.0, MAX(32.0, cardH * 0.26));
        BOOL verticalTravel = (finalDY < 0.0 && fabs(finalDY) >= fabs(finalDX) * 0.60);
        BOOL capCommit = NO;
        if (st == UIGestureRecognizerStateEnded && target >= 0) {
            capCommit = (verticalTravel && finalDY <= -distThr) ||
                        (finalDY <= -10.0 && vel.y <= -520.0 && fabs(vel.y) > fabs(vel.x) * 0.75);
        }

        gVFPanTargetCard = nil;
        gVFPanActive = NO;
        gVFPanOwner = nil;

        if (mode != 3) {
            VFDiagLog(@"PAN-END mode=2 target=%ld dy=%.1f dx=%.1f vy=%.1f w=(%.1f,%.1f) thr=%.1f commit=%d fast=1", (long)target, finalDY, finalDX, vel.y, endWinVec.x, endWinVec.y, distThr, (int)capCommit);
            gVFLastPanEnd = CFAbsoluteTimeGetCurrent();
            if (capCommit) {
                id killItem = gVFPanLayoutItem ?: VFCardDisplayItemAtIndex(target);
                VFCancelPanOverlay();
                gVFPanLayoutItem = nil;
                BOOL didKill = killItem ? VFKillCardItem(killItem) : NO;
                VFDiagLog(@"PAN-KILL mode=2 target=%ld bid=%@ did=%d fast=1", (long)target, VFLayoutBundleID(killItem), (int)didKill);
            } else {
                VFCancelPanOverlay();
            }
            return;
        }

        {
            CGFloat liftStartDY = gVFPanStartDY;
            CGFloat effFinal = finalDY - liftStartDY;
            BOOL commit = capCommit;
            VFDiagLog(@"PAN-END mode=2 target=%ld dy=%.1f eff=%.1f vy=%.1f w=(%.1f,%.1f) thr=%.1f commit=%d", (long)target, finalDY, effFinal, vel.y, endWinVec.x, endWinVec.y, distThr, (int)commit);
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
                VFDiagLog(@"PAN-KILL mode=2 target=%ld bid=%@ did=%d", (long)target, VFLayoutBundleID(killItem), (int)didKill);
                if (ov && win) {
                    objc_setAssociatedObject(ov, "VFlowExitOverlay", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                    __weak UIView *wov = ov;
                    CGPoint fb = CGPointMake(0.0, finalDY <= 0.0 ? -1.0 : 1.0);
                    CGPoint outC = VFExitCenterAlongVector(home, ov.bounds.size, endWinVec, win, fb);
                    [UIView animateWithDuration:0.18 delay:0.0
                                        options:(UIViewAnimationOptionCurveEaseOut | UIViewAnimationOptionBeginFromCurrentState)
                                     animations:^{
                        wov.center = outC;
                        wov.transform = CGAffineTransformMakeScale(0.90, 0.90);
                        wov.alpha = 0.0;
                    } completion:^(BOOL finished) {
                        [wov removeFromSuperview];
                    }];
                } else if (ov) {
                    [ov removeFromSuperview];
                }
                return;
            }

            if (ov) {
                gVFPanReturnOverlay = ov;
                gVFPanReturnCard = card;
                gVFPanReturnAlpha = cardAlpha;
                gVFPanReturnHeader = hdr;
                gVFPanReturnHeaderAlpha = hdrAlpha;
                __weak UIView *wov = ov;
                __weak UIView *wcard = card;
                __weak UIView *whdr = hdr;
                CGFloat iv = MIN(1.5, fabs(vel.y) / 900.0);
                [UIView animateWithDuration:0.30 delay:0.0
                                    usingSpringWithDamping:0.84
                                     initialSpringVelocity:iv
                                      options:(UIViewAnimationOptionCurveEaseOut | UIViewAnimationOptionBeginFromCurrentState)
                                 animations:^{
                    wov.center = home;
                    wov.transform = CGAffineTransformIdentity;
                    wov.alpha = 1.0;
                    wov.layer.shadowOpacity = 0.32f;
                } completion:^(BOOL finished) {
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
            } else {
                if (card) { card.alpha = (cardAlpha > 0.01) ? cardAlpha : 1.0; card.layer.opacity = 1.0f; }
                if (hdr) { hdr.alpha = (hdrAlpha > 0.01) ? hdrAlpha : 1.0; hdr.layer.opacity = 1.0f; }
            }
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
