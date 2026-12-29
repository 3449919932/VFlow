// VFlow 7.0 module: capsule_snapshots.inc

// VFlow 6.3.15: 胶囊快照缓存与兜底显示（从 VFCapsule.inc 拆出，降低单文件行数压力）
// 依赖：VFCapsule.inc 中的前向声明、全局缓存变量与 VFCapsuleIconView。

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

// 被淘汰的图盘上仍有 jpg，需要时 VFCapsuleCachedSnap 会重新读盘。
static const NSUInteger kVFCapsuleSnapMemMax = 10;
static NSMutableArray *gVFCapsuleSnapLRU = nil;

static void VFCapsuleSnapLRUTouch(NSString *bid) {
    if (!bid.length) return;
    if (!gVFCapsuleSnapLRU) gVFCapsuleSnapLRU = [NSMutableArray array];
    NSUInteger idx = [gVFCapsuleSnapLRU indexOfObject:bid];
    if (idx != NSNotFound) [gVFCapsuleSnapLRU removeObjectAtIndex:idx];
    [gVFCapsuleSnapLRU addObject:bid];
}

static void VFCapsuleTrimSnapCache(NSUInteger maxCount) {
    if (!gVFCapsuleSnapCache || gVFCapsuleSnapCache.count <= maxCount) return;
    while (gVFCapsuleSnapCache.count > maxCount) {
        NSString *oldKey = gVFCapsuleSnapLRU.firstObject;
        if (!oldKey) oldKey = gVFCapsuleSnapCache.allKeys.firstObject;
        if (!oldKey) break;
        [gVFCapsuleSnapCache removeObjectForKey:oldKey];
        [gVFCapsuleSnapLRU removeObject:oldKey];
    }
}

static UIImage *VFCapsuleCachedSnap(NSString *bid) {
    if (!bid.length) return nil;
    if (!gVFCapsuleSnapCache) gVFCapsuleSnapCache = [NSMutableDictionary dictionary];
    UIImage *img = gVFCapsuleSnapCache[bid];
    if (img) { VFCapsuleSnapLRUTouch(bid); return img; }
    img = [UIImage imageWithContentsOfFile:VFCapsuleSnapPath(bid)];
    if (img) {
        gVFCapsuleSnapCache[bid] = img;
        VFCapsuleSnapLRUTouch(bid);
        VFCapsuleTrimSnapCache(kVFCapsuleSnapMemMax);
    }
    return img;
}

static dispatch_queue_t VFCapsuleSnapQueue(void) {
    static dispatch_queue_t q = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        q = dispatch_queue_create("com.vflow.snap.write", DISPATCH_QUEUE_SERIAL);
    });
    return q;
}

static void VFCapsulePruneDiskCache(NSString *keepPath) {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *dir = VFCapsuleSnapDir();
    NSArray *names = [fm contentsOfDirectoryAtPath:dir error:nil];
    if (!names.count) return;
    NSMutableArray *entries = [NSMutableArray array];
    double now = CFAbsoluteTimeGetCurrent();
    const NSUInteger maxFiles = 80;
    const double maxAge = 14.0 * 24.0 * 3600.0;
    for (NSString *name in names) {
        if (![name.pathExtension.lowercaseString isEqualToString:@"jpg"]) continue;
        NSString *full = [dir stringByAppendingPathComponent:name];
        NSDictionary *a = [fm attributesOfItemAtPath:full error:nil];
        NSDate *md = [a isKindOfClass:[NSDictionary class]] ? a[NSFileModificationDate] : nil;
        double t = md ? [md timeIntervalSince1970] : now;
        if (now - t > maxAge && ![full isEqualToString:keepPath]) {
            [fm removeItemAtPath:full error:nil];
            continue;
        }
        [entries addObject:@{ @"path": full, @"time": @(t) }];
    }
    if (entries.count <= maxFiles) return;
    [entries sortUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        return [a[@"time"] compare:b[@"time"]];
    }];
    NSUInteger removeCount = entries.count - maxFiles;
    for (NSUInteger i = 0; i < removeCount; i++) {
        NSString *p = entries[i][@"path"];
        if (![p isEqualToString:keepPath]) [fm removeItemAtPath:p error:nil];
    }
}

static void VFCapsuleSaveSnap(NSString *bid, UIImage *img) {
    if (!bid.length || !img) return;
    if (!gVFCapsuleSnapCache) gVFCapsuleSnapCache = [NSMutableDictionary dictionary];
    if (!gVFCapsuleLastSnapSave) gVFCapsuleLastSnapSave = [NSMutableDictionary dictionary];
    double now = CFAbsoluteTimeGetCurrent();
    NSNumber *last = gVFCapsuleLastSnapSave[bid];
    if (last && (now - last.doubleValue) < 2.0) return;
    if (gVFCapsuleLastSnapSave.count > 96) [gVFCapsuleLastSnapSave removeAllObjects];
    gVFCapsuleLastSnapSave[bid] = @(now);
    gVFCapsuleSnapCache[bid] = img;
    VFCapsuleSnapLRUTouch(bid);
    VFCapsuleTrimSnapCache(kVFCapsuleSnapMemMax);
    NSString *path = VFCapsuleSnapPath(bid);
    uint32_t epoch = __sync_add_and_fetch(&gVFCapsuleSnapWriteEpoch, 0);
    dispatch_async(VFCapsuleSnapQueue(), ^{
        @autoreleasepool {
            if (__sync_add_and_fetch(&gVFCapsuleSnapWriteEpoch, 0) != epoch) return;
            NSData *data = UIImageJPEGRepresentation(img, 0.86);
            if (__sync_add_and_fetch(&gVFCapsuleSnapWriteEpoch, 0) != epoch) return;
            if (data && [data writeToFile:path atomically:YES]) {
                static NSUInteger saveCount = 0;
                if ((++saveCount % 8) == 0) VFCapsulePruneDiskCache(path);
            }
        }
    });
}

// 7.1.3 perf P0-6: 胶囊兜底快照按“屏幕上实际卡片尺寸 × 屏幕 scale”渲染。
// 原实现按 card.bounds（SpringBoard ItemContainer 为全屏尺寸）× 2~3x 捕获，单张约 1170x2532，
// 但最终只显示在胶囊卡片（约屏幕 40% 宽）里。改为按 card->window 的实际缩放/旋转变换渲染，
// 像素尺寸与最终显示一致，不损失显示清晰度，同时位图/JPEG 编码/磁盘写入开销大幅下降。
static UIImage *VFCapsuleCaptureView(UIView *v) {
    if (!v) return nil;
    UIWindow *win = v.window;
    if (!win) return nil;
    CGRect b = v.bounds;
    if (b.size.width < 10.0 || b.size.height < 10.0) return nil;
    CGRect wr = [v convertRect:b toView:win];
    if (CGRectIsEmpty(wr) || wr.size.width < 4.0 || wr.size.height < 4.0) return nil;
    CGPoint p0 = [v convertPoint:CGPointMake(CGRectGetMinX(b), CGRectGetMinY(b)) toView:win];
    CGPoint p1 = [v convertPoint:CGPointMake(CGRectGetMinX(b) + 1.0, CGRectGetMinY(b)) toView:win];
    CGPoint p2 = [v convertPoint:CGPointMake(CGRectGetMinX(b), CGRectGetMinY(b) + 1.0) toView:win];
    CGAffineTransform t = CGAffineTransformMake(p1.x - p0.x, p1.y - p0.y,
                                                p2.x - p0.x, p2.y - p0.y,
                                                p0.x, p0.y);
    CGFloat det = t.a * t.d - t.b * t.c;
    if (!isfinite(det) || fabs(det) < 0.0001) return nil;
    CGFloat scale = win.screen ? win.screen.scale : [UIScreen mainScreen].scale;
    if (scale < 1.0) scale = 1.0;
    UIImage *img = nil;
    @try {
        UIGraphicsImageRendererFormat *fmt = [UIGraphicsImageRendererFormat defaultFormat];
        fmt.scale = scale;
        fmt.opaque = NO;
        UIGraphicsImageRenderer *ren = [[UIGraphicsImageRenderer alloc]
            initWithBounds:CGRectMake(0.0, 0.0, wr.size.width, wr.size.height) format:fmt];
        img = [ren imageWithActions:^(UIGraphicsImageRendererContext *ctx) {
            CGContextRef c = ctx.CGContext;
            CGContextSaveGState(c);
            CGContextTranslateCTM(c, -wr.origin.x, -wr.origin.y);
            CGContextConcatCTM(c, t);
            CGContextClipToRect(c, b);
            [v drawViewHierarchyInRect:b afterScreenUpdates:NO];
            CGContextRestoreGState(c);
        }];
    } @catch (__unused NSException *e) { img = nil; }
    return img;
}

static void VFCapsuleResetCaches(BOOL clearSavedSnapCache) {
    if (!gVFCapsuleSnapChecked) gVFCapsuleSnapChecked = [NSMutableSet set];
    if (!gVFCapsuleBlankBIDs) gVFCapsuleBlankBIDs = [NSMutableSet set];
    [gVFCapsuleSnapChecked removeAllObjects];
    [gVFCapsuleBlankBIDs removeAllObjects];
    if (clearSavedSnapCache && gVFCapsuleSnapCache) [gVFCapsuleSnapCache removeAllObjects];
    if (clearSavedSnapCache) [gVFCapsuleSnapLRU removeAllObjects];
    gVFCapsuleLastBIDs = nil;
    gVFCapsuleSnapRefreshGen++;
    gVFCapsuleSnapRefreshPending = NO;
}

// 7.1.3 perf P0-6: 复用 24x24 采样上下文与像素缓冲，避免每次空白检测都创建/销毁
// CGBitmapContext 和 RGB 色彩空间。仅在主线程的胶囊快照刷新路径调用。
static BOOL VFCapsuleImageIsBlank(UIImage *img) {
    if (!img || !img.CGImage) return YES;
    const int W = 24, H = 24;
    static CGContextRef sCtx = NULL;
    static CGColorSpaceRef sCS = NULL;
    static unsigned char sPx[24 * 24 * 4];
    if (!sCtx) {
        if (!sCS) sCS = CGColorSpaceCreateDeviceRGB();
        if (!sCS) return YES;
        sCtx = CGBitmapContextCreate(sPx, W, H, 8, W * 4, sCS,
                                     kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
        if (!sCtx) return YES;
    }
    memset(sPx, 0, sizeof(sPx));
    CGContextClearRect(sCtx, CGRectMake(0.0, 0.0, W, H));
    CGContextDrawImage(sCtx, CGRectMake(0.0, 0.0, W, H), img.CGImage);
    unsigned char *px = sPx;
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
        UIView *oldOv = ov;
        UIImageView *iv = [ov isKindOfClass:[UIImageView class]] ? (UIImageView *)ov : nil;
        BOOL created = NO;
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
            created = YES;
        }
        iv.frame = card.bounds;
        iv.image = fallback;
        iv.hidden = NO;
        [card bringSubviewToFront:iv];
        if (created && !UIAccessibilityIsReduceMotionEnabled()) {
            iv.alpha = 0.0;
            [UIView animateWithDuration:0.22 delay:0.0
                                options:(UIViewAnimationOptionCurveEaseOut |
                                         UIViewAnimationOptionBeginFromCurrentState |
                                         UIViewAnimationOptionAllowUserInteraction)
                             animations:^{ iv.alpha = 1.0; }
                             completion:^(BOOL finished) {
                if (oldOv && oldOv != iv && oldOv.superview == card) [oldOv removeFromSuperview];
            }];
        } else {
            iv.alpha = 1.0;
            if (oldOv && oldOv != iv && oldOv.superview == card) [oldOv removeFromSuperview];
        }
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
                objc_setAssociatedObject(card, "VFlowFallbackSnap", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                if (UIAccessibilityIsReduceMotionEnabled()) {
                    [ov removeFromSuperview];
                } else {
                    ov.hidden = NO;
                    ov.alpha = 1.0;
                    [UIView animateWithDuration:0.22 delay:0.0
                                        options:(UIViewAnimationOptionCurveEaseOut |
                                                 UIViewAnimationOptionBeginFromCurrentState |
                                                 UIViewAnimationOptionAllowUserInteraction)
                                     animations:^{ ov.alpha = 0.0; }
                                     completion:^(BOOL finished) {
                        if (ov.superview == card) [ov removeFromSuperview];
                    }];
                }
            }
            VFCapsuleSaveSnap(bid, shot);
        } else {
            [gVFCapsuleBlankBIDs addObject:bid];
            VFCapsuleShowFallback(card, bid);
        }
    }
}
