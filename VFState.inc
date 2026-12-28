// VFlow 6.4.0: pure-C switcher visibility state machine.
// 职责：只描述“后台是否处于呼出/展示/退场”，不依赖 UIKit，不读写视图。
// 所有 hook 只投递事件，由 VFStateReduce 统一决定状态与副作用（隐藏 / 同步显示）。
// 本文件会被 scripts/test_state.sh 直接作为 C 源编译测试。

#include <stdint.h>

typedef enum {
    VFPhaseHidden = 0,  // 未展示（初始或已彻底退场）
    VFPhaseArmed,       // 已收到呼出手势/显式打开，等待系统可见确认
    VFPhaseOpening,     // 已确认展示，仍处于呼出过渡；忽略瞬态不可见回调
    VFPhaseOpen,        // 已稳定展示
    VFPhaseClosing      // 明确离场，屏蔽旧回调直到新的呼出授权
} VFPhase;

typedef enum {
    VFEvtGestureBegan = 0,
    VFEvtGestureEnded,       // flag = 1 表示手势结束时宿主已在屏，0 表示尚未在屏
    VFEvtToggleOpen,         // Home 键/外部显式打开
    VFEvtToggleClose,
    VFEvtAppearWillAuth,     // viewWillAppear 且系统权威可见
    VFEvtAppearDidAuth,      // viewDidAppear 且系统权威可见
    VFEvtAppearDidNoAuth,    // viewDidAppear 但系统可见态为 NO（需要手势/显式打开授权）
    VFEvtScrollEnabledYes,
    VFEvtScrollEnabledNo,
    VFEvtLayoutVisible,
    VFEvtLayoutHidden,
    VFEvtDismiss,            // 点应用/空白/返回桌面等明确离场
    VFEvtModeSwitch,
    VFEvtClearHide,          // 非胶囊模式一键清空时主动隐藏 HUD
    VFEvtOpenSettled,        // 呼出过渡结束（过渡完成回调/兜底检查点）
    VFEvtSystemDismissBegin,
    VFEvtSystemDismissEnd,
    VFEvtCardsVisible          // 宿主已上屏且真实卡片可见：兜底恢复慢速/异常时序下漏判的呼出
} VFVisEvent;

enum {
    VFEffectNone   = 0,
    VFEffectHide   = 1u << 0,
    VFEffectSync   = 1u << 1
};

typedef struct {
    VFPhase phase;
    uint8_t dismissLock;   // 离场抑制：只有新的呼出授权（手势/显式打开/权威可见）能解除
    uint8_t systemDismiss; // 系统 dismiss 同步调用期间的重入保护
    uint8_t hudRevealed;   // 渲染层标志：网格/时间线 HUD 已显示
    uint8_t capsuleVisible;// 渲染层标志：胶囊控件已显示
    uint32_t session;      // 每次进入呼出/退场递增，便于后续失效旧回调
} VFVisState;

static inline int VFStatePresented(const VFVisState *s) {
    return s && (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen);
}

static inline int VFStateDismissed(const VFVisState *s) {
    return s && s->dismissLock != 0;
}

static inline int VFStateSuppressed(const VFVisState *s) {
    return s && s->dismissLock != 0;
}

static inline int VFStateInSystemDismiss(const VFVisState *s) {
    return s && s->systemDismiss != 0;
}

static inline const char *VFStatePhaseName(const VFVisState *s) {
    if (!s) return "?";
    switch (s->phase) {
        case VFPhaseHidden: return "hidden";
        case VFPhaseArmed: return "armed";
        case VFPhaseOpening: return "opening";
        case VFPhaseOpen: return "open";
        case VFPhaseClosing: return "closing";
        default: return "?";
    }
}

static inline uint32_t VFStateClose(VFVisState *s) {
    if (!s) return VFEffectNone;
    // 已处于离场锁定状态时保持幂等，避免重复隐藏/重复日志/重复定时器。
    if (s->phase == VFPhaseClosing && s->dismissLock) return VFEffectNone;
    s->phase = VFPhaseClosing;
    s->dismissLock = 1;
    s->hudRevealed = 0;
    s->capsuleVisible = 0;
    s->session++;
    return VFEffectHide;
}

static inline uint32_t VFStateOpen(VFVisState *s) {
    if (!s) return VFEffectNone;
    if (s->phase != VFPhaseOpening && s->phase != VFPhaseOpen) {
        s->phase = VFPhaseOpening;
        s->session++;
    }
    s->dismissLock = 0;
    return VFEffectSync;
}

static inline uint32_t VFStateReduce(VFVisState *s, VFVisEvent ev, int flag) {
    if (!s) return VFEffectNone;

    switch (ev) {
        case VFEvtGestureBegan:
            if (s->systemDismiss) return VFEffectNone;
            // 6.4.2: 只有确认发生在离场之后的新呼出手势才能解除离场锁定。
            // 退场同一次上滑手势的延迟 didBeginGesture 不授权重新打开，避免控件残留在桌面/应用上。
            if (!flag) return VFEffectNone;
            s->dismissLock = 0;
            if (s->phase == VFPhaseClosing || s->phase == VFPhaseHidden) {
                s->phase = VFPhaseArmed;
                s->session++;
            }
            return VFEffectNone;

        case VFEvtGestureEnded:
            if (s->systemDismiss) return VFEffectNone;
            if (flag) {
                if (s->phase == VFPhaseArmed) return VFStateOpen(s);
                if (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen) return VFEffectSync;
                return VFEffectNone;
            }
            // 手势结束时宿主还未在屏：交给 AppearDid/OpenSettled 判定，不立即隐藏已展开的控件。
            return VFEffectNone;

        case VFEvtToggleOpen:
            if (s->systemDismiss) return VFEffectHide;
            return VFStateOpen(s);

        case VFEvtToggleClose:
        case VFEvtDismiss:
            return VFStateClose(s);

        case VFEvtClearHide:
            return VFStateClose(s);

        case VFEvtAppearWillAuth:
            if (s->systemDismiss) return VFEffectNone;
            s->dismissLock = 0;
            if (s->phase != VFPhaseOpening && s->phase != VFPhaseOpen) {
                s->phase = VFPhaseOpening;
                s->session++;
            }
            return VFEffectNone;

        case VFEvtAppearDidAuth:
            if (s->systemDismiss) return VFEffectNone;
            if (s->dismissLock) return VFEffectNone;
            return VFStateOpen(s);

        case VFEvtAppearDidNoAuth:
            if (s->systemDismiss) return VFEffectNone;
            if (s->dismissLock) return VFEffectNone;
            if (s->phase == VFPhaseArmed) return VFStateOpen(s);
            if (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen) return VFEffectSync;
            return VFEffectNone;

        case VFEvtScrollEnabledYes:
        case VFEvtLayoutVisible:
            if (s->systemDismiss) return VFEffectNone;
            if (s->dismissLock) return VFEffectNone;
            if (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen) return VFEffectSync;
            // 6.4.2: 只有新的呼出授权（Armed）才能被系统可见信号放行；
            // 初始 Hidden 或旧会话遗留回调不再直接打开控件。
            if (s->phase == VFPhaseArmed) return VFStateOpen(s);
            return VFEffectNone;

        case VFEvtScrollEnabledNo:
        case VFEvtLayoutHidden:
            if (s->systemDismiss) return VFEffectNone;
            // 呼出过程中（Armed/Opening）的瞬态 NO 不触发隐藏，根治上滑呼出闪烁。
            if (s->phase == VFPhaseArmed || s->phase == VFPhaseOpening) return VFEffectNone;
            if (s->phase == VFPhaseOpen || (s->phase == VFPhaseHidden && !s->dismissLock)) {
                return VFStateClose(s);
            }
            return VFEffectNone;

        case VFEvtModeSwitch:
            if (s->systemDismiss) return VFEffectNone;
            if (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen) s->dismissLock = 0;
            return VFEffectNone;

        case VFEvtOpenSettled:
            if (s->phase == VFPhaseOpening) {
                s->phase = VFPhaseOpen;
                s->dismissLock = 0;
                return VFEffectNone;
            } else if (s->phase == VFPhaseArmed) {
                // 等了一整个呼出窗口仍未被任何可见信号确认，视为取消手势。
                s->phase = VFPhaseHidden;
                s->dismissLock = 1;
                s->session++;
            }
            return VFEffectNone;

        case VFEvtSystemDismissBegin:
            s->systemDismiss = 1;
            return VFEffectNone;

        case VFEvtSystemDismissEnd:
            s->systemDismiss = 0;
            return VFEffectNone;

        case VFEvtCardsVisible:
            if (s->systemDismiss) return VFEffectNone;
            if (!flag) return VFEffectNone;
            s->dismissLock = 0;
            if (s->phase == VFPhaseClosing || s->phase == VFPhaseHidden) return VFStateOpen(s);
            if (s->phase == VFPhaseOpening || s->phase == VFPhaseOpen) return VFEffectSync;
            return VFEffectNone;

        default:
            return VFEffectNone;
    }
}

static inline void VFStateSetHUDRevealed(VFVisState *s, int on) {
    if (s) s->hudRevealed = on ? 1 : 0;
}

static inline void VFStateSetCapsuleVisible(VFVisState *s, int on) {
    if (s) s->capsuleVisible = on ? 1 : 0;
}