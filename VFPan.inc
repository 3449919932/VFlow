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
        VFDiagLog(@"CAP-HDR bounds=(%.1fx%.1f) win=(%.1fx%.1f) rel=(%.1fx%.1f) rot=(%.2f,%.2f)",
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

static void VFLoadPrefs(void) {
    NSDictionary *d = [NSDictionary dictionaryWithContentsOfFile:kVFPrefsPath];
    if (![d isKindOfClass:[NSDictionary class]]) d = nil;
    gEnabled = YES;
    gShowMemory = d[@"showMemory"] ? [d[@"showMemory"] boolValue] : NO;
    gShowCapsuleMemory = d[@"showCapsuleMemory"] ? [d[@"showCapsuleMemory"] boolValue] : YES;
    gShowClear = d[@"showClear"] ? [d[@"showClear"] boolValue] : YES;
    gShowCustomBg = d[@"customBg"] ? [d[@"customBg"] boolValue] : YES;
    gEnableLog = d[@"enableLog"] ? [d[@"enableLog"] boolValue] : YES;
    NSInteger mode = VF_MODE_CAPSULE;
    if (d[@"mode"]) mode = [d[@"mode"] integerValue];
    if (mode < VF_MODE_GRID || mode > VF_MODE_CAPSULE) mode = VF_MODE_CAPSULE;
    gVFMode = mode;
    if (gVFMode == VF_MODE_GRID) gVFNativeScale = 0.3813;
    else if (gVFMode == VF_MODE_TIMELINE) gVFNativeScale = 0.420;
    else gVFNativeScale = 0.42;
    gVFAppLastUsed = [NSMutableDictionary dictionary];
    VFDiagLog(@"boot prefs mode=%ld showMemory=%d showCapsuleMemory=%d showClear=%d customBg=%d",
              (long)gVFMode, gShowMemory ? 1 : 0, gShowCapsuleMemory ? 1 : 0,
              gShowClear ? 1 : 0, gShowCustomBg ? 1 : 0);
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
                         @"mode": @(gVFMode), @"appLastUsed": used ?: @{} };
    [d writeToFile:kVFPrefsPath atomically:YES];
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
    uint64_t total = 0;
    size_t sz = sizeof(total);
    if (sysctlbyname("hw.memsize", &total, &sz, NULL, 0) != 0 || total == 0) {
        total = [NSProcessInfo processInfo].physicalMemory;
    }
    uint64_t available = 0;
    mach_port_t host = mach_host_self();
    vm_size_t pageSize = 0;
    if (host_page_size(host, &pageSize) == KERN_SUCCESS) {
        vm_statistics64_data_t vmstat;
        mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
        if (host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vmstat, &count) == KERN_SUCCESS) {
            uint64_t pages = (uint64_t)vmstat.free_count + (uint64_t)vmstat.inactive_count +
                             (uint64_t)vmstat.speculative_count + (uint64_t)vmstat.purgeable_count;
            available = pages * (uint64_t)pageSize;
        }
    }
    return [NSString stringWithFormat:@"%.1f G 可用 | %.1f G",
            (double)available / 1073741824.0, (double)total / 1073741824.0];
}

static id VFCoordinator(void) {
    Class cls = NSClassFromString(@"SBMainSwitcherControllerCoordinator");
    if (!cls) return nil;
    return ((id (*)(id, SEL))objc_msgSend)(cls, NSSelectorFromString(@"sharedInstance"));
}

// Authoritative "is the switcher actually presented to the user" signal: SpringBoard's
// own coordinator state (the switcher view/window is cached after a dismiss, so looking
// at subviews alone gives false positives).
static BOOL VFAuthSwitcherVisible(UIView *host) {
    id coord = VFCoordinator();
    BOOL responded = NO;
    BOOL visible = NO;
    if (coord) {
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
