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

// 6.3.36: 内存快照缓存上限，避免长时间胶囊模式下打开过大量 App 后 SpringBoard 常驻图片膨胀；
// 被淘汰的图盘上仍有 jpg，需要时 VFCapsuleCachedSnap 会重新读盘。
static void VFCapsuleTrimSnapCache(NSUInteger maxCount) {
    if (!gVFCapsuleSnapCache || gVFCapsuleSnapCache.count <= maxCount) return;
    while (gVFCapsuleSnapCache.count > maxCount) {
        NSString *oldKey = gVFCapsuleSnapCache.allKeys.firstObject;
        if (!oldKey) break;
        [gVFCapsuleSnapCache removeObjectForKey:oldKey];
    }
}

static UIImage *VFCapsuleCachedSnap(NSString *bid) {
    if (!bid.length) return nil;
    if (!gVFCapsuleSnapCache) gVFCapsuleSnapCache = [NSMutableDictionary dictionary];
    UIImage *img = gVFCapsuleSnapCache[bid];
    if (img) return img;
    img = [UIImage imageWithContentsOfFile:VFCapsuleSnapPath(bid)];
    if (img) {
        gVFCapsuleSnapCache[bid] = img;
        VFCapsuleTrimSnapCache(24);
    }
    return img;
}

// 6.3.45: 磁盘快照缓存串行队列写入，限制保留数量与有效期，避免长期占用存储和残留旧截图。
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
    VFCapsuleTrimSnapCache(24);
    NSString *path = VFCapsuleSnapPath(bid);
    // 6.3.40: JPEG 压缩放后台低优先级队列；6.3.45: 改专用串行队列并顺带清理过期快照。
    dispatch_async(VFCapsuleSnapQueue(), ^{
        @autoreleasepool {
            NSData *data = UIImageJPEGRepresentation(img, 0.86);
            if (data && [data writeToFile:path atomically:YES]) VFCapsulePruneDiskCache(path);
        }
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

static void VFCapsuleResetCaches(BOOL clearSavedSnapCache) {
    if (!gVFCapsuleSnapChecked) gVFCapsuleSnapChecked = [NSMutableSet set];
    if (!gVFCapsuleBlankBIDs) gVFCapsuleBlankBIDs = [NSMutableSet set];
    [gVFCapsuleSnapChecked removeAllObjects];
    [gVFCapsuleBlankBIDs removeAllObjects];
    if (clearSavedSnapCache && gVFCapsuleSnapCache) [gVFCapsuleSnapCache removeAllObjects];
    gVFCapsuleLastBIDs = nil;
    gVFCapsuleSnapRefreshPending = NO;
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
            // 6.3.16: 缓存快照淡入覆盖占位/空白卡，旧占位等淡入完成再移除。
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
                    // 6.3.16: 真实快照已恢复，兜底层淡出而不是瞬间消失。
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
