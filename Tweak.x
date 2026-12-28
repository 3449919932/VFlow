//
//  VFlow 5.0 — 双列竖向连续最近任务 (iPhone / iOS 16.1)
//  RootHide + Rootless
//
//  模块结构（Tweak.x 负责组织依赖顺序、Logos hook 装配和入口；业务逻辑在各自 .inc 中）：
//    VFState.inc          纯 C 显隐状态机（Hidden/Armed/Opening/Open/Closing）
//    VFCommon.inc         公共状态 / 前置声明 / 诊断日志 / 滚动冻结清理
//    VFHaptic.inc         清脆点击音 + 短促触觉
//    VFPan.inc            截图、拖拽浮层与偏好持久化
//    VFTheme.inc          自适应明暗主题与自定义背景取色
//    VFGeometryPure.inc   纯 C 几何计算（可主机单测）
//    VFGeometry.inc       布局计算与 UIKit 适配（单一数据源）
//    VFCard.inc           卡片命中 / 打开 / 删除
//    VFGestures.inc       手势代理（单击 / 横滑删除）
//    VFVisibility.inc     状态机 UIKit 适配（事件 -> reducer -> 隐藏/同步）
//    VFHUD.inc            HUD 控件、设置面板、显隐同步
//    VFHUDClear.inc       清空后台异步任务链
//    VFModifiers.inc      SwitcherModifier 几何适配
//    VFCapsule*.inc       胶囊外观/布局、侧栏、快照缓存
//    VFCardLock.inc       卡片/滚动锁定与转场同步辅助（从 hooks 层拆出）
//    Tweak.x              依赖装配、Logos hooks 与入口（Logos 只能处理主 .x 文件中的 hook）
//
//  约定：修改某层时优先改该层文件；跨层只调用 VFCommon.inc 里已有的函数契约，
//  不要绕过 HUD 层直接改 gShowClear / gShowMemory 或 gVFClearButton 显隐。
//
#include "VFCommon.inc"
#include "VFHaptic.inc"
#include "VFPan.inc"
#include "VFTheme.inc"
#include "VFGeometry.inc"
#include "VFCard.inc"
#include "VFGestures.inc"
#include "VFHUD.inc"
#include "VFVisibility.inc"
#include "VFModifiers.inc"
#include "VFCapsule.inc"
#include "VFCapsuleSide.inc"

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
    if (gEnabled && !gVFExiting) {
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
    if (gEnabled && !gVFExiting) {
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
    if (gEnabled && !gVFExiting) {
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
    if (gEnabled) return 1.0e9;
    return %orig;
}

- (BOOL)isIndexRubberbandableForSwipeToKill:(unsigned long long)index {
    if (gEnabled) return NO;
    return %orig;
}

- (double)_cardCornerRadiusInSwitcher {
    if (gEnabled) return cornerRadius;
    return %orig;
}

- (double)scaleForIndex:(unsigned long long)index {
    if (gEnabled) {
        // 6.3.12: 侧栏胶囊比例必须由同一份当前 bounds 布局即时算出，不能读取上一次布局留下的全局值，
        // 否则 SpringBoard 先问 scaleForIndex: 再问 frameForIndex: 时两者可能不一致。
        if (VFCapsuleSideMode()) {
            VFLayout L = VFLayoutFromModifier(self);
            if (L.fullW > 1.0) return (double)(L.cellW / L.fullW);
            return (double)kVFCapsuleSideCardScale;
        }
        return VFScaleForIndex((NSUInteger)index);
    }
    return %orig(index);
}

- (CGRect)frameForIndex:(unsigned long long)index {
    if (!gEnabled) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return VFCardPlaceholderFrame(L);
    CGFloat oy = VFCurrentOffsetY(self);
    gVFLastGridOffsetY = oy;
    gVFHasGridOffset = YES;
    CGRect f = VFCardFrame(L, (NSUInteger)index, oy);
    
    return f;
}

- (CGRect)scaledFrameForIndex:(unsigned long long)index {
    if (!gEnabled) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return VFCellPlaceholderFrame(L);
    return VFCellFrame(L, (NSUInteger)index, VFCurrentOffsetY(self));
}

- (CGRect)_frameForIndex:(unsigned long long)index applyScrollViewContentOffset:(BOOL)apply {
    if (!gEnabled) return %orig(index, apply);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return VFCardPlaceholderFrame(L);
    CGFloat oy = apply ? VFCurrentOffsetY(self) : 0.0;
    return VFCardFrame(L, (NSUInteger)index, oy);
}

- (NSRange)_visibleAppLayoutRangeForContentOffset:(CGPoint)offset {
    if (!gEnabled) return %orig(offset);
    return VFVisibleRangeForOffset(self, offset);
}

- (NSRange)_visibleAppLayoutRangeForContentOffset:(CGPoint)offset lastVisibleIndex:(unsigned long long)last {
    if (!gEnabled) return %orig(offset, last);
    return VFVisibleRangeForOffset(self, offset);
}

- (NSRange)rangeOfVisibleAppLayouts {
    if (!gEnabled) return %orig;
    return VFVisibleRangeForOffset(self, CGPointMake(0.0, VFCurrentOffsetY(self)));
}

- (BOOL)isIndexVisible:(unsigned long long)index {
    if (!gEnabled) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return NO;
    return CGRectIntersectsRect(VFCellFrame(L, (NSUInteger)index, VFCurrentOffsetY(self)), L.bounds);
}

- (BOOL)isIndexFullyVisible:(unsigned long long)index {
    if (!gEnabled) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return NO;
    return CGRectContainsRect(L.bounds, VFCellFrame(L, (NSUInteger)index, VFCurrentOffsetY(self)));
}

- (unsigned long long)_indexOfLeadingCard {
    if (!gEnabled) return %orig;
    NSRange r = VFVisibleRangeForOffset(self, CGPointMake(0.0, VFCurrentOffsetY(self)));
    if (r.length == 0) return 0;
    return (unsigned long long)r.location;
}

- (unsigned long long)_numberOfOffScreenTrailingFullScreenCardsForContentOffset:(CGPoint)offset {
    if (!gEnabled) return %orig(offset);
    NSUInteger count = VFModifierCount(self);
    NSRange r = VFVisibleRangeForOffset(self, offset);
    if (r.length == 0) return 0;
    NSUInteger end = r.location + r.length;
    return end < count ? (count - end) : 0;
}

- (CGPoint)contentOffsetForIndex:(unsigned long long)index alignment:(long long)alignment {
    if (!gEnabled) return %orig(index, alignment);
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
    if (!gEnabled) return %orig(index);
    VFLayout L = VFLayoutFromModifier(self);
    if (index >= L.count) return CGSizeZero;
    return VFCellSize(L, (NSUInteger)index);
}

- (CGSize)_contentSize {
    if (gEnabled) {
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
    if (!gEnabled) return %orig(index);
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
        return %orig(index);
    }

    // dir==0 is grid->Home exit. Keep our vertical fly-down final frame so the
    // horizontal grid distance calculation cannot strand the side columns.
    CGRect base = CGRectZero;
    id gm = nil;
    @try { gm = [me valueForKey:@"mixedGridModifier"]; } @catch (__unused NSException *e) { gm = nil; }
    SEL txSel = NSSelectorFromString(@"performTransactionWithTemporaryChildModifier:usingBlock:");
    SEL frameSel = @selector(frameForIndex:);
    if (gm && [me respondsToSelector:txSel] && [gm respondsToSelector:frameSel]) {
        __block CGRect br = CGRectZero;
        @try {
            ((void (*)(id, SEL, id, dispatch_block_t))objc_msgSend)(me, txSel, gm, ^{
                br = ((CGRect (*)(id, SEL, unsigned long long))objc_msgSend)(gm, frameSel, index);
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
    if (gEnabled && !gVFExiting && VFIsSwitcherScroll(self)) b = YES;
    %orig(b);
}

- (void)setScrollEnabled:(BOOL)enabled {
    BOOL sysArg = enabled;
    BOOL isSV = (gEnabled && VFIsSwitcherScrollView(self));
    if (isSV && gVFClearOwnScrollWrite == 0) {
        if ((int)sysArg != gVFClearLastSystemScrollEnabled) {
            gVFClearLastSystemScrollEnabled = (int)sysArg;
            if (sysArg) VFVisDispatch(VFEvtScrollEnabledYes, 0, @"system-scroll YES");
            else VFVisDispatch(VFEvtScrollEnabledNo, 0, @"system-scroll NO");
        }
        // 外部系统写入仍保持 VFlow 的滚动约束；内部冻结/恢复写入走 own-write 通道，必须原样透传。
        if (!gVFExiting) enabled = YES;
    }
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
        if (!VFPanScrollIsFrozen(self) && self.scrollEnabled != YES) VFClearOwnSetScrollEnabled(self, YES);
        if (self.alwaysBounceHorizontal) self.alwaysBounceHorizontal = NO;
        if (!UIEdgeInsetsEqualToEdgeInsets(self.contentInset, UIEdgeInsetsZero)) self.contentInset = UIEdgeInsetsZero;
        CGPoint p = self.contentOffset;
        if (fabs(p.x) > 0.5) { p.x = 0.0; self.contentOffset = p; }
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
#include "VFCardLock.inc"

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
        enabled = NO;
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
    if (VFBlockNativeKillActive()) {
        VFNeutralizeKillScrollView(self);
        VFBlockCardDirectRecognizers((UIView *)self);
    }
}

- (void)setKillable:(BOOL)killable {
    if (VFBlockNativeKillActive()) killable = NO;
    %orig(killable);
}

- (void)setAppLayout:(id)appLayout {
    %orig(appLayout);
    if (gEnabled && !gVFExiting) VFBlockCardDirectRecognizers((UIView *)self);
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
    if (gEnabled && !gVFExiting) VFBlockCardDirectRecognizers(selfView);
}

- (void)prepareForReuse {
    %orig;
    if (gEnabled && !gVFExiting) VFBlockCardDirectRecognizers((UIView *)self);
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

- (void)didMoveToWindow {
    %orig;
    if (gEnabled && !gVFExiting) VFBlockCardDirectRecognizers((UIView *)self);
}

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
    if (!gEnabled) return;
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

%hook SBMainSwitcherViewController

- (void)_updateDisplayLayoutElementForLayoutState:(id)arg1 {
    %orig;
    if (!gEnabled) return;
    BOOL vis = NO;
    id vc = self;
    if ([vc respondsToSelector:NSSelectorFromString(@"isAnySwitcherVisible")])
        vis = ((BOOL (*)(id, SEL))objc_msgSend)(vc, NSSelectorFromString(@"isAnySwitcherVisible"));
    else if ([vc respondsToSelector:NSSelectorFromString(@"isMainSwitcherVisible")])
        vis = ((BOOL (*)(id, SEL))objc_msgSend)(vc, NSSelectorFromString(@"isMainSwitcherVisible"));
    if (vis) VFVisDispatch(VFEvtLayoutVisible, 0, @"layout-state YES");
    else VFVisDispatch(VFEvtLayoutHidden, 0, @"layout-state NO");
}

- (void)_configureRequest:(id)arg1 forSwitcherTransitionRequest:(id)arg2 withEventLabel:(id)arg3 {
    %orig;
    if (gEnabled) {
                VFClearHideForLeave();
    }
}

- (void)switcherContentController:(id)contentController layoutStateTransitionDidEndWithTransitionContext:(id)context {
    %orig;
    if (!gEnabled || gVFExiting || gClearing) return;
    VFTransitionEndSync(gVFHostView);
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
    if (gEnabled) {
        BOOL keepShowing = (gVFHostView == self.view &&
                            (gVFCapsuleVisible || gVFHUDRevealed));
        gVFHostView = self.view;
        // 6.3.46: 交互式上滑可能已提前把胶囊控件显示出来；viewWillAppear 若仍无条件 VFHideHUD，
        // 就会在呼出中途把控件隐藏再等 viewDidAppear 重建，造成肉眼可见的闪烁。
        if (!keepShowing) {
            // every fresh switcher appearance starts at the most recent matched app.
            gVFSelectedIndex = VFIndexForMostRecentLayout();
            VFHideHUD();
        }
        VFEnsureHostCardPan(self.view);
    }
    %orig;
    if (gEnabled) {
        // 6.3.41: 从主屏幕呼出时没有 App 内手势时间戳/setScrollEnabled 变化，提前用系统权威可见态补记 presented，避免 HUD/背景等卡片出来后才补。
        BOOL authVis = VFAuthSwitcherVisible(self.view);
        BOOL onScr = VFClearSwitcherOnScreen(self.view);
        // 6.3.43: 只有系统权威可见才在这里提前记 presented；onScr 只说明 host 还在窗口里，
        // 点开应用后的旧 switcher 回调也会满足 onScr（auth=0/real=0），不能再据此重显 HUD。
        if (authVis) VFVisDispatch(VFEvtAppearWillAuth, 1, @"will-auth");
        VFDiagLogf(@"APPEAR will mode=%ld auth=%d on=%d phase=%s presented=%d",
                  (long)gVFMode, authVis ? 1 : 0, onScr ? 1 : 0,
                  VFStatePhaseName(&gVFVisState), gVFClearPresented ? 1 : 0);
    }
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
    BOOL authVis = VFAuthSwitcherVisible(self.view);
    if (authVis) VFVisDispatch(VFEvtAppearDidAuth, 1, @"appear");
    else VFVisDispatch(VFEvtAppearDidNoAuth, 0, @"appear");
    VFDiagLogf(@"APPEAR did mode=%ld auth=%d phase=%s presented=%d",
              (long)gVFMode, authVis ? 1 : 0, VFStatePhaseName(&gVFVisState),
              gVFClearPresented ? 1 : 0);
    VFClearSyncVisibility(self.view, @"appear");
    // coordinator only reports visible after the open gesture settles; a few
    // one-shot checks (no repeating timer) cover that settle window.
    // 6.3.41: 增加前段密一点的一次性检查，让主屏幕呼出时 HUD/控件/背景跟上卡片出现节奏。
    __weak UIView *wcr = self.view;
    uint32_t appearSession = gVFVisState.session;
    NSArray *delays = @[@0.05, @0.12, @0.22, @0.4, @0.6, @1.0];
    for (NSNumber *dn in delays) {
        double dsec = dn.doubleValue;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(dsec * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            UIView *hv = wcr;
            if (!hv || hv != gVFHostView || !gEnabled) return;
            if (gVFVisState.session != appearSession) return;
            if (gVFExiting || gClearing) return;
            VFRecoverIfCardsVisible(hv);
            VFClearSyncVisibility(hv, [NSString stringWithFormat:@"appear+%.2f", dsec]);
        });
    }
    __weak UIView *wv = self.view;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.25 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        UIView *hv = wv;
        if (gEnabled && !gVFExiting && hv && gVFVisState.session == appearSession) VFLockVerticalNativeCards(hv);
    });
}

- (void)viewDidLayoutSubviews {
    %orig;
    if (!gVFSafeTopInsetLocked) VFCaptureSafeTopInset(self.view);
    UIView *host = gVFHostView;
    if (!host) return;
    // 6.4.2: 未展示/已退场时不在 SpringBoard 残余 layout 里做任何胶囊或 HUD 布局。
    if (!gVFClearPresented && !gVFCapsuleVisible) return;
    // 6.4.2: SpringBoard 在卡片拖动/滚动时高频触发 host layoutSubviews，但 host 尺寸、模式、
    // 选中项与卡片数常常完全没变。缓存最后一次布局签名，避免每次回调重复做整轮胶囊布局、
    // HUD 布局、背景层级扫描和主题同步（明显发热的主要来源）。
    static uintptr_t lastHost = 0;
    static CGSize lastSize = { -1.0, -1.0 };
    static double lastSafeTop = -1.0, lastSafeBottom = -1.0;
    static NSInteger lastMode = -1, lastDock = -1, lastSel = -1;
    static NSUInteger lastCount = 0;
    static BOOL lastCapVis = NO, lastCustomBg = NO, lastSettings = NO;
    static BOOL lastShowMem = NO, lastShowClear = NO, lastShowCapsMem = NO;
    CGSize sz = host.bounds.size;
    double safeTop = VFResolvedSafeTopInset(host);
    double safeBottom = gVFSafeBottomInset;
    if (@available(iOS 11.0, *)) {
        if (host.safeAreaInsets.bottom > safeBottom) safeBottom = host.safeAreaInsets.bottom;
        if (host.window && host.window.safeAreaInsets.bottom > safeBottom) safeBottom = host.window.safeAreaInsets.bottom;
    }
    NSInteger dock = (gVFMode == VF_MODE_CAPSULE && VFCapsuleSideMode()) ? gVFCapsuleDock : -1;
    NSUInteger count = VFRecentAppCount();
    BOOL hostSizeChanged = (lastHost != (uintptr_t)host || !CGSizeEqualToSize(lastSize, sz));
    BOOL changed = (hostSizeChanged ||
                    fabs(lastSafeTop - safeTop) > 0.05 ||
                    fabs(lastSafeBottom - safeBottom) > 0.05 ||
                    lastMode != gVFMode || lastDock != dock ||
                    lastSel != gVFSelectedIndex || lastCount != count ||
                    lastCapVis != gVFCapsuleVisible || lastCustomBg != gShowCustomBg ||
                    lastSettings != gVFSettingsShown || lastShowMem != gShowMemory ||
                    lastShowClear != gShowClear || lastShowCapsMem != gShowCapsuleMemory);
    if (changed) {
        lastHost = (uintptr_t)host;
        lastSize = sz;
        lastSafeTop = safeTop;
        lastSafeBottom = safeBottom;
        lastMode = gVFMode;
        lastDock = dock;
        lastSel = gVFSelectedIndex;
        lastCount = count;
        lastCapVis = gVFCapsuleVisible;
        lastCustomBg = gShowCustomBg;
        lastSettings = gVFSettingsShown;
        lastShowMem = gShowMemory;
        lastShowClear = gShowClear;
        lastShowCapsMem = gShowCapsuleMemory;
        if (gVFMode == VF_MODE_CAPSULE && gVFCapsuleVisible) VFCapsuleLayout(host);
        if (hostSizeChanged && gVFMode == VF_MODE_CAPSULE && gVFCapsuleVisible) VFCapsuleScheduleLateRelayout(host);
        VFLayoutHUD(host);
        if (gShowCustomBg) VFCustomBackgroundSync(host);
    }
    if ((!gVFGearButton || gVFGearButton.hidden) && !gClearing && gVFClearPresented) {
        static double lastLayoutSync = 0;
        double nowL = CFAbsoluteTimeGetCurrent();
        if (nowL - lastLayoutSync > 0.12) {
            lastLayoutSync = nowL;
            VFClearSyncVisibility(host, @"layout");
        }
    }
    if (gVFMemoryLabel && !gVFMemoryLabel.hidden) {
        static double lastMemRefresh = 0;
        double nowM = CFAbsoluteTimeGetCurrent();
        if (nowM - lastMemRefresh > 0.8) { lastMemRefresh = nowM; VFRefreshMemoryLabel(); }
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
    if (gEnabled) {
        // 6.4.2: 退场（上滑回桌面/点应用）过程中 SpringBoard 仍可能补发同一手势的 didBeginGesture。
        // 只有离场后超过 0.05s 才把这次手势视为新的呼出授权；否则会解除 dismissLock 并把胶囊控件
        // 在桌面或已打开的应用上重新显示出来。
        double now = CFAbsoluteTimeGetCurrent();
        BOOL fresh = (gVFLastLeaveAt <= 0.0) || ((now - gVFLastLeaveAt) > 0.05);
        VFVisDispatch(VFEvtGestureBegan, fresh ? 1 : 0, @"gesture-begin");
        if (VFDiagActive()) {
            VFDiagLogf(@"GEST-BEGIN fresh=%d phase=%s", fresh ? 1 : 0, VFStatePhaseName(&gVFVisState));
        }
    }
    %orig(mgr, gesture);
}
- (void)fluidSwitcherGestureManager:(id)mgr didUpdateGesture:(id)gesture {
    %orig(mgr, gesture);
}
- (void)fluidSwitcherGestureManager:(id)mgr didEndGesture:(id)gesture {
    %orig(mgr, gesture);
    if (gEnabled && !gVFExiting && !gClearing && gVFHostView) {
        BOOL onScr = VFClearSwitcherOnScreen(gVFHostView);
        // 6.4.5: 应用内上滑回桌面时 host 可能仍在窗口里，但系统并未真正进入后台，
        // 此时只有在已处于 Opening/Open 或系统权威判定可见时才允许 Armed -> Opening。
        BOOL auth = VFAuthSwitcherVisible(gVFHostView);
        BOOL allow = onScr && (auth || gVFVisState.phase == VFPhaseOpening || gVFVisState.phase == VFPhaseOpen);
        VFDiagLogf(@"GEST-END on=%d auth=%d allow=%d phase=%s", onScr ? 1 : 0, auth ? 1 : 0, allow ? 1 : 0,
                   VFStatePhaseName(&gVFVisState));
        VFVisDispatch(VFEvtGestureEnded, allow ? 1 : 0, @"gest-end");
    }
}

- (void)switcherContentController:(id)contentController layoutStateTransitionDidEndWithTransitionContext:(id)context {
    %orig;
    if (!gEnabled || gVFExiting || gClearing) return;
    VFTransitionEndSync(gVFHostView);
}

// Every switcher->app / Home-button dismiss funnels through these three selectors.
// Exit itself is left to SpringBoard; we only make sure the ✕ goes with it.
- (BOOL)_dismissSwitcherNoninteractivelyToAppLayout:(id)layout dismissFloatingSwitcher:(BOOL)floating animated:(BOOL)animated {
    VFClearHideForLeave();
    VFVisDispatch(VFEvtSystemDismissBegin, 0, @"sys-dismiss");
    BOOL r = NO;
    @try {
        r = %orig(layout, floating, animated);
    } @finally {
        VFVisDispatch(VFEvtSystemDismissEnd, 0, @"sys-dismiss");
    }
    return r;
}

- (void)dismissMainSwitcherNoninteractivelyAnimated:(BOOL)animated {
    VFClearHideForLeave();
    VFVisDispatch(VFEvtSystemDismissBegin, 0, @"sys-dismiss");
    @try {
        %orig(animated);
    } @finally {
        VFVisDispatch(VFEvtSystemDismissEnd, 0, @"sys-dismiss");
    }
}

- (void)dismissAllSwitchersNoninteractivelyAnimated:(BOOL)animated {
    VFClearHideForLeave();
    VFVisDispatch(VFEvtSystemDismissBegin, 0, @"sys-dismiss");
    @try {
        %orig(animated);
    } @finally {
        VFVisDispatch(VFEvtSystemDismissEnd, 0, @"sys-dismiss");
    }
}

// 4.45: SE3 Home button toggles the main switcher directly through this method;
// it bypasses dismissMain/dismissAll/dismissToApp completely. Intercept only when the
// switcher is visible and we are closing it from Home.
- (void)toggleMainSwitcherNoninteractivelyWithSource:(long long)source animated:(BOOL)animated windowScene:(id)windowScene {
    if (gVFInSystemDismiss) {
        // 6.3.46: 系统 dismiss 内部若回调 toggle，不能当成用户再次打开，否则会把刚隐藏的
        // presented/dismissed 反向置回并触发胶囊控件在退场动画中重新出现。
        VFClearHideForLeave();
    } else {
        id sid = (id)self;
        BOOL vis = NO;
        SEL vs = NSSelectorFromString(@"isMainSwitcherVisible");
        if ([sid respondsToSelector:vs]) vis = ((BOOL (*)(id, SEL))objc_msgSend)(sid, vs);
        if (vis) {
            VFClearHideForLeave();
        } else {
            VFVisDispatch(VFEvtToggleOpen, 0, @"home-open");
        }
    }
    %orig;
}
- (void)_loadContentViewControllerIfNecessaryForWindowScene:(id)windowScene {
    if (!gEnabled) {
        %orig(windowScene);
        return;
    }
    VFLoadPrefs();
    gSpoofPadIdiom = YES;
    @try {
        %orig(windowScene);
    } @finally {
        gSpoofPadIdiom = NO;
    }
}

%end

%ctor {
    @autoreleasepool {
        VFLoadPrefs();
    }
}