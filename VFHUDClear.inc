// VFlow 6.3.45: 清空后台任务状态机（从 VFHUD.inc 拆出，降低单文件行数）
// 依赖：VFCommon/VFPan 的前置声明与全局状态；仅由 VFHUD.inc 包含。

static NSMutableArray *gVFClearPendingItems = nil;
static NSInteger gVFClearPendingIndex = 0;
static __weak id gVFClearPendingCoord = nil;
static NSMutableArray *gVFClearPendingBundleIDs = nil;
static NSInteger gVFClearPendingBundleIndex = 0;
static __weak id gVFClearPendingKiller = nil;
static SEL gVFClearBulkSelector = NULL;
static int gVFClearTaskGen = 0;
static int gVFToastGen = 0;
static void VFClearKillNext(void);
static void VFClearBulkNext(void);

static void VFClearResetPending(void) {
    gVFClearPendingItems = nil;
    gVFClearPendingIndex = 0;
    gVFClearPendingBundleIDs = nil;
    gVFClearPendingBundleIndex = 0;
    gVFClearPendingKiller = nil;
    gVFClearPendingCoord = nil;
    gVFClearBulkSelector = NULL;
}
static BOOL VFClearSwitcherOnScreen(UIView *root);

static void VFHUDSettingsTapped(void);
static void VFHUDSettingChanged(NSInteger tag, BOOL isOn);
static void VFRefreshModeButtons(void);
static void VFRefreshDockButtons(void);
static void VFPresentBackgroundPicker(void);
static void VFCopyDiagLog(void);
static void VFClearDiagLog(void);
static void VFShowToast(NSString *text);

@interface VFClearTarget : NSObject
- (void)clearTapped;
- (void)gearTapped;
- (void)settingChanged:(UISwitch *)sw;
- (void)modeTapped:(UIButton *)btn;
- (void)dockTapped:(UIButton *)btn;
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
- (void)dockTapped:(UIButton *)btn {
    NSInteger dock = btn.tag - 320;
    if (dock < 0 || dock > 2) return;
    gVFCapsuleDock = dock;
    gVFCapsuleSideRight = (dock != 2);
    VFSavePrefs();
    VFRefreshDockButtons();
    VFCapsuleDockChanged(gVFHostView);
    VFLayoutHUD(gVFHostView);
    VFDiagLogf(@"CAP-DOCK tapped dock=%ld", (long)dock);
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
// 6.3.45: 选图后在后台缩图 + JPEG 压缩 + 写盘，避免大图阻塞 SpringBoard 主线程触发 watchdog。
static UIImage *VFBackgroundResizedImage(UIImage *img, CGFloat maxSide) {
    if (!img || img.size.width < 1.0 || img.size.height < 1.0) return nil;
    CGSize sz = img.size;
    CGFloat side = MAX(sz.width, sz.height);
    if (side <= maxSide) return img;
    CGFloat scale = maxSide / side;
    CGSize out = CGSizeMake(MAX(1.0, floor(sz.width * scale)), MAX(1.0, floor(sz.height * scale)));
    UIGraphicsBeginImageContextWithOptions(out, NO, 1.0);
    [img drawInRect:CGRectMake(0.0, 0.0, out.width, out.height)];
    UIImage *res = UIGraphicsGetImageFromCurrentImageContext();
    UIGraphicsEndImageContext();
    return res ?: img;
}
- (void)imagePickerController:(UIImagePickerController *)picker
 didFinishPickingMediaWithInfo:(NSDictionary<UIImagePickerControllerInfoKey,id> *)info {
    id picked = info[UIImagePickerControllerOriginalImage];
    [picker dismissViewControllerAnimated:YES completion:nil];
    if (![picked isKindOfClass:[UIImage class]]) return;
    UIImage *img = (UIImage *)picked;
    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        @autoreleasepool {
            UIImage *resized = VFBackgroundResizedImage(img, 2560.0);
            NSData *d = resized ? UIImageJPEGRepresentation(resized, 0.88) : nil;
            BOOL ok = d && [d writeToFile:@"/var/mobile/Library/Preferences/com.vflow.capsule.bg.jpg"
                                   atomically:YES];
            dispatch_async(dispatch_get_main_queue(), ^{
                if (ok) {
                    gShowCustomBg = YES;
                    VFSavePrefs();
                    VFCapsuleInvalidateBgCache();
                    VFThemeInvalidateBgRev();
                } else {
                    VFShowToast(@"背景保存失败");
                }
                if (gVFHostView) {
                    VFClearSyncVisibility(gVFHostView, ok ? @"bg-picked" : @"bg-failed");
                    VFLayoutHUD(gVFHostView);
                }
            });
        }
    });
}
- (void)imagePickerControllerDidCancel:(UIImagePickerController *)picker {
    [picker dismissViewControllerAnimated:YES completion:nil];
}
@end
static void VFPresentBackgroundPicker(void) {
    [[VFBackgroundPicker shared] present];
}

static NSArray<NSString *> *VFDiagLogPaths(void) {
    NSString *path = VFDiagActiveLogPath();
    return path.length ? @[path] : @[];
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
    VFDiagCloseFileHandles();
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
    int gen = ++gVFToastGen;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.2 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (gen == gVFToastGen && toast == gVFToastLabel) toast.alpha = 0.0;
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
    gVFClearTaskGen++;
    VFClearResetPending();
    if (gVFMode == VF_MODE_CAPSULE) {
        // Keep capsule chrome visible while the bulk deleter removes cards one by one;
        // the switcher's dismiss hook hides it cleanly when leaving.
    } else {
        VFVisDispatch(VFEvtClearHide, 0, @"clear-hide");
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

static void VFClearFinishDismiss(id coord) {
    if (!coord) return;
    SEL ds = NSSelectorFromString(@"dismissMainSwitcherNoninteractivelyAnimated:");
    if ([coord respondsToSelector:ds]) {
        @try { ((void (*)(id, SEL, BOOL))objc_msgSend)(coord, ds, YES); } @catch (__unused NSException *e) {}
    }
    int gen = gVFClearTaskGen;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.6 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (gen == gVFClearTaskGen) gClearing = NO;
    });
}

static void VFClearBulkNext(void) {
    int gen = gVFClearTaskGen;
    id coord = gVFClearPendingCoord;
    if (!coord) { gClearing = NO; VFClearResetPending(); return; }
    id killer = gVFClearPendingKiller;
    if (!killer || !gVFClearBulkSelector ||
        !gVFClearPendingBundleIDs || gVFClearPendingBundleIndex >= (NSInteger)gVFClearPendingBundleIDs.count) {
        VFClearResetPending();
        VFClearFinishDismiss(coord);
        return;
    }
    SEL bulkSel = gVFClearBulkSelector;
    id bid = gVFClearPendingBundleIDs[(NSUInteger)gVFClearPendingBundleIndex];
    gVFClearPendingBundleIndex += 1;
    if (VFClearTryStageCardDelete(bid, killer, bulkSel, ^{
        if (gen == gVFClearTaskGen) VFClearBulkNext();
    })) return;
    @try { ((void (*)(id, SEL, id))objc_msgSend)(killer, bulkSel, bid); } @catch (__unused NSException *e) {}
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.05 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (gen == gVFClearTaskGen) VFClearBulkNext();
    });
}

static void VFClearKillNext(void) {
    int gen = gVFClearTaskGen;
    id coord = gVFClearPendingCoord;
    if (!coord) { gClearing = NO; VFClearResetPending(); return; }
    if (!gVFClearPendingItems || gVFClearPendingIndex >= (NSInteger)gVFClearPendingItems.count) {
        VFClearResetPending();
        VFClearFinishDismiss(coord);
        return;
    }
    id item = gVFClearPendingItems[(NSUInteger)gVFClearPendingIndex];
    gVFClearPendingIndex += 1;
    SEL delSel = NSSelectorFromString(@"deleteAppLayoutForDisplayItem:");
    if ([coord respondsToSelector:delSel]) {
        @try { ((void (*)(id, SEL, id))objc_msgSend)(coord, delSel, item); } @catch (__unused NSException *e) {}
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.05 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (gen == gVFClearTaskGen) VFClearKillNext();
    });
}
