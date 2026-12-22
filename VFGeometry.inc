// VFlow 5.0 module: VFGeometry.inc
// 职责：布局层（纯计算）：双列竖向网格几何、卡片尺寸与间距，单一数据源
// 注意：本文件由 Tweak.x 按依赖顺序包含，只通过共享契约与其它层交互。

#pragma mark - Layout (2-column vertical grid, single source of truth)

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
}

static CGFloat VFCurrentSafeTopInset(void) {
    // 4.55: never consult keyWindow here — it flips between app/switcher windows
    // while scrolling and made topInset jump up and down (visible card wobble).
    return gVFSafeTopInset;
}

static VFLayout VFLayoutMake(NSUInteger count, CGRect b, CGFloat nativeHeader, CGFloat scale) {
    VFLayout L;
    memset(&L, 0, sizeof(L));
    if (b.size.width < 1.0 || b.size.height < 1.0) b = [UIScreen mainScreen].bounds;
    if (b.size.width < 1.0 || b.size.height < 1.0) b = CGRectMake(0, 0, 375, 667);
    L.bounds = b;
    L.count = count;
    L.rows = (count + 1) / 2;
    L.fullW = b.size.width;
    L.fullH = b.size.height;
    if (!(scale > 0.15 && scale < 1.0)) scale = 0.3813;
    L.cellW = L.fullW * scale;
    L.cellH = L.fullH * scale;
    L.cardW = L.cellW;
    L.cardH = L.cellH;
    // 4.0.1 proportions: 2 columns of ~147pt, ~26pt gutter, ~27.5pt outer margins.
    L.marginX = 27.5;
    L.gapX = b.size.width - 2.0 * L.marginX - 2.0 * L.cellW;
    if (L.gapX < 14.0) {
        L.gapX = 14.0;
        L.marginX = (b.size.width - 2.0 * L.cellW - L.gapX) * 0.5;
    }
    L.gapY = 20.0;   // vgrid1: MIUI-style compact vertical row gap
    // 4.54: 74pt was tuned on 20pt status bar (SE3). Dynamic Island devices have
    // ~59pt top safe area; add the difference so the first row clears the island.
    CGFloat st = VFCurrentSafeTopInset();
    CGFloat extraTop = (st > 20.5) ? (st - 20.0) : 0.0;
    L.topInset = 54.0 + extraTop;   // vgrid1: fits 2 rows on 375x667 like nativegrid1
    L.bottomInset = 18.0;
    L.headerH = nativeHeader;
    if (!(L.headerH > 16.0) || L.headerH > 40.0) L.headerH = 26.0;
    L.rowPitch = L.headerH + L.cellH + L.gapY;
    if (L.rows == 0) {
        L.contentH = b.size.height;
    } else {
        L.contentH = L.topInset + (CGFloat)L.rows * L.rowPitch - L.gapY + L.bottomInset;
        if (L.contentH < b.size.height) L.contentH = b.size.height;
    }
    return L;
}

// Visible (already scaled by native transform) card rect used for ranges/hit testing.
static CGRect VFCellFrame(VFLayout L, NSUInteger index, CGFloat scrollY) {
    NSUInteger col = index % 2ULL;
    NSUInteger row = index / 2ULL;
    CGFloat x = L.bounds.origin.x + L.marginX + (CGFloat)col * (L.cellW + L.gapX);
    CGFloat y = L.bounds.origin.y + L.topInset + (CGFloat)row * L.rowPitch + L.headerH - scrollY;
    return CGRectMake(x, y, L.cellW, L.cellH);
}

// Modifier frame stays at native full-screen card size: SBFluidSwitcherItemContainer
// applies scaleForIndex: as a transform around the frame center, so position the
// full-size frame with its center on the grid cell center.
static CGRect VFCardFrame(VFLayout L, NSUInteger index, CGFloat scrollY) {
    CGRect cell = VFCellFrame(L, index, scrollY);
    CGFloat cx = CGRectGetMidX(cell);
    CGFloat cy = CGRectGetMidY(cell);
    return CGRectMake(cx - L.fullW * 0.5, cy - L.fullH * 0.5, L.fullW, L.fullH);
}

