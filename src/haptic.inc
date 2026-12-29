// VFlow 7.0 module: haptic.inc
// 7.0.1 rewrite: generated from verified platform behavior with unified session layer.

// VFlow 6.3.32: 统一触觉反馈与内存文字过渡（6.3.34 起图标栏为清脆“哒”声 + 短促强触感）
// 三种后台样式共用一套触觉接口，震动与清脆“哒”提示音可分别开启/关闭：
//   VFHapticTick()       胶囊图标栏滑过/切换图标时的轻微刻度感
//   VFHapticBoundary()   双排/时间线滑到列表顶部边界时的一次清脆“哒”声 + 短促轻触感
//   VFHapticCommit()     删卡提交复用 VFHapticTick() 的清脆“哒”声 + 短促轻触感（见 VFGestures.inc）


#import <AudioToolbox/AudioToolbox.h>

static UIScrollView *VFLiveOuterScrollForHost(UIView *host);
static void VFHapticBoundary(void);
static void VFHapticTick(void);
static __weak UIScrollView *gVFTopObservedScroll = nil;
static BOOL gVFTopKVOArmed = YES;
static char kVFTopHapticKVOCtx = 0;

@interface VFTopHapticObserver : NSObject
@end
@implementation VFTopHapticObserver
- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object change:(NSDictionary *)change context:(void *)context {
    if (context != &kVFTopHapticKVOCtx) return;
    if (![object isKindOfClass:[UIScrollView class]]) return;
    UIScrollView *sv = (UIScrollView *)object;
    if (gVFMode == VF_MODE_CAPSULE || (!gVFVibrationEnabled && !gVFSoundEnabled)) { gVFTopKVOArmed = YES; return; }
    if (gVFClearDismissed || !gVFHUDRevealed) return;
    CGPoint oldP = CGPointZero, newP = sv.contentOffset;
    id oldV = change[NSKeyValueChangeOldKey];
    if ([oldV isKindOfClass:[NSValue class]]) oldP = [(NSValue *)oldV CGPointValue];
    id newV = change[NSKeyValueChangeNewKey];
    if ([newV isKindOfClass:[NSValue class]]) newP = [(NSValue *)newV CGPointValue];
    if (newP.y > 8.0) { gVFTopKVOArmed = YES; return; }
    BOOL active = sv.dragging || sv.tracking || sv.decelerating;
    if (!active) { if (newP.y <= 2.0) gVFTopKVOArmed = YES; return; }
    // 松手后回弹/回到顶部附近时重新上膛；短列表一直停在顶部也能在下次下拉时再触发。
    if (!sv.dragging && !sv.tracking && newP.y >= -0.5) gVFTopKVOArmed = YES;
    if (gVFTopKVOArmed && newP.y <= 2.0 && newP.y < oldP.y - 0.2) {
        gVFTopKVOArmed = NO;
        VFHapticBoundary();
        VFDiagLogf(@"HAPTIC top mode=%ld y=%.1f", (long)gVFMode, newP.y);
    }
}
@end

static VFTopHapticObserver *gVFTopHapticObserver = nil;

// 离场/HUD 隐藏时显式卸载 KVO，保证离开后台后不再收到任何 scroll 回调。
static void VFHapticDetachTopObserver(void) {
    if (gVFTopHapticObserver && gVFTopObservedScroll) {
        @try {
            [gVFTopObservedScroll removeObserver:gVFTopHapticObserver
                                      forKeyPath:@"contentOffset"
                                         context:&kVFTopHapticKVOCtx];
        } @catch (__unused NSException *e) {}
    }
    gVFTopObservedScroll = nil;
    gVFTopKVOArmed = YES;
}

static void VFHapticAttachTopObserver(UIView *host) {
    if (!gVFTopHapticObserver) gVFTopHapticObserver = [[VFTopHapticObserver alloc] init];
    if (gVFMode == VF_MODE_CAPSULE || (!gVFVibrationEnabled && !gVFSoundEnabled)) {
        VFHapticDetachTopObserver();
        return;
    }
    UIScrollView *sv = host ? VFLiveOuterScrollForHost(host) : nil;
    if (gVFTopObservedScroll == sv && sv) return;
    VFHapticDetachTopObserver();
    gVFTopObservedScroll = sv;
    gVFTopKVOArmed = YES;
    if (sv) {
        @try {
            [sv addObserver:gVFTopHapticObserver forKeyPath:@"contentOffset"
                    options:(NSKeyValueObservingOptionOld | NSKeyValueObservingOptionNew)
                    context:&kVFTopHapticKVOCtx];
        } @catch (__unused NSException *e) {}
    }
}

static double gVFLastTickHapticAt = 0.0;
static double gVFLastBoundaryHapticAt = 0.0;

// 不再使用 0.4s 系统长震（kSystemSoundID_Vibrate），避免震动过强或糊成一片。
static void VFHapticClickSound(void) {
    if (!gVFSoundEnabled) return;
    AudioServicesPlaySystemSound(1104);
}

static void VFHapticCrispTap(void) {
    if (!gVFVibrationEnabled) return;
    static UIImpactFeedbackGenerator *gen = nil;
    if (!gen) {
        UIImpactFeedbackStyle st = UIImpactFeedbackStyleHeavy;
        if (@available(iOS 13.0, *)) st = UIImpactFeedbackStyleRigid;
        gen = [[UIImpactFeedbackGenerator alloc] initWithStyle:st];
    }
    if (@available(iOS 13.0, *)) [gen impactOccurredWithIntensity:1.0];
    else [gen impactOccurred];
}

static void VFHapticTick(void) {
    if (!gVFVibrationEnabled && !gVFSoundEnabled) return;
    double now = CFAbsoluteTimeGetCurrent();
    if (now - gVFLastTickHapticAt < 0.16) return;
    gVFLastTickHapticAt = now;
    VFHapticClickSound();
    VFHapticCrispTap();
    VFDiagLogf(@"HAPTIC tick sound=%d tap=%d mode=%ld idx=%ld", gVFSoundEnabled ? 1 : 0, gVFVibrationEnabled ? 1 : 0,
              (long)gVFMode, (long)gVFSelectedIndex);
}

static void VFHapticBoundary(void) {
    if (!gVFVibrationEnabled && !gVFSoundEnabled) return;
    double now = CFAbsoluteTimeGetCurrent();
    if (now - gVFLastBoundaryHapticAt < 0.35) return;
    gVFLastBoundaryHapticAt = now;
    VFHapticClickSound();
    VFHapticCrispTap();
}

// 内存文字变化时短交叉淡入；文本未变时调用方不会触发，避免每次布局都动画。
static void VFAnimateMemoryTextChange(UILabel *label, void (^apply)(void)) {
    if (!apply) return;
    if (!label || UIAccessibilityIsReduceMotionEnabled()) { apply(); return; }
    [UIView transitionWithView:label duration:0.18
                        options:(UIViewAnimationOptionTransitionCrossDissolve |
                                 UIViewAnimationOptionAllowUserInteraction)
                     animations:apply completion:nil];
}

// 设置面板“震动 / 哒哒音”两个独立开关行（三种样式共用）。
static void VFEnsureHapticRows(UIView *sv, id target) {
    if (!sv) return;
    NSArray *titles = @[@"震动（触感反馈）", @"哒哒音（提示音效）"];
    for (int i = 0; i < 2; i++) {
        UILabel *l = [[UILabel alloc] initWithFrame:CGRectZero];
        l.text = titles[i];
        l.textColor = [UIColor whiteColor];
        l.font = [UIFont systemFontOfSize:14.0 weight:UIFontWeightMedium];
        l.tag = 205 + i;
        [sv addSubview:l];
        UISwitch *sw = [[UISwitch alloc] initWithFrame:CGRectZero];
        sw.tag = 108 + i;
        sw.onTintColor = [UIColor systemGreenColor];
        sw.on = (i == 0) ? gVFVibrationEnabled : gVFSoundEnabled;
        [sw addTarget:target action:@selector(settingChanged:) forControlEvents:UIControlEventValueChanged];
        [sv addSubview:sw];
        if (i == 0) gVFVibrationSwitch = sw;
        else gVFSoundSwitch = sw;
    }
}

static void VFLayoutHapticRows(UIView *sv, CGFloat swW, CGFloat rowY) {
    if (!sv) return;
    for (int i = 0; i < 2; i++) {
        CGFloat y = rowY + (CGFloat)i * 42.0;
        UIView *l = [sv viewWithTag:205 + i];
        if (l) l.frame = CGRectMake(16.0, y, swW - 16.0 - 60.0 - 12.0, 31.0);
        UISwitch *sw = (i == 0) ? gVFVibrationSwitch : gVFSoundSwitch;
        if (sw) sw.frame = CGRectMake(swW - 16.0 - 51.0, y, 51.0, 31.0);
    }
}
