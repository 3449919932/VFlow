// VFlow 7.0 module: overlay.inc
// 7.0.1 rewrite: generated from verified platform behavior with unified session layer.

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
static CGFloat VFHeaderFitScore(UIView *v, CGRect cr, UIWindow *win) {
    if (!v || !win) return CGFLOAT_MAX;
    NSString *cn = NSStringFromClass([v class]);
    if (![cn containsString:@"ItemContainerHeaderView"]) return CGFLOAT_MAX;
    CGRect r = [v convertRect:v.bounds toView:win];
    if (r.size.width <= 4.0 || r.size.height <= 2.0) return CGFLOAT_MAX;
    BOOL xOverlap = (r.origin.x < CGRectGetMaxX(cr)) && (CGRectGetMaxX(r) > cr.origin.x);
    CGFloat gap = cr.origin.y - CGRectGetMaxY(r);
    if (!xOverlap || gap <= -25.0 || gap >= 80.0) return CGFLOAT_MAX;
    return fabs(r.origin.x - cr.origin.x) + fabs(gap);
}

static UIView *VFFindHeaderForCard(UIView *card, UIWindow *win) {
    if (!card || !win) return nil;
    CGRect cr = [card convertRect:card.bounds toView:win];
    UIView *best = nil;
    CGFloat bestScore = CGFLOAT_MAX;
    // 避免每次删卡滑动都遍历整窗最多 1500 个视图。
    UIView *anc = card.superview;
    for (int up = 0; up < 4 && anc && !best; up++) {
        NSMutableArray *stack = [NSMutableArray arrayWithObject:anc];
        int visited = 0;
        while (stack.count > 0 && visited < 240) {
            UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
            CGFloat sc = VFHeaderFitScore(v, cr, win);
            if (sc < bestScore) { bestScore = sc; best = v; }
            for (UIView *sub in v.subviews) [stack addObject:sub];
        }
        anc = anc.superview;
    }
    if (best) return best;
    // 回退：极少数布局把 header 放在更远的兄弟/包装层，保留整窗扫描但只作为兜底。
    NSMutableArray *stack = [NSMutableArray arrayWithObject:win];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        CGFloat sc = VFHeaderFitScore(v, cr, win);
        if (sc < bestScore) { bestScore = sc; best = v; }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return best;
}

// 7.0.7 perf P0-3: 外层 Switcher ScrollView 缓存。
// 原实现每次都从 window 根视图 BFS 最多 5000 个节点，而滚动/删卡/点击路径会反复调用。
// 缓存只在 window 根视图一致且缓存视图仍挂在同一 window 时命中；以下情况立即失效并重新全树查找：
//   - window/host 变化（viewWillAppear / viewDidAppear / 退场）
//   - 任一缓存视图脱离当前 window
//   - 上次查找结果为空（不缓存空结果，保证延迟创建的 scroll view 能被发现）
static __weak UIView *gVFOuterScrollCacheRoot = nil;
static NSHashTable *gVFOuterScrollCacheViews = nil;
static BOOL gVFOuterScrollCacheValid = NO;

static void VFInvalidateOuterScrollCache(void) {
    gVFOuterScrollCacheValid = NO;
    gVFOuterScrollCacheRoot = nil;
    if (gVFOuterScrollCacheViews) [gVFOuterScrollCacheViews removeAllObjects];
}

static BOOL VFOuterScrollCacheMatchesRoot(UIView *root) {
    if (!gVFOuterScrollCacheValid || !gVFOuterScrollCacheViews) return NO;
    if (gVFOuterScrollCacheRoot != root) return NO;
    NSArray *views = gVFOuterScrollCacheViews.allObjects;
    if (views.count == 0) return NO;
    for (UIView *v in views) {
        if (![v isKindOfClass:[UIScrollView class]]) return NO;
        if (v.window != root) return NO;
        if (!v.superview) return NO;
    }
    return YES;
}

// Outer grid scroll views (FluidSwitcherTouchPassThroughScrollView / AppSwitcherScrollView)
// that are NOT inside a card. There can be several; callers pick the one they need.
static NSArray *VFFindOuterScrolls(UIView *anyView) {
    if (!anyView) return @[];
    UIView *start = anyView.window ?: anyView;
    BOOL cacheable = (anyView.window != nil);
    if (cacheable && VFOuterScrollCacheMatchesRoot(start)) {
        NSArray *cached = gVFOuterScrollCacheViews.allObjects;
        if (cached.count > 0) return cached;
    }
    if (cacheable) VFInvalidateOuterScrollCache();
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
    if (cacheable && out.count > 0) {
        if (!gVFOuterScrollCacheViews) gVFOuterScrollCacheViews = [NSHashTable weakObjectsHashTable];
        else [gVFOuterScrollCacheViews removeAllObjects];
        for (UIView *v in out) [gVFOuterScrollCacheViews addObject:v];
        gVFOuterScrollCacheRoot = start;
        gVFOuterScrollCacheValid = YES;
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

// 7.1.0 perf P0-5: 优先只渲染目标 card 子树，避免每次拖拽/快甩都整窗 drawViewHierarchy。
// 卡片可能处于 SpringBoard 的缩放/旋转变换下，因此通过 convertPoint 取得 card.bounds -> window
// 的完整仿射变换，把卡片内容按屏幕上的实际位置/方向绘制进与卡片等大的位图；不改变后续圆角、
// 阴影、透明度与动画路径。
static BOOL VFCardHasBackdropOrBlur(UIView *card) {
    if (!card) return NO;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:card];
    int visited = 0;
    Class effectClass = NSClassFromString(@"UIVisualEffectView");
    while (stack.count > 0 && visited < 160) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        if (effectClass && [v isKindOfClass:effectClass]) return YES;
        NSString *cn = NSStringFromClass([v class]);
        if ([cn containsString:@"Backdrop"] || [cn containsString:@"BlurEffect"] ||
            [cn containsString:@"Vibrancy"] || [cn containsString:@"VisualEffect"]) return YES;
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return NO;
}

// 轻量空白/单色检测：私有快照层若在局部渲染路径下取不到像素，局部图会全透明或纯单色，
// 此时返回 NO 并自动回退整窗截图，保证卡片不会变空白。
static BOOL VFImageHasVisibleVariation(UIImage *img) {
    if (!img || !img.CGImage) return NO;
    enum { VF_SIDE = 12 };
    uint8_t buf[VF_SIDE * VF_SIDE * 4];
    memset(buf, 0, sizeof(buf));
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    if (!cs) return NO;
    CGContextRef ctx = CGBitmapContextCreate(buf, VF_SIDE, VF_SIDE, 8, VF_SIDE * 4, cs,
                                             kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) return NO;
    CGContextSetInterpolationQuality(ctx, kCGInterpolationLow);
    CGContextDrawImage(ctx, CGRectMake(0, 0, VF_SIDE, VF_SIDE), img.CGImage);
    CGContextRelease(ctx);
    uint8_t r0 = buf[0], g0 = buf[1], b0 = buf[2], a0 = buf[3];
    int opaque = (a0 > 4) ? 1 : 0;
    BOOL varied = NO;
    for (int i = 1; i < VF_SIDE * VF_SIDE; i++) {
        uint8_t r = buf[i * 4], g = buf[i * 4 + 1], b = buf[i * 4 + 2], a = buf[i * 4 + 3];
        if (a > 4) opaque++;
        if (abs((int)r - (int)r0) > 2 || abs((int)g - (int)g0) > 2 ||
            abs((int)b - (int)b0) > 2 || abs((int)a - (int)a0) > 2) {
            varied = YES;
        }
    }
    return (opaque >= (VF_SIDE * VF_SIDE) / 4 && varied);
}

static UIImage *VFCaptureCardImageLocal(UIView *card, UIWindow *win, CGRect rect, CGFloat scale) {
    if (!card || !win || !card.superview) return nil;
    if (CGRectIsEmpty(rect) || rect.size.width < 4.0 || rect.size.height < 4.0) return nil;
    if (scale < 1.0) scale = 1.0;
    CGRect b = card.bounds;
    if (CGRectIsEmpty(b) || b.size.width < 1.0 || b.size.height < 1.0) return nil;
    CGPoint p0 = [card convertPoint:CGPointMake(CGRectGetMinX(b), CGRectGetMinY(b)) toView:win];
    CGPoint p1 = [card convertPoint:CGPointMake(CGRectGetMinX(b) + 1.0, CGRectGetMinY(b)) toView:win];
    CGPoint p2 = [card convertPoint:CGPointMake(CGRectGetMinX(b), CGRectGetMinY(b) + 1.0) toView:win];
    CGAffineTransform t = CGAffineTransformMake(p1.x - p0.x, p1.y - p0.y,
                                                p2.x - p0.x, p2.y - p0.y,
                                                p0.x, p0.y);
    CGFloat det = t.a * t.d - t.b * t.c;
    if (!isfinite(det) || fabs(det) < 0.0001) return nil;
    // 局部路径会跳过卡片本身之外的窗口合成（外发光/原生卡片阴影由 overlay 自己重绘）。
    // 模糊/背景效果依赖 render server 合成，存在此类子视图时直接保留整窗路径。
    if (VFCardHasBackdropOrBlur(card)) return nil;
    UIImage *img = nil;
    @try {
        UIGraphicsImageRendererFormat *fmt = [UIGraphicsImageRendererFormat defaultFormat];
        fmt.scale = scale;
        fmt.opaque = NO;
        UIGraphicsImageRenderer *ren = [[UIGraphicsImageRenderer alloc]
            initWithBounds:CGRectMake(0.0, 0.0, rect.size.width, rect.size.height) format:fmt];
        img = [ren imageWithActions:^(UIGraphicsImageRendererContext *ctx) {
            CGContextRef c = ctx.CGContext;
            CGContextSaveGState(c);
            CGContextTranslateCTM(c, -rect.origin.x, -rect.origin.y);
            CGContextConcatCTM(c, t);
            CGContextClipToRect(c, b);
            [card drawViewHierarchyInRect:b afterScreenUpdates:NO];
            CGContextRestoreGState(c);
        }];
    } @catch (__unused NSException *e) { img = nil; }
    if (!img || !VFImageHasVisibleVariation(img)) return nil;
    return img;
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
    // captured. Drop it before screenshot instead of hiding and restoring it.
    NSMutableArray *hiddenExits = nil;
    for (UIView *sv in win.subviews) {
        if (objc_getAssociatedObject(sv, "VFlowExitOverlay") && !sv.hidden) {
            if (!hiddenExits) hiddenExits = [NSMutableArray array];
            [hiddenExits addObject:sv];
        }
    }
    for (UIView *sv in hiddenExits) {
        [sv.layer removeAllAnimations];
        sv.hidden = YES;
        sv.alpha = 0.0;
        [sv removeFromSuperview];
        objc_setAssociatedObject(sv, "VFlowExitOverlay", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    UIImage *localImg = VFCaptureCardImageLocal(card, win, rect, scale);
    UIImageView *cardView = nil;
    if (localImg) {
        cardView = [[UIImageView alloc] initWithImage:localImg];
        cardView.frame = CGRectMake(0.0, 0.0, rect.size.width, rect.size.height);
        cardView.userInteractionEnabled = NO;
    } else {
        UIImage *full = VFCaptureWindowImage(win);
        if (!full || !full.CGImage) return nil;
        cardView = VFCropImageView(full, rect, rect, scale);
    }
    if (!cardView) return nil;
    CGFloat rad = VFCardVisualCornerRadius(card, rect);
    cardView.layer.cornerRadius = rad;
    cardView.layer.masksToBounds = YES;

    UIView *container = [[UIView alloc] initWithFrame:rect];
    container.backgroundColor = [UIColor clearColor];
    container.userInteractionEnabled = NO;
    [container addSubview:cardView];
    if (rad > 0.3) {
        container.layer.shadowColor = [UIColor blackColor].CGColor;
        container.layer.shadowOpacity = 0.0;
        container.layer.shadowRadius = 7.0;
        container.layer.shadowOffset = CGSizeMake(0.0, 3.0);
        container.layer.shadowPath = [UIBezierPath bezierPathWithRoundedRect:container.bounds cornerRadius:rad].CGPath;
    }
    if (outHeader) *outHeader = header;
    return container;
}

// the icon and card always move together as one floating piece. Header is rendered
// on its own transparent background so no wallpaper patch travels with it.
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
    for (UIView *sv in hiddenExits) {
        [sv.layer removeAllAnimations];
        sv.hidden = YES;
        sv.alpha = 0.0;
        [sv removeFromSuperview];
        objc_setAssociatedObject(sv, "VFlowExitOverlay", nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    UIImage *localImg = VFCaptureCardImageLocal(card, win, cr, scale);
    UIImageView *cardView = nil;
    if (localImg) {
        cardView = [[UIImageView alloc] initWithImage:localImg];
        cardView.frame = CGRectMake(0.0, 0.0, cr.size.width, cr.size.height);
        cardView.userInteractionEnabled = NO;
    } else {
        UIImage *full = VFCaptureWindowImage(win);
        if (!full || !full.CGImage) return nil;
        cardView = VFCropImageView(full, cr, unionRect, scale);
    }
    if (!cardView) return nil;
    CGFloat rad = VFCardVisualCornerRadius(card, cr);
    cardView.layer.cornerRadius = rad;
    cardView.layer.masksToBounds = YES;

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
        container.layer.shadowOpacity = 0.0f;
        container.layer.shadowRadius = 7.0;
        container.layer.shadowOffset = CGSizeMake(0.0, 3.0);
        container.layer.shadowPath = [UIBezierPath bezierPathWithRoundedRect:relCard cornerRadius:rad].CGPath;
    }
    if (outHeader) *outHeader = header;
    return container;
}

// 卡片滚动层之下，不拦截触摸；不引入模糊/截图，避免额外 GPU 与残影风险。
static __weak UIView *gVFDragScrim = nil;
static NSInteger gVFDragScrimGen = 0;
static BOOL gVFDragScrimOrdered = NO;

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
    if (!gVFDragScrimOrdered) {
        gVFDragScrimOrdered = YES;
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
    }
    if (s.superview != host) gVFDragScrimOrdered = NO;
    if (!CGRectEqualToRect(s.frame, host.bounds)) s.frame = host.bounds;
    if (progress <= 0.001) {
        gVFDragScrimOrdered = NO;
        gVFDragScrimGen++;
        [s.layer removeAllAnimations];
        s.alpha = 0.0;
        s.hidden = YES;
        return;
    }
    CGFloat wantAlpha = 0.18 * progress;
    if (!s.hidden && fabs(s.alpha - wantAlpha) < 0.0015) return;
    gVFDragScrimGen++;
    [s.layer removeAllAnimations];
    s.hidden = NO;
    s.alpha = wantAlpha;
}

static void VFDragScrimFadeOut(void) {
    UIView *s = gVFDragScrim;
    gVFDragScrimOrdered = NO;
    if (!s) return;
    gVFDragScrimGen++;
    NSInteger gen = gVFDragScrimGen;
    [s.layer removeAllAnimations];
    if (s.hidden || s.alpha <= 0.001) {
        s.alpha = 0.0;
        s.hidden = YES;
        return;
    }
    [UIView animateWithDuration:0.18 delay:0.0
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
    gVFDragScrimOrdered = NO;
    gVFDragScrimGen++;
    if (!s) return;
    [s.layer removeAllAnimations];
    s.alpha = 0.0;
    s.hidden = YES;
}

static void VFLoadPrefs(void) {
    // 旧逻辑每次重载 switcher 都重读 plist，而 VFSavePrefs 是异步写盘，
    // 可能读到旧文件并把刚切换的模式/停靠/最近使用顺序覆盖回去。
    static BOOL loaded = NO;
    if (loaded) return;
    loaded = YES;
    NSDictionary *d = [NSDictionary dictionaryWithContentsOfFile:kVFPrefsPath];
    if (![d isKindOfClass:[NSDictionary class]]) d = nil;
    gEnabled = YES;
    gShowMemory = d[@"showMemory"] ? [d[@"showMemory"] boolValue] : NO;
    gShowCapsuleMemory = d[@"showCapsuleMemory"] ? [d[@"showCapsuleMemory"] boolValue] : YES;
    gShowClear = d[@"showClear"] ? [d[@"showClear"] boolValue] : YES;
    gShowCustomBg = d[@"customBg"] ? [d[@"customBg"] boolValue] : YES;
    gEnableLog = d[@"enableLog"] ? [d[@"enableLog"] boolValue] : NO;
    BOOL vib = d[@"vibration"] ? [d[@"vibration"] boolValue] : YES;
    gVFVibrationEnabled = vib;
    // 旧版本只有一个“震动 + 哒哒音”总开关：首次迁移时沿用旧值，之后可分别开关。
    gVFSoundEnabled = d[@"sound"] ? [d[@"sound"] boolValue] : vib;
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
    VFDiagLogf(@"boot prefs mode=%ld showMemory=%d showCapsuleMemory=%d showClear=%d customBg=%d capsuleDock=%ld vibration=%d sound=%d",
              (long)gVFMode, gShowMemory ? 1 : 0, gShowCapsuleMemory ? 1 : 0,
              gShowClear ? 1 : 0, gShowCustomBg ? 1 : 0, (long)gVFCapsuleDock,
              gVFVibrationEnabled ? 1 : 0, gVFSoundEnabled ? 1 : 0);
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
                         @"sound": @(gVFSoundEnabled),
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

static SEL VFRecentAppLayoutsSelector(void) {
    static SEL sel = NULL;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ sel = NSSelectorFromString(@"recentAppLayouts"); });
    return sel;
}

static id VFCoordinator(void) {
    static Class cls = Nil;
    static SEL sel = NULL;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        cls = NSClassFromString(@"SBMainSwitcherControllerCoordinator");
        sel = NSSelectorFromString(@"sharedInstance");
    });
    if (!cls || !sel || ![cls respondsToSelector:sel]) return nil;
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
        static SEL sels[8];
        static int nsel = 0;
        static dispatch_once_t once;
        dispatch_once(&once, ^{
            NSArray *names = @[@"isAnySwitcherVisible", @"isAppSwitcherVisible", @"isMainSwitcherVisible",
                               @"switcherIsVisible", @"isSwitcherVisible", @"switcherVisible"];
            for (NSString *sn in names) {
                SEL sel = NSSelectorFromString(sn);
                if (sel && nsel < 8) sels[nsel++] = sel;
            }
        });
        for (int i = 0; i < nsel; i++) {
            SEL sel = sels[i];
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
