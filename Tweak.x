//
//  VFlow 5.0 — 双列竖向连续最近任务 (iPhone / iOS 16.1)
//  RootHide + Rootless
//
//  模块结构（Tweak.x 负责组织依赖顺序、Logos hook 装配和入口；业务逻辑在各自 .inc 中）：
//    VFCommon.inc    公共状态 / 前置声明 / 滚动冻结清理
//    VFPan.inc       截图与拖拽浮层构造
//    VFGeometry.inc  布局纯计算（单一数据源）
//    VFCard.inc      卡片命中 / 打开 / 删除
//    VFGestures.inc  手势代理（单击 / 横滑删除）
//    VFHUD.inc       偏好 / 内存文字 / 齿轮设置 / ✕ 清后台
//    VFModifiers.inc SwitcherModifier 几何适配
//    VFHooks.inc     系统 hook 装配（本文件下方）
//
//  约定：修改某层时优先改该层文件；跨层只调用 VFCommon.inc 里已有的函数契约，
//  不要绕过 HUD 层直接改 gShowClear / gShowMemory 或 gVFClearButton 显隐。
//
#include "VFCommon.inc"
#include "VFPan.inc"
#include "VFGeometry.inc"
#include "VFCard.inc"
#include "VFGestures.inc"
#include "VFHUD.inc"
#include "VFModifiers.inc"
#include "VFCapsule.inc"

// ======================= Hooks 装配层 =======================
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
    if (gEnabled && gVFVerticalGrid) return VFScaleForIndex((NSUInteger)index);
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

- (CGSize)_scaledCardSizeForIndex:(unsigned long long)index {
    if (!gEnabled || !gVFVerticalGrid) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return CGSizeZero;
    return VFCellSize(L, (NSUInteger)index);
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
    // 横屏旋转包装层里 host 级 pan 可能接不到卡片触摸；在卡片容器上再挂一个非 host pan，
    // 保证直接落在卡片上的滑动不会因为 host 坐标/层级错位而完全无反应。
    if (nativeVertical && !objc_getAssociatedObject(card, "VFlowCardPan")) {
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

- (void)setAppLayout:(id)appLayout {
    %orig(appLayout);
    VFDiagDumpContainer(self, @"setAppLayout");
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
    UIView *selfView = (UIView *)self;
    if (gEnabled && !gVFExiting && !objc_getAssociatedObject(self, "VFlowCardLocked")) VFLockSingleCard(selfView);
    if (selfView.alpha <= 0.05 || selfView.hidden) {
        NSNumber *stamp = objc_getAssociatedObject(self, "VFlowDiagLayoutStamp");
        double now = CFAbsoluteTimeGetCurrent();
        if (!stamp || now - stamp.doubleValue > 0.5) {
            objc_setAssociatedObject(self, "VFlowDiagLayoutStamp", @(now), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            VFDiagDumpContainer(self, @"layout-stale");
        }
    }
}

- (void)prepareForReuse {
    %orig;
    VFDiagDumpContainer(self, @"prepareForReuse");
}

- (void)removeFromSuperview {
    %orig;
    VFDiagDumpContainer(self, @"removeFromSuperview");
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

- (void)switcherContentController:(id)contentController layoutStateTransitionDidEndWithTransitionContext:(id)context {
    %orig;
    if (!gEnabled || !gVFNativeGrid || !gVFVerticalGrid || gVFExiting || gClearing) return;
    UIView *host = gVFHostView;
    if (!host) return;
    VFClearSyncVisibility(host, @"transition-end");
    if (gVFMode == VF_MODE_CAPSULE) {
        VFCapsuleRebuildBar(host);
        VFCapsuleLayout(host);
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
    // 6.2: every fresh switcher appearance starts at the most recent matched app;
    // fall back to index 0 when no recent-app stamp can be matched.
    gVFSelectedIndex = VFIndexForMostRecentLayout();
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
        if (gVFMode == VF_MODE_CAPSULE) VFCapsuleLayout(gVFHostView);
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

- (void)switcherContentController:(id)contentController layoutStateTransitionDidEndWithTransitionContext:(id)context {
    %orig;
    if (!gEnabled || !gVFNativeGrid || !gVFVerticalGrid || gVFExiting || gClearing) return;
    UIView *host = gVFHostView;
    if (!host) return;
    VFClearSyncVisibility(host, @"transition-end");
    if (gVFMode == VF_MODE_CAPSULE) {
        VFCapsuleRebuildBar(host);
        VFCapsuleLayout(host);
    }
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