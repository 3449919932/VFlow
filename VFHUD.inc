// VFlow 5.0 module: VFHUD.inc
// 职责：HUD 层：偏好读写、内存文字、齿轮设置面板、✕ 清后台与显隐同步
// 注意：本文件由 Tweak.x 按依赖顺序包含，只通过共享契约与其它层交互。

#pragma mark - Clear-all button / HUD controls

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
static void VFRefreshModeButtons(void);
static void VFPresentBackgroundPicker(void);
static void VFCopyDiagLog(void);
static void VFClearDiagLog(void);
static void VFShowToast(NSString *text);

@interface VFClearTarget : NSObject
- (void)clearTapped;
- (void)gearTapped;
- (void)settingChanged:(UISwitch *)sw;
- (void)modeTapped:(UIButton *)btn;
- (void)bgTapped:(UIButton *)btn;
- (void)copyLogTapped;
- (void)clearLogTapped;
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
- (void)modeTapped:(UIButton *)btn {
    NSInteger m = btn.tag - 301;
    if (m < VF_MODE_GRID || m > VF_MODE_CAPSULE) return;
    gVFSettingsShown = NO;
    VFSwitchMode(m);
}
- (void)bgTapped:(UIButton *)btn {
    VFPresentBackgroundPicker();
}
- (void)copyLogTapped {
    VFCopyDiagLog();
    if (gVFHintLabel) gVFHintLabel.text = @"日志已复制到剪贴板";
    VFShowToast(@"日志已复制到剪贴板");
}
- (void)clearLogTapped {
    VFClearDiagLog();
    if (gVFHintLabel) gVFHintLabel.text = @"日志已清除";
    VFShowToast(@"日志已清除");
}
@end

// 从相册选择背景图（沿用旧版独立胶囊已经验证过的 UIImagePickerController 路径）
@interface VFBackgroundPicker : NSObject <UIImagePickerControllerDelegate, UINavigationControllerDelegate>
+ (instancetype)shared;
- (void)present;
@end
@implementation VFBackgroundPicker
+ (instancetype)shared {
    static VFBackgroundPicker *p = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ p = [[VFBackgroundPicker alloc] init]; });
    return p;
}
- (void)present {
    UIWindow *kw = nil;
    @try { kw = [UIApplication sharedApplication].keyWindow; } @catch (__unused NSException *e) {}
    if (!kw) kw = gVFHostView.window;
    UIViewController *vc = kw.rootViewController;
    if (!vc && gVFHostView) {
        UIResponder *r = gVFHostView;
        while (r && ![r isKindOfClass:[UIViewController class]]) r = r.nextResponder;
        vc = (UIViewController *)r;
    }
    while (vc.presentedViewController) vc = vc.presentedViewController;
    if (!vc) return;
    UIImagePickerController *p = [[UIImagePickerController alloc] init];
    p.sourceType = UIImagePickerControllerSourceTypePhotoLibrary;
    p.delegate = self;
    p.allowsEditing = NO;
    @try { [vc presentViewController:p animated:YES completion:nil]; }
    @catch (__unused NSException *e) {}
}
- (void)imagePickerController:(UIImagePickerController *)picker
 didFinishPickingMediaWithInfo:(NSDictionary<UIImagePickerControllerInfoKey,id> *)info {
    UIImage *img = info[UIImagePickerControllerOriginalImage];
    if ([img isKindOfClass:[UIImage class]]) {
        NSData *d = UIImageJPEGRepresentation((UIImage *)img, 0.92);
        [d writeToFile:@"/var/mobile/Library/Preferences/com.vflow.capsule.bg.jpg" atomically:YES];
        gShowCustomBg = YES;
        VFSavePrefs();
    }
    [picker dismissViewControllerAnimated:YES completion:^{
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.12 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            if (gVFHostView) {
                VFClearSyncVisibility(gVFHostView, @"bg-picked");
                VFLayoutHUD(gVFHostView);
            }
        });
    }];
}
- (void)imagePickerControllerDidCancel:(UIImagePickerController *)picker {
    [picker dismissViewControllerAnimated:YES completion:nil];
}
@end
static void VFPresentBackgroundPicker(void) {
    [[VFBackgroundPicker shared] present];
}

static NSArray<NSString *> *VFDiagLogPaths(void) {
    return @[
        kVFDiagLogPath,
        @"/var/jb/var/mobile/Library/Preferences/com.vflow.tweak.log"
    ];
}

static NSString *VFReadDiagLog(void) {
    NSMutableArray *parts = [NSMutableArray array];
    for (NSString *path in VFDiagLogPaths()) {
        NSData *data = [NSData dataWithContentsOfFile:path];
        if (!data.length) continue;
        NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
        if (text.length) [parts addObject:text];
    }
    return [parts componentsJoinedByString:@"\n"];
}

static void VFCopyDiagLog(void) {
    NSString *text = VFReadDiagLog();
    if (!text.length) text = @"(VFlow 日志为空)";
    [UIPasteboard generalPasteboard].string = text;
}

static void VFClearDiagLog(void) {
    for (NSString *path in VFDiagLogPaths()) {
        [@"" writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
    }
}

static void VFShowToast(NSString *text) {
    UIView *host = gVFSettingsView ?: gVFHostView;
    if (!host || !text.length) return;
    if (!gVFToastLabel) {
        UILabel *t = [[UILabel alloc] initWithFrame:CGRectZero];
        t.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.72];
        t.textColor = [UIColor whiteColor];
        t.font = [UIFont systemFontOfSize:13.0 weight:UIFontWeightSemibold];
        t.textAlignment = NSTextAlignmentCenter;
        t.layer.cornerRadius = 12.0;
        t.layer.masksToBounds = YES;
        t.userInteractionEnabled = NO;
        [host addSubview:t];
        gVFToastLabel = t;
    }
    UILabel *toast = gVFToastLabel;
    if (toast.superview != host) [host addSubview:toast];
    toast.text = text;
    CGSize size = [text sizeWithAttributes:@{ NSFontAttributeName: toast.font }];
    CGFloat w = MIN(MAX(ceil(size.width) + 32.0, 120.0), host.bounds.size.width - 32.0);
    CGFloat h = 32.0;
    toast.frame = CGRectMake((host.bounds.size.width - w) * 0.5, host.bounds.size.height - 48.0, w, h);
    toast.alpha = 1.0;
    [host bringSubviewToFront:toast];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.2 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (toast == gVFToastLabel) toast.alpha = 0.0;
    });
}

// 时间轴中线：纯视觉层，不参与触摸；上下渐隐的白色细线，带很淡的发光。
@interface VFTimelineAxisView : UIView
@end
@implementation VFTimelineAxisView
+ (Class)layerClass { return [CAGradientLayer class]; }
- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.userInteractionEnabled = NO;
        self.backgroundColor = [UIColor clearColor];
        CAGradientLayer *g = (CAGradientLayer *)self.layer;
        g.colors = @[
            (id)[UIColor colorWithWhite:1.0 alpha:0.0].CGColor,
            (id)[UIColor colorWithWhite:1.0 alpha:0.28].CGColor,
            (id)[UIColor colorWithWhite:1.0 alpha:0.46].CGColor,
            (id)[UIColor colorWithWhite:1.0 alpha:0.28].CGColor,
            (id)[UIColor colorWithWhite:1.0 alpha:0.0].CGColor
        ];
        g.locations = @[@0.0, @0.14, @0.5, @0.86, @1.0];
        g.startPoint = CGPointMake(0.5, 0.0);
        g.endPoint = CGPointMake(0.5, 1.0);
        self.layer.shadowColor = [UIColor whiteColor].CGColor;
        self.layer.shadowOpacity = 0.28;
        self.layer.shadowRadius = 4.0;
        self.layer.shadowOffset = CGSizeZero;
        self.layer.masksToBounds = NO;
    }
    return self;
}
- (void)layoutSubviews {
    [super layoutSubviews];
    self.layer.shadowPath = [UIBezierPath bezierPathWithRect:self.bounds].CGPath;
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
    if (gVFMode == VF_MODE_CAPSULE) {
        // Keep capsule chrome visible while the bulk deleter removes cards one by one;
        // the switcher's dismiss hook hides it cleanly when leaving.
    } else {
        gVFClearDismissed = YES;
        VFHideHUD();
    }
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
    btn.layer.borderColor = [UIColor colorWithWhite:0.0 alpha:0.20].CGColor;
    btn.layer.borderWidth = 1.0;
    btn.layer.shadowColor = [UIColor blackColor].CGColor;
    btn.layer.shadowOpacity = 0.34;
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
        NSMutableArray *oldViews = [NSMutableArray array];
        if (gVFTimelineAxis) [oldViews addObject:gVFTimelineAxis];
        if (gVFTimelineAxisSegments) [oldViews addObjectsFromArray:gVFTimelineAxisSegments];
        if (gVFTimelineLabels) [oldViews addObjectsFromArray:gVFTimelineLabels];
        for (UIView *v in @[gVFMemoryLabel ?: [NSNull null], gVFGearButton ?: [NSNull null],
                            gVFSettingsView ?: [NSNull null], gVFClearButton ?: [NSNull null]]) {
            if ([v isKindOfClass:[UIView class]]) [oldViews addObject:v];
        }
        for (UIView *v in oldViews) [v removeFromSuperview];
        gVFMemoryLabel = nil; gVFGearButton = nil; gVFSettingsView = nil; gVFTimelineAxis = nil; gVFTimelineAxisSegments = nil; gVFTimelineLabels = nil;
        gVFMemorySwitch = nil; gVFClearSwitch = nil; gVFCustomBgSwitch = nil; gVFLogSwitch = nil; gVFHintLabel = nil;
        gVFSettingsShown = NO;

        NSMutableArray *segs = [NSMutableArray array];
        for (NSUInteger i = 0; i < 24; i++) {
            UIView *seg = [[UIView alloc] initWithFrame:CGRectZero];
            seg.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.34];
            seg.layer.cornerRadius = 1.0;
            seg.userInteractionEnabled = NO;
            seg.hidden = YES;
            objc_setAssociatedObject(seg, "VFlowHUD", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            [segs addObject:seg];
        }
        gVFTimelineAxisSegments = segs;

        NSMutableArray *labs = [NSMutableArray array];
        for (NSUInteger i = 0; i < 20; i++) {
            UILabel *l = [[UILabel alloc] initWithFrame:CGRectZero];
            l.text = @"";
            l.numberOfLines = 0;
            l.font = [UIFont systemFontOfSize:9.5 weight:UIFontWeightSemibold];
            l.textColor = [UIColor whiteColor];
            l.textAlignment = NSTextAlignmentCenter;
            l.lineBreakMode = NSLineBreakByClipping;
            l.backgroundColor = [UIColor clearColor];
            l.shadowColor = [UIColor colorWithWhite:0.0 alpha:0.72];
            l.shadowOffset = CGSizeMake(0.0, 1.0);
            l.userInteractionEnabled = NO;
            l.hidden = YES;
            objc_setAssociatedObject(l, "VFlowHUD", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            [labs addObject:l];
        }
        gVFTimelineLabels = labs;

        UILabel *label = [[UILabel alloc] initWithFrame:CGRectZero];
        label.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.28];
        label.textColor = [UIColor colorWithWhite:1.0 alpha:0.96];
        label.font = [UIFont monospacedDigitSystemFontOfSize:15.0 weight:UIFontWeightSemibold];
        label.textAlignment = NSTextAlignmentCenter;
        label.adjustsFontSizeToFitWidth = YES;
        label.minimumScaleFactor = 0.8;
        label.userInteractionEnabled = NO;
        label.layer.cornerRadius = 12.0;
        label.layer.masksToBounds = YES;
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
        // 使用自定义背景（三种样式共用）
        UILabel *bgLabel = [[UILabel alloc] initWithFrame:CGRectZero];
        bgLabel.text = @"使用自定义背景（所有样式）";
        bgLabel.textColor = [UIColor whiteColor];
        bgLabel.font = [UIFont systemFontOfSize:14.0 weight:UIFontWeightMedium];
        bgLabel.tag = 203;
        [sv addSubview:bgLabel];
        UISwitch *bgSw = [[UISwitch alloc] initWithFrame:CGRectZero];
        bgSw.tag = 103;
        bgSw.onTintColor = [UIColor systemGreenColor];
        [bgSw addTarget:target action:@selector(settingChanged:) forControlEvents:UIControlEventValueChanged];
        [sv addSubview:bgSw];
        gVFCustomBgSwitch = bgSw;

        UILabel *logLabel = [[UILabel alloc] initWithFrame:CGRectZero];
        logLabel.text = @"启用诊断日志";
        logLabel.textColor = [UIColor whiteColor];
        logLabel.font = [UIFont systemFontOfSize:14.0 weight:UIFontWeightMedium];
        logLabel.tag = 204;
        [sv addSubview:logLabel];
        UISwitch *logSw = [[UISwitch alloc] initWithFrame:CGRectZero];
        logSw.tag = 105;
        logSw.onTintColor = [UIColor systemGreenColor];
        [logSw addTarget:target action:@selector(settingChanged:) forControlEvents:UIControlEventValueChanged];
        [sv addSubview:logSw];
        gVFLogSwitch = logSw;

        UIButton *copyLogBtn = [UIButton buttonWithType:UIButtonTypeCustom];
        [copyLogBtn setTitle:@"复制日志" forState:UIControlStateNormal];
        [copyLogBtn setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
        copyLogBtn.titleLabel.font = [UIFont systemFontOfSize:12.0 weight:UIFontWeightSemibold];
        copyLogBtn.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.14];
        copyLogBtn.layer.cornerRadius = 8.0;
        copyLogBtn.tag = 106;
        [copyLogBtn addTarget:target action:@selector(copyLogTapped) forControlEvents:UIControlEventTouchUpInside];
        [sv addSubview:copyLogBtn];

        UIButton *clearLogBtn = [UIButton buttonWithType:UIButtonTypeCustom];
        [clearLogBtn setTitle:@"清空日志" forState:UIControlStateNormal];
        [clearLogBtn setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
        clearLogBtn.titleLabel.font = [UIFont systemFontOfSize:12.0 weight:UIFontWeightSemibold];
        clearLogBtn.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.14];
        clearLogBtn.layer.cornerRadius = 8.0;
        clearLogBtn.tag = 107;
        [clearLogBtn addTarget:target action:@selector(clearLogTapped) forControlEvents:UIControlEventTouchUpInside];
        [sv addSubview:clearLogBtn];

        // 后台样式切换按钮（右上角齿轮面板内）
        UILabel *modeTitle = [[UILabel alloc] initWithFrame:CGRectZero];
        modeTitle.text = @"后台样式（点击立即切换）";
        modeTitle.textColor = [UIColor colorWithWhite:0.86 alpha:1.0];
        modeTitle.font = [UIFont systemFontOfSize:12.0 weight:UIFontWeightSemibold];
        modeTitle.textAlignment = NSTextAlignmentLeft;
        modeTitle.tag = 250;
        [sv addSubview:modeTitle];
        NSArray *modeTitles = @[@"双排 5.0", @"时间线", @"胶囊"];
        for (int i = 0; i < 3; i++) {
            UIButton *mb = [UIButton buttonWithType:UIButtonTypeCustom];
            [mb setTitle:modeTitles[i] forState:UIControlStateNormal];
            [mb setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
            mb.titleLabel.font = [UIFont systemFontOfSize:13.0 weight:UIFontWeightSemibold];
            mb.layer.cornerRadius = 8.0;
            mb.tag = 301 + i;
            mb.backgroundColor = (i == 2) ? [UIColor systemGreenColor] : [UIColor colorWithWhite:1.0 alpha:0.14];
            [mb addTarget:target action:@selector(modeTapped:) forControlEvents:UIControlEventTouchUpInside];
            [sv addSubview:mb];
        }

        UIButton *bgBtn = [UIButton buttonWithType:UIButtonTypeCustom];
        [bgBtn setTitle:@"换背景（从相册选择一张图）" forState:UIControlStateNormal];
        [bgBtn setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
        bgBtn.titleLabel.font = [UIFont systemFontOfSize:13.0 weight:UIFontWeightSemibold];
        bgBtn.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.14];
        bgBtn.layer.cornerRadius = 8.0;
        bgBtn.tag = 104;
        [bgBtn addTarget:target action:@selector(bgTapped:) forControlEvents:UIControlEventTouchUpInside];
        [sv addSubview:bgBtn];

        UILabel *hint = [[UILabel alloc] initWithFrame:CGRectZero];
        hint.text = @"改完立即生效 · 点齿轮关闭";
        hint.textColor = [UIColor colorWithWhite:0.7 alpha:1.0];
        hint.font = [UIFont systemFontOfSize:11.0];
        hint.numberOfLines = 2;
        hint.textAlignment = NSTextAlignmentCenter;
        [sv addSubview:hint];
        gVFHintLabel = hint;

        UIView *labelHost = host;
        for (UIView *sub in host.subviews) {
            if ([NSStringFromClass([sub class]) isEqualToString:@"SBAppSwitcherScrollView"]) {
                labelHost = sub;
                break;
            }
        }
        for (UIView *seg in gVFTimelineAxisSegments) [labelHost addSubview:seg];
        for (UIView *lv in gVFTimelineLabels) [labelHost addSubview:lv];
        for (UIView *v in @[label, gear, sv]) [host addSubview:v];
    }
    return host;
}


// ---- 时间轴真实时间标签 ----------------------------------------------------
static NSArray *VFRecentLayoutsArray(void) {
    id coord = VFCoordinator();
    if (!coord) return @[];
    SEL sel = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:sel]) return @[];
    id obj = ((id (*)(id, SEL))objc_msgSend)(coord, sel);
    return [obj isKindOfClass:[NSArray class]] ? (NSArray *)obj : @[];
}

static NSDate *VFNewestSnapshotDateAtPath(NSString *root) {
    if (!root.length) return nil;
    NSFileManager *fm = [NSFileManager defaultManager];
    BOOL isDir = NO;
    if (![fm fileExistsAtPath:root isDirectory:&isDir] || !isDir) return nil;
    NSDirectoryEnumerator *en = [fm enumeratorAtPath:root];
    if (!en) return nil;
    NSDate *latest = nil;
    NSUInteger seen = 0;
    NSString *rel = nil;
    while ((rel = [en nextObject]) && seen < 240) {
        NSString *full = [root stringByAppendingPathComponent:rel];
        NSDictionary *attrs = [fm attributesOfItemAtPath:full error:nil];
        if (!attrs) continue;
        if ([attrs[NSFileType] isEqual:NSFileTypeDirectory]) continue;
        seen++;
        NSDate *d = attrs[NSFileModificationDate];
        if (d && (!latest || [d compare:latest] == NSOrderedDescending)) latest = d;
    }
    return latest;
}

static NSDate *VFSnapshotDateForBundleID(NSString *bid) {
    if (!bid.length) return nil;
    if (!gVFSnapshotTimeCache) gVFSnapshotTimeCache = [NSMutableDictionary dictionary];
    id cached = gVFSnapshotTimeCache[bid];
    if (cached) return (cached == [NSNull null]) ? nil : (NSDate *)cached;

    NSMutableArray *roots = [NSMutableArray array];
    NSString *globalBase = @"/var/mobile/Library/SplashBoard/Snapshots";
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *direct = [globalBase stringByAppendingPathComponent:bid];
    if ([fm fileExistsAtPath:direct]) [roots addObject:direct];
    NSArray *entries = [fm contentsOfDirectoryAtPath:globalBase error:nil];
    for (NSString *e in entries) {
        if ([e containsString:bid]) [roots addObject:[globalBase stringByAppendingPathComponent:e]];
    }
    // 应用容器内的 SplashBoard 快照目录
    Class proxyCls = NSClassFromString(@"LSApplicationProxy");
    if (proxyCls) {
        SEL apSel = NSSelectorFromString(@"applicationProxyForIdentifier:");
        if ([proxyCls respondsToSelector:apSel]) {
            id proxy = ((id (*)(id, SEL, id))objc_msgSend)(proxyCls, apSel, bid);
            if (proxy) {
                for (NSString *key in @[@"dataContainerURL", @"dataContainerPath", @"containerURL"]) {
                    SEL ks = NSSelectorFromString(key);
                    if (![proxy respondsToSelector:ks]) continue;
                    id v = ((id (*)(id, SEL))objc_msgSend)(proxy, ks);
                    NSString *base = nil;
                    if ([v isKindOfClass:[NSURL class]]) base = [(NSURL *)v path];
                    else if ([v isKindOfClass:[NSString class]]) base = (NSString *)v;
                    if (base.length) {
                        [roots addObject:[base stringByAppendingPathComponent:@"Library/SplashBoard/Snapshots"]];
                        [roots addObject:[base stringByAppendingPathComponent:@"Library/Caches/Snapshots"]];
                    }
                }
            }
        }
    }
    NSDate *latest = nil;
    for (NSString *r in roots) {
        NSDate *d = VFNewestSnapshotDateAtPath(r);
        if (d && (!latest || [d compare:latest] == NSOrderedDescending)) latest = d;
    }
    gVFSnapshotTimeCache[bid] = latest ?: [NSNull null];
    return latest;
}

static NSString *VFRelativeTimeStringSince(NSDate *date) {
    if (!date) return nil;
    NSTimeInterval age = [[NSDate date] timeIntervalSinceDate:date];
    if (age < 0) age = 0;
    if (age < 60.0) return @"刚刚";
    if (age < 3600.0) {
        NSInteger m = (NSInteger)(age / 60.0);
        if (m < 1) m = 1;
        return [NSString stringWithFormat:@"%ld分钟前", (long)m];
    }
    if (age < 86400.0) {
        NSInteger h = (NSInteger)(age / 3600.0);
        if (h < 1) h = 1;
        return [NSString stringWithFormat:@"%ld小时前", (long)h];
    }
    return @"更早";
}

static NSString *VFFallbackTimeString(NSUInteger index) {
    static NSArray *tiers = nil;
    if (!tiers) tiers = @[@"刚刚", @"1分钟前", @"5分钟前", @"10分钟前", @"1小时前", @"更早"];
    return tiers[MIN(index, tiers.count - 1)];
}

static NSString *VFVerticalTimeString(NSString *s) {
    if (!s.length) return @"";
    NSUInteger i = 0;
    while (i < s.length) {
        unichar c = [s characterAtIndex:i];
        if (c >= '0' && c <= '9') i++; else break;
    }
    NSMutableArray *parts = [NSMutableArray array];
    if (i > 0) [parts addObject:[s substringToIndex:i]];
    while (i < s.length) {
        [parts addObject:[s substringWithRange:NSMakeRange(i, 1)]];
        i++;
    }
    return [parts componentsJoinedByString:@"\n"];
}

// 时间标签与分段竖线都挂在 SBAppSwitcherScrollView 内容层：
// 标签贴在各自卡片行中心随卡片滚动；竖线在文字上下留空，文字背后不画线。
static void VFLayoutTimelineLabels(UIView *root) {
    if (!root || !root.window || !gVFTimelineLabels.count) return;
    CGFloat W = root.bounds.size.width;
    if (W < 1.0) return;

    // 离开/退场时即使还有迟到的 layout 回调，也不能把标签重新显示出来。
    if (!gVFHUDRevealed || gVFExiting || gClearing || gVFClearDismissed) {
        for (UIView *lv in gVFTimelineLabels) lv.hidden = YES;
        for (UIView *seg in gVFTimelineAxisSegments) seg.hidden = YES;
        return;
    }

    NSArray *layouts = VFRecentLayoutsArray();
    NSUInteger count = layouts.count ? layouts.count : gVFCachedCount;
    if (count == 0) {
        for (UIView *lv in gVFTimelineLabels) lv.hidden = YES;
        for (UIView *seg in gVFTimelineAxisSegments) seg.hidden = YES;
        return;
    }
    VFLayout L = VFLayoutMake(count, root.bounds, 26.0, gVFNativeScale);
    NSUInteger n = MIN(count, gVFTimelineLabels.count);
    NSMutableArray *dates = [NSMutableArray arrayWithCapacity:n];
    for (NSUInteger i = 0; i < n; i++) {
        id layout = (i < layouts.count) ? layouts[i] : nil;
        NSString *bid = VFLayoutBundleID(layout);
        NSDate *snap = VFSnapshotDateForBundleID(bid);
        NSDate *used = bid.length ? gVFAppLastUsed[bid] : nil;
        NSDate *d = used;
        if ([used isKindOfClass:[NSDate class]] && [snap isKindOfClass:[NSDate class]]) {
            d = ([(NSDate *)used compare:snap] == NSOrderedAscending) ? snap : used;
        } else if (!d && [snap isKindOfClass:[NSDate class]]) {
            d = snap;
        }
        [dates addObject:(d ?: [NSNull null])];
    }
    // 最近任务顺序一定是从新到旧；某个 App 快照文件没刷新导致时间偏旧时，用后一张的较新时间往上托，
    // 避免第一张明明最新却显示成"更早"。
    for (NSInteger i = (NSInteger)n - 2; i >= 0; i--) {
        id a = dates[(NSUInteger)i], b = dates[(NSUInteger)i + 1];
        if ([a isKindOfClass:[NSDate class]] && [b isKindOfClass:[NSDate class]]) {
            if ([(NSDate *)a compare:(NSDate *)b] == NSOrderedAscending) dates[(NSUInteger)i] = b;
        }
    }
    NSMutableArray *rels = [NSMutableArray arrayWithCapacity:n];
    for (NSUInteger i = 0; i < n; i++) {
        id d = dates[i];
        NSString *rel = [d isKindOfClass:[NSDate class]]
            ? VFRelativeTimeStringSince((NSDate *)d)
            : VFFallbackTimeString(i);
        [rels addObject:rel ?: @""];
    }

    CGFloat tops[20] = {0}, bottoms[20] = {0};
    NSUInteger shown = 0;
    NSString *lastRel = nil;
    for (NSUInteger i = 0; i < gVFTimelineLabels.count; i++) {
        UILabel *lab = (UILabel *)gVFTimelineLabels[i];
        if (i >= n) { lab.hidden = YES; continue; }
        NSString *rel = rels[i];
        // 连续多张卡片属于同一时间层（比如 3 张都是 1 分钟前）只保留第一张的标签，
        // 竖线在这一段连续画过去，不重复占位。
        if (lastRel && [rel isEqualToString:lastRel]) { lab.hidden = YES; continue; }
        lastRel = rel;
        NSString *vert = VFVerticalTimeString(rel);
        if (![lab.text isEqualToString:vert]) lab.text = vert;
        NSInteger lines = (NSInteger)[vert componentsSeparatedByString:@"\n"].count;
        CGFloat labW = 24.0;
        CGFloat labH = 8.0 + (CGFloat)lines * 11.0;
        if (labH < 28.0) labH = 28.0;
        CGRect cell = VFCellFrame(L, i, 0.0);
        CGFloat cy = CGRectGetMidY(cell);
        CGRect r = CGRectMake((W - labW) * 0.5, cy - labH * 0.5, labW, labH);
        if (!CGRectEqualToRect(lab.frame, r)) lab.frame = r;
        lab.hidden = NO;
        if (shown < 20) {
            tops[shown] = CGRectGetMinY(r);
            bottoms[shown] = CGRectGetMaxY(r);
            shown++;
        }
    }

    for (UIView *seg in gVFTimelineAxisSegments) seg.hidden = YES;
    if (shown == 0 || !gVFTimelineAxisSegments.count) return;
    CGFloat lineTop = L.topInset + 4.0;
    CGFloat lineBottom = L.contentH - L.bottomInset - 10.0;
    if (lineBottom < lineTop + 40.0) lineBottom = lineTop + 40.0;
    CGFloat lineW = 2.0;
    CGFloat lineX = (W - lineW) * 0.5;
    CGFloat gap = 6.0;
    NSUInteger segIdx = 0;
    CGFloat cursor = lineTop;
    for (NSUInteger i = 0; i < shown; i++) {
        CGFloat segEnd = tops[i] - gap;
        if (segEnd > cursor + 4.0 && segIdx < gVFTimelineAxisSegments.count) {
            UIView *seg = gVFTimelineAxisSegments[segIdx++];
            CGRect sr = CGRectMake(lineX, cursor, lineW, segEnd - cursor);
            if (!CGRectEqualToRect(seg.frame, sr)) seg.frame = sr;
            seg.hidden = NO;
        }
        if (bottoms[i] + gap > cursor) cursor = bottoms[i] + gap;
    }
    if (segIdx < gVFTimelineAxisSegments.count && lineBottom > cursor + 4.0) {
        UIView *seg = gVFTimelineAxisSegments[segIdx++];
        CGRect sr = CGRectMake(lineX, cursor, lineW, lineBottom - cursor);
        if (!CGRectEqualToRect(seg.frame, sr)) seg.frame = sr;
        seg.hidden = NO;
    }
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
        CGFloat labelW = 170.0, labelH = 26.0;
        VF_SET_ROOT_FRAME(gVFMemoryLabel, CGRectMake(W - 12.0 - 32.0 - 6.0 - labelW, topY + 3.0, labelW, labelH));
    }
    if (gVFMode == VF_MODE_TIMELINE) VFLayoutTimelineLabels(host);
    else {
        for (UIView *lv in gVFTimelineLabels) lv.hidden = YES;
        for (UIView *seg in gVFTimelineAxisSegments) seg.hidden = YES;
    }
    if (gVFClearButton) {
        CGFloat d = 40.0;
        VF_SET_ROOT_FRAME(gVFClearButton, CGRectMake((W - d) * 0.5, H - d - 16.0, d, d));
    }
    if (gVFSettingsView) {
        BOOL cap = (gVFMode == VF_MODE_CAPSULE);
        CGFloat swW = MIN(320.0, W - 24.0);
        CGFloat swH = cap ? 310.0 : 356.0;
        VF_SET_ROOT_FRAME(gVFSettingsView, CGRectMake((W - swW) * 0.5, topY + 34.0, swW, swH));
        UILabel *memLabel = (UILabel *)[gVFSettingsView viewWithTag:201];
        if ([memLabel isKindOfClass:[UILabel class]]) {
            memLabel.text = cap ? @"显示胶囊内存文字" : @"显示右上角内存文字";
        }
        for (int i = 0; i < 2; i++) {
            UIView *l = [gVFSettingsView viewWithTag:201 + i];
            UIView *sw = [gVFSettingsView viewWithTag:101 + i];
            CGFloat rowY = 12.0 + (CGFloat)i * 42.0;
            BOOL hideRow = (cap && i == 1);
            l.hidden = hideRow;
            sw.hidden = hideRow;
            l.frame = CGRectMake(16.0, rowY, swW - 16.0 - 60.0 - 12.0, 31.0);
            sw.frame = CGRectMake(swW - 16.0 - 51.0, rowY, 51.0, 31.0);
        }
        CGFloat bgRowY = cap ? 54.0 : 100.0;
        UIView *bgl = [gVFSettingsView viewWithTag:203];
        UIView *bgsw = [gVFSettingsView viewWithTag:103];
        if (bgl) {
            bgl.hidden = NO;
            bgl.frame = CGRectMake(16.0, bgRowY, swW - 16.0 - 60.0 - 12.0, 31.0);
        }
        if (bgsw) {
            bgsw.hidden = NO;
            bgsw.frame = CGRectMake(swW - 16.0 - 51.0, bgRowY, 51.0, 31.0);
        }
        CGFloat logRowY = cap ? 96.0 : 142.0;
        UIView *logLabel = [gVFSettingsView viewWithTag:204];
        if (logLabel) logLabel.frame = CGRectMake(16.0, logRowY, swW - 16.0 - 60.0 - 12.0, 31.0);
        if (gVFLogSwitch) gVFLogSwitch.frame = CGRectMake(swW - 16.0 - 51.0, logRowY, 51.0, 31.0);
        CGFloat logBtnW = (swW - 32.0 - 8.0) / 2.0;
        UIView *copyLogBtn = [gVFSettingsView viewWithTag:106];
        UIView *clearLogBtn = [gVFSettingsView viewWithTag:107];
        if (copyLogBtn) copyLogBtn.frame = CGRectMake(16.0, logRowY + 38.0, logBtnW, 30.0);
        if (clearLogBtn) clearLogBtn.frame = CGRectMake(16.0 + logBtnW + 8.0, logRowY + 38.0, logBtnW, 30.0);

        UIView *mt = [gVFSettingsView viewWithTag:250];
        CGFloat mtY = cap ? 174.0 : 224.0;
        if (mt) mt.frame = CGRectMake(16.0, mtY, swW - 32.0, 18.0);
        CGFloat btnGap = 8.0;
        CGFloat btnW = (swW - 32.0 - btnGap * 2.0) / 3.0;
        CGFloat btnY = mtY + 24.0;
        for (int i = 0; i < 3; i++) {
            UIView *mb = [gVFSettingsView viewWithTag:301 + i];
            if (!mb) continue;
            mb.frame = CGRectMake(16.0 + (CGFloat)i * (btnW + btnGap), btnY, btnW, 34.0);
        }
        UIView *bgb = [gVFSettingsView viewWithTag:104];
        CGFloat bgbY = btnY + 42.0;
        if (bgb) bgb.frame = CGRectMake(16.0, bgbY, swW - 32.0, 34.0);
        if (gVFHintLabel) gVFHintLabel.frame = CGRectMake(8.0, bgbY + 44.0, swW - 16.0, 24.0);
        VFRefreshModeButtons();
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
    if (gVFMemorySwitch) gVFMemorySwitch.on = (gVFMode == VF_MODE_CAPSULE) ? gShowCapsuleMemory : gShowMemory;
    if (gVFClearSwitch) gVFClearSwitch.on = gShowClear;
    if (gVFCustomBgSwitch) gVFCustomBgSwitch.on = gShowCustomBg;
    if (gVFLogSwitch) gVFLogSwitch.on = gEnableLog;
    VFClearSyncVisibility(gVFHostView, @"gear");
    VFLayoutHUD(gVFHostView);
    VFDiagLog(@"settings-open mode=%ld shown=%d", (long)gVFMode, gVFSettingsShown ? 1 : 0);
    VFDiagScheduleDump(@"settings-open", 0.05, YES);
}

static void VFHUDSettingChanged(NSInteger tag, BOOL isOn) {
    if (tag == 101) {
        if (gVFMode == VF_MODE_CAPSULE) gShowCapsuleMemory = isOn;
        else gShowMemory = isOn;
    }
    else if (tag == 102) gShowClear = isOn;
    else if (tag == 103) gShowCustomBg = isOn;
    else if (tag == 105) gEnableLog = isOn;
    VFSavePrefs();
    VFClearSyncVisibility(gVFHostView, @"setting");
    VFLayoutHUD(gVFHostView);
}

static void VFRefreshModeButtons(void) {
    if (!gVFSettingsView) return;
    for (int i = 0; i < 3; i++) {
        UIButton *mb = (UIButton *)[gVFSettingsView viewWithTag:301 + i];
        if (![mb isKindOfClass:[UIButton class]]) continue;
        BOOL active = (gVFMode == i);
        mb.backgroundColor = active ? [UIColor systemGreenColor] : [UIColor colorWithWhite:1.0 alpha:0.14];
    }
}

static void VFSwitchMode(NSInteger mode) {
    if (mode < VF_MODE_GRID || mode > VF_MODE_CAPSULE) return;
    if (mode == gVFMode) return;
    gVFMode = mode;
    if (gVFMode == VF_MODE_GRID) gVFNativeScale = 0.3813;
    else if (gVFMode == VF_MODE_TIMELINE) gVFNativeScale = 0.420;
    else gVFNativeScale = 0.42;
    gVFSelectedIndex = 0;
    gVFBlankExitStamp = 0.0;
    VFCapsuleResetCaches(YES);
    if (gVFSnapshotTimeCache) [gVFSnapshotTimeCache removeAllObjects];
    VFHideHUD();
    VFSavePrefs();
    UIView *host = gVFHostView;
    if (!host) return;
    gVFClearDismissed = NO;
    [host setNeedsLayout];
    [host layoutIfNeeded];
    NSArray *scrolls = VFFindOuterScrolls(host);
    for (UIScrollView *sv in scrolls) {
        [sv setNeedsLayout];
        [sv layoutIfNeeded];
    }
    for (UIScrollView *sv in scrolls) {
        CGPoint co = sv.contentOffset;
        sv.contentOffset = CGPointMake(co.x, co.y + 0.01);
        sv.contentOffset = co;
    }
    // Rebuild capsule chrome immediately when capsule is chosen; for grid/timeline
    // the normal sync pass recreates the HUD/timeline labels.
    if (gVFMode == VF_MODE_CAPSULE) {
        VFCapsuleRequestRelayout(host);
    }
    VFClearSyncVisibility(host, @"mode");
}

static void VFHideHUD(void) {
    gVFHUDRevealed = NO;
    [gVFSnapshotTimeCache removeAllObjects];
    if (gVFTimelineAxis) gVFTimelineAxis.hidden = YES;
    for (UIView *seg in gVFTimelineAxisSegments) seg.hidden = YES;
    for (UIView *lv in gVFTimelineLabels) lv.hidden = YES;
    if (gVFClearButton) { gVFClearButton.hidden = YES; gVFClearButton.enabled = NO; }
    if (gVFMemoryLabel) gVFMemoryLabel.hidden = YES;
    if (gVFGearButton) gVFGearButton.hidden = YES;
    if (gVFSettingsView) gVFSettingsView.hidden = YES;
    if (gVFToastLabel) { gVFToastLabel.hidden = YES; gVFToastLabel.alpha = 0.0; gVFToastLabel.userInteractionEnabled = NO; }
    gVFSettingsShown = NO;
    VFCapsuleHide();
}

// explicit "we are leaving the switcher" hide (cheap, no polling).
static void VFClearHideForLeave(void) {
    VFDiagDumpHUDState(@"leave-before");
    gVFClearDismissed = YES;
    gVFClearPresented = NO;
    VFHideHUD();
    VFDiagDumpHUDState(@"leave-after");
    for (NSNumber *delay in @[@0.25, @0.60, @1.00]) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay.doubleValue * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            VFDiagDumpHUDState([NSString stringWithFormat:@"leave-late-%.2f", delay.doubleValue]);
        });
    }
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

// 只有真实卡片容器已经进入窗口并可见时才放行 HUD/时间轴；避免"手势呼出但卡片未出现，线先出现"。
static BOOL VFCardsVisibleForHUD(UIView *host) {
    if (!host || !host.window) return NO;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count && visited++ < 1600) {
        UIView *v = stack.lastObject;
        [stack removeLastObject];
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn) && v.window && !v.hidden && v.alpha > 0.12) {
            CGRect r = [v convertRect:v.bounds toView:host];
            CGRect vis = CGRectIntersection(r, host.bounds);
            if (vis.size.width > host.bounds.size.width * 0.18 &&
                vis.size.height > host.bounds.size.height * 0.18) return YES;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return NO;
}

// Returns YES when p (in root coordinates) falls on any visible VFlow HUD control.
static BOOL VFPointInHUD(UIView *root, CGPoint p) {
    if (!root) return NO;
    for (UIView *v in @[gVFGearButton ?: [NSNull null], gVFMemoryLabel ?: [NSNull null],
                        gVFSettingsView ?: [NSNull null],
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

static NSInteger VFIndexForMostRecentLayout(void) {
    NSArray *recent = VFRecentLayoutsArray();
    if (recent.count == 0) return 0;
    NSInteger best = 0;
    NSDate *bestDate = nil;
    for (NSUInteger i = 0; i < recent.count; i++) {
        NSString *bid = VFLayoutBundleID(recent[i]);
        NSDate *used = bid.length ? gVFAppLastUsed[bid] : nil;
        if (![used isKindOfClass:[NSDate class]]) continue;
        if (!bestDate || [used compare:bestDate] == NSOrderedDescending) {
            best = (NSInteger)i;
            bestDate = used;
        }
    }
    return best;
}

static void VFClearSyncVisibility(UIView *root, NSString *why) {
    UIView *hv = root ?: gVFHostView;
    if (!hv) return;
    BOOL onScreen = VFClearSwitcherOnScreen(hv);
    BOOL cardsReady = gVFHUDRevealed || VFCardsVisibleForHUD(hv);
    BOOL allowClearing = (gVFMode == VF_MODE_CAPSULE && gClearing && !gVFClearDismissed);
    BOOL baseWant = (gEnabled && gVFNativeGrid && gVFVerticalGrid && !gVFExiting &&
                     (allowClearing || !gClearing) &&
                     !gVFClearDismissed && gVFClearPresented && onScreen && cardsReady);
    if (!baseWant) {
        VFHideHUD();
        return;
    }

    // Keep capsule chrome visible during clear-all (cards disappear sequentially).
    if (gVFMode == VF_MODE_CAPSULE && gClearing) {
        VFCapsuleSyncVisibility(hv, why);
        VFCustomBackgroundSync(hv);
        return;
    }

    BOOL firstReveal = !gVFHUDRevealed;
    gVFClearDismissed = NO;
    gVFHUDRevealed = YES;
    if (firstReveal) {
        gVFSelectedIndex = VFIndexForMostRecentLayout();
        NSArray *recent = VFRecentLayoutsArray();
        if (recent.count && gVFSelectedIndex < (NSInteger)recent.count) {
            NSString *matchedBid = VFLayoutBundleID(recent[(NSUInteger)gVFSelectedIndex]);
            if (matchedBid.length) VFStampAppLastUsed(matchedBid, [NSDate date]);
        }
    }

    if (gVFMode == VF_MODE_CAPSULE) {
        // Capsule draws its own background / icon bar / ✕ / memory row. Reuse only the
        // shared gear button + settings panel (top-right) for mode switching.
        VFCapsuleSyncVisibility(hv, why);
        VFCustomBackgroundSync(hv);
        UIView *anchor = VFClearAnchorView(hv);
        if (anchor) {
            VFEnsureHUDViews(hv);
            if (gVFMemoryLabel) gVFMemoryLabel.hidden = YES;
            if (gVFClearButton) { gVFClearButton.hidden = YES; gVFClearButton.enabled = NO; }
            if (gVFGearButton) {
                gVFGearButton.hidden = NO;
                [anchor bringSubviewToFront:gVFGearButton];
            }
            if (gVFSettingsView) {
                gVFSettingsView.hidden = !gVFSettingsShown;
                [anchor bringSubviewToFront:gVFSettingsView];
            }
            VFLayoutHUD(hv);
            if (gVFGearButton && !gVFGearButton.hidden) [anchor bringSubviewToFront:gVFGearButton];
            if (gVFSettingsView && !gVFSettingsView.hidden) [anchor bringSubviewToFront:gVFSettingsView];
        }
        return;
    }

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
    if (gVFMode == VF_MODE_TIMELINE) {
        if (gVFTimelineAxis) gVFTimelineAxis.hidden = NO;
        for (UIView *seg in gVFTimelineAxisSegments) seg.hidden = NO;
        for (UIView *lv in gVFTimelineLabels) lv.hidden = NO;
    } else {
        if (gVFTimelineAxis) gVFTimelineAxis.hidden = YES;
        for (UIView *seg in gVFTimelineAxisSegments) seg.hidden = YES;
        for (UIView *lv in gVFTimelineLabels) lv.hidden = YES;
    }
    if (gVFSettingsView) gVFSettingsView.hidden = !gVFSettingsShown;
    VFLayoutHUD(hv);
    VFCustomBackgroundSync(hv);
}