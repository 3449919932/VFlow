// VFlow Unified module: VFGeometry.inc
// Three layout modes selected by gVFMode:
//   0 = 5.0 dual-column grid
//   1 = timeline staggered waterfall
//   2 = capsule two-card preview
#pragma mark - Layout (single source of truth)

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
    SEL sel = NSSelectorFromString(@"recentAppLayouts");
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

static CGFloat VFScaleForIndex(NSUInteger index) {
    if (gVFMode != VF_MODE_TIMELINE) return gVFNativeScale;
    if (index == 0) return 0.420;
    if (index == 1) return 0.405;
    NSUInteger step = (index > 2) ? (index - 2) : 0;
    if (step > 7) step = 7;
    return 0.392 - (CGFloat)step * 0.0025;
}

static CGSize VFCellSize(VFLayout L, NSUInteger index) {
    if (gVFMode == VF_MODE_TIMELINE) {
        CGFloat s = VFScaleForIndex(index);
        return CGSizeMake(L.fullW * s, L.fullH * s);
    }
    return CGSizeMake(L.cellW, L.cellH);
}

static NSUInteger VFDisplayedCountFor(NSUInteger count, NSInteger sel) {
    if (count == 0) return 0;
    if (sel < 0) sel = 0;
    if ((NSUInteger)sel >= count) sel = (NSInteger)count - 1;
    NSUInteger n = 1;
    if ((NSUInteger)sel + 1 < count) n = 2;
    return n;
}

static NSInteger VFClampedSelected(NSUInteger count) {
    if (count == 0) return 0;
    NSInteger sel = gVFSelectedIndex;
    if (sel < 0) sel = 0;
    if ((NSUInteger)sel >= count) sel = (NSInteger)count - 1;
    gVFSelectedIndex = sel;
    return sel;
}

static CGRect VFCellFrame(VFLayout L, NSUInteger index, CGFloat scrollY);

static VFLayout VFLayoutMake(NSUInteger count, CGRect b, CGFloat nativeHeader, CGFloat scale) {
    VFLayout L;
    memset(&L, 0, sizeof(L));
    if (b.size.width < 1.0 || b.size.height < 1.0) b = [UIScreen mainScreen].bounds;
    if (b.size.width < 1.0 || b.size.height < 1.0) b = CGRectMake(0, 0, 375, 667);
    L.bounds = b;
    L.count = count;
    L.fullW = b.size.width;
    L.fullH = b.size.height;
    L.headerH = nativeHeader;
    if (!(L.headerH > 16.0) || L.headerH > 40.0) L.headerH = 26.0;
    CGFloat st = VFCurrentSafeTopInset();
    CGFloat extraTop = (st > 20.5) ? (st - 20.0) : 0.0;

    if (gVFMode == VF_MODE_CAPSULE) {
        NSInteger sel = VFClampedSelected(count);
        NSUInteger shown = VFDisplayedCountFor(count, sel);
        L.rows = shown;
        if (!(scale > 0.15 && scale < 1.0)) scale = 0.42;
        L.cellW = L.fullW * scale;
        L.cellH = L.fullH * scale;
        L.cardW = L.cellW;
        L.cardH = L.cellH;
        L.marginX = 18.0;
        L.gapX = b.size.width - 2.0 * L.marginX - 2.0 * L.cellW;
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
        if (!(scale > 0.15 && scale < 1.0)) scale = 0.420;
        L.cellW = L.fullW * scale;
        L.cellH = L.fullH * scale;
        L.cardW = L.cellW;
        L.cardH = L.cellH;
        L.marginX = 12.0;
        L.gapX = b.size.width - 2.0 * L.marginX - 2.0 * L.cellW;
        if (L.gapX < 24.0) {
            L.gapX = 24.0;
            L.marginX = (b.size.width - 2.0 * L.cellW - L.gapX) * 0.5;
            if (L.marginX < 6.0) L.marginX = 6.0;
        }
        L.gapY = 18.0;
        L.topInset = 54.0 + extraTop;
        L.bottomInset = 18.0;
        L.rowPitch = L.headerH + L.cellH + L.gapY;
        L.staggerY = L.rowPitch * 0.47;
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

    // 5.0 dual-column grid
    L.rows = (count + 1) / 2;
    if (!(scale > 0.15 && scale < 1.0)) scale = 0.3813;
    L.cellW = L.fullW * scale;
    L.cellH = L.fullH * scale;
    L.cardW = L.cellW;
    L.cardH = L.cellH;
    L.marginX = 27.5;
    L.gapX = b.size.width - 2.0 * L.marginX - 2.0 * L.cellW;
    if (L.gapX < 14.0) {
        L.gapX = 14.0;
        L.marginX = (b.size.width - 2.0 * L.cellW - L.gapX) * 0.5;
    }
    L.gapY = 20.0;
    L.topInset = 54.0 + extraTop;
    L.bottomInset = 18.0;
    L.rowPitch = L.headerH + L.cellH + L.gapY;
    if (L.rows == 0) {
        L.contentH = b.size.height;
    } else {
        L.contentH = L.topInset + (CGFloat)L.rows * L.rowPitch - L.gapY + L.bottomInset;
        if (L.contentH < b.size.height) L.contentH = b.size.height;
    }
    return L;
}

static CGRect VFCellFrame(VFLayout L, NSUInteger index, CGFloat scrollY) {
    if (gVFMode == VF_MODE_CAPSULE) {
        NSUInteger count = L.count;
        NSInteger sel = VFClampedSelected(count);
        NSUInteger shown = VFDisplayedCountFor(count, sel);
        BOOL left = (count > 0 && index == (NSUInteger)sel);
        BOOL right = (shown == 2 && index == (NSUInteger)sel + 1);
        if (!left && !right) {
            return CGRectMake(-4000.0 - L.cellW, -4000.0, L.cellW, L.cellH);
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
