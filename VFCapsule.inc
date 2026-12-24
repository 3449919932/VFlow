// VFlow 5.0-capsule module: VFCapsule.inc
// 职责：胶囊外观层：自定义背景、底部无外框图标栏、左右双卡选择与栏位同步。
// 原生双列后台 5.0 继续负责卡片快照、打开 App 与删除，本层只做胶囊 UI 与索引控制。

#define VF_CAPSULE_BG_JPG @"/var/mobile/Library/Preferences/com.vflow.capsule.bg.jpg"
#define VF_CAPSULE_BG_PNG @"/var/mobile/Library/Preferences/com.vflow.capsule.bg.png"
#define VF_CAPSULE_BG_JPG2 @"/var/mobile/Documents/VFlowCapsule/bg.jpg"
#define VF_CAPSULE_BG_PNG2 @"/var/mobile/Documents/VFlowCapsule/bg.png"

static CAGradientLayer *gVFCapsuleGradientLayer = nil;
static NSArray *gVFCapsuleLastBIDs = nil;
static UIPanGestureRecognizer *gVFCapsuleHostPan = nil;
static BOOL gVFCapsuleBarDragging = NO;
static NSArray *VFRecentLayoutsSafe(void);
static NSInteger VFCapsuleNearestIndex(UIScrollView *sc);
static void VFCapsuleHighlightOnly(NSInteger selIdx);
static void VFCapsuleCenterOnIndex(NSInteger selIdx);
static void VFCapsuleUpdateHighlight(void);
static void VFCapsuleScheduleSnapshotRefresh(UIView *host);
static UIImageView *VFCapsuleIconView(NSString *bid, CGFloat size, NSString *name);
static NSMutableDictionary *gVFCapsuleSnapCache = nil;
static NSMutableDictionary *gVFCapsuleLastSnapSave = nil;
static BOOL gVFCapsuleSnapRefreshPending = NO;
static NSMutableSet *gVFCapsuleSnapChecked = nil;
static NSMutableSet *gVFCapsuleBlankBIDs = nil;
static BOOL gVFCapsuleChromeShown = NO;
static int gVFCapsuleRevealGen = 0;
static void VFCapsuleRevealChrome(UIView *host, int gen, double startTime);

static void VFCapsuleLog(NSString *fmt, ...) {
    if (!gVFEnableLog) return;
    va_list ap;
    va_start(ap, fmt);
    NSString *s = [[NSString alloc] initWithFormat:fmt arguments:ap];
    va_end(ap);
    NSString *line = [NSString stringWithFormat:@"%.3f %@\n", CFAbsoluteTimeGetCurrent(), s];
    NSData *d = [line dataUsingEncoding:NSUTF8StringEncoding];
    if (![[NSFileManager defaultManager] fileExistsAtPath:kVFCapsuleLogPath])
        [[NSFileManager defaultManager] createFileAtPath:kVFCapsuleLogPath contents:nil attributes:nil];
    NSFileHandle *fh = [NSFileHandle fileHandleForWritingAtPath:kVFCapsuleLogPath];
    if (fh) { @try { [fh seekToEndOfFile]; [fh writeData:d]; [fh closeFile]; } @catch (__unused NSException *e) {} }
}

static void VFCapsuleClearLog(void) {
    @try {
        NSData *empty = [NSData data];
        [[NSFileManager defaultManager] createFileAtPath:kVFCapsuleLogPath contents:empty attributes:nil];
    } @catch (__unused NSException *e) {}
}

static void VFCapsuleCopyLog(void) {
    @try {
        NSString *contents = [NSString stringWithContentsOfFile:kVFCapsuleLogPath encoding:NSUTF8StringEncoding error:nil];
        if (!contents) contents = @"";
        if (contents.length > 64000) contents = [contents substringFromIndex:contents.length - 64000];
        [UIPasteboard generalPasteboard].string = contents;
    } @catch (__unused NSException *e) {}
}

static NSString *VFCapsuleAppName(NSString *bid) {
    if (!bid.length) return @"应用";
    @try {
        Class cls = NSClassFromString(@"LSApplicationProxy");
        SEL sel = NSSelectorFromString(@"applicationProxyForIdentifier:");
        if (cls && [cls respondsToSelector:sel]) {
            id proxy = ((id (*)(id, SEL, id))objc_msgSend)(cls, sel, bid);
            if (proxy) {
                for (NSString *k in @[@"localizedShortName", @"localizedName", @"itemName"]) {
                    SEL ks = NSSelectorFromString(k);
                    if ([proxy respondsToSelector:ks]) {
                        id n = ((id (*)(id, SEL))objc_msgSend)(proxy, ks);
                        if ([n isKindOfClass:[NSString class]] && [n length]) return n;
                    }
                }
            }
        }
    } @catch (__unused NSException *e) {}
    NSString *last = [bid componentsSeparatedByString:@"."].lastObject;
    return last.length ? last : @"应用";
}

static UIImage *VFCapsuleAppIcon(NSString *bid) {
    if (!bid.length) return nil;
    @try {
        Class cls = [UIImage class];
        SEL sel = NSSelectorFromString(@"_applicationIconImageForBundleIdentifier:format:scale:");
        if ([cls respondsToSelector:sel]) {
            double sc = [UIScreen mainScreen].scale;
            if (sc < 1.0) sc = 2.0;
            id img = ((id (*)(id, SEL, id, int, double))objc_msgSend)(cls, sel, bid, 0, sc);
            if ([img isKindOfClass:[UIImage class]]) return img;
        }
    } @catch (__unused NSException *e) {}
    return nil;
}

static UIImage *VFCapsuleLoadBg(void) {
    for (NSString *p in @[VF_CAPSULE_BG_JPG, VF_CAPSULE_BG_PNG, VF_CAPSULE_BG_JPG2, VF_CAPSULE_BG_PNG2]) {
        if ([[NSFileManager defaultManager] fileExistsAtPath:p]) {
            UIImage *img = [UIImage imageWithContentsOfFile:p];
            if (img) return img;
        }
    }
    return nil;
}


#pragma mark - Persistent last-snapshot cache (old apps lose system snapshots -> reuse last good one)

static NSString *VFCapsuleSnapDir(void) {
    NSString *dir = @"/var/mobile/Library/Preferences/com.vflow.capsule.snaps";
    if (![[NSFileManager defaultManager] fileExistsAtPath:dir]) {
        [[NSFileManager defaultManager] createDirectoryAtPath:dir
                                  withIntermediateDirectories:YES attributes:nil error:nil];
    }
    return dir;
}

static NSString *VFCapsuleSanitizeBID(NSString *bid) {
    NSMutableString *out = [NSMutableString stringWithCapacity:bid.length];
    for (NSUInteger i = 0; i < bid.length; i++) {
        unichar c = [bid characterAtIndex:i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_') [out appendFormat:@"%C", c];
        else [out appendString:@"_"];
    }
    return out.length ? out : @"app";
}

static NSString *VFCapsuleSnapPath(NSString *bid) {
    return [VFCapsuleSnapDir() stringByAppendingPathComponent:
            [VFCapsuleSanitizeBID(bid) stringByAppendingString:@".jpg"]];
}

static UIImage *VFCapsuleCachedSnap(NSString *bid) {
    if (!bid.length) return nil;
    if (!gVFCapsuleSnapCache) gVFCapsuleSnapCache = [NSMutableDictionary dictionary];
    UIImage *img = gVFCapsuleSnapCache[bid];
    if (img) return img;
    img = [UIImage imageWithContentsOfFile:VFCapsuleSnapPath(bid)];
    if (img) gVFCapsuleSnapCache[bid] = img;
    return img;
}

static void VFCapsuleSaveSnap(NSString *bid, UIImage *img) {
    if (!bid.length || !img) return;
    if (!gVFCapsuleSnapCache) gVFCapsuleSnapCache = [NSMutableDictionary dictionary];
    if (!gVFCapsuleLastSnapSave) gVFCapsuleLastSnapSave = [NSMutableDictionary dictionary];
    double now = CFAbsoluteTimeGetCurrent();
    NSNumber *last = gVFCapsuleLastSnapSave[bid];
    if (last && (now - last.doubleValue) < 2.0) return;
    gVFCapsuleLastSnapSave[bid] = @(now);
    gVFCapsuleSnapCache[bid] = img;
    NSString *path = VFCapsuleSnapPath(bid);
    NSData *data = UIImageJPEGRepresentation(img, 0.86);
    if (!data) return;
    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_LOW, 0), ^{
        [data writeToFile:path atomically:YES];
    });
}

static UIImage *VFCapsuleCaptureView(UIView *v) {
    if (!v) return nil;
    CGSize sz = v.bounds.size;
    if (sz.width < 10.0 || sz.height < 10.0) return nil;
    UIImage *img = nil;
    @try {
        UIGraphicsImageRendererFormat *fmt = [UIGraphicsImageRendererFormat defaultFormat];
        fmt.scale = MIN(3.0, MAX(2.0, [UIScreen mainScreen].scale));
        fmt.opaque = NO;
        UIGraphicsImageRenderer *ren = [[UIGraphicsImageRenderer alloc] initWithSize:sz format:fmt];
        img = [ren imageWithActions:^(UIGraphicsImageRendererContext *ctx) {
            [v drawViewHierarchyInRect:CGRectMake(0.0, 0.0, sz.width, sz.height) afterScreenUpdates:NO];
        }];
    } @catch (__unused NSException *e) { img = nil; }
    return img;
}

static BOOL VFCapsuleImageIsBlank(UIImage *img) {
    if (!img || !img.CGImage) return YES;
    const int W = 24, H = 24;
    unsigned char px[24 * 24 * 4];
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(px, W, H, 8, W * 4, cs,
                                             kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) return YES;
    CGContextDrawImage(ctx, CGRectMake(0.0, 0.0, W, H), img.CGImage);
    CGContextRelease(ctx);
    double sum = 0.0, sum2 = 0.0;
    double minL = 1.0, maxL = 0.0;
    int n = W * H;
    for (int i = 0; i < n; i++) {
        double r = px[i * 4] / 255.0, g = px[i * 4 + 1] / 255.0, b = px[i * 4 + 2] / 255.0;
        double l = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        sum += l; sum2 += l * l;
        if (l < minL) minL = l;
        if (l > maxL) maxL = l;
    }
    double mean = sum / n;
    double var = sum2 / n - mean * mean;
    double std = var > 0.0 ? sqrt(var) : 0.0;
    if (std < 0.026) return YES;              // uniform white/black/placeholder
    if ((maxL - minL) < 0.08) return YES;     // basically flat colour
    return NO;
}

static id VFCapsuleCardLayout(UIView *card) {
    id layout = nil;
    @try { layout = [card valueForKey:@"appLayout"]; } @catch (__unused NSException *e) {}
    if (!layout) { @try { layout = [card valueForKey:@"_appLayout"]; } @catch (__unused NSException *e) {} }
    return layout;
}

static UIView *VFCapsuleCardForIndex(UIView *host, NSInteger idx, NSArray *layouts) {
    if (!host || idx < 0 || (NSUInteger)idx >= layouts.count) return nil;
    id target = layouts[(NSUInteger)idx];
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 2200) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn)) {
            id clayout = VFCapsuleCardLayout(v);
            if (clayout == target) return v;
            if (!clayout && VFCardIndexForView(v, host) == idx) return v;
            continue;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return nil;
}

static UIView *VFCapsuleFallbackContainer(UIView *card, NSString *bid, UIView *existing) {
    if (existing && existing.superview == card) return existing;
    UIView *box = [[UIView alloc] initWithFrame:card.bounds];
    box.userInteractionEnabled = NO;
    box.backgroundColor = [UIColor colorWithWhite:0.08 alpha:0.94];
    box.layer.cornerRadius = MAX(12.0, 16.0 / gVFNativeScale);
    box.layer.masksToBounds = YES;
    box.accessibilityIdentifier = bid;
    [card addSubview:box];
    return box;
}

static void VFCapsuleShowFallback(UIView *card, NSString *bid) {
    if (!card || !bid.length) return;
    UIView *ov = objc_getAssociatedObject(card, "VFlowFallbackSnap");
    if (ov && ov.superview != card) ov = nil;
    if (ov && ![ov.accessibilityIdentifier isEqualToString:bid]) {
        [ov removeFromSuperview];
        objc_setAssociatedObject(card, "VFlowFallbackSnap", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        ov = nil;
    }
    UIImage *fallback = VFCapsuleCachedSnap(bid);
    if (fallback) {
        if (ov && ![ov isKindOfClass:[UIImageView class]]) {
            [ov removeFromSuperview];
            objc_setAssociatedObject(card, "VFlowFallbackSnap", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            ov = nil;
        }
        UIImageView *iv = (UIImageView *)ov;
        if (!iv) {
            iv = [[UIImageView alloc] initWithFrame:card.bounds];
            iv.contentMode = UIViewContentModeScaleAspectFill;
            iv.clipsToBounds = YES;
            iv.layer.cornerRadius = MAX(12.0, 16.0 / gVFNativeScale);
            iv.layer.masksToBounds = YES;
            iv.backgroundColor = [UIColor clearColor];
            iv.userInteractionEnabled = NO;
            iv.accessibilityIdentifier = bid;
            [card addSubview:iv];
            objc_setAssociatedObject(card, "VFlowFallbackSnap", iv, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        iv.frame = card.bounds;
        iv.image = fallback;
        iv.hidden = NO;
        [card bringSubviewToFront:iv];
        return;
    }
    // No cached snapshot yet: icon placeholder instead of a blank white card.
    if (ov && [ov isKindOfClass:[UIImageView class]]) {
        [ov removeFromSuperview];
        objc_setAssociatedObject(card, "VFlowFallbackSnap", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        ov = nil;
    }
    UIView *box = VFCapsuleFallbackContainer(card, bid, ov);
    objc_setAssociatedObject(card, "VFlowFallbackSnap", box, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if (box.accessibilityIdentifier && ![box.accessibilityIdentifier isEqualToString:bid]) {
        box.accessibilityIdentifier = bid;
        for (UIView *sub in box.subviews) [sub removeFromSuperview];
    }
    // Rebuild placeholder lazily if it has no children or bid changed.
    NSString *wantTag = [@"ph:" stringByAppendingString:bid];
    if (!box.accessibilityLabel || ![box.accessibilityLabel isEqualToString:wantTag]) {
        box.accessibilityLabel = wantTag;
        for (UIView *sub in box.subviews) [sub removeFromSuperview];
        NSString *name = VFCapsuleAppName(bid);
        CGFloat bw = box.bounds.size.width, bh = box.bounds.size.height;
        CGFloat iconS = 60.0;
        UIImageView *iv = VFCapsuleIconView(bid, iconS, name);
        iv.frame = CGRectMake((bw - iconS) * 0.5, bh * 0.40 - iconS * 0.5, iconS, iconS);
        [box addSubview:iv];
        UILabel *nl = [[UILabel alloc] initWithFrame:CGRectMake(12.0, CGRectGetMaxY(iv.frame) + 12.0, bw - 24.0, 22.0)];
        nl.text = name;
        nl.textAlignment = NSTextAlignmentCenter;
        nl.textColor = [UIColor colorWithWhite:1.0 alpha:0.92];
        nl.font = [UIFont systemFontOfSize:15.0 weight:UIFontWeightSemibold];
        nl.adjustsFontSizeToFitWidth = YES;
        nl.minimumScaleFactor = 0.6;
        [box addSubview:nl];
    }
    box.hidden = NO;
    [card bringSubviewToFront:box];
}

static void VFCapsuleApplyKnownFallbacks(UIView *host) {
    if (!host || !gVFCapsuleVisible || !gVFCapsuleBlankBIDs || gVFCapsuleBlankBIDs.count == 0) return;
    NSArray *layouts = VFRecentLayoutsSafe();
    if (layouts.count == 0) return;
    NSRange vis = VFDisplayedRange(layouts.count);
    for (NSUInteger i = vis.location; i < vis.location + vis.length; i++) {
        if (i >= layouts.count) continue;
        NSString *bid = VFLayoutBundleID(layouts[i]);
        if (!bid.length || ![gVFCapsuleBlankBIDs containsObject:bid]) continue;
        UIView *card = VFCapsuleCardForIndex(host, (NSInteger)i, layouts);
        if (card) VFCapsuleShowFallback(card, bid);
    }
}

static void VFCapsuleRefreshSnapshots(UIView *host) {
    if (!host || !gVFCapsuleVisible || gVFCapsuleBarDragging) return;
    if (!gVFCapsuleSnapChecked) gVFCapsuleSnapChecked = [NSMutableSet set];
    if (!gVFCapsuleBlankBIDs) gVFCapsuleBlankBIDs = [NSMutableSet set];
    NSArray *layouts = VFRecentLayoutsSafe();
    if (layouts.count == 0) return;
    NSRange vis = VFDisplayedRange(layouts.count);
    for (NSUInteger i = vis.location; i < vis.location + vis.length; i++) {
        if (i >= layouts.count) continue;
        NSString *bid = VFLayoutBundleID(layouts[i]);
        if (!bid.length || [gVFCapsuleSnapChecked containsObject:bid]) continue;
        UIView *card = VFCapsuleCardForIndex(host, (NSInteger)i, layouts);
        if (!card) continue;
        UIView *ov = objc_getAssociatedObject(card, "VFlowFallbackSnap");
        BOOL hadOv = (ov && ov.superview == card && [ov.accessibilityIdentifier isEqualToString:bid]);
        if (ov && !hadOv) {
            [ov removeFromSuperview];
            objc_setAssociatedObject(card, "VFlowFallbackSnap", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            ov = nil;
        }
        if (hadOv) ov.hidden = YES;
        UIImage *shot = VFCapsuleCaptureView(card);
        BOOL blank = VFCapsuleImageIsBlank(shot);
        [gVFCapsuleSnapChecked addObject:bid];
        if (!blank) {
            [gVFCapsuleBlankBIDs removeObject:bid];
            if (hadOv) {
                [ov removeFromSuperview];
                objc_setAssociatedObject(card, "VFlowFallbackSnap", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            }
            VFCapsuleSaveSnap(bid, shot);
            VFCapsuleLog(@"snap %@ HIT -> saved", bid);
        } else {
            [gVFCapsuleBlankBIDs addObject:bid];
            VFCapsuleShowFallback(card, bid);
            VFCapsuleLog(@"snap %@ BLANK -> fallback", bid);
        }
    }
}

static void VFCapsuleSetChromeAlpha(CGFloat a) {
    if (gVFCapsuleBar) gVFCapsuleBar.alpha = a;
    if (gVFCapsuleHint) gVFCapsuleHint.alpha = a;
    if (gVFCapsuleArrow) gVFCapsuleArrow.alpha = a;
    if (gVFCapsuleClearButton) gVFCapsuleClearButton.alpha = a;
    if (gVFCapsuleMemoryLabel) gVFCapsuleMemoryLabel.alpha = a;
}

static BOOL VFCapsuleAnyCardVisible(UIView *host) {
    if (!host) return NO;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 1600) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn) && !v.hidden && v.alpha > 0.05) {
            CGRect r = [v convertRect:v.bounds toView:host];
            CGFloat cx = CGRectGetMidX(r), cy = CGRectGetMidY(r);
            if (r.size.width > 30.0 && r.size.height > 30.0 &&
                cx > 0.0 && cx < host.bounds.size.width &&
                cy > 0.0 && cy < host.bounds.size.height) return YES;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return NO;
}

static void VFCapsuleRevealChrome(UIView *host, int gen, double startTime) {
    if (!gVFCapsuleVisible || gen != gVFCapsuleRevealGen) return;
    double elapsed = CFAbsoluteTimeGetCurrent() - startTime;
    if (!VFCapsuleAnyCardVisible(host) && elapsed < 0.45) {
        __weak UIView *wh = host;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.04 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            VFCapsuleRevealChrome(wh, gen, startTime);
        });
        return;
    }
    gVFCapsuleChromeShown = YES;
    [UIView animateWithDuration:0.14 delay:0.0
                        options:(UIViewAnimationOptionCurveEaseOut | UIViewAnimationOptionBeginFromCurrentState)
                     animations:^{ VFCapsuleSetChromeAlpha(1.0); }
                     completion:^(BOOL finished) {
        if (gVFCapsuleVisible) VFCapsuleScheduleSnapshotRefresh(gVFHostView);
    }];
}

static void VFCapsuleScheduleSnapshotRefresh(UIView *host) {
    if (!host || gVFCapsuleSnapRefreshPending || gVFCapsuleBarDragging || !gVFCapsuleVisible || !gVFCapsuleChromeShown) return;
    gVFCapsuleSnapRefreshPending = YES;
    __weak UIView *wh = host;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.35 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        gVFCapsuleSnapRefreshPending = NO;
        UIView *h = wh;
        if (!h || !gVFCapsuleVisible || gVFCapsuleBarDragging) return;
        VFCapsuleRefreshSnapshots(h);
    });
}

@interface VFCapsuleTarget : NSObject <UIScrollViewDelegate>
- (void)iconTapped:(UIButton *)b;
- (void)clearTapped:(UIButton *)b;
- (void)finishBarScroll:(UIScrollView *)sv;
@end

@implementation VFCapsuleTarget
- (void)iconTapped:(UIButton *)b {
    NSString *bid = b.accessibilityIdentifier;
    NSInteger idx = (NSInteger)b.tag;
    VFCapsuleLog(@"icon tap idx=%ld bid=%@", (long)idx, bid ?: @"?");
    if (idx >= 0 && idx < (NSInteger)VFRecentAppCount()) {
        VFOpenCardAtIndex(idx);
    }
}
- (void)clearTapped:(UIButton *)b {
    VFCapsuleLog(@"clear-all tap");
    VFCancelPanOverlay();
    VFClearAllApps();
}
- (void)scrollViewWillBeginDragging:(UIScrollView *)sv {
    if (sv == gVFCapsuleBarScroll) gVFCapsuleBarDragging = YES;
}
- (void)scrollViewDidScroll:(UIScrollView *)sv {
    if (sv != gVFCapsuleBarScroll || !gVFCapsuleBarDragging) return;
    NSInteger idx = VFCapsuleNearestIndex(sv);
    VFCapsuleHighlightOnly(idx);
    if (idx != gVFSelectedIndex) {
        // Live-follow while the icon strip is dragged/decelerating: cards above must
        // update immediately instead of waiting for scroll end.
        gVFSelectedIndex = idx;
        VFCapsuleLog(@"bar live select idx=%ld", (long)idx);
        VFCapsuleRequestRelayout(gVFHostView);
    }
}
- (void)scrollViewDidEndDragging:(UIScrollView *)sv willDecelerate:(BOOL)decelerate {
    if (sv != gVFCapsuleBarScroll || decelerate) return;
    [self finishBarScroll:sv];
}
- (void)scrollViewDidEndDecelerating:(UIScrollView *)sv {
    if (sv != gVFCapsuleBarScroll) return;
    [self finishBarScroll:sv];
}
- (void)finishBarScroll:(UIScrollView *)sv {
    gVFCapsuleBarDragging = NO;
    NSInteger idx = VFCapsuleNearestIndex(sv);
    if (idx != gVFSelectedIndex) VFSelectIndex(idx, YES);
    else VFCapsuleUpdateHighlight();
    VFCapsuleApplyKnownFallbacks(gVFHostView);
    VFCapsuleScheduleSnapshotRefresh(gVFHostView);
}
@end

static VFCapsuleTarget *VFCapsuleTargetShared(void) {
    static VFCapsuleTarget *t = nil;
    if (!t) t = [[VFCapsuleTarget alloc] init];
    return t;
}

static void VFCapsuleApplyBg(UIView *host) {
    if (!host) return;
    UIView *bg = gVFCapsuleBg;
    if (!bg || bg.superview != host) {
        if (bg) [bg removeFromSuperview];
        UIImageView *iv = [[UIImageView alloc] initWithFrame:host.bounds];
        iv.contentMode = UIViewContentModeScaleAspectFill;
        iv.clipsToBounds = YES;
        iv.userInteractionEnabled = NO;
        iv.backgroundColor = [UIColor colorWithRed:0.05 green:0.06 blue:0.09 alpha:1.0];
        iv.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        gVFCapsuleGradientLayer = [CAGradientLayer layer];
        gVFCapsuleGradientLayer.colors = @[
            (id)[UIColor colorWithRed:0.06 green:0.07 blue:0.10 alpha:1].CGColor,
            (id)[UIColor colorWithRed:0.12 green:0.10 blue:0.16 alpha:1].CGColor,
            (id)[UIColor colorWithRed:0.03 green:0.04 blue:0.06 alpha:1].CGColor];
        [iv.layer addSublayer:gVFCapsuleGradientLayer];
        // Put the background directly below the switcher scroll view so it sits above
        // any native SpringBoard backdrop but below all native task cards.
        UIView *scrollAnchor = nil;
        for (UIView *sub in host.subviews) {
            if ([NSStringFromClass([sub class]) isEqualToString:@"SBAppSwitcherScrollView"]) {
                scrollAnchor = sub; break;
            }
        }
        if (scrollAnchor) [host insertSubview:iv belowSubview:scrollAnchor];
        else [host insertSubview:iv atIndex:0];
        gVFCapsuleBg = iv;
    }
    UIView *bgv = gVFCapsuleBg;
    bgv.frame = host.bounds;
    if (gVFCapsuleGradientLayer) gVFCapsuleGradientLayer.frame = bgv.bounds;
    UIImage *img = VFCapsuleLoadBg();
    if ([bgv isKindOfClass:[UIImageView class]]) ((UIImageView *)bgv).image = img;
    if (gVFCapsuleGradientLayer) gVFCapsuleGradientLayer.hidden = (img != nil);
}

// Shared custom background layer for all three modes. In capsule mode the normal
// capsule path manages it; in grid/timeline mode we reuse the exact same image view
// so one switch controls every style.
static void VFCustomBackgroundSync(UIView *host) {
    UIView *hv = host ?: gVFHostView;
    if (!hv) return;
    UIView *bg = gVFCapsuleBg;
    if (gVFMode == VF_MODE_CAPSULE) {
        if (!bg) return;
        if (!gShowCustomBg) { bg.hidden = YES; return; }
        if (gVFCapsuleVisible) {
            bg.hidden = NO;
            bg.frame = hv.bounds;
            if (gVFCapsuleGradientLayer) gVFCapsuleGradientLayer.frame = bg.bounds;
        }
        return;
    }
    BOOL onScreen = VFClearSwitcherOnScreen(hv);
    BOOL want = (gEnabled && gVFNativeGrid && gVFVerticalGrid && !gVFExiting &&
                 !gVFClearDismissed && gVFClearPresented && onScreen && gShowCustomBg);
    if (!want) {
        if (bg) bg.hidden = YES;
        return;
    }
    VFCapsuleApplyBg(hv);
    if (!gVFCapsuleBg) return;
    gVFCapsuleBg.hidden = NO;
    gVFCapsuleBg.frame = hv.bounds;
    if (gVFCapsuleGradientLayer) gVFCapsuleGradientLayer.frame = gVFCapsuleBg.bounds;
    UIView *scrollAnchor = nil;
    for (UIView *sub in hv.subviews) {
        if ([NSStringFromClass([sub class]) isEqualToString:@"SBAppSwitcherScrollView"]) {
            scrollAnchor = sub; break;
        }
    }
    if (scrollAnchor && gVFCapsuleBg.superview == hv && gVFCapsuleBg != scrollAnchor)
        [hv insertSubview:gVFCapsuleBg belowSubview:scrollAnchor];
}

static UIImageView *VFCapsuleIconView(NSString *bid, CGFloat size, NSString *name) {
    UIImageView *iv = [[UIImageView alloc] initWithFrame:CGRectMake(0, 0, size, size)];
    iv.contentMode = UIViewContentModeScaleAspectFit;
    iv.layer.cornerRadius = size * 0.24;
    iv.layer.masksToBounds = YES;
    UIImage *img = VFCapsuleAppIcon(bid);
    if (img) iv.image = img;
    else {
        iv.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.16];
        UILabel *lb = [[UILabel alloc] initWithFrame:iv.bounds];
        lb.text = name.length ? [name substringToIndex:1] : @"A";
        lb.textAlignment = NSTextAlignmentCenter;
        lb.textColor = [UIColor whiteColor];
        lb.font = [UIFont systemFontOfSize:size * 0.42 weight:UIFontWeightSemibold];
        [iv addSubview:lb];
    }
    return iv;
}

static NSInteger VFCapsuleNearestIndex(UIScrollView *sc) {
    if (!sc) return gVFSelectedIndex;
    CGFloat centerX = sc.contentOffset.x + sc.bounds.size.width * 0.5;
    NSInteger best = -1;
    CGFloat bestD = CGFLOAT_MAX;
    for (UIView *v in sc.subviews) {
        if (![v isKindOfClass:[UIButton class]]) continue;
        CGFloat cx = v.frame.origin.x + v.frame.size.width * 0.5;
        CGFloat d = fabs(cx - centerX);
        if (d < bestD) { bestD = d; best = (NSInteger)v.tag; }
    }
    return best >= 0 ? best : gVFSelectedIndex;
}

static void VFCapsuleHighlightOnly(NSInteger selIdx) {
    UIScrollView *sc = gVFCapsuleBarScroll;
    if (!sc) return;
    for (UIView *v in sc.subviews) {
        if (![v isKindOfClass:[UIButton class]]) continue;
        UIButton *b = (UIButton *)v;
        UIView *box = [b viewWithTag:7701];
        if (box) box.hidden = (b.tag != selIdx);
    }
}

static void VFCapsuleCenterOnIndex(NSInteger selIdx) {
    UIScrollView *sc = gVFCapsuleBarScroll;
    if (!sc || sc.bounds.size.width < 1.0) return;
    UIButton *sel = nil;
    for (UIView *v in sc.subviews) {
        if ([v isKindOfClass:[UIButton class]] && (NSInteger)v.tag == selIdx) { sel = (UIButton *)v; break; }
    }
    if (!sel) return;
    CGFloat targetX = sel.frame.origin.x + sel.frame.size.width * 0.5 - sc.bounds.size.width * 0.5;
    CGFloat maxX = MAX(0.0, sc.contentSize.width - sc.bounds.size.width);
    if (targetX < 0.0) targetX = 0.0;
    if (targetX > maxX) targetX = maxX;
    [sc setContentOffset:CGPointMake(targetX, 0.0) animated:NO];
}

static void VFCapsuleUpdateHighlight(void) {
    UIView *bar = gVFCapsuleBar;
    UIScrollView *sc = gVFCapsuleBarScroll;
    if (!bar || !sc) return;
    VFCapsuleHighlightOnly(gVFSelectedIndex);
    if (!gVFCapsuleBarDragging) VFCapsuleCenterOnIndex(gVFSelectedIndex);
}

static void VFCapsuleRebuildBar(UIView *host) {
    if (!host || !gVFCapsuleBarScroll) return;
    NSArray *layouts = VFRecentLayoutsSafe();
    NSUInteger n = layouts.count;
    NSInteger sel = VFClampedSelected(n);
    NSMutableArray *bids = [NSMutableArray array];
    for (id l in layouts) {
        NSString *bid = VFLayoutBundleID(l);
        [bids addObject:bid ?: @""];
    }
    BOOL same = (gVFCapsuleLastBIDs && [gVFCapsuleLastBIDs isEqualToArray:bids]);
    UIScrollView *sc = gVFCapsuleBarScroll;
    if (!same) {
        for (UIView *v in sc.subviews) [v removeFromSuperview];
        gVFCapsuleLastBIDs = [bids copy];
        CGFloat bh = 72.0;
        CGFloat itemW = 60.0, itemH = 68.0, iconSize = 46.0;
        CGFloat barW = gVFCapsuleBar ? gVFCapsuleBar.bounds.size.width : (host.bounds.size.width - 16.0);
        CGFloat sideInset = MAX(8.0, (barW - itemW) * 0.5);
        CGFloat x = sideInset;
        VFCapsuleTarget *target = VFCapsuleTargetShared();
        for (NSUInteger i = 0; i < n; i++) {
            NSString *bid = bids[i];
            if (!bid.length) continue;
            UIButton *b = [UIButton buttonWithType:UIButtonTypeCustom];
            b.frame = CGRectMake(x, (bh - itemH) * 0.5, itemW, itemH);
            b.accessibilityIdentifier = bid;
            b.tag = (NSInteger)i;
            b.backgroundColor = [UIColor clearColor];
            NSString *name = VFCapsuleAppName(bid);
            UIView *box = [[UIView alloc] initWithFrame:CGRectMake((itemW - iconSize - 8.0) * 0.5, 0.0, iconSize + 8.0, iconSize + 8.0)];
            box.tag = 7701;
            box.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.12];
            box.layer.cornerRadius = 16.0;
            box.layer.borderWidth = 1.5;
            box.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.82].CGColor;
            box.userInteractionEnabled = NO;
            box.hidden = ((NSInteger)i != sel);
            [b addSubview:box];
            UIImageView *iv = VFCapsuleIconView(bid, iconSize, name);
            iv.frame = CGRectMake((itemW - iconSize) * 0.5, 4.0, iconSize, iconSize);
            iv.userInteractionEnabled = NO;
            [b addSubview:iv];
            UILabel *lb = [[UILabel alloc] initWithFrame:CGRectMake(0, iconSize + 9.0, itemW, 14.0)];
            lb.text = name;
            lb.textAlignment = NSTextAlignmentCenter;
            lb.textColor = [UIColor colorWithWhite:1.0 alpha:0.86];
            lb.font = [UIFont systemFontOfSize:10.0 weight:UIFontWeightMedium];
            lb.adjustsFontSizeToFitWidth = YES;
            lb.minimumScaleFactor = 0.6;
            lb.userInteractionEnabled = NO;
            [b addSubview:lb];
            [b addTarget:target action:@selector(iconTapped:) forControlEvents:UIControlEventTouchUpInside];
            [sc addSubview:b];
            x += itemW + 6.0;
        }
        sc.contentSize = CGSizeMake(MAX(x + sideInset - 6.0, barW), bh);
    }
    VFCapsuleUpdateHighlight();
}

static void VFCapsuleEnsure(UIView *host) {
    if (!host) return;
    VFCapsuleApplyBg(host);

    if (!gVFCapsuleBar || gVFCapsuleBar.superview != host) {
        if (gVFCapsuleBar) [gVFCapsuleBar removeFromSuperview];
        UIView *bar = [[UIView alloc] initWithFrame:CGRectZero];
        bar.backgroundColor = [UIColor clearColor];
        bar.userInteractionEnabled = YES;
        UIScrollView *sc = [[UIScrollView alloc] initWithFrame:CGRectZero];
        objc_setAssociatedObject(sc, "VFlowCapsuleBarScroll", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        sc.showsHorizontalScrollIndicator = NO;
        sc.showsVerticalScrollIndicator = NO;
        sc.alwaysBounceHorizontal = YES;
        sc.alwaysBounceVertical = NO;
        sc.scrollEnabled = YES;
        sc.userInteractionEnabled = YES;
        sc.directionalLockEnabled = YES;
        sc.contentInset = UIEdgeInsetsZero;
        sc.backgroundColor = [UIColor clearColor];
        sc.decelerationRate = UIScrollViewDecelerationRateFast;
        sc.delegate = VFCapsuleTargetShared();
        [bar addSubview:sc];
        [host addSubview:bar];
        gVFCapsuleBar = bar;
        gVFCapsuleBarScroll = sc;
        gVFCapsuleLastBIDs = nil;
    }

    if (!gVFCapsuleHint || gVFCapsuleHint.superview != host) {
        if (gVFCapsuleHint) [gVFCapsuleHint removeFromSuperview];
        UILabel *h = [[UILabel alloc] initWithFrame:CGRectZero];
        h.text = @"滑动下方图标切换 · 上滑卡片清除后台";
        h.textAlignment = NSTextAlignmentCenter;
        h.textColor = [UIColor colorWithWhite:1.0 alpha:0.62];
        h.font = [UIFont systemFontOfSize:11.0 weight:UIFontWeightMedium];
        h.userInteractionEnabled = NO;
        h.layer.shadowColor = [UIColor blackColor].CGColor;
        h.layer.shadowOpacity = 0.55;
        h.layer.shadowRadius = 3.0;
        h.layer.shadowOffset = CGSizeMake(0.0, 1.0);
        [host addSubview:h];
        gVFCapsuleHint = h;
    }

    if (!gVFCapsuleArrow || gVFCapsuleArrow.superview != host) {
        if (gVFCapsuleArrow) [gVFCapsuleArrow removeFromSuperview];
        UILabel *a = [[UILabel alloc] initWithFrame:CGRectZero];
        a.text = @"▼";
        a.textAlignment = NSTextAlignmentCenter;
        a.textColor = [UIColor colorWithWhite:1.0 alpha:0.90];
        a.font = [UIFont systemFontOfSize:13.0 weight:UIFontWeightBold];
        a.userInteractionEnabled = NO;
        a.layer.shadowColor = [UIColor blackColor].CGColor;
        a.layer.shadowOpacity = 0.6;
        a.layer.shadowRadius = 3.0;
        a.layer.shadowOffset = CGSizeMake(0.0, 1.0);
        [host addSubview:a];
        gVFCapsuleArrow = a;
    }

    if (!gVFCapsuleClearButton || gVFCapsuleClearButton.superview != host) {
        if (gVFCapsuleClearButton) [gVFCapsuleClearButton removeFromSuperview];
        UIButton *btn = [UIButton buttonWithType:UIButtonTypeCustom];
        btn.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.94];
        btn.layer.cornerRadius = 17.0;
        btn.layer.shadowColor = [UIColor blackColor].CGColor;
        btn.layer.shadowOpacity = 0.20;
        btn.layer.shadowRadius = 7.0;
        btn.layer.shadowOffset = CGSizeMake(0.0, 2.0);
        UIImage *xmark = [UIImage systemImageNamed:@"xmark"
                                 withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:14.0
                                                                                                           weight:UIImageSymbolWeightSemibold]];
        if (xmark) {
            [btn setImage:xmark forState:UIControlStateNormal];
            btn.tintColor = [UIColor colorWithWhite:0.12 alpha:1.0];
        } else {
            [btn setTitle:@"✕" forState:UIControlStateNormal];
            [btn setTitleColor:[UIColor colorWithWhite:0.12 alpha:1.0] forState:UIControlStateNormal];
            btn.titleLabel.font = [UIFont systemFontOfSize:16.0 weight:UIFontWeightSemibold];
        }
        btn.accessibilityLabel = @"清除所有后台";
        [btn addTarget:VFCapsuleTargetShared() action:@selector(clearTapped:) forControlEvents:UIControlEventTouchUpInside];
        [host addSubview:btn];
        gVFCapsuleClearButton = btn;
    }

    if (!gVFCapsuleMemoryLabel || gVFCapsuleMemoryLabel.superview != host) {
        if (gVFCapsuleMemoryLabel) [gVFCapsuleMemoryLabel removeFromSuperview];
        UILabel *m = [[UILabel alloc] initWithFrame:CGRectZero];
        m.backgroundColor = [UIColor clearColor];
        m.textColor = [UIColor colorWithWhite:1.0 alpha:0.92];
        m.font = [UIFont monospacedDigitSystemFontOfSize:12.0 weight:UIFontWeightMedium];
        m.textAlignment = NSTextAlignmentLeft;
        m.lineBreakMode = NSLineBreakByClipping;
        m.userInteractionEnabled = NO;
        m.layer.shadowColor = [UIColor blackColor].CGColor;
        m.layer.shadowOpacity = 0.65;
        m.layer.shadowRadius = 3.0;
        m.layer.shadowOffset = CGSizeMake(0.0, 1.0);
        m.text = VFMemoryString();
        [host addSubview:m];
        gVFCapsuleMemoryLabel = m;
    }
}

static void VFCapsuleLayout(UIView *host) {
    if (!host) return;
    UIView *bg = gVFCapsuleBg;
    if (bg && bg.superview == host) {
        bg.frame = host.bounds;
        if (gVFCapsuleGradientLayer) gVFCapsuleGradientLayer.frame = bg.bounds;
    }
    CGFloat W = host.bounds.size.width, H = host.bounds.size.height;
    CGFloat safeTop = gVFSafeTopInset;
    if (safeTop < 1.0) {
        if (@available(iOS 11.0, *)) safeTop = host.safeAreaInsets.top;
    }
    UILabel *hint = gVFCapsuleHint;
    if (hint) hint.frame = CGRectMake(0.0, MAX(26.0, safeTop + 16.0), W, 18.0);
    CGFloat sb = (gVFSafeBottomInset > 0.5) ? gVFSafeBottomInset : 16.0;
    if (@available(iOS 11.0, *)) {
        if (host.safeAreaInsets.bottom > sb) sb = host.safeAreaInsets.bottom;
        if (host.window && host.window.safeAreaInsets.bottom > sb) sb = host.window.safeAreaInsets.bottom;
    }
    UIView *bar = gVFCapsuleBar;
    // Clear-all ✕ + memory text side by side, anchored above the bottom icon bar so the
    // row follows every screen size and home-indicator inset instead of a fixed offset.
    VFLayout L = VFLayoutMake(VFRecentAppCount(), host.bounds, 26.0, gVFNativeScale);
    CGFloat cardBottom = L.topInset + L.headerH + L.cellH;
    CGFloat rowH = 34.0;
    CGFloat controlGap = (L.gapY > 1.0) ? L.gapY : MAX(14.0, H * 0.022);
    CGFloat bottomGap = MAX(8.0, H * 0.012);
    CGFloat barY = H - sb - bottomGap - 72.0;
    CGFloat rowY = barY - rowH - 12.0;
    if (rowY < cardBottom + controlGap) rowY = cardBottom + controlGap;
    if (gVFCapsuleMemoryLabel) gVFCapsuleMemoryLabel.text = VFMemoryString();
    CGSize memSize = CGSizeMake(0.0, 0.0);
    if (gVFCapsuleMemoryLabel && gVFCapsuleMemoryLabel.text.length) {
        memSize = [gVFCapsuleMemoryLabel.text sizeWithAttributes:@{ NSFontAttributeName: gVFCapsuleMemoryLabel.font }];
    }
    CGFloat memW = MIN(ceil(memSize.width) + 2.0, W - 120.0);
    CGFloat clearD = 34.0;
    CGFloat gap = 10.0;
    CGFloat totalW = clearD + gap + memW;
    CGFloat rowX = (W - totalW) * 0.5;
    if (gVFCapsuleClearButton) {
        gVFCapsuleClearButton.frame = CGRectMake(rowX, rowY, clearD, clearD);
    }
    if (gVFCapsuleMemoryLabel) {
        gVFCapsuleMemoryLabel.frame = CGRectMake(rowX + clearD + gap, rowY + (rowH - 18.0) * 0.5, memW, 18.0);
    }

    if (bar) {
        bar.frame = CGRectMake(8.0, barY, W - 16.0, 72.0);
        if (gVFCapsuleBarScroll) gVFCapsuleBarScroll.frame = bar.bounds;
    }
    if (gVFCapsuleArrow) {
        gVFCapsuleArrow.frame = CGRectMake((W - 22.0) * 0.5, barY - 23.0, 22.0, 18.0);
    }
    if (bar && bar.superview == host) [host bringSubviewToFront:bar];
    if (gVFCapsuleArrow && gVFCapsuleArrow.superview == host) [host bringSubviewToFront:gVFCapsuleArrow];
    if (hint && hint.superview == host) [host bringSubviewToFront:hint];
    if (gVFCapsuleClearButton && gVFCapsuleClearButton.superview == host) [host bringSubviewToFront:gVFCapsuleClearButton];
    if (gVFCapsuleMemoryLabel && gVFCapsuleMemoryLabel.superview == host) [host bringSubviewToFront:gVFCapsuleMemoryLabel];
}

static void VFCapsuleSyncVisibility(UIView *root, NSString *why) {
    UIView *hv = root ?: gVFHostView;
    if (!hv) return;
    BOOL onScreen = VFClearSwitcherOnScreen(hv);
    BOOL want = (gEnabled && gVFNativeGrid && gVFVerticalGrid && !gVFExiting &&
                 !gVFClearDismissed && gVFClearPresented && onScreen);
    if (!want) {
        VFCapsuleHide();
        return;
    }
    if (!gVFCapsuleVisible) VFResolveSelectedIndex();
    VFCapsuleEnsure(hv);
    VFCapsuleLayout(hv);
    VFCapsuleRebuildBar(hv);
    BOOL wasVisible = gVFCapsuleVisible;
    if (gVFCapsuleBg) gVFCapsuleBg.hidden = !gShowCustomBg;
    if (gVFCapsuleBar) gVFCapsuleBar.hidden = NO;
    if (gVFCapsuleHint) gVFCapsuleHint.hidden = NO;
    if (gVFCapsuleArrow) gVFCapsuleArrow.hidden = NO;
    if (gVFCapsuleClearButton) gVFCapsuleClearButton.hidden = NO;
    if (gVFCapsuleMemoryLabel) gVFCapsuleMemoryLabel.hidden = NO;
    gVFCapsuleVisible = YES;
    if (!wasVisible) {
        // Fresh show: keep chrome hidden until the native cards are actually on screen,
        // then fade bar / clear / memory / arrow in together with the cards.
        gVFCapsuleRevealGen++;
        gVFCapsuleChromeShown = NO;
        gVFCapsuleSnapChecked = [NSMutableSet set];
        gVFCapsuleBlankBIDs = [NSMutableSet set];
        VFCapsuleSetChromeAlpha(0.0);
        int gen = gVFCapsuleRevealGen;
        double st = CFAbsoluteTimeGetCurrent();
        __weak UIView *wh = hv;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.16 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            VFCapsuleRevealChrome(wh, gen, st);
        });
    } else if (gVFCapsuleChromeShown) {
        VFCapsuleScheduleSnapshotRefresh(hv);
    }
    static NSString *lastWhy = nil;
    if (!lastWhy || ![lastWhy isEqualToString:why ?: @""]) {
        lastWhy = [why copy];
        VFCapsuleLog(@"show capsule (%@) count=%lu sel=%ld", why ?: @"?", (unsigned long)VFRecentAppCount(), (long)gVFSelectedIndex);
    }
}

static void VFCapsuleHide(void) {
    if (gVFCapsuleVisible) VFCapsuleLog(@"hide capsule");
    gVFCapsuleVisible = NO;
    gVFCapsuleRevealGen++;
    gVFCapsuleChromeShown = NO;
    if (gVFCapsuleBg) gVFCapsuleBg.hidden = YES;
    if (gVFCapsuleBar) gVFCapsuleBar.hidden = YES;
    if (gVFCapsuleHint) gVFCapsuleHint.hidden = YES;
    if (gVFCapsuleArrow) gVFCapsuleArrow.hidden = YES;
    if (gVFCapsuleClearButton) gVFCapsuleClearButton.hidden = YES;
    if (gVFCapsuleMemoryLabel) gVFCapsuleMemoryLabel.hidden = YES;
}

static void VFCapsuleRequestRelayout(UIView *host) {
    if (!host) return;
    [host setNeedsLayout];
    [host layoutIfNeeded];
    NSArray *scrolls = VFFindOuterScrolls(host);
    for (UIScrollView *sv in scrolls) {
        [sv setNeedsLayout];
        [sv layoutIfNeeded];
    }
    // Nudge the outer scroll view a hair so SpringBoard runs a modifier transaction
    // and re-queries frameForIndex: with the new selected/next pair.
    NSArray *ss0 = VFFindOuterScrolls(host);
    for (UIScrollView *sv in ss0) {
        CGPoint co = sv.contentOffset;
        sv.contentOffset = CGPointMake(0.0, co.y + 0.01);
        sv.contentOffset = CGPointMake(0.0, co.y);
    }
    VFCapsuleRebuildBar(host);
    VFCapsuleLayout(host);
    VFCapsuleApplyKnownFallbacks(host);
    __weak UIView *wh = host;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.03 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        UIView *h = wh;
        if (!h) return;
        [h setNeedsLayout];
        NSArray *ss = VFFindOuterScrolls(h);
        for (UIScrollView *sv in ss) [sv setNeedsLayout];
        VFCapsuleRebuildBar(h);
        VFCapsuleLayout(h);
        VFCapsuleApplyKnownFallbacks(h);
    });
}

static void VFSelectIndex(NSInteger idx, BOOL logIt) {
    NSInteger n = (NSInteger)VFRecentAppCount();
    if (n <= 0) return;
    if (idx < 0) idx = 0;
    if (idx >= n) idx = n - 1;
    if (idx == gVFSelectedIndex) {
        VFCapsuleRebuildBar(gVFHostView);
        return;
    }
    gVFSelectedIndex = idx;
    NSString *bid = nil;
    NSArray *layouts = VFRecentLayoutsSafe();
    if (idx < (NSInteger)layouts.count) bid = VFLayoutBundleID(layouts[(NSUInteger)idx]);
    if (logIt) VFCapsuleLog(@"select idx=%ld/%ld bid=%@", (long)idx, (long)n, bid ?: @"?");
    VFCapsuleRequestRelayout(gVFHostView);
}

static void VFSelectDelta(NSInteger delta) {
    NSInteger n = (NSInteger)VFRecentAppCount();
    if (n <= 0) return;
    NSInteger idx = gVFSelectedIndex + delta;
    if (idx < 0) idx = n - 1;
    if (idx >= n) idx = 0;
    VFSelectIndex(idx, YES);
}

static void VFCapsuleAfterDelete(NSInteger oldIndex) {
    if (gVFMode != VF_MODE_CAPSULE) return;
    NSUInteger remain = VFRecentAppCount();
    if (remain == 0) {
        gVFSelectedIndex = 0;
        VFCapsuleHide();
        return;
    }
    if ((NSUInteger)oldIndex >= remain) oldIndex = (NSInteger)remain - 1;
    if (oldIndex < 0) oldIndex = 0;
    gVFSelectedIndex = oldIndex;
    VFCapsuleLog(@"after delete remain=%lu sel=%ld", (unsigned long)remain, (long)gVFSelectedIndex);
    VFCapsuleRequestRelayout(gVFHostView);
}

static BOOL VFCapsulePointInBar(UIView *root, CGPoint p) {
    UIView *bar = gVFCapsuleBar;
    if (bar && !bar.hidden && bar.window && ([bar isDescendantOfView:root] || bar == root)) {
        CGRect r = [bar convertRect:bar.bounds toView:root];
        if (CGRectContainsPoint(CGRectInset(r, -4.0, -4.0), p)) return YES;
    }
    UIButton *btn = gVFCapsuleClearButton;
    if (btn && !btn.hidden && btn.window && ([btn isDescendantOfView:root] || btn == root)) {
        CGRect r = [btn convertRect:btn.bounds toView:root];
        if (CGRectContainsPoint(CGRectInset(r, -4.0, -4.0), p)) return YES;
    }
    return NO;
}

