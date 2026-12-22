// VFlow 5.0 module: VFHUD.inc
// 职责：HUD 层：偏好读写、内存文字、齿轮设置面板、✕ 清后台与显隐同步
// 注意：本文件由 Tweak.x 按依赖顺序包含，只通过共享契约与其它层交互。

#pragma mark - Clear-all button (vgrid17: single ✕, no gear / no memory HUD)

static NSMutableArray *gVFClearPendingItems = nil;
static NSInteger gVFClearPendingIndex = 0;
static __weak id gVFClearPendingCoord = nil;
static NSMutableArray *gVFClearPendingBundleIDs = nil;
static NSInteger gVFClearPendingBundleIndex = 0;
static __weak id gVFClearPendingKiller = nil;
static SEL gVFClearBulkSelector = NULL;
static void VFClearKillNext(void);
static void VFClearBulkNext(void);
static BOOL VFClearSwitcherOnScreen(UIView *root);

static void VFHUDSettingsTapped(void);
static void VFHUDSettingChanged(NSInteger tag, BOOL isOn);

@interface VFClearTarget : NSObject
- (void)clearTapped;
- (void)gearTapped;
- (void)settingChanged:(UISwitch *)sw;
@end

@implementation VFClearTarget
- (void)clearTapped {
    VFClearAllApps();
}
- (void)gearTapped {
    VFHUDSettingsTapped();
}
- (void)settingChanged:(UISwitch *)sw {
    VFHUDSettingChanged(sw.tag, sw.isOn);
}
@end

// vgrid20: borrow QuickAppsKill's host = SBAppSwitcherScrollView.superview, so the ✕
// lives inside the switcher's own view tree and leaves with it (no watchdog needed).
static UIView *VFClearAnchorView(UIView *root) {
    UIView *cap = gVFClearAnchorWeak;
    if (cap) return cap;
    if (!root) return nil;
    UIView *found = nil;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:root];
    NSUInteger guard = 0;
    while (stack.count && guard++ < 1200) {
        UIView *v = stack.lastObject;
        [stack removeLastObject];
        if ([NSStringFromClass([v class]) isEqualToString:@"SBAppSwitcherScrollView"]) {
            found = v;
            break;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    if (found && found.superview) return found.superview;
    return root;
}

// vgrid20: clear all running apps through SpringBoard's own bulk API
// `_deleteAppLayoutsMatchingBundleIdentifier:` (same API QuickAppsKill uses), then
// dismiss the switcher like before. Falls back to per-item deletion if missing.
static void VFClearAllApps(void) {
    if (gClearing) return;
    id coord = VFCoordinator();
    if (!coord) return;
    gClearing = YES;
    gVFClearDismissed = YES;
    VFHideHUD();
    SEL rsel = NSSelectorFromString(@"recentAppLayouts");
    NSArray *layouts = nil;
    if ([coord respondsToSelector:rsel]) {
        id obj = ((id (*)(id, SEL))objc_msgSend)(coord, rsel);
        if ([obj isKindOfClass:[NSArray class]]) layouts = (NSArray *)obj;
    }
    // collect unique bundle identifiers, keeping layout order
    NSMutableArray *bundleIDs = [NSMutableArray array];
    NSMutableArray *items = [NSMutableArray array];
    for (id layout in layouts) {
        SEL isel = NSSelectorFromString(@"allItems");
        if (![layout respondsToSelector:isel]) continue;
        id allObj = ((id (*)(id, SEL))objc_msgSend)(layout, isel);
        if (![allObj isKindOfClass:[NSArray class]]) continue;
        NSArray *arr = (NSArray *)allObj;
        for (id it in arr) {
            if (it && ![items containsObject:it]) [items addObject:it];
        }
        id first = arr.firstObject;
        NSString *bid = nil;
        if (first) {
            SEL bsel = NSSelectorFromString(@"bundleIdentifier");
            if ([first respondsToSelector:bsel]) bid = ((id (*)(id, SEL))objc_msgSend)(first, bsel);
            else bid = VFLayoutBundleID(first);
        }
        if ([bid isKindOfClass:[NSString class]] && bid.length > 0 && ![bundleIDs containsObject:bid])
            [bundleIDs addObject:bid];
    }
    SEL bulkSel = NSSelectorFromString(@"_deleteAppLayoutsMatchingBundleIdentifier:");
    id killer = nil;
    if ([coord respondsToSelector:bulkSel]) {
        killer = coord;
    } else {
        Class vcCls = NSClassFromString(@"SBMainSwitcherViewController");
        id vc = nil;
        if (vcCls && [vcCls respondsToSelector:@selector(sharedInstance)])
            vc = ((id (*)(id, SEL))objc_msgSend)(vcCls, @selector(sharedInstance));
        if (vc && [vc respondsToSelector:bulkSel]) killer = vc;
    }
    if (killer && bundleIDs.count > 0) {
                // vgrid21: stagger one app every 0.05s (keeps the old nice sequential clear
        // animation) then dismiss the switcher with its native animated exit.
        gVFClearPendingKiller = killer;
        gVFClearBulkSelector = bulkSel;
        gVFClearPendingBundleIDs = bundleIDs;
        gVFClearPendingBundleIndex = 0;
        gVFClearPendingCoord = coord;
        VFClearBulkNext();
        return;
    }
    // fallback: legacy per-item delete with small delay
        gVFClearPendingCoord = coord;
    gVFClearPendingItems = items;
    gVFClearPendingIndex = 0;
    VFClearKillNext();
}

static void VFClearBulkNext(void) {
    id coord = gVFClearPendingCoord;
    if (!coord) { gClearing = NO; return; }
    id killer = gVFClearPendingKiller;
    if (!killer || !gVFClearBulkSelector ||
        !gVFClearPendingBundleIDs || gVFClearPendingBundleIndex >= (NSInteger)gVFClearPendingBundleIDs.count) {
        gVFClearPendingBundleIDs = nil;
        gVFClearPendingBundleIndex = 0;
        gVFClearPendingKiller = nil;
        gVFClearPendingCoord = nil;
        SEL ds = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
        if ([coord respondsToSelector:ds]) {
            @try { ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, ds, YES); } @catch (__unused NSException *e) {}
        }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.6 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            gClearing = NO;
        });
        return;
    }
    id bid = gVFClearPendingBundleIDs[(NSUInteger)gVFClearPendingBundleIndex];
    gVFClearPendingBundleIndex += 1;
    @try { ((void (*)(id, SEL, id))objc_msgSend)(killer, gVFClearBulkSelector, bid); } @catch (__unused NSException *e) {}
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.05 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        VFClearBulkNext();
    });
}

static void VFClearKillNext(void) {
    id coord = gVFClearPendingCoord;
    if (!coord) { gClearing = NO; return; }
    if (!gVFClearPendingItems || gVFClearPendingIndex >= (NSInteger)gVFClearPendingItems.count) {
        gVFClearPendingItems = nil;
        gVFClearPendingIndex = 0;
        gVFClearPendingCoord = nil;
        SEL ds = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
        if ([coord respondsToSelector:ds]) {
            @try { ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, ds, YES); } @catch (__unused NSException *e) {}
        }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.6 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            gClearing = NO;
        });
        return;
    }
    id item = gVFClearPendingItems[(NSUInteger)gVFClearPendingIndex];
    gVFClearPendingIndex += 1;
    SEL delSel = NSSelectorFromString(@"deleteAppLayoutForDisplayItem:");
    if ([coord respondsToSelector:delSel]) {
        @try { ((void (*)(id, SEL, id))objc_msgSend)(coord, delSel, item); } @catch (__unused NSException *e) {}
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.05 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        VFClearKillNext();
    });
}

static UIButton *VFEnsureClearButton(UIView *root) {
    UIView *host = VFClearAnchorView(root);
    if (!host) return nil;
    if (gVFClearButton && gVFClearButton.superview == host) {
        [host bringSubviewToFront:gVFClearButton];
        return gVFClearButton;
    }
    if (gVFClearButton) { [gVFClearButton removeFromSuperview]; gVFClearButton = nil; }
    UIButton *btn = [UIButton buttonWithType:UIButtonTypeCustom];
    btn.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.94];
    btn.layer.cornerRadius = 20.0;
    btn.layer.shadowColor = [UIColor blackColor].CGColor;
    btn.layer.shadowOpacity = 0.18;
    btn.layer.shadowRadius = 8.0;
    btn.layer.shadowOffset = CGSizeMake(0.0, 2.0);
    UIImage *xmark = [UIImage systemImageNamed:@"xmark"
                             withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:17.0
                                                                                                       weight:UIImageSymbolWeightSemibold]];
    if (xmark) {
        [btn setImage:xmark forState:UIControlStateNormal];
        btn.tintColor = [UIColor colorWithWhite:0.12 alpha:1.0];
    } else {
        [btn setTitle:@"✕" forState:UIControlStateNormal];
        [btn setTitleColor:[UIColor colorWithWhite:0.12 alpha:1.0] forState:UIControlStateNormal];
        btn.titleLabel.font = [UIFont systemFontOfSize:18.0 weight:UIFontWeightSemibold];
    }
    btn.accessibilityLabel = @"清后台";
    btn.exclusiveTouch = NO;
    static VFClearTarget *target = nil;
    if (!target) target = [[VFClearTarget alloc] init];
    [btn addTarget:target action:@selector(clearTapped) forControlEvents:UIControlEventTouchUpInside];
    gVFClearButton = btn;
    [host addSubview:btn];
    [host bringSubviewToFront:btn];
    return btn;
}

// Build gear + memory label + settings panel once and attach to the same anchor host
// the ✕ uses (SBAppSwitcherScrollView.superview). All positions are computed in root
// (switcher) coordinates and converted into the anchor's coordinates.
static UIView *VFEnsureHUDViews(UIView *root) {
    UIView *host = VFClearAnchorView(root);
    if (!host) return nil;
    static VFClearTarget *target = nil;
    if (!target) target = [[VFClearTarget alloc] init];

    if (!gVFGearButton || gVFGearButton.superview != host) {
        for (UIView *v in @[gVFMemoryLabel ?: [NSNull null], gVFGearButton ?: [NSNull null],
                            gVFSettingsView ?: [NSNull null], gVFClearButton ?: [NSNull null]]) {
            if ([v isKindOfClass:[UIView class]]) [(UIView *)v removeFromSuperview];
        }
        gVFMemoryLabel = nil; gVFGearButton = nil; gVFSettingsView = nil;
        gVFMemorySwitch = nil; gVFClearSwitch = nil; gVFHintLabel = nil;
        gVFSettingsShown = NO;

        UILabel *label = [[UILabel alloc] initWithFrame:CGRectZero];
        label.backgroundColor = [UIColor clearColor];
        label.textColor = [UIColor whiteColor];
        label.font = [UIFont monospacedDigitSystemFontOfSize:15.0 weight:UIFontWeightSemibold];
        label.textAlignment = NSTextAlignmentRight;
        label.adjustsFontSizeToFitWidth = YES;
        label.minimumScaleFactor = 0.8;
        label.userInteractionEnabled = NO;
        label.layer.shadowColor = [UIColor blackColor].CGColor;
        label.layer.shadowOpacity = 0.7;
        label.layer.shadowRadius = 3.0;
        label.layer.shadowOffset = CGSizeMake(0.0, 1.0);
        label.text = VFMemoryString();
        label.hidden = YES;
        objc_setAssociatedObject(label, "VFlowHUD", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        gVFMemoryLabel = label;

        UIButton *gear = [UIButton buttonWithType:UIButtonTypeCustom];
        gear.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.16];
        gear.layer.cornerRadius = 15.0;
        UIImage *gimg = [UIImage systemImageNamed:@"gearshape.fill"
                                  withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:15.0
                                                                                                            weight:UIImageSymbolWeightMedium]];
        if (gimg) {
            [gear setImage:gimg forState:UIControlStateNormal];
            gear.tintColor = [UIColor whiteColor];
        } else {
            [gear setTitle:@"⚙" forState:UIControlStateNormal];
            [gear setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
        }
        gear.accessibilityLabel = @"VFlow 设置";
        [gear addTarget:target action:@selector(gearTapped) forControlEvents:UIControlEventTouchUpInside];
        gear.hidden = YES;
        objc_setAssociatedObject(gear, "VFlowHUD", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        gVFGearButton = gear;

        UIView *sv = [[UIView alloc] initWithFrame:CGRectZero];
        sv.backgroundColor = [UIColor colorWithWhite:0.08 alpha:0.92];
        sv.layer.cornerRadius = 14.0;
        sv.layer.masksToBounds = YES;
        sv.hidden = YES;
        objc_setAssociatedObject(sv, "VFlowHUD", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        gVFSettingsView = sv;

        NSArray *titles = @[@"显示右上角内存文字", @"显示底部 ✕ 清空按钮"];
        for (int i = 0; i < 2; i++) {
            UILabel *l = [[UILabel alloc] initWithFrame:CGRectZero];
            l.text = titles[i];
            l.textColor = [UIColor whiteColor];
            l.font = [UIFont systemFontOfSize:14.0 weight:UIFontWeightMedium];
            l.tag = 201 + i;
            [sv addSubview:l];
            UISwitch *sw = [[UISwitch alloc] initWithFrame:CGRectZero];
            sw.tag = 101 + i;
            sw.onTintColor = [UIColor systemGreenColor];
            [sw addTarget:target action:@selector(settingChanged:) forControlEvents:UIControlEventValueChanged];
            [sv addSubview:sw];
            if (i == 0) gVFMemorySwitch = sw;
            else gVFClearSwitch = sw;
        }

        UILabel *hint = [[UILabel alloc] initWithFrame:CGRectZero];
        hint.text = @"改完立即生效 · 点齿轮关闭";
        hint.textColor = [UIColor colorWithWhite:0.7 alpha:1.0];
        hint.font = [UIFont systemFontOfSize:11.0];
        hint.numberOfLines = 2;
        hint.textAlignment = NSTextAlignmentCenter;
        [sv addSubview:hint];
        gVFHintLabel = hint;

        for (UIView *v in @[label, gear, sv]) [host addSubview:v];
    }
    return host;
}

static void VFLayoutHUD(UIView *host) {
    if (!host || !host.window) return;
    UIView *sv = VFClearAnchorView(host);
    if (!sv) return;
    CGFloat W = host.bounds.size.width;
    CGFloat H = host.bounds.size.height;
    if (W < 1.0 || H < 1.0) return;

    CGFloat safeTop = gVFSafeTopInset;
    if (safeTop < 1.0) {
        if (@available(iOS 11.0, *)) {
            safeTop = host.safeAreaInsets.top;
            if (safeTop < 1.0 && host.window) safeTop = host.window.safeAreaInsets.top;
        }
    }
    CGFloat topY = (safeTop > 20.5) ? (safeTop + 6.0) : 22.0;

    #define VF_SET_ROOT_FRAME(v, rect) do { \
        CGRect _r = [host convertRect:(rect) toView:sv]; \
        UIView *_v = (v); \
        if (!CGRectEqualToRect(_v.frame, _r)) _v.frame = _r; \
    } while (0)

    if (gVFGearButton) {
        CGFloat gearS = 32.0;
        VF_SET_ROOT_FRAME(gVFGearButton, CGRectMake(W - 10.0 - gearS, topY, gearS, gearS));
    }
    if (gVFMemoryLabel) {
        CGFloat labelW = 170.0, labelH = 21.0;
        VF_SET_ROOT_FRAME(gVFMemoryLabel, CGRectMake(W - 12.0 - 32.0 - 6.0 - labelW, topY + 5.0, labelW, labelH));
    }
    if (gVFClearButton) {
        CGFloat d = 40.0;
        VF_SET_ROOT_FRAME(gVFClearButton, CGRectMake((W - d) * 0.5, H - d - 16.0, d, d));
    }
    if (gVFSettingsView) {
        CGFloat swW = MIN(310.0, W - 28.0);
        CGFloat swH = 148.0;
        VF_SET_ROOT_FRAME(gVFSettingsView, CGRectMake((W - swW) * 0.5, topY + 30.0, swW, swH));
        for (int i = 0; i < 2; i++) {
            UIView *l = [gVFSettingsView viewWithTag:201 + i];
            UIView *sw = [gVFSettingsView viewWithTag:101 + i];
            CGFloat rowY = 16.0 + (CGFloat)i * 48.0;
            l.frame = CGRectMake(16.0, rowY, swW - 16.0 - 60.0 - 12.0, 31.0);
            sw.frame = CGRectMake(swW - 16.0 - 51.0, rowY, 51.0, 31.0);
        }
        if (gVFHintLabel) gVFHintLabel.frame = CGRectMake(8.0, 112.0, swW - 16.0, 24.0);
    }
    #undef VF_SET_ROOT_FRAME

    if (gVFMemoryLabel && !gVFMemoryLabel.hidden) [sv bringSubviewToFront:gVFMemoryLabel];
    if (gVFGearButton && !gVFGearButton.hidden) [sv bringSubviewToFront:gVFGearButton];
    if (gVFClearButton && !gVFClearButton.hidden) [sv bringSubviewToFront:gVFClearButton];
    if (gVFSettingsView && !gVFSettingsView.hidden) [sv bringSubviewToFront:gVFSettingsView];
}

static void VFRefreshMemoryLabel(void) {
    if (!gVFMemoryLabel || gVFMemoryLabel.hidden) return;
    NSString *text = VFMemoryString();
    if (![gVFMemoryLabel.text isEqualToString:text]) gVFMemoryLabel.text = text;
}

static void VFHUDSettingsTapped(void) {
    if (!gVFGearButton || gVFGearButton.hidden) return;
    gVFSettingsShown = !gVFSettingsShown;
    if (gVFMemorySwitch) gVFMemorySwitch.on = gShowMemory;
    if (gVFClearSwitch) gVFClearSwitch.on = gShowClear;
    VFClearSyncVisibility(gVFHostView, @"gear");
    VFLayoutHUD(gVFHostView);
}

static void VFHUDSettingChanged(NSInteger tag, BOOL isOn) {
    if (tag == 101) gShowMemory = isOn;
    else if (tag == 102) gShowClear = isOn;
    VFSavePrefs();
        VFClearSyncVisibility(gVFHostView, @"setting");
    VFLayoutHUD(gVFHostView);
}

static void VFHideHUD(void) {
    if (gVFClearButton) { gVFClearButton.hidden = YES; gVFClearButton.enabled = NO; }
    if (gVFMemoryLabel) gVFMemoryLabel.hidden = YES;
    if (gVFGearButton) gVFGearButton.hidden = YES;
    if (gVFSettingsView) gVFSettingsView.hidden = YES;
    gVFSettingsShown = NO;
}

// explicit "we are leaving the switcher" hide (cheap, no polling).
static void VFClearHideForLeave(void) {
    gVFClearDismissed = YES;
    gVFClearPresented = NO;
    VFHideHUD();
}

// Purely visual check: host/window visible + apps present. Event-driven only (no timer).
static BOOL VFClearSwitcherOnScreen(UIView *root) {
    UIView *host = root ?: gVFHostView;
    if (!host) return NO;
    UIWindow *w = host.window;
    if (!w || w.hidden || w.alpha < 0.05) return NO;
    if (host.hidden || host.alpha < 0.05) return NO;
    return VFRecentAppCount() > 0;
}

// Returns YES when p (in root coordinates) falls on any visible VFlow HUD control.
static BOOL VFPointInHUD(UIView *root, CGPoint p) {
    if (!root) return NO;
    for (UIView *v in @[gVFGearButton ?: [NSNull null], gVFMemoryLabel ?: [NSNull null],
                        gVFMemoryLabel ? gVFSettingsView ?: [NSNull null] : [NSNull null],
                        gVFClearButton ?: [NSNull null]]) {
        if (![v isKindOfClass:[UIView class]]) continue;
        UIView *hv = (UIView *)v;
        if (hv.hidden || !hv.window) continue;
        if (![hv isDescendantOfView:root] && hv != root) continue;
        CGRect r = [hv convertRect:hv.bounds toView:root];
        if (CGRectContainsPoint(CGRectInset(r, -3.0, -3.0), p)) return YES;
    }
    return NO;
}

static void VFClearSyncVisibility(UIView *root, NSString *why) {
    UIView *hv = root ?: gVFHostView;
    if (!hv) return;
    BOOL onScreen = VFClearSwitcherOnScreen(hv);
    BOOL baseWant = (gEnabled && gVFNativeGrid && gVFVerticalGrid && !gVFExiting && !gClearing &&
                     !gVFClearDismissed && gVFClearPresented && onScreen);
    if (baseWant) {
        BOOL wasHidden = (!gVFGearButton || gVFGearButton.hidden);
        gVFClearDismissed = NO;
        VFEnsureHUDViews(hv);
        if (gShowClear && VFEnsureClearButton(hv)) { /* ✕ */ }
        if (gVFClearButton) {
            gVFClearButton.hidden = !gShowClear;
            gVFClearButton.enabled = gShowClear;
        }
        if (gVFMemoryLabel) {
            gVFMemoryLabel.hidden = !gShowMemory;
            if (gShowMemory) VFRefreshMemoryLabel();
        }
        if (gVFGearButton) gVFGearButton.hidden = NO;
        if (gVFSettingsView) gVFSettingsView.hidden = !gVFSettingsShown;
        VFLayoutHUD(hv);
    } else {
        BOOL wasVisible = (gVFGearButton && !gVFGearButton.hidden);
        VFHideHUD();
    }
}

