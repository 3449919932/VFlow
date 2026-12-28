// VFlow 5.0 module: VFPan.inc
// 职责：手势视觉层：窗口截图、卡片裁剪、圆角遮罩与拖拽浮层构造
// 注意：本文件由 Tweak.x 按依赖顺序包含，只通过共享契约与其它层交互。

#pragma mark - Screenshot helpers (window capture, card crop, rounded mask)

// Full-window screenshot of the switcher window (real on-screen pixels; works for the
// private snapshot layers where snapshotViewAfterScreenUpdates / per-view drawing fail).
static UIImage *VFCaptureWindowImage(UIWindow *win) {
    if (!win) return nil;
    CGFloat scale = win.screen ? win.screen.scale : [UIScreen mainScreen].scale;
    if (scale < 1.0) scale = 1.0;
    UIImage *img = nil;
    @try {
        UIGraphicsImageRendererFormat *fmt = [UIGraphicsImageRendererFormat defaultFormat];
        fmt.scale = scale;
        fmt.opaque = NO;
        UIGraphicsImageRenderer *ren = [[UIGraphicsImageRenderer alloc] initWithBounds:win.bounds format:fmt];
        img = [ren imageWithActions:^(UIGraphicsImageRendererContext *ctx) {
            [win drawViewHierarchyInRect:win.bounds afterScreenUpdates:NO];
        }];
    } @catch (NSException *e) { img = nil; }
    return img;
}

static UIImageView *VFCropImageView(UIImage *full, CGRect winRect, CGRect containerWinRect, CGFloat scale) {
    if (!full || !full.CGImage) return nil;
    CGRect crop = CGRectMake(winRect.origin.x * scale, winRect.origin.y * scale,
                             winRect.size.width * scale, winRect.size.height * scale);
    CGImageRef cg = CGImageCreateWithImageInRect(full.CGImage, crop);
    if (!cg) return nil;
    UIImage *img = [UIImage imageWithCGImage:cg scale:scale orientation:UIImageOrientationUp];
    CGImageRelease(cg);
    UIImageView *iv = [[UIImageView alloc] initWithImage:img];
    iv.frame = CGRectMake(winRect.origin.x - containerWinRect.origin.x,
                          winRect.origin.y - containerWinRect.origin.y,
                          winRect.size.width, winRect.size.height);
    iv.userInteractionEnabled = NO;
    return iv;
}

// Re-render the cropped screenshot with transparent corners so the dragged card looks
// like a real floating card instead of an opaque rectangle cut out of the wallpaper.
static UIImage *VFRoundCornerImage(UIImage *img, CGFloat radius) {
    if (!img || radius <= 0.3) return img;
    CGSize sz = img.size;
    if (sz.width < 1.0 || sz.height < 1.0) return img;
    UIImage *out = nil;
    @try {
        UIGraphicsImageRendererFormat *fmt = [UIGraphicsImageRendererFormat defaultFormat];
        fmt.scale = img.scale;
        fmt.opaque = NO;
        UIGraphicsImageRenderer *ren = [[UIGraphicsImageRenderer alloc] initWithSize:sz format:fmt];
        out = [ren imageWithActions:^(UIGraphicsImageRendererContext *ctx) {
            UIBezierPath *path = [UIBezierPath bezierPathWithRoundedRect:CGRectMake(0.0, 0.0, sz.width, sz.height)
                                                               cornerRadius:radius];
            [path addClip];
            [img drawInRect:CGRectMake(0.0, 0.0, sz.width, sz.height)];
        }];
    } @catch (NSException *e) { out = nil; }
    return out ?: img;
}

// Visual corner radius of the card on screen, read from the real layer (scaled through
// the container transform), with a sane fallback matching the configured radius.
static CGFloat VFCardVisualCornerRadius(UIView *card, CGRect winRect) {
    CGFloat result = 0.0;
    @try {
        NSMutableArray *stack = [NSMutableArray arrayWithObject:card];
        int visited = 0;
        while (stack.count > 0 && visited < 80) {
            UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
            CGFloat bw = v.bounds.size.width;
            CGFloat cr = v.layer.cornerRadius;
            if (cr > 0.5 && bw > 1.0) {
                CGFloat vis = cr * (winRect.size.width / bw);
                if (vis > result && vis < 30.0) result = vis;
            }
            for (UIView *s in v.subviews) [stack addObject:s];
        }
    } @catch (NSException *e) {}
    if (result <= 0.5) result = cornerRadius * (winRect.size.width / 375.0);
    return result;
}

// The app-icon + name header sits ABOVE its card (header bottom == card top).
static UIView *VFFindHeaderForCard(UIView *card, UIWindow *win) {
    if (!card || !win) return nil;
    CGRect cr = [card convertRect:card.bounds toView:win];
    UIView *best = nil;
    CGFloat bestScore = CGFLOAT_MAX;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:win];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if ([cn containsString:@"ItemContainerHeaderView"]) {
            CGRect r = [v convertRect:v.bounds toView:win];
            if (r.size.width > 4.0 && r.size.height > 2.0) {
                BOOL xOverlap = (r.origin.x < CGRectGetMaxX(cr)) && (CGRectGetMaxX(r) > cr.origin.x);
                CGFloat gap = cr.origin.y - CGRectGetMaxY(r);
                if (xOverlap && gap > -25.0 && gap < 80.0) {
                    CGFloat score = fabs(r.origin.x - cr.origin.x) + fabs(gap);
                    if (score < bestScore) { bestScore = score; best = v; }
                }
            }
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return best;
}

// Outer grid scroll views (FluidSwitcherTouchPassThroughScrollView / AppSwitcherScrollView)
// that are NOT inside a card. There can be several; callers pick the one they need.
static NSArray *VFFindOuterScrolls(UIView *anyView) {
    if (!anyView) return @[];
    UIView *start = anyView.window ?: anyView;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:start];
    NSMutableArray *out = [NSMutableArray array];
    int visited = 0;
    while (stack.count > 0 && visited < 5000) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        if ([v isKindOfClass:[UIScrollView class]] && !VFViewIsInCard(v, start)) {
            NSString *cn = NSStringFromClass([v class]);
            if ([cn containsString:@"FluidSwitcherTouchPassThroughScrollView"] ||
                [cn containsString:@"AppSwitcherScrollView"]) {
                [out addObject:v];
            }
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return out;
}

static UIScrollView *VFFindOuterScroll(UIView *anyView) {
    NSArray *all = VFFindOuterScrolls(anyView);
    UIScrollView *best = nil;
    CGFloat bestH = -1.0;
    for (UIScrollView *sv in all) {
        CGFloat h = sv.contentSize.height + (fabs(sv.contentOffset.y) > 0.5 ? 10000.0 : 0.0);
        if (h > bestH) { bestH = h; best = sv; }
    }
    return best;
}

// Build the dragged card overlay: the card's own pixels, masked to its real rounded
// corners, on a transparent container with a soft shadow. The app-icon/name header is
// NOT part of the overlay (it is hidden while the card is lifted -> see handleCardPan).
static UIView *VFCaptureCardOverlay(UIView *card, UIView **outHeader, CGRect *outWinRect) {
    if (outHeader) *outHeader = nil;
    UIWindow *win = card.window;
    if (!win) return nil;
    CGRect rect = [card convertRect:card.bounds toView:win];
    if (CGRectIsEmpty(rect) || rect.size.width < 4.0 || rect.size.height < 4.0) return nil;

    UIView *header = VFFindHeaderForCard(card, win);
    if (header) {
        CGRect hrect = [header convertRect:header.bounds toView:win];
        if (CGRectIsEmpty(hrect) || hrect.size.width < 4.0 || hrect.size.height < 2.0) header = nil;
    }
    if (outWinRect) *outWinRect = rect;

    CGFloat scale = win.screen ? win.screen.scale : [UIScreen mainScreen].scale;
    if (scale < 1.0) scale = 1.0;
    // 6.2.7: a prior delete overlay must not reappear after the new overlay is
    // captured. Drop it before screenshot instead of hiding and restoring it.
    NSMutableArray *hiddenExits = nil;
    for (UIView *sv in win.subviews) {
        if (objc_getAssociatedObject(sv, "VFlowExitOverlay") && !sv.hidden) {
            if (!hiddenExits) hiddenExits = [NSMutableArray array];
            [hiddenExits addObject:sv];
        }
    }
    UIImage *full = VFCaptureWindowImage(win);
    for (UIView *sv in hiddenExits) {
        [sv.layer removeAllAnimations];
        sv.hidden = YES;
        sv.alpha = 0.0;
        [sv removeFromSuperview];
        objc_setAssociatedObject(sv, "VFlowExitOverlay", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (!full || !full.CGImage) return nil;

    UIImageView *cardView = VFCropImageView(full, rect, rect, scale);
    if (!cardView) return nil;
    CGFloat rad = VFCardVisualCornerRadius(card, rect);
    cardView.image = VFRoundCornerImage(cardView.image, rad);

    UIView *container = [[UIView alloc] initWithFrame:rect];
    container.backgroundColor = [UIColor clearColor];
    container.userInteractionEnabled = NO;
    [container addSubview:cardView];
    if (rad > 0.3) {
        container.layer.shadowColor = [UIColor blackColor].CGColor;
        container.layer.shadowOpacity = 0.32;
        container.layer.shadowRadius = 12.0;
        container.layer.shadowOffset = CGSizeMake(0.0, 6.0);
        container.layer.shadowPath = [UIBezierPath bezierPathWithRoundedRect:container.bounds cornerRadius:rad].CGPath;
    }
    if (outHeader) *outHeader = header;
    return container;
}

// 6.2.1: capsule drag overlay includes the app icon/name header above the card, so
// the icon and card always move together as one floating piece. Header is rendered
// on its own transparent background so no wallpaper patch travels with it.
// 6.2.30: in landscape the header lives inside SpringBoard's orientation wrapper, so
// its local bounds/axes are rotated relative to the window. A plain snapshotView keeps
// that local orientation and forcing it into the window-space frame stretched the icon
// into a thin horizontal smear. Render the layer with the actual header->window
// transform so the snapshot is always upright in window coordinates.
static UIView *VFCapsuleHeaderSnapshot(UIView *header, CGRect relFrame, CGRect unionWinRect) {
    if (!header) return nil;
    UIWindow *win = header.window;
    if (!win) return nil;
    UIImage *img = nil;
    @try {
        CGFloat sc = win.screen ? win.screen.scale : [UIScreen mainScreen].scale;
        if (sc < 1.0) sc = 1.0;
        CGPoint origin = CGPointMake(CGRectGetMinX(header.bounds), CGRectGetMinY(header.bounds));
        CGPoint o = [header convertPoint:origin toView:win];
        CGPoint ux = [header convertPoint:CGPointMake(origin.x + 1.0, origin.y) toView:win];
        CGPoint uy = [header convertPoint:CGPointMake(origin.x, origin.y + 1.0) toView:win];
        CGAffineTransform t = CGAffineTransformMake(ux.x - o.x, ux.y - o.y,
                                                     uy.x - o.x, uy.y - o.y,
                                                     o.x - unionWinRect.origin.x,
                                                     o.y - unionWinRect.origin.y);
        VFDiagLogf(@"CAP-HDR bounds=(%.1fx%.1f) win=(%.1fx%.1f) rel=(%.1fx%.1f) rot=(%.2f,%.2f)",
                  header.bounds.size.width, header.bounds.size.height,
                  unionWinRect.size.width, unionWinRect.size.height,
                  relFrame.size.width, relFrame.size.height,
                  (double)t.a, (double)t.b);
        UIGraphicsImageRendererFormat *fmt = [UIGraphicsImageRendererFormat defaultFormat];
        fmt.scale = sc; fmt.opaque = NO;
        UIGraphicsImageRenderer *ren = [[UIGraphicsImageRenderer alloc] initWithSize:relFrame.size format:fmt];
        img = [ren imageWithActions:^(UIGraphicsImageRendererContext *ctx) {
            CGContextRef c = ctx.CGContext;
            CGContextSaveGState(c);
            CGContextConcatCTM(c, t);
            [header.layer renderInContext:c];
            CGContextRestoreGState(c);
        }];
    } @catch (__unused NSException *e) { img = nil; }
    if (!img || !img.CGImage) return nil;
    UIImageView *iv = [[UIImageView alloc] initWithImage:img];
    iv.frame = relFrame;
    iv.userInteractionEnabled = NO;
    return iv;
}

static UIView *VFCapsuleCaptureOverlay(UIView *card, UIView **outHeader, CGRect *outWinRect) {
    if (outHeader) *outHeader = nil;
    UIWindow *win = card.window;
    if (!win) return nil;
    CGRect cr = [card convertRect:card.bounds toView:win];
    if (CGRectIsEmpty(cr) || cr.size.width < 4.0 || cr.size.height < 4.0) return nil;
    UIView *header = VFFindHeaderForCard(card, win);
    CGRect hr = CGRectZero;
    if (header) {
        hr = [header convertRect:header.bounds toView:win];
        if (CGRectIsEmpty(hr) || hr.size.width < 4.0 || hr.size.height < 2.0) header = nil;
    }
    CGRect unionRect = cr;
    if (header) unionRect = CGRectUnion(unionRect, hr);
    if (outWinRect) *outWinRect = unionRect;

    CGFloat scale = win.screen ? win.screen.scale : [UIScreen mainScreen].scale;
    if (scale < 1.0) scale = 1.0;
    NSMutableArray *hiddenExits = nil;
    for (UIView *sv in win.subviews) {
        if (objc_getAssociatedObject(sv, "VFlowExitOverlay") && !sv.hidden) {
            if (!hiddenExits) hiddenExits = [NSMutableArray array];
            [hiddenExits addObject:sv];
        }
    }
    UIImage *full = VFCaptureWindowImage(win);
    for (UIView *sv in hiddenExits) {
        [sv.layer removeAllAnimations];
        sv.hidden = YES;
        sv.alpha = 0.0;
        [sv removeFromSuperview];
        objc_setAssociatedObject(sv, "VFlowExitOverlay", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (!full || !full.CGImage) return nil;

    UIImageView *cardView = VFCropImageView(full, cr, unionRect, scale);
    if (!cardView) return nil;
    CGFloat rad = VFCardVisualCornerRadius(card, cr);
    cardView.image = VFRoundCornerImage(cardView.image, rad);

    UIView *container = [[UIView alloc] initWithFrame:unionRect];
    container.backgroundColor = [UIColor clearColor];
    container.userInteractionEnabled = NO;
    [container addSubview:cardView];

    if (header) {
        CGRect relHdr = CGRectMake(hr.origin.x - unionRect.origin.x,
                                   hr.origin.y - unionRect.origin.y,
                                   hr.size.width, hr.size.height);
        UIView *hdrSnap = VFCapsuleHeaderSnapshot(header, relHdr, unionRect);
        if (hdrSnap) [container addSubview:hdrSnap];
    }

    if (rad > 0.3) {
        CGRect relCard = CGRectMake(cr.origin.x - unionRect.origin.x,
                                    cr.origin.y - unionRect.origin.y,
                                    cr.size.width, cr.size.height);
        container.layer.shadowColor = [UIColor blackColor].CGColor;
        container.layer.shadowOpacity = 0.32f;
        container.layer.shadowRadius = 12.0;
        container.layer.shadowOffset = CGSizeMake(0.0, 6.0);
        container.layer.shadowPath = [UIBezierPath bezierPathWithRoundedRect:relCard cornerRadius:rad].CGPath;
    }
    if (outHeader) *outHeader = header;
    return container;
}

// 6.3.27: 拖动删卡时的背景蒙层——随拖动进度从 0 渐变到轻微压暗，放在背景之上、
// 卡片滚动层之下，不拦截触摸；不引入模糊/截图，避免额外 GPU 与残影风险。
static __weak UIView *gVFDragScrim = nil;
static NSInteger gVFDragScrimGen = 0;

static void VFDragScrimSetProgress(UIView *host, CGFloat progress) {
    if (!host) host = gVFHostView;
    if (!host || !host.window) return;
    if (progress < 0.0) progress = 0.0;
    if (progress > 1.0) progress = 1.0;
    UIView *s = gVFDragScrim;
    if (!s) {
        s = [[UIView alloc] initWithFrame:host.bounds];
        s.backgroundColor = [UIColor blackColor];
        s.userInteractionEnabled = NO;
        s.hidden = YES;
        s.alpha = 0.0;
        s.autoresizingMask = (UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight);
        objc_setAssociatedObject(s, "VFlowDragScrim", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        gVFDragScrim = s;
    }
    // 6.3.28: 每次拖动都校准层级——双排/时间线会由自定义背景同步把背景重新插到
    // scroll 下方，之前只在首次创建时定位，导致蒙层被背景压住而完全看不见。
    UIView *scrollAnchor = nil;
    for (UIView *sub in host.subviews) {
        if (sub == s || sub == gVFCapsuleBarScroll) continue;
        NSString *cn = NSStringFromClass([sub class]);
        if ([cn containsString:@"AppSwitcherScrollView"] ||
            [cn containsString:@"FluidSwitcherTouchPassThroughScrollView"]) {
            scrollAnchor = sub; break;
        }
    }
    BOOL needOrder = (s.superview != host);
    if (!needOrder && scrollAnchor) {
        NSArray *subs = host.subviews;
        NSUInteger si = [subs indexOfObjectIdenticalTo:s];
        NSUInteger ai = [subs indexOfObjectIdenticalTo:scrollAnchor];
        if (si != NSNotFound && ai != NSNotFound && si + 1 != ai) needOrder = YES;
    } else if (!needOrder && gVFCapsuleBg && gVFCapsuleBg.superview == host) {
        NSArray *subs = host.subviews;
        NSUInteger si = [subs indexOfObjectIdenticalTo:s];
        NSUInteger bi = [subs indexOfObjectIdenticalTo:gVFCapsuleBg];
        if (si != NSNotFound && bi != NSNotFound && si < bi) needOrder = YES;
    }
    if (needOrder) {
        if (scrollAnchor) {
            [host insertSubview:s belowSubview:scrollAnchor];
        } else if (gVFCapsuleBg && gVFCapsuleBg.superview == host) {
            [host insertSubview:s aboveSubview:gVFCapsuleBg];
        } else if (s.superview != host) {
            [host insertSubview:s atIndex:0];
        }
    }
    s.frame = host.bounds;
    if (progress <= 0.001) {
        gVFDragScrimGen++;
        [s.layer removeAllAnimations];
        s.alpha = 0.0;
        s.hidden = YES;
        return;
    }
    gVFDragScrimGen++;
    [s.layer removeAllAnimations];
    s.hidden = NO;
    s.alpha = 0.18 * progress;
}

static void VFDragScrimFadeOut(void) {
    UIView *s = gVFDragScrim;
    if (!s) return;
    gVFDragScrimGen++;
    NSInteger gen = gVFDragScrimGen;
    [s.layer removeAllAnimations];
    if (s.hidden || s.alpha <= 0.001) {
        s.alpha = 0.0;
        s.hidden = YES;
        return;
    }
    [UIView animateWithDuration:0.20 delay:0.0
                        options:(UIViewAnimationOptionCurveEaseOut |
                                 UIViewAnimationOptionBeginFromCurrentState |
                                 UIViewAnimationOptionAllowUserInteraction)
                     animations:^{
        s.alpha = 0.0;
    } completion:^(BOOL finished) {
        if (gen != gVFDragScrimGen) return;
        s.hidden = YES;
    }];
}

static void VFDragScrimReset(void) {
    UIView *s = gVFDragScrim;
    gVFDragScrimGen++;
    if (!s) return;
    [s.layer removeAllAnimations];
    s.alpha = 0.0;
    s.hidden = YES;
}

static void VFLoadPrefs(void) {
    NSDictionary *d = [NSDictionary dictionaryWithContentsOfFile:kVFPrefsPath];
    if (![d isKindOfClass:[NSDictionary class]]) d = nil;
    gEnabled = YES;
    gShowMemory = d[@"showMemory"] ? [d[@"showMemory"] boolValue] : NO;
    gShowCapsuleMemory = d[@"showCapsuleMemory"] ? [d[@"showCapsuleMemory"] boolValue] : YES;
    gShowClear = d[@"showClear"] ? [d[@"showClear"] boolValue] : YES;
    gShowCustomBg = d[@"customBg"] ? [d[@"customBg"] boolValue] : YES;
    gEnableLog = d[@"enableLog"] ? [d[@"enableLog"] boolValue] : NO;
    gVFVibrationEnabled = d[@"vibration"] ? [d[@"vibration"] boolValue] : YES;
    NSInteger dock = d[@"capsuleDock"] ? [d[@"capsuleDock"] integerValue] : 0;
    if (dock < 0 || dock > 2) dock = 0;
    gVFCapsuleDock = dock;
    gVFCapsuleSideRight = (gVFCapsuleDock != 2);
    NSInteger mode = VF_MODE_CAPSULE;
    if (d[@"mode"]) mode = [d[@"mode"] integerValue];
    if (mode < VF_MODE_GRID || mode > VF_MODE_CAPSULE) mode = VF_MODE_CAPSULE;
    gVFMode = mode;
    if (gVFMode == VF_MODE_GRID) gVFNativeScale = 0.3813;
    else if (gVFMode == VF_MODE_TIMELINE) gVFNativeScale = 0.420;
    else gVFNativeScale = 0.42;
    gVFAppLastUsed = [NSMutableDictionary dictionary];
    VFDiagLogf(@"boot prefs mode=%ld showMemory=%d showCapsuleMemory=%d showClear=%d customBg=%d capsuleDock=%ld vibration=%d",
              (long)gVFMode, gShowMemory ? 1 : 0, gShowCapsuleMemory ? 1 : 0,
              gShowClear ? 1 : 0, gShowCustomBg ? 1 : 0, (long)gVFCapsuleDock, gVFVibrationEnabled ? 1 : 0);
    id savedUsed = d[@"appLastUsed"];
    if ([savedUsed isKindOfClass:[NSDictionary class]]) {
        for (id k in (NSDictionary *)savedUsed) {
            id t = ((NSDictionary *)savedUsed)[k];
            if ([k isKindOfClass:[NSString class]] && [t isKindOfClass:[NSNumber class]]) {
                gVFAppLastUsed[k] = [NSDate dateWithTimeIntervalSince1970:[t doubleValue]];
            }
        }
    }
}

// 6.3.45: 偏好写盘放到串行后台队列，主线程只构造不可变字典快照。
static dispatch_queue_t VFPrefsWriteQueue(void) {
    static dispatch_queue_t q = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ q = dispatch_queue_create("com.vflow.prefs.write", DISPATCH_QUEUE_SERIAL); });
    return q;
}

static void VFSavePrefs(void) {
    NSMutableDictionary *used = [NSMutableDictionary dictionary];
    for (id k in gVFAppLastUsed) {
        id dt = gVFAppLastUsed[k];
        if ([k isKindOfClass:[NSString class]] && [dt isKindOfClass:[NSDate class]]) {
            used[k] = @([(NSDate *)dt timeIntervalSince1970]);
        }
    }
    NSDictionary *d = @{ @"showMemory": @(gShowMemory),
                         @"showCapsuleMemory": @(gShowCapsuleMemory),
                         @"showClear": @(gShowClear),
                         @"customBg": @(gShowCustomBg), @"enableLog": @(gEnableLog),
                         @"vibration": @(gVFVibrationEnabled),
                         @"mode": @(gVFMode), @"capsuleDock": @(gVFCapsuleDock),
                         @"appLastUsed": used ?: @{} };
    dispatch_async(VFPrefsWriteQueue(), ^{
        @autoreleasepool { [d writeToFile:kVFPrefsPath atomically:YES]; }
    });
}

static void VFStampAppLastUsed(NSString *bid, NSDate *when) {
    if (!bid.length) return;
    if (!when) when = [NSDate date];
    if (!gVFAppLastUsed) gVFAppLastUsed = [NSMutableDictionary dictionary];
    gVFAppLastUsed[bid] = when;
    if (gVFAppLastUsed.count > 80) {
        NSArray *sorted = [gVFAppLastUsed keysSortedByValueUsingComparator:^NSComparisonResult(id a, id b) {
            return [(NSDate *)a compare:(NSDate *)b];
        }];
        NSUInteger drop = sorted.count - 60;
        for (NSUInteger i = 0; i < drop; i++) [gVFAppLastUsed removeObjectForKey:sorted[i]];
    }
    VFSavePrefs();
}

static NSString *VFMemoryString(void) {
    // 6.3.40: 总内存/主机端口/页大小只取一次，结果缓存 0.8s，避免布局期间高频 syscall 与端口引用累积。
    static uint64_t totalMem = 0;
    static vm_size_t pageSize = 0;
    static double lastAt = 0.0;
    static NSString *lastText = nil;
    double now = CFAbsoluteTimeGetCurrent();
    if (lastText && now - lastAt < 0.8) return lastText;
    if (totalMem == 0) {
        size_t sz = sizeof(totalMem);
        if (sysctlbyname("hw.memsize", &totalMem, &sz, NULL, 0) != 0 || totalMem == 0) {
            totalMem = [NSProcessInfo processInfo].physicalMemory;
        }
    }
    if (pageSize == 0) {
        mach_port_t tmp = mach_host_self();
        if (tmp != MACH_PORT_NULL) {
            if (host_page_size(tmp, &pageSize) != KERN_SUCCESS) pageSize = 0;
            mach_port_deallocate(mach_task_self(), tmp);
        }
    }
    uint64_t available = 0;
    mach_port_t hostPort = mach_host_self();
    if (hostPort != MACH_PORT_NULL && pageSize > 0) {
        vm_statistics64_data_t vmstat;
        mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
        if (host_statistics64(hostPort, HOST_VM_INFO64, (host_info64_t)&vmstat, &count) == KERN_SUCCESS) {
            uint64_t pages = (uint64_t)vmstat.free_count + (uint64_t)vmstat.inactive_count +
                             (uint64_t)vmstat.speculative_count + (uint64_t)vmstat.purgeable_count;
            available = pages * (uint64_t)pageSize;
        }
    }
    if (hostPort != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), hostPort);
    lastAt = now;
    lastText = [NSString stringWithFormat:@"%.1f G 可用 | %.1f G",
                (double)available / 1073741824.0, (double)totalMem / 1073741824.0];
    return lastText;
}

static id VFCoordinator(void) {
    Class cls = NSClassFromString(@"SBMainSwitcherControllerCoordinator");
    SEL sel = NSSelectorFromString(@"sharedInstance");
    if (!cls || ![cls respondsToSelector:sel]) return nil;
    return ((id (*)(id, SEL))objc_msgSend)(cls, sel);
}

// Authoritative "is the switcher actually presented to the user" signal: SpringBoard's
// own coordinator state (the switcher view/window is cached after a dismiss, so looking
// at subviews alone gives false positives).
static BOOL VFAuthSwitcherVisible(UIView *host) {
    id coord = VFCoordinator();
    BOOL responded = NO;
    BOOL visible = NO;
    if (coord) {
        // 6.4.8: 恢复兼容选择器 OR 判定。不同 iOS 过渡阶段各私有查询口径不同，
        // 6.4.7 改成只取第一个 responder 后，慢速上滑会出现 switcher 已可见但 auth=0，导致控件组不揭示。
        NSArray *sels = @[@"isAnySwitcherVisible", @"isAppSwitcherVisible", @"isMainSwitcherVisible",
                          @"switcherIsVisible", @"isSwitcherVisible", @"switcherVisible"];
        for (NSString *sn in sels) {
            SEL sel = NSSelectorFromString(sn);
            if ([coord respondsToSelector:sel]) {
                responded = YES;
                BOOL v = ((BOOL (*)(id, SEL))objc_msgSend)(coord, sel);
                if (v) visible = YES;
            }
        }
    }
    BOOL keyWinSwitcher = NO;
    Class uiApp = NSClassFromString(@"UIApplication");
    id app = uiApp ? ((id (*)(id, SEL))objc_msgSend)(uiApp, @selector(sharedApplication)) : nil;
    if (app && [app respondsToSelector:NSSelectorFromString(@"keyWindow")]) {
        UIWindow *kw = ((id (*)(id, SEL))objc_msgSend)(app, @selector(keyWindow));
        if (kw && host && kw == host.window) keyWinSwitcher = YES;
        if (!keyWinSwitcher) {
            NSString *kcn = NSStringFromClass([kw class]);
            NSString *krcn = NSStringFromClass([kw.rootViewController class]);
            keyWinSwitcher = ([kcn containsString:@"Switcher"] || [krcn containsString:@"Switcher"] ||
                              [kcn containsString:@"Fluid"]);
        }
    }
    return responded ? visible : keyWinSwitcher;
}

// True while the switcher is genuinely on screen and can be dismissed by us.
static BOOL VFSwitcherCanExit(void) {
    UIView *host = gVFHostView;
    if (!host) return NO;
    UIWindow *w = host.window;
    if (!w || w.hidden || w.alpha < 0.05) return NO;
    return VFAuthSwitcherVisible(host);
}
