// VFlow 6.4.1: 卡片/滚动锁定与转场同步辅助（从 Tweak.x 拆出，非 Logos hook）
#pragma mark - Card locks / transition helpers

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
    return gEnabled && !gVFExiting;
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
}


// 4.53: lock a single card container immediately when it enters the window / is reused
// while scrolling. Cards recycled during a fast scroll used to miss the idle full-tree
// pass, keeping SpringBoard's native swipe-up-to-kill gesture alive.
// vgrid11: one host-level horizontal pan instead of per-card pans. Per-card pans
// changed SpringBoard's scroll/lift arbitration (grid scroll froze, single cards
// lifted vertically). A host pan leaves the card hierarchy exactly like vgrid4.
static void VFEnsureHostCardPan(UIView *host) {
    if (!host || !gEnabled || gVFExiting) return;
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
    // 自己接管空白点击：不依赖 SpringBoard 在混合网格里时灵时不灵的原生空白 tap。
    if (!objc_getAssociatedObject(host, "VFlowHostBlankTap")) {
        objc_setAssociatedObject(host, "VFlowHostBlankTap", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        UITapGestureRecognizer *btap = [[UITapGestureRecognizer alloc] initWithTarget:[VFTapProxy shared] action:@selector(handleBlankTap:)];
        btap.numberOfTapsRequired = 1;
        btap.numberOfTouchesRequired = 1;
        btap.delegate = [VFTapProxy shared];
        btap.cancelsTouchesInView = NO;
        btap.delaysTouchesBegan = NO;
        btap.delaysTouchesEnded = NO;
        objc_setAssociatedObject(btap, "VFlowOwned", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [host addGestureRecognizer:btap];
    }
    }

// 6.3.5: SpringBoard can recreate/re-enable its container tap recognizer after the
// first lock pass. Re-block the container's direct recognizers cheaply on every layout.
static void VFBlockCardDirectRecognizers(UIView *card) {
    if (!card) return;
    for (UIGestureRecognizer *gr in card.gestureRecognizers) {
        if (objc_getAssociatedObject(gr, "VFlowOwned")) continue;
        VFBlockRecognizer(gr);
    }
}

static void VFLockSingleCard(UIView *card) {
    if (!card || !gEnabled || gVFExiting) return;
    // 横屏旋转包装层里 host 级 pan 可能接不到卡片触摸；在卡片容器上再挂一个非 host pan，
    // 保证直接落在卡片上的滑动不会因为 host 坐标/层级错位而完全无反应。
    if (!objc_getAssociatedObject(card, "VFlowCardPan")) {
        objc_setAssociatedObject(card, "VFlowCardPan", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        UIPanGestureRecognizer *cardPan = [[UIPanGestureRecognizer alloc] initWithTarget:[VFTapProxy shared] action:@selector(handleCardPan:)];
        cardPan.delegate = [VFTapProxy shared];
        cardPan.cancelsTouchesInView = NO;
        cardPan.delaysTouchesBegan = NO;
        cardPan.delaysTouchesEnded = NO;
        cardPan.maximumNumberOfTouches = 1;
        objc_setAssociatedObject(cardPan, "VFlowOwned", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [card addGestureRecognizer:cardPan];
    }
    // vgrid9: own single-tap recognizer on every card container. Single tap always
    // opens the app; it does not depend on SpringBoard's internal card tap gesture.
    if (!objc_getAssociatedObject(card, "VFlowCardTap")) {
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
    VFNeutralizeKillScrollView(card);
    VFBlockCardDirectRecognizers(card);
    objc_setAssociatedObject(card, "VFlowCardLocked", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

// vgrid5: lock every currently-present card container in the native vertical grid.
static void VFLockVerticalNativeCards(UIView *root) {
    if (!root || !gEnabled || gVFExiting) return;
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

static void VFTransitionEndSync(UIView *host) {
    if (!host) return;
    VFVisDispatch(VFEvtOpenSettled, 0, @"transition-end");
    VFClearSyncVisibility(host, @"transition-end");
    if (gVFMode == VF_MODE_CAPSULE) {
        VFCapsuleRebuildBar(host);
        VFCapsuleLayout(host);
    }
}

// vgrid26: Vaon (GitHub) pattern — SBMainSwitcherViewController's own
// _updateDisplayLayoutElementForLayoutState: fires with switcher layout changes and
// isAnySwitcherVisible there reflects the real presented state; the transition
// request hook fires when entering an app. Event-driven, no timer.
