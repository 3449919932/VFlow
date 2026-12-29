// VFlow 7.0 module: switcher.inc
// 7.0.1 rewrite: generated from verified platform behavior with unified session layer.

// VFlow 5.0 module: VFModifiers.inc
// 职责：SwitcherModifier 适配层：SBMixedGridSwitcherModifier 几何覆盖与布局参数
// 注意：本文件由 Tweak.x 按依赖顺序包含，只通过共享契约与其它层交互。

#pragma mark - Modifier / scroll-view helpers

@interface SBMixedGridSwitcherModifier : NSObject
- (double)_cardCornerRadiusInSwitcher;
- (unsigned long long)_numberOfFullScreenAppLayouts;
- (unsigned long long)_numberOfFullScreenRows;
- (unsigned long long)_numberOfFullScreenColumns;
- (CGRect)_frameForIndex:(unsigned long long)index applyScrollViewContentOffset:(BOOL)apply;
- (CGRect)scaledFrameForIndex:(unsigned long long)index;
- (CGSize)_scaledCardSizeForIndex:(unsigned long long)index;
- (CGSize)fullScreenCardSize;
- (NSRange)rangeOfVisibleAppLayouts;
- (NSArray *)appLayouts;
- (BOOL)isIndexVisible:(unsigned long long)index;
- (BOOL)isIndexFullyVisible:(unsigned long long)index;
- (NSRange)_visibleAppLayoutRangeForContentOffset:(CGPoint)offset;
- (NSRange)_visibleAppLayoutRangeForContentOffset:(CGPoint)offset lastVisibleIndex:(unsigned long long)last;
- (unsigned long long)_numberOfOffScreenTrailingFullScreenCardsForContentOffset:(CGPoint)offset;
- (CGRect)_frameForIndex:(unsigned long long)index ignoringScrollOffset:(BOOL)ignoringScrollOffset;
- (CGRect)frameForIndex:(unsigned long long)index;
- (CGPoint)contentOffsetForIndex:(unsigned long long)index alignment:(long long)alignment;
- (double)scaleForIndex:(unsigned long long)index;
- (CGPoint)scrollViewContentOffset;
- (CGRect)switcherViewBounds;
- (double)_cardHeaderHeight;
- (unsigned long long)_indexOfLeadingCard;
@end

static NSUInteger VFModifierCount(SBMixedGridSwitcherModifier *m) {
    if ([m respondsToSelector:@selector(_numberOfFullScreenAppLayouts)]) {
        NSUInteger n = (NSUInteger)[m _numberOfFullScreenAppLayouts];
        if (n > 0) { gVFCachedCount = n; return n; }
    }
    return gVFCachedCount;
}

// 7.0.7 perf P0-1: VFLayoutFromModifier 是 SpringBoard 几何查询的最高频入口。
// VFLayoutMake 会读屏幕/方向/安全区并重建整份布局；滚动与动画期间相同输入会被连续查询多次。
// 这里用带完整输入键的小型缓存（4 槽，避免 grid 与 grid->Home modifier 交替时互相淘汰），
// 任一影响布局的输入变化都会自然 miss 并重新计算，不依赖任何猜测性失效时机。
#define VF_LAYOUT_CACHE_SLOTS 4
typedef struct {
    BOOL valid;
    uintptr_t modifier;
    CGRect bounds;
    CGRect hostBounds;
    CGRect screenBounds;
    CGFloat headerH;
    CGFloat nativeScale;
    CGFloat safeTop;
    CGFloat safeBottom;
    CGFloat resolvedSafeTop;
    NSUInteger count;
    NSInteger mode;
    NSInteger dock;
    NSInteger selectedIndex;
    NSInteger clampedSelectedIndex;
    int orientationProbe;
    VFLayout layout;
    BOOL layoutLandscape;
    CGFloat capsuleCardScale;
} VFLayoutCacheEntry;
static VFLayoutCacheEntry gVFLayoutCache[VF_LAYOUT_CACHE_SLOTS];
static NSUInteger gVFLayoutCacheNext = 0;

static BOOL VFLayoutCacheEntryMatches(const VFLayoutCacheEntry *e, uintptr_t modifier,
                                      CGRect bounds, CGRect hostBounds, CGRect screenBounds,
                                      CGFloat headerH, CGFloat nativeScale,
                                      CGFloat safeTop, CGFloat safeBottom, CGFloat resolvedSafeTop,
                                      NSUInteger count, NSInteger mode, NSInteger dock,
                                      NSInteger selectedIndex, int orientationProbe) {
    return e->valid
        && e->modifier == modifier
        && CGRectEqualToRect(e->bounds, bounds)
        && CGRectEqualToRect(e->hostBounds, hostBounds)
        && CGRectEqualToRect(e->screenBounds, screenBounds)
        && e->headerH == headerH
        && e->nativeScale == nativeScale
        && e->safeTop == safeTop
        && e->safeBottom == safeBottom
        && e->resolvedSafeTop == resolvedSafeTop
        && e->count == count
        && e->mode == mode
        && e->dock == dock
        && e->selectedIndex == selectedIndex
        && e->orientationProbe == orientationProbe;
}

static VFLayout VFLayoutFromModifier(SBMixedGridSwitcherModifier *m) {
    CGRect screen = [UIScreen mainScreen].bounds;
    CGRect b = CGRectZero;
    if ([m respondsToSelector:@selector(switcherViewBounds)]) b = [m switcherViewBounds];
    if (b.size.width < 1.0 || b.size.height < 1.0) b = screen;
    CGFloat hh = 26.0;
    if ([m respondsToSelector:@selector(_cardHeaderHeight)]) {
        CGFloat v = [m _cardHeaderHeight];
        if (v > 16.0 && v < 40.0) hh = v;
    }
    // Do NOT query [m scaleForIndex:] here: SpringBoard's implementation calls
    // _frameForIndex:applyScrollViewContentOffset:, which would recurse forever.
    if (gVFNativeScale <= 0.0) gVFNativeScale = (gVFMode == VF_MODE_TIMELINE) ? 0.420 : 0.392;

    NSUInteger count = VFModifierCount(m);
    UIView *host = gVFHostView;
    CGRect hostBounds = host ? host.bounds : CGRectZero;
    CGFloat safeTop = gVFSafeTopInset;
    CGFloat safeBottom = gVFSafeBottomInset;
    CGFloat resolvedSafeTop = VFCapsuleSideMode() ? VFResolvedSafeTopInset(host) : 0.0;
    NSInteger mode = (NSInteger)gVFMode;
    NSInteger dock = (NSInteger)gVFCapsuleDock;
    NSInteger selected = (NSInteger)gVFSelectedIndex;
    int probe = VFProbeOrientationState();
    uintptr_t modifierKey = (uintptr_t)(__bridge void *)m;

    for (NSUInteger i = 0; i < VF_LAYOUT_CACHE_SLOTS; i++) {
        VFLayoutCacheEntry *e = &gVFLayoutCache[i];
        if (!VFLayoutCacheEntryMatches(e, modifierKey, b, hostBounds, screen, hh,
                                       gVFNativeScale, safeTop, safeBottom, resolvedSafeTop,
                                       count, mode, dock, selected, probe)) continue;
        // VFLayoutMake 会写入这些全局状态；命中缓存时按同一次布局的结果原样恢复。
        gVFLayoutLandscape = e->layoutLandscape;
        gVFCapsuleCardScale = e->capsuleCardScale;
        if (gVFMode == VF_MODE_CAPSULE) gVFSelectedIndex = e->clampedSelectedIndex;
        return e->layout;
    }

    VFLayout L = VFLayoutMake(count, b, hh, gVFNativeScale);
    VFLayoutCacheEntry *slot = &gVFLayoutCache[gVFLayoutCacheNext];
    gVFLayoutCacheNext = (gVFLayoutCacheNext + 1) % VF_LAYOUT_CACHE_SLOTS;
    memset(slot, 0, sizeof(*slot));
    slot->valid = YES;
    slot->modifier = modifierKey;
    slot->bounds = b;
    slot->hostBounds = hostBounds;
    slot->screenBounds = screen;
    slot->headerH = hh;
    slot->nativeScale = gVFNativeScale;
    slot->safeTop = safeTop;
    slot->safeBottom = safeBottom;
    slot->resolvedSafeTop = resolvedSafeTop;
    slot->count = count;
    slot->mode = mode;
    slot->dock = dock;
    // 记录本次真实布局前的原始选中值；下一次调用若仍越界会再走一次计算并夹紧。
    slot->selectedIndex = selected;
    slot->clampedSelectedIndex = (NSInteger)gVFSelectedIndex;
    slot->orientationProbe = probe;
    slot->layout = L;
    slot->layoutLandscape = gVFLayoutLandscape;
    slot->capsuleCardScale = gVFCapsuleCardScale;
    return L;
}

// vgrid1: read the live vertical scroll offset from SpringBoard's own scroll view.
static CGFloat VFCurrentOffsetY(SBMixedGridSwitcherModifier *m) {
    if ([m respondsToSelector:@selector(scrollViewContentOffset)]) {
        CGPoint p = [m scrollViewContentOffset];
        return p.y;
    }
    return 0.0;
}

static NSRange VFVisibleRangeForOffset(SBMixedGridSwitcherModifier *m, CGPoint offset) {
    VFLayout L = VFLayoutFromModifier(m);
    NSUInteger arrCount = L.count;
    SEL appSel = @selector(appLayouts);
    if ([m respondsToSelector:appSel]) {
        id arrobj = ((id (*)(id, SEL))objc_msgSend)(m, appSel);
        if ([arrobj isKindOfClass:[NSArray class]]) {
            NSUInteger c = [(NSArray *)arrobj count];
            if (c < arrCount) arrCount = c;
        }
    }
    if (arrCount == 0 || L.count == 0) return NSMakeRange(0, 0);
    if (gVFMode == VF_MODE_CAPSULE) {
        NSRange r = VFDisplayedRange(MIN(L.count, arrCount));
        if (r.location >= arrCount) return NSMakeRange(0, 0);
        if (r.location + r.length > arrCount) r.length = arrCount - r.location;
        return r;
    }
    CGFloat viewTop = offset.y;
    CGFloat viewBottom = viewTop + L.bounds.size.height;
    NSInteger first = -1;
    NSInteger last = -1;
    if (gVFMode == VF_MODE_TIMELINE) {
        for (NSUInteger i = 0; i < L.count; i++) {
            CGRect cell = VFCellFrame(L, i, 0.0);
            CGFloat rTop = CGRectGetMinY(cell);
            CGFloat rBot = CGRectGetMaxY(cell);
            if (rBot > viewTop - 2.0 && rTop < viewBottom + 2.0) {
                if (first < 0) first = (NSInteger)i;
                last = (NSInteger)i;
            }
        }
    } else {
        for (NSUInteger r = 0; r < L.rows; r++) {
            CGFloat rTop = L.bounds.origin.y + L.topInset + (CGFloat)r * L.rowPitch;
            CGFloat rBot = rTop + L.headerH + L.cellH;
            if (rBot > viewTop - 2.0 && rTop < viewBottom + 2.0) {
                NSUInteger i0 = r * 2;
                if (i0 >= L.count) break;
                NSUInteger i1 = (i0 + 1 < L.count) ? (i0 + 1) : (L.count - 1);
                if (first < 0) first = (NSInteger)i0;
                last = (NSInteger)i1;
            }
        }
    }
    if (first < 0 || last < first) return NSMakeRange(0, 0);
    if ((NSUInteger)first >= arrCount) return NSMakeRange(0, 0);
    if ((NSUInteger)last >= arrCount) last = (NSInteger)arrCount - 1;
    if (last < first) return NSMakeRange(0, 0);
    return NSMakeRange((NSUInteger)first, (NSUInteger)(last - first + 1));
}

static BOOL VFIsSwitcherScrollView(UIScrollView *sv) {
    if (!sv) return NO;
    if (objc_getAssociatedObject(sv, "VFlowCapsuleBarScroll")) return NO;
    if (objc_getAssociatedObject(sv, "VFlowHUD")) return NO;
    if (VFViewIsInCard(sv, nil)) return NO;    // scroll views inside a card snapshot are not the grid
    static Class sc = Nil;
    static Class pt = Nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        sc = NSClassFromString(@"SBAppSwitcherScrollView");
        pt = NSClassFromString(@"SBFluidSwitcherTouchPassThroughScrollView");
    });
    if (sc && [sv isKindOfClass:sc]) return YES;
    if (pt && [sv isKindOfClass:pt]) return YES;
    UIView *v = sv.superview;
    for (int i = 0; i < 5 && v; i++) {
        NSString *cn = NSStringFromClass([v class]);
        if ([cn containsString:@"Switcher"]) return YES;
        v = v.superview;
    }
    return NO;
}

// vgrid1: grid content height = rows * rowPitch + insets.
static CGSize VFGridContentSize(void) {
    CGRect b = gVFHostView ? gVFHostView.bounds : [UIScreen mainScreen].bounds;
    if (b.size.width < 1.0 || b.size.height < 1.0) b = [UIScreen mainScreen].bounds;
    if (gVFMode == VF_MODE_CAPSULE) return b.size;
    NSUInteger count = gVFCachedCount;
    if (count == 0) return b.size;
    VFLayout L = VFLayoutMake(count, b, 26.0, gVFNativeScale);
    return CGSizeMake(L.bounds.size.width, L.contentH);
}


#pragma mark - Layout settings helpers

static double CardScaleTargetForStyle(void) {
    switch (cardStyle) {
        case 0: return 0.30;
        case 1: return 0.34;
        case 2: return 0.35;
        case 3: return 0.42;
        default: return 0.35;
    }
}
static double CardScaleFactorForStyle(void) { return CardScaleTargetForStyle() / 0.30; }
static double SettingsScaledAppExposeValue(double native) {
    if (!gEnabled) return native;
    return native * CardScaleFactorForStyle();
}
static BOOL IsLandscape(void) {
    return VFDecideLandscapeOrientation(CGRectZero, gVFHostView);
}
static double SpacingMultiplier(BOOL vertical) {
    double value = 0.0;
    if (IsLandscape()) value = vertical ? vertSpacingLand : horizSpacingLand;
    else value = vertical ? vertSpacingPort : horizSpacingPort;
    if (value <= 0.0) return 1.0;
    return value / 50.0;
}

