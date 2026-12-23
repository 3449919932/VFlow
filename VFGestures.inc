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
        if (gVFMode == VF_MODE_CAPSULE) {
            if (objc_getAssociatedObject(gestureRecognizer, "VFlowHostPan")) {
                UIView *host = gVFHostView ?: pv;
                CGPoint p = [pan locationInView:host];
                if (VFPointInHUD(host, p)) return NO;
                if (VFCapsulePointInBar(host, p)) return NO;
                BOOL upward = (t.y <= -4.0 && fabs(t.y) > fabs(t.x) * 0.85) ||
                              (vel.y <= -120.0 && fabs(vel.y) > fabs(vel.x) * 1.10);
                if (upward && VFCardContainerAtPoint(host, p)) return YES;
                return NO;
            }
            return YES;
        }
        // Grid / timeline: horizontal swipe-to-delete on cards only; vertical
        // scrolling is left to the outer switcher scroll view.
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
        if (gVFPanMode != 0 || (nowTap - gVFLastPanEnd) < 0.20) return;
    } else {
        if (gVFPanMode == 1 || (nowTap - gVFLastPanEnd) < 0.25) return;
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
    if (gVFMode == VF_MODE_CAPSULE) [self handleCapsulePan:pan];
    else [self handleTimelinePan:pan];
}

- (void)handleTimelinePan:(UIPanGestureRecognizer *)pan {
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

- (void)handleCapsulePan:(UIPanGestureRecognizer *)pan {
    UIView *gestureView = pan.view;
    if (!gestureView || gClearing) return;
    UIGestureRecognizerState st = pan.state;
    BOOL hostPan = (objc_getAssociatedObject(pan, "VFlowHostPan") != nil);
    UIView *host = gVFHostView ?: gestureView;
    UIView *v = hostPan ? gVFPanTargetCard : gestureView;

    if (st == UIGestureRecognizerStateBegan) {
        VFCancelPanOverlay();
        if (hostPan) {
            CGPoint p = [pan locationInView:host];
            v = VFCardContainerAtPoint(host, p);
        } else {
            v = gestureView;
        }
        gVFPanTargetCard = v;
        gVFLastPanEnd = 0.0;
        gVFPanMode = 0;
        gVFPanIdx = v ? VFCardIndexForView(v, host) : -1;
        gVFPanActive = YES;
        if (v) VFLockSingleCard(v);
        return;
    }

    if (!hostPan && !v) { VFCancelPanOverlay(); return; }

    UIWindow *win = v.window ?: host.window;
    CGPoint t = [pan translationInView:win ?: gestureView];
    CGFloat dx = t.x;
    CGFloat dy = t.y;

    if (st == UIGestureRecognizerStateChanged) {
        if (gVFPanMode == 0) {
            if (fabs(dx) >= 12.0 && fabs(dx) > fabs(dy) * 1.05) {
                // Horizontal drag on cards is disabled in capsule mode.
                VFCancelPanOverlay();
                gVFPanActive = NO;
                gVFPanTargetCard = nil;
                gVFPanMode = 0;
                return;
            }
            if (dy <= -12.0 && fabs(dy) > fabs(dx) * 1.05 && v) {
                gVFPanMode = 3;              // vertical up on a card: clear it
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
            CGPoint c = gVFPanHomeCenter;
            gVFPanOverlay.center = CGPointMake(c.x, c.y + dy);
            CGFloat prog = MIN(1.0, fabs(dy) / 180.0);
            CGFloat sc = 1.0 - 0.045 * prog;
            gVFPanOverlay.transform = CGAffineTransformMakeScale(sc, sc);
            gVFPanOverlay.layer.shadowOpacity = 0.32f * (0.55f + 0.45f * (float)prog);
        }
        return;
    }

    if (st == UIGestureRecognizerStateEnded || st == UIGestureRecognizerStateCancelled) {
        int mode = gVFPanMode;
        NSInteger target = gVFPanIdx;
        CGFloat finalDX = dx;
        CGFloat finalDY = dy;
        CGPoint vel = [pan velocityInView:win ?: gestureView];

        gVFPanTargetCard = nil;
        gVFPanActive = NO;

        if (mode == 3) {
            BOOL commit = NO;
            if (st == UIGestureRecognizerStateEnded && target >= 0) {
                commit = (finalDY <= -90.0) || (vel.y <= -450.0);
            }
            gVFLastPanEnd = CFAbsoluteTimeGetCurrent();
            VFRestorePanScroll();

            UIView *ov = gVFPanOverlay;
            UIView *card = gVFPanCard;
            UIView *hdr = gVFPanHeader;
            CGFloat cardAlpha = gVFPanCardAlpha;
            CGFloat hdrAlpha = gVFPanHeaderAlpha;
            gVFPanOverlay = nil; gVFPanCard = nil; gVFPanHeader = nil;
            gVFPanHeaderAlpha = 1.0;
            gVFPanIdx = -1; gVFPanMode = 0;

            if (commit) {
                id killItem = VFCardDisplayItemAtIndex(target);
                VFCapsuleLog(@"swipe-up delete idx=%ld", (long)target);
                if (card) { card.alpha = (cardAlpha > 0.01) ? cardAlpha : 1.0; card.layer.opacity = 1.0f; }
                if (hdr) { hdr.alpha = (hdrAlpha > 0.01) ? hdrAlpha : 1.0; hdr.layer.opacity = 1.0f; }
                VFKillCardItem(killItem);
                if (ov && win) {
                    objc_setAssociatedObject(ov, "VFlowExitOverlay", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                    __weak UIView *wov = ov;
                    CGFloat outY = -ov.bounds.size.height - 50.0;
                    CGPoint outC = CGPointMake(gVFPanHomeCenter.x, outY);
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

