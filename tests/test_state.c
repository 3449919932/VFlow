// VFlow visibility state machine host tests (pure C, no UIKit).
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "state_machine.inc"

static VFVisState fresh(void) {
    VFVisState s;
    memset(&s, 0, sizeof(s));
    s.phase = VFPhaseHidden;
    return s;
}

int main(void) {
    // 1. Hidden stale layout signals cannot open; authorized gesture -> armed -> visible -> opening -> open.
    VFVisState s = fresh();
    assert(VFStateReduce(&s, VFEvtScrollEnabledYes, 0) == VFEffectNone);
    assert(VFStateReduce(&s, VFEvtLayoutVisible, 0) == VFEffectNone);
    assert(s.phase == VFPhaseHidden && !VFStatePresented(&s));
    assert(VFStateReduce(&s, VFEvtGestureBegan, 1) == VFEffectNone);
    assert(s.phase == VFPhaseArmed);
    assert(VFStateReduce(&s, VFEvtLayoutVisible, 0) == VFEffectSync);
    assert(s.phase == VFPhaseOpening && VFStatePresented(&s) && !VFStateDismissed(&s));
    assert(VFStateReduce(&s, VFEvtLayoutHidden, 0) == VFEffectNone); // transient during open
    assert(s.phase == VFPhaseOpening);
    assert(VFStateReduce(&s, VFEvtOpenSettled, 0) == VFEffectNone);
    assert(s.phase == VFPhaseOpen);

    // 2. Explicit dismiss locks state and hides; stale layout-visible cannot reopen.
    assert(VFStateReduce(&s, VFEvtDismiss, 0) == VFEffectHide);
    assert(s.phase == VFPhaseClosing && !VFStatePresented(&s) && VFStateDismissed(&s));
    uint32_t sess = s.session;
    assert(VFStateReduce(&s, VFEvtLayoutVisible, 0) == VFEffectNone);
    assert(VFStateReduce(&s, VFEvtScrollEnabledYes, 0) == VFEffectNone);
    assert(VFStateReduce(&s, VFEvtAppearDidNoAuth, 0) == VFEffectNone);
    assert(VFStateReduce(&s, VFEvtDismiss, 0) == VFEffectNone); // idempotent
    assert(s.session == sess && s.phase == VFPhaseClosing);

    // 3. Exit gesture delayed didBeginGesture (flag=0) must not unlock; a fresh gesture (flag=1) does.
    assert(VFStateReduce(&s, VFEvtGestureBegan, 0) == VFEffectNone);
    assert(s.phase == VFPhaseClosing && VFStateDismissed(&s));
    assert(VFStateReduce(&s, VFEvtLayoutVisible, 0) == VFEffectNone);
    assert(VFStateReduce(&s, VFEvtGestureBegan, 1) == VFEffectNone);
    assert(s.phase == VFPhaseArmed && !VFStatePresented(&s) && !VFStateDismissed(&s));
    assert(VFStateReduce(&s, VFEvtLayoutVisible, 0) == VFEffectSync);
    assert(s.phase == VFPhaseOpening && VFStatePresented(&s));
    // Opening ignores transient NO from SpringBoard (the 6.3.46 flicker case).
    assert(VFStateReduce(&s, VFEvtScrollEnabledNo, 0) == VFEffectNone);
    assert(VFStateReduce(&s, VFEvtLayoutHidden, 0) == VFEffectNone);
    assert(s.phase == VFPhaseOpening && VFStatePresented(&s));

    // 4. Double-tap Home open while locked: explicit toggle authorizes and syncs.
    VFVisState h = fresh();
    VFStateReduce(&h, VFEvtDismiss, 0);
    assert(VFStateReduce(&h, VFEvtToggleOpen, 0) == VFEffectSync);
    assert(h.phase == VFPhaseOpening && VFStatePresented(&h) && !VFStateDismissed(&h));
    assert(VFStateReduce(&h, VFEvtAppearWillAuth, 0) == VFEffectNone);
    assert(VFStateReduce(&h, VFEvtAppearDidNoAuth, 0) == VFEffectSync);
    assert(h.phase == VFPhaseOpening && VFStatePresented(&h));

    // 5. Auth visible appearance clears previous leave suppression and syncs.
    VFVisState a = fresh();
    VFStateReduce(&a, VFEvtDismiss, 0);
    VFStateReduce(&a, VFEvtAppearWillAuth, 1);
    assert(!VFStateDismissed(&a) && a.phase == VFPhaseOpening);
    assert(VFStateReduce(&a, VFEvtAppearDidAuth, 1) == VFEffectSync);
    assert(a.phase == VFPhaseOpening);

    // 6. System dismiss internal toggle must not re-arm an open.
    VFVisState d = fresh();
    VFStateReduce(&d, VFEvtToggleOpen, 0);
    VFStateReduce(&d, VFEvtOpenSettled, 0);
    VFStateReduce(&d, VFEvtDismiss, 0);
    VFStateReduce(&d, VFEvtSystemDismissBegin, 0);
    assert(VFStateReduce(&d, VFEvtToggleOpen, 0) == VFEffectHide);
    VFStateReduce(&d, VFEvtSystemDismissEnd, 0);
    assert(d.phase == VFPhaseClosing && VFStateDismissed(&d));
    VFStateReduce(&d, VFEvtLayoutVisible, 0);
    assert(d.phase == VFPhaseClosing && !VFStatePresented(&d));

    // 7. Armed gesture that never opens settles back to locked hidden.
    VFVisState c = fresh();
    VFStateReduce(&c, VFEvtGestureBegan, 1);
    assert(c.phase == VFPhaseArmed);
    VFStateReduce(&c, VFEvtOpenSettled, 0);
    assert(c.phase == VFPhaseHidden && VFStateDismissed(&c));
    // Canceled/stale gesture must still wait for a fresh gesture to reopen.
    VFStateReduce(&c, VFEvtLayoutVisible, 0);
    assert(c.phase == VFPhaseHidden && !VFStatePresented(&c));

    // 8. Gesture end while host on-screen promotes armed -> opening and syncs.
    VFVisState g = fresh();
    VFStateReduce(&g, VFEvtGestureBegan, 1);
    assert(VFStateReduce(&g, VFEvtGestureEnded, 1) == VFEffectSync);
    assert(g.phase == VFPhaseOpening && VFStatePresented(&g));

    // 9. Stable open then layout hidden is the fallback dismiss path.
    VFVisState o = fresh();
    VFStateReduce(&o, VFEvtToggleOpen, 0);
    VFStateReduce(&o, VFEvtOpenSettled, 0);
    assert(o.phase == VFPhaseOpen);
    assert(VFStateReduce(&o, VFEvtLayoutHidden, 0) == VFEffectHide);
    assert(o.phase == VFPhaseClosing && VFStateDismissed(&o));

    // 10. Mode switch keeps open unlocked; clear-hide closes; render flags independent.
    VFVisState m = fresh();
    VFStateReduce(&m, VFEvtToggleOpen, 0);
    VFStateReduce(&m, VFEvtModeSwitch, 0);
    assert(m.phase == VFPhaseOpening && !m.dismissLock);
    VFStateReduce(&m, VFEvtClearHide, 0);
    assert(m.phase == VFPhaseClosing && m.dismissLock);
    VFVisState v = fresh();
    VFStateReduce(&v, VFEvtToggleOpen, 0);
    VFStateSetHUDRevealed(&v, 1);
    VFStateSetCapsuleVisible(&v, 1);
    assert(v.hudRevealed == 1 && v.capsuleVisible == 1);
    assert(VFStateReduce(&v, VFEvtDismiss, 0) == VFEffectHide);
    assert(v.hudRevealed == 0 && v.capsuleVisible == 0);

    // 11. Repeated toggle close/open sequences stay deterministic.
    VFVisState r = fresh();
    for (int i = 0; i < 5; i++) {
        assert(VFStateReduce(&r, VFEvtToggleOpen, 0) == VFEffectSync);
        assert(r.phase == VFPhaseOpening);
        assert(VFStateReduce(&r, VFEvtToggleClose, 0) == VFEffectHide);
        assert(r.phase == VFPhaseClosing);
        assert(VFStateReduce(&r, VFEvtToggleOpen, 0) == VFEffectSync);
        assert(r.phase == VFPhaseOpening);
        VFStateReduce(&r, VFEvtDismiss, 0);
    }

    // 12. Late OpenSettled from an old session is harmless after close/reopen/state changes.
    VFVisState q = fresh();
    VFStateReduce(&q, VFEvtToggleOpen, 0);
    uint32_t oldSess = q.session;
    VFStateReduce(&q, VFEvtDismiss, 0);
    VFStateReduce(&q, VFEvtToggleOpen, 0);
    assert(q.session != oldSess && q.phase == VFPhaseOpening);
    assert(VFStateReduce(&q, VFEvtOpenSettled, 0) == VFEffectNone);
    assert(q.phase == VFPhaseOpen && !VFStateDismissed(&q));
    // While Closing, OpenSettled must not reopen or clear lock.
    VFStateReduce(&q, VFEvtDismiss, 0);
    VFStateReduce(&q, VFEvtOpenSettled, 0);
    assert(q.phase == VFPhaseClosing && VFStateDismissed(&q));

    // 13. Cards visibly on screen recover a spurious Closing lock without changing normal dismiss rules.
    VFVisState cv = fresh();
    VFStateReduce(&cv, VFEvtDismiss, 0);
    assert(cv.phase == VFPhaseClosing && VFStateDismissed(&cv));
    assert(VFStateReduce(&cv, VFEvtCardsVisible, 1) == VFEffectSync);
    assert(cv.phase == VFPhaseOpening && !VFStateDismissed(&cv));
    // without visible-card flag it must not clear the lock
    VFStateReduce(&cv, VFEvtDismiss, 0);
    assert(VFStateReduce(&cv, VFEvtCardsVisible, 0) == VFEffectNone);
    assert(cv.phase == VFPhaseClosing && VFStateDismissed(&cv));

    printf("OK vflow-state tests: 13 scenarios passed\n");
    return 0;
}