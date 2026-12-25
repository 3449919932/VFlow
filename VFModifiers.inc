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

static VFLayout VFLayoutFromModifier(SBMixedGridSwitcherModifier *m) {
    CGRect b = CGRectZero;
    if ([m respondsToSelector:@selector(switcherViewBounds)]) b = [m switcherViewBounds];
    if (b.size.width < 1.0 || b.size.height < 1.0) b = [UIScreen mainScreen].bounds;
    CGFloat hh = 26.0;
    if ([m respondsToSelector:@selector(_cardHeaderHeight)]) {
        CGFloat v = [m _cardHeaderHeight];
        if (v > 16.0 && v < 40.0) hh = v;
    }
    // Do NOT query [m scaleForIndex:] here: SpringBoard's implementation calls
    // _frameForIndex:applyScrollViewContentOffset:, which would recurse forever.
    if (gVFNativeScale <= 0.0) gVFNativeScale = (gVFMode == VF_MODE_TIMELINE) ? 0.420 : 0.392;
    return VFLayoutMake(VFModifierCount(m), b, hh, gVFNativeScale);
}

// vgrid1: read the live vertical scroll offset from SpringBoard's own scroll view.
static CGFloat VFCurrentOffsetY(SBMixedGridSwitcherModifier *m) {
    if (!gVFVerticalGrid) return 0.0;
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
    if (gVFNativeGrid && !gVFVerticalGrid) return NO;
    if (gVFExiting) return NO;
    if (VFViewIsInCard(sv, nil)) return NO;    // scroll views inside a card snapshot are not the grid
    Class sc = NSClassFromString(@"SBAppSwitcherScrollView");
    if (sc && [sv isKindOfClass:sc]) return YES;
    Class pt = NSClassFromString(@"SBFluidSwitcherTouchPassThroughScrollView");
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

