// VFlow 7.0 module: geometry.inc
// 7.0.1 rewrite: generated from verified platform behavior with unified session layer.

// VFlow Unified module: VFGeometry.inc
// Three layout modes selected by gVFMode:
//   0 = 5.0 dual-column grid
//   1 = timeline staggered waterfall
//   2 = capsule two-card preview
#pragma mark - Layout (single source of truth)

// VFlow 6.4.4: pure-C geometry math shared by VFGeometry and host tests.
// 不依赖 UIKit / CoreGraphics，可直接用 cc 在主机编译测试。
#ifndef VF_GEOMETRY_PURE_INC
#define VF_GEOMETRY_PURE_INC

static inline long long VFGeoClampIndex(long long count, long long sel) {
    if (count <= 0) return 0;
    if (sel < 0) return 0;
    if (sel >= count) return count - 1;
    return sel;
}

// 胶囊在指定选中项下实际显示 1 或 2 张卡片。
static inline long long VFGeoDisplayedCount(long long count, long long sel) {
    if (count <= 0) return 0;
    long long s = VFGeoClampIndex(count, sel);
    return (s + 1 < count) ? 2 : 1;
}

// 横屏包装层 bounds 修正：竖屏宽高先互换；若高度超过物理竖屏宽则收紧。
static inline void VFGeoNormalizeLandscapeSize(double *w, double *h, double screenW, double screenH, int landscape) {
    if (!w || !h) return;
    double W = *w, H = *h;
    if (landscape && W < H) {
        double t = W;
        W = H;
        H = t;
    }
    if (landscape && screenW < screenH && H > screenW) H = screenW;
    *w = W;
    *h = H;
}

// 双列/时间线通用：先按左右留白算卡片间距；不足最小间距时固定间距并重新居中。
static inline double VFGeoGapForWidth(double width, double cellW, double margin, double minGap, double *marginOut) {
    double gap = width - 2.0 * margin - 2.0 * cellW;
    double m = margin;
    if (gap < minGap) {
        gap = minGap;
        m = (width - 2.0 * cellW - gap) * 0.5;
    }
    if (marginOut) *marginOut = m;
    return gap;
}

static inline double VFGeoGridContentHeight(long long rows, double topInset, double rowPitch,
                                            double gapY, double bottomInset, double minHeight) {
    if (rows <= 0) return minHeight;
    double h = topInset + (double)rows * rowPitch - gapY + bottomInset;
    return (h < minHeight) ? minHeight : h;
}

// 胶囊/侧栏不参与当前显示的卡片统一移到屏外固定占位位置。
static inline double VFGeoPlaceholderX(double cellW) {
    return -4000.0 - cellW;
}

#endif

typedef struct {
    CGRect bounds;
    NSUInteger count;
    NSUInteger rows;
    CGFloat cardW;
    CGFloat cardH;
    CGFloat cellW;
    CGFloat cellH;
    CGFloat fullW;
    CGFloat fullH;
    CGFloat headerH;
    CGFloat gapX;
    CGFloat gapY;
    CGFloat marginX;
    CGFloat topInset;
    CGFloat bottomInset;
    CGFloat rowPitch;
    CGFloat staggerY;
    CGFloat contentH;
} VFLayout;

static NSUInteger VFRecentAppCount(void) {
    id coord = VFCoordinator();
    if (!coord) return 0;
    SEL sel = VFRecentAppLayoutsSelector();
    if (![coord respondsToSelector:sel]) return 0;
    NSArray *layouts = ((id (*)(id, SEL))objc_msgSend)(coord, sel);
    return [layouts isKindOfClass:[NSArray class]] ? layouts.count : 0;
}

static void VFCaptureSafeTopInset(UIView *host) {
    if (!host || gVFSafeTopInsetLocked) return;
    CGFloat st = 0.0;
    if (@available(iOS 11.0, *)) {
        st = host.safeAreaInsets.top;
        if (host.window && host.window.safeAreaInsets.top > st) st = host.window.safeAreaInsets.top;
    }
    if (st > 0.5 && st < 120.0) {
        gVFSafeTopInset = st;
        gVFSafeTopInsetLocked = YES;
    }
    CGFloat sb = 0.0;
    if (@available(iOS 11.0, *)) {
        sb = host.safeAreaInsets.bottom;
        if (host.window && host.window.safeAreaInsets.bottom > sb) sb = host.window.safeAreaInsets.bottom;
    }
    if (sb > 0.5 && sb < 60.0) gVFSafeBottomInset = sb;
}

static CGFloat VFCurrentSafeTopInset(void) {
    return gVFSafeTopInset;
}

static CGFloat VFResolvedSafeTopInset(UIView *host) {
    CGFloat st = gVFSafeTopInset;
    if (st < 1.0 && host) {
        if (@available(iOS 11.0, *)) {
            st = host.safeAreaInsets.top;
            if (st < 1.0 && host.window) st = host.window.safeAreaInsets.top;
        }
    }
    return st;
}

static CGFloat VFScaleForIndex(NSUInteger index) {
    if (VFCapsuleSideMode()) return gVFCapsuleCardScale;
    if (gVFMode != VF_MODE_TIMELINE) return gVFNativeScale;
    if (gVFLayoutLandscape) {
        if (index == 0) return 0.455;
        if (index == 1) return 0.445;
        NSUInteger step = (index > 2) ? (index - 2) : 0;
        if (step > 7) step = 7;
        return 0.435 - (CGFloat)step * 0.0025;
    }
    if (index == 0) return 0.420;
    if (index == 1) return 0.405;
    NSUInteger step = (index > 2) ? (index - 2) : 0;
    if (step > 7) step = 7;
    return 0.392 - (CGFloat)step * 0.0025;
}

static CGSize VFCellSize(VFLayout L, NSUInteger index) {
    if (gVFMode == VF_MODE_TIMELINE) {
        CGFloat s = VFScaleForIndex(index);
        CGFloat hScale = gVFLayoutLandscape ? (index == 0 ? 0.265 : 0.255) : s;
        return CGSizeMake(L.fullW * s, L.fullH * hScale);
    }
    return CGSizeMake(L.cellW, L.cellH);
}

static NSUInteger VFDisplayedCountFor(NSUInteger count, NSInteger sel) {
    return (NSUInteger)VFGeoDisplayedCount((long long)count, (long long)sel);
}

static NSInteger VFClampedSelected(NSUInteger count) {
    NSInteger sel = (NSInteger)VFGeoClampIndex((long long)count, (long long)gVFSelectedIndex);
    gVFSelectedIndex = sel;
    return sel;
}

static CGRect VFCellFrame(VFLayout L, NSUInteger index, CGFloat scrollY);

// 横/竖屏状态探测：1=横屏、0=竖屏、-1=无法确定（交给视图/screen bounds 兜底）。
// 7.0.7 perf P0-1：独立成函数，供几何缓存键与 VFDecideLandscapeOrientation 共用，
// 保证缓存命中判断与真实布局使用完全相同的方向优先级。
static int VFProbeOrientationState(void) {
    @try {
        UIInterfaceOrientation so = [[UIApplication sharedApplication] statusBarOrientation];
        if (UIInterfaceOrientationIsLandscape(so)) return 1;
        if (UIInterfaceOrientationIsPortrait(so)) return 0;
    } @catch (__unused NSException *e) {}
    @try {
        UIDeviceOrientation dev = [UIDevice currentDevice].orientation;
        if (UIDeviceOrientationIsLandscape(dev)) return 1;
        if (UIDeviceOrientationIsPortrait(dev)) return 0;
    } @catch (__unused NSException *e) {}
    return -1;
}

// 横/竖屏决策：包装层 bounds 可能仍是竖屏尺寸，不能只按 b 的宽高判断；先看状态栏方向，
// 再看设备方向，最后才退回视图/screen bounds。
static BOOL VFDecideLandscapeOrientation(CGRect b, UIView *view) {
    int probe = VFProbeOrientationState();
    if (probe >= 0) return probe == 1;
    if (view && view.bounds.size.width > view.bounds.size.height) return YES;
    if (b.size.width > b.size.height) return YES;
    return NO;
}

static VFLayout VFLayoutMake(NSUInteger count, CGRect b, CGFloat nativeHeader, CGFloat scale) {
    VFLayout L;
    memset(&L, 0, sizeof(L));
    if (b.size.width < 1.0 || b.size.height < 1.0) b = [UIScreen mainScreen].bounds;
    if (b.size.width < 1.0 || b.size.height < 1.0) b = CGRectMake(0, 0, 375, 667);
    CGSize screenSize = [UIScreen mainScreen].bounds.size;
    CGRect rawB = b;
    BOOL landscape = VFDecideLandscapeOrientation(b, gVFHostView);
    // 仅横屏：包装层若仍给竖屏宽高，才交换为横屏 bounds；竖屏保持原 bounds 不动。
    // 横屏时部分 SpringBoard 包装层仍给出近正方形/竖屏高度；按本机竖屏宽收紧。
    double normW = b.size.width, normH = b.size.height;
    VFGeoNormalizeLandscapeSize(&normW, &normH, screenSize.width, screenSize.height, landscape ? 1 : 0);
    if (normW != b.size.width || normH != b.size.height) {
        b.size = CGSizeMake(normW, normH);
    }
    gVFLayoutLandscape = landscape;
    if (VFDiagActive()) {
        @try {
            static NSString *lastOrientKey = nil;
            UIInterfaceOrientation so = [[UIApplication sharedApplication] statusBarOrientation];
            UIDeviceOrientation dev = [UIDevice currentDevice].orientation;
            // 避免每次布局都构造字符串并刷屏写盘。
            NSString *key = [NSString stringWithFormat:@"%d|%ld|%ld|%.1fx%.1f",
                             (int)landscape, (long)so, (long)dev, screenSize.width, screenSize.height];
            if (![key isEqualToString:lastOrientKey]) {
                lastOrientKey = [key copy];
                VFDiagLogf(@"VF-ORIENT landscape=%d app=%ld device=%ld raw=(%.1f,%.1f) bounds=(%.1f,%.1f) screen=(%.1fx%.1f)",
                          (int)landscape, (long)so, (long)dev, rawB.size.width, rawB.size.height,
                          b.size.width, b.size.height, screenSize.width, screenSize.height);
            }
        } @catch (__unused NSException *e) {}
    }
    L.bounds = b;
    L.count = count;
    L.fullW = b.size.width;
    L.fullH = b.size.height;
    L.headerH = nativeHeader;
    if (!(L.headerH > 16.0) || L.headerH > 40.0) L.headerH = 26.0;
    CGFloat st = VFCurrentSafeTopInset();
    CGFloat extraTop = (st > 20.5) ? (st - 20.0) : 0.0;
    CGFloat safeBot = (gVFSafeBottomInset > 0.5) ? gVFSafeBottomInset : 0.0;
    if (landscape) scale = (gVFMode == VF_MODE_CAPSULE) ? 0.360 : (gVFMode == VF_MODE_TIMELINE) ? 0.400 : 0.340;

    if (VFCapsuleSideMode()) {
        // 底部图标栏的原胶囊基线完全不走这里。
        NSInteger sel = VFClampedSelected(count);
        NSUInteger shown = VFDisplayedCountFor(count, sel);
        L.rows = shown;
        BOOL capsuleLandscape = landscape || (screenSize.width > screenSize.height);
        CGFloat W = b.size.width, H = b.size.height;
        CGFloat resolvedTop = VFResolvedSafeTopInset(gVFHostView);
        CGFloat sTop = (resolvedTop > 1.0) ? resolvedTop : 20.0;
        CGFloat sBot = (gVFSafeBottomInset > 0.5) ? gVFSafeBottomInset : 0.0;
        CGFloat hintY = MAX(6.0, sTop + 4.0);
        if (W > H) {
            CGFloat edgeY = MAX(4.0, H * 0.016);
            if (edgeY < hintY) hintY = edgeY;
        }
        CGFloat headerSpace = (L.headerH > 16.0 && L.headerH <= 40.0) ? L.headerH : 26.0;
        L.headerH = headerSpace;
        CGFloat bottomGap = MAX(10.0, H * 0.016);
        CGFloat bottomBound = H - sBot - bottomGap;
        CGFloat cardTopMin = hintY + 18.0 + 6.0 + headerSpace;
        CGFloat topInset = MAX(sTop + 30.0, cardTopMin - headerSpace);
        CGFloat baseCardTop = topInset + headerSpace;
        CGFloat gapY = MAX(headerSpace + 20.0, H * (capsuleLandscape ? 0.045 : 0.036));
        CGFloat availH = bottomBound - baseCardTop;
        CGFloat fitScale = (availH - gapY) / 2.0 / MAX(H, 1.0);
        CGFloat sc = MIN(kVFCapsuleSideCardScale, fitScale);
        if (sc < 0.22) sc = 0.22;
        CGFloat maxCardW = W - 2.0 * (kVFCapsuleSideBarW + 12.0);
        if (maxCardW < 80.0) maxCardW = MAX(80.0, W - 24.0);
        if (sc * W > maxCardW) sc = maxCardW / MAX(W, 1.0);
        CGFloat cellW = W * sc;
        CGFloat cellH = H * sc;
        gVFCapsuleCardScale = sc;
        CGFloat blockH = 2.0 * cellH + gapY;
        CGFloat freeH = (bottomBound - baseCardTop) - blockH;
        if (freeH > 0.0) topInset += freeH * 0.5;
        L.cellW = cellW;
        L.cellH = cellH;
        L.cardW = cellW;
        L.cardH = cellH;
        // 卡片朝图标栏反方向让位，在卡片与图标栏之间留出竖排 ✕/内存的控制走廊。
        CGFloat centeredX = (W - cellW) * 0.5;
        CGFloat wantCorridor = kVFCapsuleSideCorridorW;
        BOOL sideRight = (gVFCapsuleDock != 2);
        CGFloat corridorNow = sideRight
            ? ((W - kVFCapsuleSideBarEdge - kVFCapsuleSideBarW) - (centeredX + cellW))
            : (centeredX - (kVFCapsuleSideBarEdge + kVFCapsuleSideBarW));
        CGFloat shift = MAX(0.0, wantCorridor - corridorNow);
        CGFloat maxShift = MAX(0.0, centeredX - 30.0);
        if (shift > maxShift) shift = maxShift;
        L.marginX = sideRight ? (centeredX - shift) : (centeredX + shift);
        L.gapX = 0.0;
        L.gapY = gapY;
        L.topInset = topInset;
        L.bottomInset = 0.0;
        L.rowPitch = headerSpace + cellH + gapY;
        L.contentH = H;
        return L;
    }
    if (gVFMode == VF_MODE_CAPSULE) {
        NSInteger sel = VFClampedSelected(count);
        NSUInteger shown = VFDisplayedCountFor(count, sel);
        L.rows = shown;
        // 只收胶囊模式的物理横屏尺寸；双排/时间线仍走上面的基线参数，不随这里变化。
        BOOL capsuleLandscape = landscape || (screenSize.width > screenSize.height);
        BOOL boundsLandscape = b.size.width > b.size.height;
        CGFloat longSide = MAX(b.size.width, b.size.height);
        CGFloat shortSide = MIN(b.size.width, b.size.height);
        CGFloat physWRatio = capsuleLandscape ? 0.38 : 0.42;
        CGFloat physHRatio = capsuleLandscape ? 0.34 : 0.42;
        CGFloat physW = longSide * physWRatio;
        CGFloat physH = shortSide * physHRatio;
        if (boundsLandscape) {
            L.cellW = physW;
            L.cellH = physH;
        } else {
            // 部分包装层仍给竖屏 bounds，父级旋转后宿主 x/y 与物理宽高互换。
            L.cellW = physH;
            L.cellH = physW;
        }
        if (!(scale > 0.15 && scale < 1.0)) scale = capsuleLandscape ? physWRatio : 0.42;
        L.cardW = physW;
        L.cardH = physH;
        if (capsuleLandscape) {
            // 横屏按宿主宽/短边计算卡片间距和两侧留白，避免按当前机型固定坐标；
            // 间距先按比例取，余量不足时只落到安全最小值。
            CGFloat sideBase = boundsLandscape ? L.fullW : shortSide;
            L.gapX = MAX(8.0, sideBase * 0.07);
            L.marginX = MAX(8.0, sideBase * 0.05);
        } else {
            L.marginX = 18.0;
            L.gapX = b.size.width - 2.0 * L.marginX - 2.0 * L.cellW;
        }
        if (L.gapX < 8.0) L.gapX = 8.0;
        L.gapY = 0.0;
        CGFloat safeTop = (gVFSafeTopInset > 1.0) ? gVFSafeTopInset : 20.0;
        CGFloat safeBot = (gVFSafeBottomInset > 0.5) ? gVFSafeBottomInset : 16.0;
        CGFloat barH = 72.0;
        CGFloat bottomGap = MAX(8.0, L.fullH * 0.012);
        CGFloat barY = L.fullH - safeBot - bottomGap - barH;
        CGFloat arrowY = barY - 23.0;
        CGFloat bottomBound = arrowY - 12.0;
        CGFloat topBound = MAX(safeTop + 44.0, L.fullH * 0.11);
        CGFloat controlGap = MAX(14.0, L.fullH * 0.022);
        CGFloat rowH = 34.0;
        CGFloat blockH = L.cellH + controlGap + rowH;
        CGFloat avail = MAX(blockH, bottomBound - topBound);
        CGFloat bias = 0.72;
        CGFloat blockTop = topBound + (avail - blockH) * bias;
        L.topInset = MAX(safeTop + 30.0, blockTop - L.headerH);
        L.bottomInset = 0.0;
        L.gapY = controlGap;
        L.rowPitch = L.headerH + L.cellH;
        L.contentH = L.fullH;
        return L;
    }

    if (gVFMode == VF_MODE_TIMELINE) {
        L.rows = (count + 1) / 2;
        if (!(scale > 0.15 && scale < 1.0)) scale = landscape ? 0.400 : 0.420;
        L.cellW = L.fullW * scale;
        L.cellH = L.fullH * (landscape ? 0.28 : scale);
        L.cardW = L.cellW;
        L.cardH = L.cellH;
        L.marginX = 12.0;
        double timelineMarginOut = L.marginX;
        L.gapX = VFGeoGapForWidth(b.size.width, L.cellW, L.marginX, 24.0, &timelineMarginOut);
        L.marginX = timelineMarginOut;
        if (L.marginX < 6.0) L.marginX = 6.0;
        L.gapY = landscape ? 10.0 : 18.0;
        L.topInset = (landscape ? 28.0 : 54.0) + extraTop;
        L.bottomInset = landscape ? 62.0 : 18.0 + safeBot;
        L.rowPitch = L.headerH + L.cellH + L.gapY;
        L.staggerY = L.rowPitch * (landscape ? 0.18 : 0.47);
        if (L.rows == 0) {
            L.contentH = b.size.height;
        } else {
            CGFloat maxBottom = L.topInset + L.headerH + L.cellH;
            NSUInteger start = (count > 6) ? (count - 6) : 0;
            for (NSUInteger i = start; i < count; i++) {
                CGRect cell = VFCellFrame(L, i, 0.0);
                if (CGRectGetMaxY(cell) > maxBottom) maxBottom = CGRectGetMaxY(cell);
            }
            L.contentH = maxBottom + L.bottomInset;
            if (L.contentH < b.size.height) L.contentH = b.size.height;
        }
        return L;
    }

    L.rows = (count + 1) / 2;
    if (!(scale > 0.15 && scale < 1.0)) scale = landscape ? 0.455 : 0.3813;
    L.cellW = L.fullW * scale;
    L.cellH = L.fullH * (landscape ? 0.265 : scale);
    L.cardW = L.cellW;
    L.cardH = L.cellH;
    // 横屏继续保持 6.2.26 已确认基线（10pt）不动。
    L.marginX = landscape ? 10.0 : 27.5;
    double gridMarginOut = L.marginX;
    L.gapX = VFGeoGapForWidth(b.size.width, L.cellW, L.marginX, 22.0, &gridMarginOut);
    L.marginX = gridMarginOut;
    L.gapY = landscape ? 8.0 : 20.0;
    L.topInset = (landscape ? 20.0 : 80.0) + extraTop;
    L.bottomInset = landscape ? 58.0 : 18.0 + safeBot;
    L.rowPitch = L.headerH + L.cellH + L.gapY;
    L.contentH = VFGeoGridContentHeight((long long)L.rows, L.topInset, L.rowPitch, L.gapY,
                                        L.bottomInset, b.size.height);
    return L;
}

static CGRect VFCellFrame(VFLayout L, NSUInteger index, CGFloat scrollY) {
    // 胶囊两种布局都不能承接双排/时间线遗留的外层滚动偏移，否则切换模式后卡片会被整体顶出屏幕。
    if (gVFMode == VF_MODE_CAPSULE) scrollY = 0.0;
    if (VFCapsuleSideMode()) {
        NSUInteger count = L.count;
        NSInteger sel = VFClampedSelected(count);
        NSUInteger shown = VFDisplayedCountFor(count, sel);
        BOOL topCard = (count > 0 && index == (NSUInteger)sel);
        BOOL bottomCard = (shown == 2 && index == (NSUInteger)sel + 1);
        if (!topCard && !bottomCard) {
            return CGRectMake(VFGeoPlaceholderX(L.cellW), -4000.0, L.cellW, L.cellH);
        }
        CGFloat x = L.bounds.origin.x + L.marginX;
        CGFloat y = L.bounds.origin.y + L.topInset + L.headerH - scrollY;
        if (bottomCard) y += L.cellH + L.gapY;
        return CGRectMake(x, y, L.cellW, L.cellH);
    }
    if (gVFMode == VF_MODE_CAPSULE) {
        NSUInteger count = L.count;
        NSInteger sel = VFClampedSelected(count);
        NSUInteger shown = VFDisplayedCountFor(count, sel);
        BOOL left = (count > 0 && index == (NSUInteger)sel);
        BOOL right = (shown == 2 && index == (NSUInteger)sel + 1);
        if (!left && !right) {
            return CGRectMake(VFGeoPlaceholderX(L.cellW), -4000.0, L.cellW, L.cellH);
        }
        CGFloat x = left
            ? L.bounds.origin.x + L.marginX
            : L.bounds.origin.x + L.bounds.size.width - L.marginX - L.cellW;
        CGFloat y = L.bounds.origin.y + L.topInset + L.headerH - scrollY;
        return CGRectMake(x, y, L.cellW, L.cellH);
    }
    if (gVFMode == VF_MODE_TIMELINE) {
        NSUInteger col = index % 2ULL;
        NSUInteger sideRow = index / 2ULL;
        CGSize size = VFCellSize(L, index);
        CGFloat axisX = CGRectGetMidX(L.bounds);
        CGFloat halfGap = L.gapX * 0.5;
        CGFloat x = (col == 0)
            ? (axisX - halfGap - size.width)
            : (axisX + halfGap);
        CGFloat y = L.bounds.origin.y + L.topInset + (CGFloat)sideRow * L.rowPitch + L.headerH - scrollY;
        if (col == 1) y += L.staggerY;
        return CGRectMake(x, y, size.width, size.height);
    }
    NSUInteger col = index % 2ULL;
    NSUInteger row = index / 2ULL;
    CGFloat x = L.bounds.origin.x + L.marginX + (CGFloat)col * (L.cellW + L.gapX);
    CGFloat y = L.bounds.origin.y + L.topInset + (CGFloat)row * L.rowPitch + L.headerH - scrollY;
    return CGRectMake(x, y, L.cellW, L.cellH);
}

// 避免瞬时保留的旧卡片容器被重新放回可见区域并与当前胶囊卡片重叠。
static CGRect VFCellPlaceholderFrame(VFLayout L) {
    return CGRectMake(VFGeoPlaceholderX(L.cellW), -4000.0, L.cellW, L.cellH);
}

static CGRect VFCardPlaceholderFrame(VFLayout L) {
    CGRect cell = VFCellPlaceholderFrame(L);
    CGFloat cx = CGRectGetMidX(cell);
    CGFloat cy = CGRectGetMidY(cell);
    return CGRectMake(cx - L.fullW * 0.5, cy - L.fullH * 0.5, L.fullW, L.fullH);
}

static CGRect VFCardFrame(VFLayout L, NSUInteger index, CGFloat scrollY) {
    CGRect cell = VFCellFrame(L, index, scrollY);
    CGFloat cx = CGRectGetMidX(cell);
    CGFloat cy = CGRectGetMidY(cell);
    return CGRectMake(cx - L.fullW * 0.5, cy - L.fullH * 0.5, L.fullW, L.fullH);
}

static NSRange VFDisplayedRange(NSUInteger count) {
    if (count == 0) return NSMakeRange(0, 0);
    if (gVFMode != VF_MODE_CAPSULE) return NSMakeRange(0, count);
    NSInteger sel = VFClampedSelected(count);
    NSUInteger shown = VFDisplayedCountFor(count, sel);
    return NSMakeRange((NSUInteger)sel, shown);
}
