// VFlow 7.0 module: session.inc
// 7.0.2 P0: session generation + full control consistency + coalesced recovery.

// VFlow 7.0: 统一会话不变量层
// 目标：后台会话仍可见时，任何滚动/布局瞬态信号都不得把控件/背景隐藏。
// 真正的离场只由 switcher VC 生命周期、显式 dismiss/toggle 负责。

#pragma mark - 7.0 session invariants

// A delayed task may only touch the exact host + session + mode it was scheduled for.
static BOOL VF7SessionValidForMode(uint32_t session, UIView *host, NSInteger mode) {
    if (!gEnabled || session == 0 || gVFVisState.session != session) return NO;
    if (gVFMode != mode) return NO;
    if (!host || host != gVFHostView || !host.window) return NO;
    return YES;
}

// 7.0: 系统信号是否允许触发“隐藏控件”。返回 NO 时，Hook 应忽略该瞬态信号。
static BOOL VF7AllowSystemHideSignal(void) {
    if (!gEnabled || gClearing) return NO;
    if (gVFPanActive) return NO;
    UIView *host = gVFHostView;
    if (!host || !host.window) return NO;
    if (VFAuthSwitcherVisible(host)) return NO;
    if (VFCardsVisibleForHUD(host)) return NO;
    return YES;
}

#pragma mark - 7.0.2 P0 control consistency

static BOOL VF7ViewAttached(UIView *v, UIView *root) {
    if (!v || !root || !v.window) return NO;
    if (v != root && ![v isDescendantOfView:root]) return NO;
    return YES;
}

// A view that is mid-animation (e.g. capsule chrome fade) is not "missing".
static BOOL VF7ViewActuallyVisible(UIView *v, UIView *root) {
    if (!VF7ViewAttached(v, root)) return NO;
    if (v.hidden) return NO;
    if (v.alpha <= 0.05 && v.layer.animationKeys.count == 0) return NO;
    return YES;
}

static BOOL VF7CapsuleStructuralMissing(UIView *host) {
    if (!host) return YES;
    if (!gVFCapsuleBar || gVFCapsuleBar.superview != host) return YES;
    if (!gVFCapsuleHint || gVFCapsuleHint.superview != host) return YES;
    if (!gVFCapsuleArrow || gVFCapsuleArrow.superview != host) return YES;
    if (!gVFCapsuleClearButton || gVFCapsuleClearButton.superview != host) return YES;
    if (!gVFCapsuleMemoryLabel || gVFCapsuleMemoryLabel.superview != host) return YES;
    if (!gVFCapsuleBarScroll || gVFCapsuleBarScroll.superview != gVFCapsuleBar) return YES;
    return NO;
}

// Cheap reference-only consistency check (no UIKit view-tree traversal).
// Expected state follows current mode + user settings; controls the user turned off
// are never treated as missing and are never forced on.
static BOOL VF7ControlsNeedRepair(UIView *host) {
    if (!host) return NO;
    UIView *anchor = VFClearAnchorView(host);
    if (!anchor) return YES;
    if (gVFMode == VF_MODE_CAPSULE) {
        if (!gVFCapsuleVisible) return YES;
        if (VF7CapsuleStructuralMissing(host)) return YES;
        // Chrome reveal is still pending/fading: hidden or alpha 0 is expected there.
        if (!gVFCapsuleChromeShown) return NO;
        BOOL fading = (gVFCapsuleBar && !gVFCapsuleBar.userInteractionEnabled);
        if (fading) return NO;
        if (!gVFCapsuleBottomBarSuspended && !VF7ViewActuallyVisible(gVFCapsuleBar, host)) return YES;
        if (!VF7ViewActuallyVisible(gVFCapsuleHint, host)) return YES;
        if (!VFCapsuleSideMode() && !VF7ViewActuallyVisible(gVFCapsuleArrow, host)) return YES;
        if (!VF7ViewActuallyVisible(gVFCapsuleClearButton, host)) return YES;
        if (gShowCapsuleMemory && !VF7ViewActuallyVisible(gVFCapsuleMemoryLabel, host)) return YES;
        if (!VF7ViewActuallyVisible(gVFGearButton, anchor)) return YES;
        if (gVFSettingsShown && !VF7ViewActuallyVisible(gVFSettingsView, anchor)) return YES;
        return NO;
    }
    if (!gVFHUDRevealed) return YES;
    if (!VF7ViewActuallyVisible(gVFGearButton, anchor)) return YES;
    if (gShowClear && !VF7ViewActuallyVisible(gVFClearButton, anchor)) return YES;
    if (gShowMemory && !VF7ViewActuallyVisible(gVFMemoryLabel, anchor)) return YES;
    if (gVFMode == VF_MODE_TIMELINE) {
        // 7.0.3: timeline visuals are the segment views + labels mounted in the scroll
        // content layer; gVFTimelineAxis is a legacy nil pointer (never created), so
        // requiring it caused a false 7-REPAIR every 0.12s in timeline mode.
        if (gVFTimelineLabels.count == 0) return YES;
        if (!VF7ViewActuallyVisible(gVFTimelineLabels.firstObject, host)) return YES;
        if (gVFTimelineAxisSegments.count == 0) return YES;
        if (!VF7ViewAttached(gVFTimelineAxisSegments.firstObject, host)) return YES;
    }
    if (gVFSettingsShown && !VF7ViewActuallyVisible(gVFSettingsView, anchor)) return YES;
    return NO;
}

// Restore only what is actually missing/wrong; never tear down or rebuild a healthy HUD.
static void VF7RepairControls(UIView *host, NSString *why) {
    UIView *anchor = VFClearAnchorView(host);
    if (!anchor) { VFClearSyncVisibility(host, why); return; }
    if (gVFMode == VF_MODE_CAPSULE) {
        if (!gVFCapsuleVisible) { VFClearSyncVisibility(host, why); return; }
        BOOL structural = VF7CapsuleStructuralMissing(host);
        if (structural) {
            VFCapsuleEnsure(host);
            VFCapsuleRebuildBar(host);
            VFCapsuleLayout(host);
        }
        if (!gVFCapsuleChromeShown) return;
        BOOL fading = (gVFCapsuleBar && !gVFCapsuleBar.userInteractionEnabled);
        if (fading) return;
        if (gVFCapsuleBar) {
            if (!gVFCapsuleBottomBarSuspended) {
                gVFCapsuleBar.hidden = NO;
                if (gVFCapsuleBar.alpha <= 0.05 && gVFCapsuleBar.layer.animationKeys.count == 0) gVFCapsuleBar.alpha = 1.0;
            }
        }
        if (gVFCapsuleHint) {
            gVFCapsuleHint.hidden = NO;
            if (gVFCapsuleHint.alpha <= 0.05 && gVFCapsuleHint.layer.animationKeys.count == 0) gVFCapsuleHint.alpha = 1.0;
        }
        if (gVFCapsuleArrow) {
            gVFCapsuleArrow.hidden = VFCapsuleSideMode();
            if (!gVFCapsuleArrow.hidden && gVFCapsuleArrow.alpha <= 0.05 && gVFCapsuleArrow.layer.animationKeys.count == 0) gVFCapsuleArrow.alpha = 1.0;
        }
        if (gVFCapsuleClearButton) {
            gVFCapsuleClearButton.hidden = NO;
            gVFCapsuleClearButton.enabled = YES;
            if (gVFCapsuleClearButton.alpha <= 0.05 && gVFCapsuleClearButton.layer.animationKeys.count == 0) gVFCapsuleClearButton.alpha = 1.0;
        }
        if (gVFCapsuleMemoryLabel) {
            gVFCapsuleMemoryLabel.hidden = !gShowCapsuleMemory;
            if (!gVFCapsuleMemoryLabel.hidden && gVFCapsuleMemoryLabel.alpha <= 0.05 && gVFCapsuleMemoryLabel.layer.animationKeys.count == 0) gVFCapsuleMemoryLabel.alpha = 1.0;
        }
        if (!gVFGearButton || gVFGearButton.superview != anchor) VFEnsureHUDViews(host);
        if (gVFGearButton) {
            gVFGearButton.hidden = NO;
            if (gVFGearButton.alpha <= 0.05 && gVFGearButton.layer.animationKeys.count == 0) gVFGearButton.alpha = 1.0;
            if (gVFGearButton.superview == anchor) [anchor bringSubviewToFront:gVFGearButton];
        }
        if (gVFSettingsView) {
            gVFSettingsView.hidden = !gVFSettingsShown;
            if (gVFSettingsShown) [anchor bringSubviewToFront:gVFSettingsView];
        }
        VFLayoutHUD(host);
    } else {
        if (!gVFHUDRevealed) { VFClearSyncVisibility(host, why); return; }
        BOOL structural = (!gVFGearButton || gVFGearButton.superview != anchor ||
                           (gShowClear && (!gVFClearButton || gVFClearButton.superview != anchor)));
        if (structural) {
            VFEnsureHUDViews(host);
            if (gShowClear) VFEnsureClearButton(host);
            VFClearSyncVisibility(host, why);
            return;
        }
        if (gVFGearButton) {
            gVFGearButton.hidden = NO;
            if (gVFGearButton.alpha <= 0.05 && gVFGearButton.layer.animationKeys.count == 0) gVFGearButton.alpha = 1.0;
        }
        if (gShowClear && gVFClearButton) {
            gVFClearButton.hidden = NO;
            gVFClearButton.enabled = YES;
            if (gVFClearButton.alpha <= 0.05 && gVFClearButton.layer.animationKeys.count == 0) gVFClearButton.alpha = 1.0;
        }
        if (gShowMemory && gVFMemoryLabel) {
            gVFMemoryLabel.hidden = NO;
            if (gVFMemoryLabel.alpha <= 0.05 && gVFMemoryLabel.layer.animationKeys.count == 0) gVFMemoryLabel.alpha = 1.0;
        }
        if (gVFMode == VF_MODE_TIMELINE && gVFTimelineAxis) gVFTimelineAxis.hidden = NO;
        if (gVFSettingsView) gVFSettingsView.hidden = !gVFSettingsShown;
        VFLayoutHUD(host);
        if (gShowMemory) VFRefreshMemoryLabel();
    }
    VFDiagLogf(@"7-REPAIR why=%@ mode=%ld", why ?: @"?", (long)gVFMode);
}

// 7.0.2: 会话仍成立且控件/背景被误隐藏时的幂等恢复；不改变状态机 phase。
// Fast path checks references only; expensive authority/card scans run only on mismatch.
static void VF7ReassertControls(UIView *host, NSString *why) {
    if (!gEnabled || gClearing) return;
    UIView *hv = host ?: gVFHostView;
    if (!hv || hv != gVFHostView || !hv.window) return;
    if (!gVFClearPresented || gVFVisState.phase != VFPhaseOpen) return;
    BOOL controlsNeed = VF7ControlsNeedRepair(hv);
    BOOL bgNeed = !VFBackgroundIsConsistent(hv);
    if (!controlsNeed && !bgNeed) return;
    // Only repair while the switcher is truly presented and real cards are visible.
    if (!VFAuthSwitcherVisible(hv) || !VFCardsVisibleForHUD(hv)) return;
    if (controlsNeed) VF7RepairControls(hv, why);
    if (bgNeed || !VFBackgroundIsConsistent(hv)) VFBackgroundUpdate(hv, why);
}

// 7.0.2: coalesced 0.12s recovery check. Replaces direct work in viewDidLayoutSubviews:
// multiple layout callbacks collapse into one scheduled check; stale checks are dropped
// by host/session/mode guards instead of polling the view tree at layout frequency.
static BOOL gVF7ReassertPending = NO;
static uint32_t gVF7ReassertPendingSession = 0;
static NSInteger gVF7ReassertPendingMode = -1;
static NSInteger gVF7ReassertGen = 0;
static void VF7ScheduleReassert(UIView *host, NSString *why) {
    if (!gEnabled || gClearing) return;
    if (!host || host != gVFHostView) return;
    if (!gVFClearPresented || gVFVisState.phase != VFPhaseOpen) return;
    uint32_t sess = gVFVisState.session;
    NSInteger mode = gVFMode;
    // Coalesce repeated layout callbacks for the same live session.
    if (gVF7ReassertPending && gVF7ReassertPendingSession == sess && gVF7ReassertPendingMode == mode) return;
    gVF7ReassertPending = YES;
    gVF7ReassertPendingSession = sess;
    gVF7ReassertPendingMode = mode;
    NSInteger gen = ++gVF7ReassertGen;
    __weak UIView *wh = host;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.12 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (gen != gVF7ReassertGen) return;
        gVF7ReassertPending = NO;
        UIView *h = wh;
        if (!VF7SessionValidForMode(sess, h, mode)) return;
        if (gClearing) return;
        VF7ReassertControls(h, why);
    });
}

// VFlow 6.4.0: UIKit adapter for the pure-C visibility state machine.
// 所有显隐事件统一从这里进入 VFStateReduce，再按 reducer 的副作用执行隐藏或同步显示。

static uint32_t VFVisDispatch(VFVisEvent ev, int flag, NSString *why);
static uint32_t gVFSettleSchedSession = 0;

static void VFScheduleVisibilitySettle(void) {
    if (gVFVisState.phase != VFPhaseArmed && gVFVisState.phase != VFPhaseOpening) return;
    uint32_t sess = gVFVisState.session;
    if (sess == 0 || sess == gVFSettleSchedSession) return;
    gVFSettleSchedSession = sess;
    __weak UIView *wh = gVFHostView;
    double delay = (gVFVisState.phase == VFPhaseOpening) ? 0.35 : 0.60;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        UIView *h = wh;
        if (!h || h != gVFHostView) return;
        if (gVFVisState.phase != VFPhaseArmed && gVFVisState.phase != VFPhaseOpening) return;
        if (gVFVisState.session != sess) return;
        VFVisDispatch(VFEvtOpenSettled, 0, @"settle");
    });
}

//   - 系统权威可见（VFAuthSwitcherVisible）与真实卡片可见同时成立；
//   - 状态机处于 Closing/Hidden 且当前会话一致；
//   - 距最近一次离场至少 0.25s，避开退场过渡里的旧卡片；
// 每 0.12s 重试一次，最多 16 次（约 1.9s），超时自动停止，不常驻轮询。
// 7.0.2: 每次重试都校验 host/session/mode/window，旧会话任务不会影响新会话。
static void VFRecoverAttempt(UIView *hv, uint32_t session, int attempt, NSInteger mode) {
    if (attempt < 0 || attempt > 15) return;
    if (!hv || hv != gVFHostView || !hv.window || !gEnabled || gClearing) return;
    if (gVFMode != mode) return;
    if (gVFVisState.session != session) return;
    VFPhase ph = gVFVisState.phase;
    if (ph != VFPhaseClosing && ph != VFPhaseHidden) return;
    if (!gVFClearDismissed || gVFClearPresented) return;
    if (VFClearSwitcherOnScreen(hv)) {
        double dt = CFAbsoluteTimeGetCurrent() - gVFLastLeaveAt;
        if (!(gVFLastLeaveAt > 0.0 && dt < 0.25) &&
            VFAuthSwitcherVisible(hv) && VFCardsVisibleForHUD(hv)) {
            VFDiagLogf(@"CARDS-RECOVER attempt=%d dt=%.2f phase=%s", attempt, dt,
                       VFStatePhaseName(&gVFVisState));
            VFVisDispatch(VFEvtCardsVisible, 1, @"cards-visible");
            return;
        }
    }
    if (attempt >= 15) return;
    __weak UIView *wh = hv;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.12 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        UIView *h = wh;
        if (!h || h != gVFHostView || !h.window) return;
        if (gVFMode != mode || gVFVisState.session != session) return;
        VFRecoverAttempt(h, session, attempt + 1, mode);
    });
}

static uint32_t VFVisDispatch(VFVisEvent ev, int flag, NSString *why) {
    uint32_t fx = VFStateReduce(&gVFVisState, ev, flag);
    if (fx & VFEffectHide) VFHideHUD();
    if (fx & VFEffectSync) VFClearSyncVisibility(gVFHostView, why ?: @"state");
    VFScheduleVisibilitySettle();
    // 仅在系统随后真的显示 switcher 且卡片可见时恢复；未进入后台则静默结束。
    if (ev == VFEvtOpenSettled && gVFVisState.phase == VFPhaseHidden) {
        // 7.0.4: Armed may have pre-attached the custom background; if the open was
        // cancelled and settled back to Hidden, remove it without touching HUD controls.
        VFBackgroundUpdate(gVFHostView, @"settle-hidden");
        if (gVFVisState.dismissLock) {
            VFRecoverAttempt(gVFHostView, gVFVisState.session, 0, gVFMode);
        }
    }
    return fx;
}
