// VFlow 6.4.0: UIKit adapter for the pure-C visibility state machine.
// 所有显隐事件统一从这里进入 VFStateReduce，再按 reducer 的副作用执行隐藏或同步显示。

static uint32_t VFVisDispatch(VFVisEvent ev, int flag, NSString *why);
static uint32_t gVFSettleSchedSession = 0;

static void VFScheduleVisibilitySettle(void) {
    if (gVFVisState.phase != VFPhaseArmed && gVFVisState.phase != VFPhaseOpening) return;
    uint32_t sess = gVFVisState.session;
    if (sess == 0 || sess == gVFSettleSchedSession) return;
    gVFSettleSchedSession = sess;
    double delay = (gVFVisState.phase == VFPhaseOpening) ? 0.35 : 0.60;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (gVFVisState.phase != VFPhaseArmed && gVFVisState.phase != VFPhaseOpening) return;
        if (gVFVisState.session != sess) return;
        VFVisDispatch(VFEvtOpenSettled, 0, @"settle");
    });
}

// 6.4.10: 6.4.8 的卡片可见恢复会在“应用仍在前台、switcher 宿主藏在应用窗口后面"时误触发，
// 导致点开应用后 HUD 悬浮在应用上。恢复必须同时满足：宿主真正处于前台可见状态
// （VFAuthSwitcherVisible 为真）且真实卡片可见；在慢速上滑过渡期先短暂重试等待 auth 转真，
// 不再因为“旧卡片还在宿主视图树里”就提前放行。
static NSInteger sVFRecoverRetryGen = 0;

static void VFRecoverAttempt(UIView *hv, int attempt, NSInteger gen) {
    if (gen != sVFRecoverRetryGen) return;
    if (!hv || hv != gVFHostView || !gEnabled || gVFExiting || gClearing) return;
    if (!gVFClearDismissed || gVFClearPresented) return;
    if (!hv.window || !VFClearSwitcherOnScreen(hv)) return;
    if (gVFVisState.phase != VFPhaseClosing && gVFVisState.phase != VFPhaseHidden) return;
    double dt = CFAbsoluteTimeGetCurrent() - gVFLastLeaveAt;
    if (gVFLastLeaveAt > 0.0 && dt < 0.25) return;
    BOOL ready = VFAuthSwitcherVisible(hv) && VFCardsVisibleForHUD(hv);
    if (ready) {
        VFDiagLogf(@"CARDS-RECOVER dt=%.2f phase=%s", dt, VFStatePhaseName(&gVFVisState));
        VFVisDispatch(VFEvtCardsVisible, 1, @"cards-visible");
        return;
    }
    if (attempt >= 16) return;
    __weak UIView *wh = hv;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.12 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        VFRecoverAttempt(wh, attempt + 1, gen);
    });
}

static void VFRecoverIfCardsVisible(UIView *hv) {
    NSInteger gen = ++sVFRecoverRetryGen;
    VFRecoverAttempt(hv, 0, gen);
}

static uint32_t VFVisDispatch(VFVisEvent ev, int flag, NSString *why) {
    uint32_t fx = VFStateReduce(&gVFVisState, ev, flag);
    if (fx & VFEffectHide) VFHideHUD();
    if (fx & VFEffectSync) VFClearSyncVisibility(gVFHostView, why ?: @"state");
    VFScheduleVisibilitySettle();
    return fx;
}