// VFlow 5.0-capsule module: VFCapsule.inc
// 职责：胶囊外观层：自定义背景、底部无外框图标栏、左右双卡选择与栏位同步。
// 原生双列后台 5.0 继续负责卡片快照、打开 App 与删除，本层只做胶囊 UI 与索引控制。

#define VF_CAPSULE_BG_JPG @"/var/mobile/Library/Preferences/com.vflow.capsule.bg.jpg"
#define VF_CAPSULE_BG_PNG @"/var/mobile/Library/Preferences/com.vflow.capsule.bg.png"
#define VF_CAPSULE_BG_JPG2 @"/var/mobile/Documents/VFlowCapsule/bg.jpg"
#define VF_CAPSULE_BG_PNG2 @"/var/mobile/Documents/VFlowCapsule/bg.png"

static CAGradientLayer *gVFCapsuleGradientLayer = nil;
static NSArray *gVFCapsuleLastBIDs = nil;
static BOOL gVFCapsuleBarDragging = NO;
static BOOL gVFCapsuleBottomBarSuspended = NO;
static NSArray *VFRecentLayoutsSafe(void);
static NSInteger VFCapsuleNearestIndex(UIScrollView *sc);
static void VFCapsuleHighlightOnly(NSInteger selIdx);
static void VFCapsuleCenterOnIndex(NSInteger selIdx);
static void VFCapsuleUpdateHighlight(void);
static void VFCapsuleScheduleSnapshotRefresh(UIView *host);
static UIImageView *VFCapsuleIconView(NSString *bid, CGFloat size, NSString *name);
static NSString *VFCapsuleAppName(NSString *bid);
static UIImage *VFCapsuleAppIcon(NSString *bid);
static NSMutableDictionary *gVFCapsuleSnapCache = nil;
static NSMutableDictionary *gVFCapsuleLastSnapSave = nil;
static BOOL gVFCapsuleSnapRefreshPending = NO;
static NSMutableSet *gVFCapsuleSnapChecked = nil;
static NSMutableSet *gVFCapsuleBlankBIDs = nil;
static int gVFCapsuleRevealGen = 0;
static void VFCapsuleRevealChrome(UIView *host, int gen, double startTime);
static void VFCapsuleRequestRelayout(UIView *host);
static void VFCapsuleScheduleLateRelayout(UIView *host);
static NSInteger VFCapsuleNearestIndexAtOffset(UIScrollView *sc, CGFloat offsetX);
static NSInteger VFCapsuleNearestIndexAtOffsetY(UIScrollView *sc, CGFloat offsetY);
static CGFloat VFCapsuleCenterYForIndex(UIScrollView *sc, NSInteger idx);
static CGFloat VFCapsuleCenterXForIndex(UIScrollView *sc, NSInteger idx);
static BOOL gVFCapsuleLiveRelayoutPending = NO;
static CGSize gVFCapsuleBarBuiltSize = { -1.0, -1.0 };
static BOOL gVFCapsuleBarBuiltSide = NO;
static NSInteger gVFCapsuleDeleteSettleGen = 0;
static NSInteger gVFCapsuleLateLayoutGen = 0;
static void VFCapsuleScheduleDeleteSettle(UIView *host);
static void VFCapsuleSettlePass(UIView *host);
static void VFCapsuleLayoutSide(UIView *host, VFLayout L, CGFloat W, CGFloat H, CGFloat safeTop, CGFloat hintY, CGFloat sb);
static void VFCapsuleRebuildBarSide(NSArray *bids, NSUInteger n, NSInteger sel, BOOL same);
static NSInteger gVFCapsuleSideAnimGen = 0;
static BOOL gVFCapsuleSideAnimating = NO;
static void VFCapsuleSideAnimReset(void);
static NSInteger gVFCapsuleEmptyFadeGen = 0;

// 6.3.31: 最后一张卡被删除时，控件组（图标栏/提示/箭头/✕/内存/齿轮）一起淡出，
// 再交给原有的 VFCapsuleHide 收尾；只动 alpha，不截图、不建浮层、不改删除与显隐状态机。

#include "VFCapsuleSnapshots.inc"
#include "VFCapsuleChrome.inc"
    static VFCapsuleTarget *t = nil;
    if (!t) t = [[VFCapsuleTarget alloc] init];
    return t;
}

static void VFCapsuleEnsureBgOrder(UIView *host);
static void VFCapsuleApplyBg(UIView *host) {
    if (!host) return;
    UIView *bg = gVFCapsuleBg;
    if (!bg || bg.superview != host) {
        if (bg) [bg removeFromSuperview];
        UIImageView *iv = [[UIImageView alloc] initWithFrame:host.bounds];
        iv.contentMode = UIViewContentModeScaleAspectFill;
        iv.clipsToBounds = YES;
        iv.userInteractionEnabled = NO;
        iv.backgroundColor = [UIColor colorWithRed:0.05 green:0.06 blue:0.09 alpha:1.0];
        iv.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        gVFCapsuleGradientLayer = [CAGradientLayer layer];
        gVFCapsuleGradientLayer.colors = @[
            (id)[UIColor colorWithRed:0.06 green:0.07 blue:0.10 alpha:1].CGColor,
            (id)[UIColor colorWithRed:0.12 green:0.10 blue:0.16 alpha:1].CGColor,
            (id)[UIColor colorWithRed:0.03 green:0.04 blue:0.06 alpha:1].CGColor];
        [iv.layer addSublayer:gVFCapsuleGradientLayer];
        // Put the background directly below the switcher scroll view so it sits above
        // any native SpringBoard backdrop but below all native task cards.
        UIView *scrollAnchor = nil;
        for (UIView *sub in host.subviews) {
            if ([NSStringFromClass([sub class]) isEqualToString:@"SBAppSwitcherScrollView"]) {
                scrollAnchor = sub; break;
            }
        }
        if (gVFDragScrim && gVFDragScrim.superview == host) [host insertSubview:iv belowSubview:gVFDragScrim];
        else if (scrollAnchor) [host insertSubview:iv belowSubview:scrollAnchor];
        else [host insertSubview:iv atIndex:0];
        gVFCapsuleBg = iv;
    }
    UIView *bgv = gVFCapsuleBg;
    VFCapsuleSetFrameIfChanged(bgv, host.bounds);
    if (gVFCapsuleGradientLayer) VFCapsuleSetLayerFrameIfChanged(gVFCapsuleGradientLayer, bgv.bounds);
    UIImage *img = VFCapsuleLoadBg();
    if ([bgv isKindOfClass:[UIImageView class]] && ((UIImageView *)bgv).image != img)
        ((UIImageView *)bgv).image = img;
    if (gVFCapsuleGradientLayer && gVFCapsuleGradientLayer.hidden != (img != nil))
        gVFCapsuleGradientLayer.hidden = (img != nil);
    VFCapsuleEnsureBgOrder(host);
}

// Shared custom background layer for all three modes. In capsule mode the normal
// capsule path manages it; in grid/timeline mode we reuse the exact same image view
// so one switch controls every style.
static void VFCustomBackgroundSync(UIView *host) {
    UIView *hv = host ?: gVFHostView;
    if (!hv) return;
    UIView *bg = gVFCapsuleBg;
    BOOL onScreen = VFClearSwitcherOnScreen(hv);
    BOOL want = (gEnabled && !gVFExiting &&
                 !gVFClearDismissed && gVFClearPresented && onScreen && gShowCustomBg);
    if (!want) { if (bg) bg.hidden = YES; return; }
    if (gVFMode == VF_MODE_CAPSULE) {
        // 6.3.39: 胶囊背景不再等胶囊控件/卡片就绪，随后台呈现立即创建并显示。
        VFCapsuleApplyBg(hv);
        bg = gVFCapsuleBg;
        if (!bg) return;
        // 6.3.42: 每次同步都校准背景层级，防止 SpringBoard 重排后背景盖住卡片。
        VFCapsuleEnsureBgOrder(hv);
        bg.hidden = NO;
        VFCapsuleSetFrameIfChanged(bg, hv.bounds);
        if (gVFCapsuleGradientLayer) VFCapsuleSetLayerFrameIfChanged(gVFCapsuleGradientLayer, bg.bounds);
        return;
    }
    VFCapsuleApplyBg(hv);
    if (!gVFCapsuleBg) return;
    gVFCapsuleBg.hidden = NO;
    VFCapsuleSetFrameIfChanged(gVFCapsuleBg, hv.bounds);
    if (gVFCapsuleGradientLayer) VFCapsuleSetLayerFrameIfChanged(gVFCapsuleGradientLayer, gVFCapsuleBg.bounds);
    UIView *scrollAnchor = nil;
    for (UIView *sub in hv.subviews) {
        if ([NSStringFromClass([sub class]) isEqualToString:@"SBAppSwitcherScrollView"]) {
            scrollAnchor = sub; break;
        }
    }
    UIView *ref = nil;
    if (gVFDragScrim && gVFDragScrim.superview == hv && gVFCapsuleBg != gVFDragScrim) ref = gVFDragScrim;
    else if (scrollAnchor && gVFCapsuleBg.superview == hv && gVFCapsuleBg != scrollAnchor) ref = scrollAnchor;
    if (ref) {
        NSInteger bi = [hv.subviews indexOfObjectIdenticalTo:gVFCapsuleBg];
        NSInteger ri = [hv.subviews indexOfObjectIdenticalTo:ref];
        if (bi == NSNotFound || bi > ri) [hv insertSubview:gVFCapsuleBg belowSubview:ref];
    }
}

static UIImageView *VFCapsuleIconView(NSString *bid, CGFloat size, NSString *name) {
    UIImageView *iv = [[UIImageView alloc] initWithFrame:CGRectMake(0, 0, size, size)];
    iv.contentMode = UIViewContentModeScaleAspectFit;
    iv.layer.cornerRadius = size * 0.24;
    iv.layer.masksToBounds = YES;
    UIImage *img = VFCapsuleAppIcon(bid);
    if (img) iv.image = img;
    else {
        iv.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.16];
        UILabel *lb = [[UILabel alloc] initWithFrame:iv.bounds];
        lb.text = name.length ? [name substringToIndex:1] : @"A";
        lb.textAlignment = NSTextAlignmentCenter;
        lb.textColor = [UIColor whiteColor];
        lb.font = [UIFont systemFontOfSize:size * 0.42 weight:UIFontWeightSemibold];
        [iv addSubview:lb];
    }
    return iv;
}

static NSInteger VFCapsuleNearestIndexAtOffset(UIScrollView *sc, CGFloat offsetX) {
    if (!sc) return gVFSelectedIndex;
    CGFloat centerX = offsetX + sc.bounds.size.width * 0.5;
    NSInteger best = -1;
    CGFloat bestD = CGFLOAT_MAX;
    for (UIView *v in sc.subviews) {
        if (![v isKindOfClass:[UIButton class]]) continue;
        CGFloat cx = v.frame.origin.x + v.frame.size.width * 0.5;
        CGFloat d = fabs(cx - centerX);
        if (d < bestD) { bestD = d; best = (NSInteger)v.tag; }
    }
    return best;
}

static CGFloat VFCapsuleCenterXForIndex(UIScrollView *sc, NSInteger idx) {
    if (!sc) return 0.0;
    for (UIView *v in sc.subviews) {
        if ([v isKindOfClass:[UIButton class]] && (NSInteger)v.tag == idx) {
            return v.frame.origin.x + v.frame.size.width * 0.5;
        }
    }
    return sc.bounds.size.width * 0.5;
}

static NSInteger VFCapsuleNearestIndexAtOffsetY(UIScrollView *sc, CGFloat offsetY) {
    if (!sc) return gVFSelectedIndex;
    CGFloat centerY = offsetY + sc.bounds.size.height * 0.5;
    NSInteger best = -1;
    CGFloat bestD = CGFLOAT_MAX;
    for (UIView *v in sc.subviews) {
        if (![v isKindOfClass:[UIButton class]]) continue;
        CGFloat cy = v.frame.origin.y + v.frame.size.height * 0.5;
        CGFloat d = fabs(cy - centerY);
        if (d < bestD) { bestD = d; best = (NSInteger)v.tag; }
    }
    return best;
}

static CGFloat VFCapsuleCenterYForIndex(UIScrollView *sc, NSInteger idx) {
    if (!sc) return 0.0;
    for (UIView *v in sc.subviews) {
        if ([v isKindOfClass:[UIButton class]] && (NSInteger)v.tag == idx) {
            return v.frame.origin.y + v.frame.size.height * 0.5;
        }
    }
    return sc.bounds.size.height * 0.5;
}

static NSInteger VFCapsuleNearestIndex(UIScrollView *sc) {
    if (!sc) return gVFSelectedIndex;
    NSInteger best = VFCapsuleSideMode()
        ? VFCapsuleNearestIndexAtOffsetY(sc, sc.contentOffset.y)
        : VFCapsuleNearestIndexAtOffset(sc, sc.contentOffset.x);
    return best >= 0 ? best : gVFSelectedIndex;
}

static void VFCapsuleHighlightOnly(NSInteger selIdx) {
    UIScrollView *sc = gVFCapsuleBarScroll;
    if (!sc) return;
    BOOL reduceMotion = UIAccessibilityIsReduceMotionEnabled();
    for (UIView *v in sc.subviews) {
        if (![v isKindOfClass:[UIButton class]]) continue;
        UIButton *b = (UIButton *)v;
        UIView *box = [b viewWithTag:7701];
        if (!box) continue;
        BOOL selected = ((NSInteger)b.tag == selIdx);
        CGFloat targetAlpha = selected ? 1.0 : 0.0;
        CGAffineTransform targetT = selected ? CGAffineTransformIdentity : CGAffineTransformMakeScale(0.86, 0.86);
        if (fabs(box.alpha - targetAlpha) < 0.001 &&
            CGAffineTransformEqualToTransform(box.transform, targetT)) continue;
        if (reduceMotion) {
            box.alpha = targetAlpha;
            box.transform = targetT;
            continue;
        }
        // 6.3.16: 选中框淡入并轻微放大，连续滑动时用 BeginFromCurrentState 衔接。
        [UIView animateWithDuration:0.22 delay:0.0
             usingSpringWithDamping:0.82 initialSpringVelocity:0.35
                            options:(UIViewAnimationOptionBeginFromCurrentState |
                                     UIViewAnimationOptionAllowUserInteraction)
                         animations:^{
            box.alpha = targetAlpha;
            box.transform = targetT;
        } completion:nil];
    }
}

static void VFCapsuleSetBarOffset(CGPoint target) {
    UIScrollView *sc = gVFCapsuleBarScroll;
    if (!sc) return;
    CGPoint cur = sc.contentOffset;
    if (fabs(cur.x - target.x) < 0.5 && fabs(cur.y - target.y) < 0.5) return;
    if (UIAccessibilityIsReduceMotionEnabled()) {
        [sc setContentOffset:target animated:NO];
        return;
    }
    // 6.3.16: 图标栏居中改为短缓动，避免松手后或重排后内容偏移硬跳。
    [UIView animateWithDuration:0.24 delay:0.0
                        options:(UIViewAnimationOptionCurveEaseOut |
                                 UIViewAnimationOptionBeginFromCurrentState |
                                 UIViewAnimationOptionAllowUserInteraction)
                     animations:^{ sc.contentOffset = target; }
                     completion:nil];
}

static void VFCapsuleCenterOnIndex(NSInteger selIdx) {
    UIScrollView *sc = gVFCapsuleBarScroll;
    UIButton *sel = nil;
    for (UIView *v in sc.subviews) {
        if ([v isKindOfClass:[UIButton class]] && (NSInteger)v.tag == selIdx) { sel = (UIButton *)v; break; }
    }
    if (VFCapsuleSideMode()) {
        if (!sc || sc.bounds.size.height < 1.0 || !sel) return;
        CGFloat targetY = sel.frame.origin.y + sel.frame.size.height * 0.5 - sc.bounds.size.height * 0.5;
        CGFloat maxY = MAX(0.0, sc.contentSize.height - sc.bounds.size.height);
        if (targetY < 0.0) targetY = 0.0;
        if (targetY > maxY) targetY = maxY;
        VFCapsuleSetBarOffset(CGPointMake(0.0, targetY));
        return;
    }
    if (!sc || sc.bounds.size.width < 1.0) return;
    if (!sel) return;
    CGFloat targetX = sel.frame.origin.x + sel.frame.size.width * 0.5 - sc.bounds.size.width * 0.5;
    CGFloat maxX = MAX(0.0, sc.contentSize.width - sc.bounds.size.width);
    if (targetX < 0.0) targetX = 0.0;
    if (targetX > maxX) targetX = maxX;
    VFCapsuleSetBarOffset(CGPointMake(targetX, 0.0));
}

static void VFCapsuleUpdateHighlight(void) {
    UIView *bar = gVFCapsuleBar;
    UIScrollView *sc = gVFCapsuleBarScroll;
    if (!bar || !sc) return;
    VFCapsuleHighlightOnly(gVFSelectedIndex);
    if (!gVFCapsuleBarDragging) VFCapsuleCenterOnIndex(gVFSelectedIndex);
}

static void VFCapsuleRebuildBar(UIView *host) {
    if (!host || !gVFCapsuleBarScroll) return;
    BOOL sideMode = VFCapsuleSideMode();
    NSArray *layouts = VFRecentLayoutsSafe();
    NSUInteger n = layouts.count;
    NSInteger sel = VFClampedSelected(n);
    NSMutableArray *bids = [NSMutableArray array];
    for (id l in layouts) {
        NSString *bid = VFLayoutBundleID(l);
        [bids addObject:bid ?: @""];
    }
    BOOL same = (gVFCapsuleLastBIDs && [gVFCapsuleLastBIDs isEqualToArray:bids]);
    UIScrollView *sc = gVFCapsuleBarScroll;
    if (gVFCapsuleBarBuiltSide != sideMode) same = NO;
    if (!sideMode && !CGSizeEqualToSize(gVFCapsuleBarBuiltSize, sc.bounds.size)) same = NO;
    if (sideMode) {
        if (!CGSizeEqualToSize(gVFCapsuleBarBuiltSize, sc.bounds.size)) same = NO;
        VFCapsuleRebuildBarSide(bids, n, sel, same);
        gVFCapsuleBarBuiltSide = YES;
        gVFCapsuleBarBuiltSize = sc.bounds.size;
        VFCapsuleUpdateHighlight();
        VFAdaptiveThemeUpdate(host, NO);
        return;
    }
    if (!same) {
        for (UIView *v in sc.subviews) [v removeFromSuperview];
        gVFCapsuleLastBIDs = [bids copy];
        CGFloat bh = 72.0;
        CGFloat itemW = 60.0, itemH = 68.0, iconSize = 46.0;
        CGFloat barW = gVFCapsuleBar ? gVFCapsuleBar.bounds.size.width : (host.bounds.size.width - 16.0);
        CGFloat sideInset = MAX(8.0, (barW - itemW) * 0.5);
        CGFloat x = sideInset;
        VFCapsuleTarget *target = VFCapsuleTargetShared();
        for (NSUInteger i = 0; i < n; i++) {
            NSString *bid = bids[i];
            if (!bid.length) continue;
            UIButton *b = [UIButton buttonWithType:UIButtonTypeCustom];
            b.frame = CGRectMake(x, (bh - itemH) * 0.5, itemW, itemH);
            b.accessibilityIdentifier = bid;
            b.tag = (NSInteger)i;
            b.backgroundColor = [UIColor clearColor];
            NSString *name = VFCapsuleAppName(bid);
            UIView *box = [[UIView alloc] initWithFrame:CGRectMake((itemW - iconSize - 8.0) * 0.5, 0.0, iconSize + 8.0, iconSize + 8.0)];
            box.tag = 7701;
            box.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.12];
            box.layer.cornerRadius = 16.0;
            box.layer.borderWidth = 1.5;
            box.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.82].CGColor;
            box.userInteractionEnabled = NO;
            BOOL boxSel = ((NSInteger)i == sel);
            box.alpha = boxSel ? 1.0 : 0.0;
            box.transform = boxSel ? CGAffineTransformIdentity : CGAffineTransformMakeScale(0.86, 0.86);
            [b addSubview:box];
            UIImageView *iv = VFCapsuleIconView(bid, iconSize, name);
            iv.frame = CGRectMake((itemW - iconSize) * 0.5, 4.0, iconSize, iconSize);
            iv.userInteractionEnabled = NO;
            [b addSubview:iv];
            UILabel *lb = [[UILabel alloc] initWithFrame:CGRectMake(0, iconSize + 9.0, itemW, 14.0)];
            lb.text = name;
            lb.textAlignment = NSTextAlignmentCenter;
            lb.textColor = [UIColor colorWithWhite:1.0 alpha:0.86];
            lb.font = [UIFont systemFontOfSize:10.0 weight:UIFontWeightMedium];
            lb.adjustsFontSizeToFitWidth = YES;
            lb.minimumScaleFactor = 0.6;
            lb.userInteractionEnabled = NO;
            [b addSubview:lb];
            [b addTarget:target action:@selector(iconTapped:) forControlEvents:UIControlEventTouchUpInside];
            [sc addSubview:b];
            x += itemW + 6.0;
        }
        sc.contentSize = CGSizeMake(MAX(x + sideInset - 6.0, barW), bh);
    }
    gVFCapsuleBarBuiltSide = NO;
    gVFCapsuleBarBuiltSize = sc.bounds.size;
    VFCapsuleUpdateHighlight();
    VFAdaptiveThemeUpdate(host, NO);
}

static void VFCapsuleEnsure(UIView *host) {
    if (!host) return;
    VFCapsuleApplyBg(host);

    if (!gVFCapsuleBar || gVFCapsuleBar.superview != host) {
        if (gVFCapsuleBar) [gVFCapsuleBar removeFromSuperview];
        UIView *bar = [[UIView alloc] initWithFrame:CGRectZero];
        bar.backgroundColor = [UIColor clearColor];
        bar.userInteractionEnabled = YES;
        UIScrollView *sc = [[UIScrollView alloc] initWithFrame:CGRectZero];
        objc_setAssociatedObject(sc, "VFlowCapsuleBarScroll", @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        sc.showsHorizontalScrollIndicator = NO;
        sc.showsVerticalScrollIndicator = NO;
        BOOL sideCfg = VFCapsuleSideMode();
        sc.alwaysBounceHorizontal = !sideCfg;
        sc.alwaysBounceVertical = sideCfg;
        sc.scrollEnabled = YES;
        sc.userInteractionEnabled = YES;
        sc.directionalLockEnabled = YES;
        sc.contentInset = UIEdgeInsetsZero;
        sc.backgroundColor = [UIColor clearColor];
        sc.decelerationRate = UIScrollViewDecelerationRateNormal;
        sc.delegate = VFCapsuleTargetShared();
        [bar addSubview:sc];
        [host addSubview:bar];
        gVFCapsuleBar = bar;
        gVFCapsuleBarScroll = sc;
        gVFCapsuleLastBIDs = nil;
        gVFCapsuleBarBuiltSize = CGSizeMake(-1.0, -1.0);
        gVFCapsuleBarBuiltSide = !sideCfg;
    }
    if (gVFCapsuleBar) {
        if (!gVFCapsuleSideToggle || gVFCapsuleSideToggle.superview != gVFCapsuleBar) {
            if (gVFCapsuleSideToggle) [gVFCapsuleSideToggle removeFromSuperview];
            UIButton *t = [UIButton buttonWithType:UIButtonTypeCustom];
            t.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.16];
            t.layer.cornerRadius = 15.0;
            t.layer.borderWidth = 0.0;
            [t setTitle:@"⇄" forState:UIControlStateNormal];
            [t setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
            t.titleLabel.font = [UIFont systemFontOfSize:16.0 weight:UIFontWeightSemibold];
            t.accessibilityLabel = @"切换左右图标栏";
            [t addTarget:VFCapsuleTargetShared() action:@selector(sideToggled:) forControlEvents:UIControlEventTouchUpInside];
            [gVFCapsuleBar addSubview:t];
            gVFCapsuleSideToggle = t;
        }
        gVFCapsuleSideToggle.hidden = !VFCapsuleSideMode();
    }

    if (!gVFCapsuleHint || gVFCapsuleHint.superview != host) {
        if (gVFCapsuleHint) [gVFCapsuleHint removeFromSuperview];
        UILabel *h = [[UILabel alloc] initWithFrame:CGRectZero];
        h.text = @"滑动下方图标切换 · 上滑卡片清除后台";
        h.textAlignment = NSTextAlignmentCenter;
        h.textColor = [UIColor colorWithWhite:1.0 alpha:0.62];
        h.font = [UIFont systemFontOfSize:11.0 weight:UIFontWeightMedium];
        h.userInteractionEnabled = NO;
        h.layer.shadowColor = [UIColor blackColor].CGColor;
        h.layer.shadowOpacity = 0.55;
        h.layer.shadowRadius = 3.0;
        h.layer.shadowOffset = CGSizeMake(0.0, 1.0);
        [host addSubview:h];
        gVFCapsuleHint = h;
    }

    if (!gVFCapsuleArrow || gVFCapsuleArrow.superview != host) {
        if (gVFCapsuleArrow) [gVFCapsuleArrow removeFromSuperview];
        UILabel *a = [[UILabel alloc] initWithFrame:CGRectZero];
        a.text = @"▼";
        a.textAlignment = NSTextAlignmentCenter;
        a.textColor = [UIColor colorWithWhite:1.0 alpha:0.90];
        a.font = [UIFont systemFontOfSize:13.0 weight:UIFontWeightBold];
        a.userInteractionEnabled = NO;
        a.layer.shadowColor = [UIColor blackColor].CGColor;
        a.layer.shadowOpacity = 0.6;
        a.layer.shadowRadius = 3.0;
        a.layer.shadowOffset = CGSizeMake(0.0, 1.0);
        [host addSubview:a];
        gVFCapsuleArrow = a;
    }

    if (!gVFCapsuleClearButton || gVFCapsuleClearButton.superview != host) {
        if (gVFCapsuleClearButton) [gVFCapsuleClearButton removeFromSuperview];
        UIButton *btn = [UIButton buttonWithType:UIButtonTypeCustom];
        // 6.3.29: 与内存胶囊统一为深底白图标，背景为浅色时由自适应主题一起切成浅底深色。
        btn.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.55];
        btn.layer.cornerRadius = 17.0;
        btn.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.18].CGColor;
        btn.layer.borderWidth = 1.0;
        btn.layer.shadowColor = [UIColor blackColor].CGColor;
        btn.layer.shadowOpacity = 0.34;
        btn.layer.shadowRadius = 7.0;
        btn.layer.shadowOffset = CGSizeMake(0.0, 2.0);
        UIImage *xmark = [UIImage systemImageNamed:@"xmark"
                                 withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:14.0
                                                                                                           weight:UIImageSymbolWeightSemibold]];
        if (xmark) {
            [btn setImage:xmark forState:UIControlStateNormal];
            btn.tintColor = [UIColor colorWithWhite:1.0 alpha:0.96];
        } else {
            [btn setTitle:@"✕" forState:UIControlStateNormal];
            [btn setTitleColor:[UIColor colorWithWhite:1.0 alpha:0.96] forState:UIControlStateNormal];
            btn.titleLabel.font = [UIFont systemFontOfSize:16.0 weight:UIFontWeightSemibold];
        }
        btn.accessibilityLabel = @"清除所有后台";
        [btn addTarget:VFCapsuleTargetShared() action:@selector(clearTapped:) forControlEvents:UIControlEventTouchUpInside];
        [host addSubview:btn];
        gVFCapsuleClearButton = btn;
    }

    if (!gVFCapsuleMemoryLabel || gVFCapsuleMemoryLabel.superview != host) {
        if (gVFCapsuleMemoryLabel) [gVFCapsuleMemoryLabel removeFromSuperview];
        UILabel *m = [[UILabel alloc] initWithFrame:CGRectZero];
        m.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.55];
        m.textColor = [UIColor colorWithWhite:1.0 alpha:0.96];
        m.font = [UIFont monospacedDigitSystemFontOfSize:12.0 weight:UIFontWeightMedium];
        m.textAlignment = NSTextAlignmentCenter;
        m.lineBreakMode = NSLineBreakByClipping;
        m.userInteractionEnabled = NO;
        m.layer.cornerRadius = 17.0;
        m.layer.masksToBounds = YES;
        m.layer.shadowColor = [UIColor blackColor].CGColor;
        m.layer.shadowOpacity = 0.65;
        m.layer.shadowRadius = 3.0;
        m.layer.shadowOffset = CGSizeMake(0.0, 1.0);
        m.text = VFMemoryString();
        [host addSubview:m];
        gVFCapsuleMemoryLabel = m;
    }
}

static void VFCapsuleLayout(UIView *host) {
    // 6.3.15: 胶囊不可见时（含退出后的 SpringBoard 残余 layout）直接返回，不在布局里做任何写入。
    if (!host || !gVFCapsuleVisible) return;
    UIView *bg = gVFCapsuleBg;
    if (bg && bg.superview == host) {
        VFCapsuleEnsureBgOrder(host);
        VFCapsuleSetFrameIfChanged(bg, host.bounds);
        if (gVFCapsuleGradientLayer && !CGRectEqualToRect(gVFCapsuleGradientLayer.frame, bg.bounds)) gVFCapsuleGradientLayer.frame = bg.bounds;
    }
    CGFloat W = host.bounds.size.width, H = host.bounds.size.height;
    CGFloat safeTop = VFResolvedSafeTopInset(host);
    UILabel *hint = gVFCapsuleHint;
    CGFloat hintY = MAX(6.0, safeTop + 4.0);
    if (W > H) {
        CGFloat edgeY = MAX(4.0, H * 0.016);
        if (edgeY < hintY) hintY = edgeY;
    }
    if (hint) {
        NSString *ht = VFCapsuleSideMode()
            ? @"上下滑动图标切换 · 点 ⇄ 换边 · 上滑卡片清除后台"
            : @"滑动下方图标切换 · 上滑卡片清除后台";
        if (![hint.text isEqualToString:ht]) hint.text = ht;
        VFCapsuleSetFrameIfChanged(hint, CGRectMake(0.0, hintY, W, 18.0));
    }
    CGFloat sb = (gVFSafeBottomInset > 0.5) ? gVFSafeBottomInset : (VFCapsuleSideMode() ? 0.0 : 16.0);
    if (@available(iOS 11.0, *)) {
        if (host.safeAreaInsets.bottom > sb) sb = host.safeAreaInsets.bottom;
        if (host.window && host.window.safeAreaInsets.bottom > sb) sb = host.window.safeAreaInsets.bottom;
    }
    UIView *bar = gVFCapsuleBar;
    if (gVFCapsuleBarScroll) {
        BOOL sideCfg = VFCapsuleSideMode();
        gVFCapsuleBarScroll.alwaysBounceHorizontal = !sideCfg;
        gVFCapsuleBarScroll.alwaysBounceVertical = sideCfg;
    }
    VFLayout L = VFLayoutMake(VFRecentAppCount(), host.bounds, 26.0, gVFNativeScale);
    VFCapsuleSetHiddenIfChanged(gVFCapsuleSideToggle, !VFCapsuleSideMode());

    if (VFCapsuleSideMode()) {
        VFCapsuleLayoutSide(host, L, W, H, safeTop, hintY, sb);
        return;
    }

    // ---- 原胶囊基线：底部横向图标栏 + 左右两张卡片（保持不变） ----
    CGFloat cardBottom = L.topInset + L.headerH + L.cellH;
    CGFloat rowH = 34.0;
    CGFloat controlGap = (L.gapY > 1.0) ? L.gapY : MAX(14.0, H * 0.022);
    CGFloat bottomGap = MAX(8.0, H * 0.012);
    CGFloat barY = H - sb - bottomGap - 72.0;
    CGFloat rowY = barY - rowH - 12.0;
    if (rowY < cardBottom + controlGap) rowY = cardBottom + controlGap;
    CGFloat arrowY = barY - 23.0;
    if (VFDiagActive()) {
        NSString *layoutKey = [NSString stringWithFormat:@"%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f",
                               W, H, L.cellW, L.cellH, L.topInset, cardBottom, rowY, barY, hintY];
        if (VFDiagThrottleKey(layoutKey, 2.0)) {
            VFDiagLogf(@"CAP-LAYOUT host=(%.1fx%.1f) bounds=(%.1fx%.1f) cell=(%.1fx%.1f) card=(%.1fx%.1f) top=%.1f bottom=%.1f rowY=%.1f barY=%.1f gap=%.1f hintY=%.1f",
                      W, H, L.bounds.size.width, L.bounds.size.height, L.cellW, L.cellH,
                      L.cardW, L.cardH, L.topInset, cardBottom, rowY, barY, controlGap, hintY);
        }
    }
    if (gVFCapsuleMemoryLabel) {
        BOOL bottomStyle = (CGAffineTransformIsIdentity(gVFCapsuleMemoryLabel.transform) &&
                            gVFCapsuleMemoryLabel.numberOfLines == 1 &&
                            gVFCapsuleMemoryLabel.adjustsFontSizeToFitWidth == NO &&
                            gVFCapsuleMemoryLabel.minimumScaleFactor == 1.0 &&
                            gVFCapsuleMemoryLabel.lineBreakMode == NSLineBreakByClipping &&
                            gVFCapsuleMemoryLabel.textAlignment == NSTextAlignmentCenter &&
                            fabs(gVFCapsuleMemoryLabel.layer.cornerRadius - 17.0) < 0.01);
        if (!bottomStyle) {
            gVFCapsuleMemoryLabel.transform = CGAffineTransformIdentity;
            gVFCapsuleMemoryLabel.font = [UIFont monospacedDigitSystemFontOfSize:12.0 weight:UIFontWeightMedium];
            gVFCapsuleMemoryLabel.adjustsFontSizeToFitWidth = NO;
            gVFCapsuleMemoryLabel.minimumScaleFactor = 1.0;
            gVFCapsuleMemoryLabel.numberOfLines = 1;
            gVFCapsuleMemoryLabel.lineBreakMode = NSLineBreakByClipping;
            gVFCapsuleMemoryLabel.textAlignment = NSTextAlignmentCenter;
            gVFCapsuleMemoryLabel.layer.cornerRadius = 17.0;
        }
        NSString *memText = VFMemoryString() ?: @"";
        if (![gVFCapsuleMemoryLabel.text isEqualToString:memText]) {
            VFAnimateMemoryTextChange(gVFCapsuleMemoryLabel, ^{ gVFCapsuleMemoryLabel.text = memText; });
        }
    }
    CGSize memSize = CGSizeMake(0.0, 0.0);
    if (gShowCapsuleMemory && gVFCapsuleMemoryLabel && gVFCapsuleMemoryLabel.text.length) {
        memSize = [gVFCapsuleMemoryLabel.text sizeWithAttributes:@{ NSFontAttributeName: gVFCapsuleMemoryLabel.font }];
    }
    CGFloat memW = gShowCapsuleMemory ? MIN(ceil(memSize.width) + 20.0, W - 120.0) : 0.0;
    CGFloat clearD = 34.0;
    CGFloat gap = 10.0;
    CGFloat totalW = clearD + (gShowCapsuleMemory ? (gap + memW) : 0.0);
    CGFloat rowX = (W - totalW) * 0.5;
    VFCapsuleSetFrameIfChanged(gVFCapsuleClearButton, CGRectMake(rowX, rowY, clearD, clearD));
    if (gVFCapsuleMemoryLabel && gShowCapsuleMemory) {
        VFCapsuleSetFrameIfChanged(gVFCapsuleMemoryLabel, CGRectMake(rowX + clearD + gap, rowY, memW, rowH));
    }
    if (bar) {
        VFCapsuleSetFrameIfChanged(bar, CGRectMake(8.0, barY, W - 16.0, 72.0));
        VFCapsuleSetFrameIfChanged(gVFCapsuleBarScroll, bar.bounds);
        VFCapsuleSetHiddenIfChanged(gVFCapsuleSideToggle, YES);
    }
    if (gVFCapsuleArrow) {
        // 6.3.14: 退出后 SpringBoard 仍可能再触发一次 layout；箭头只能在胶囊可见且下边栏模式下显示，
        // 不能像之前那样在 layout 里无条件设为 NO，否则横屏退出后会留下一个 ▼ 残影。
        BOOL showArrow = (gVFCapsuleVisible && !VFCapsuleSideMode());
        VFCapsuleSetHiddenIfChanged(gVFCapsuleArrow, !showArrow);
        VFCapsuleSetFrameIfChanged(gVFCapsuleArrow, CGRectMake((W - 22.0) * 0.5, arrowY, 22.0, 18.0));
    }
    VFCapsuleBringToFrontIfNeeded(host, bar);
    VFCapsuleSetHiddenIfChanged(bar, (!gVFCapsuleVisible || gVFCapsuleBottomBarSuspended));
    VFCapsuleBringToFrontIfNeeded(host, gVFCapsuleArrow);
    VFCapsuleBringToFrontIfNeeded(host, hint);
    VFCapsuleBringToFrontIfNeeded(host, gVFCapsuleClearButton);
    VFCapsuleBringToFrontIfNeeded(host, gVFCapsuleMemoryLabel);
}

static void VFCapsuleSyncVisibility(UIView *root, NSString *why) {
    UIView *hv = root ?: gVFHostView;
    if (!hv) return;
    if (gVFHostView && hv != gVFHostView) return;
    BOOL onScreen = VFClearSwitcherOnScreen(hv);
    BOOL want = (gEnabled && !gVFExiting &&
                 !gVFClearDismissed && gVFClearPresented && onScreen);
    if (!want) {
        if (gEnabled && gVFVisState.phase == VFPhaseOpening &&
            !gVFExiting && !gVFClearDismissed) return;
        VFCapsuleHide();
        return;
    }
    BOOL wasVisible = gVFCapsuleVisible;
    if (!wasVisible) gVFSelectedIndex = 0;
    // 6.3.15: 先置可见再布局，保证 VFCapsuleLayout 的可见性 guard 不会拦掉首次展示。
    VFStateSetCapsuleVisible(&gVFVisState, 1);
    VFCapsuleEnsure(hv);
    VFCapsuleLayout(hv);
    VFCapsuleRebuildBar(hv);
    if (gVFCapsuleBg) gVFCapsuleBg.hidden = !gShowCustomBg;
    if (gVFCapsuleBar) gVFCapsuleBar.hidden = gVFCapsuleBottomBarSuspended;
    if (gVFCapsuleHint) gVFCapsuleHint.hidden = NO;
    if (gVFCapsuleArrow) gVFCapsuleArrow.hidden = VFCapsuleSideMode();
    if (gVFCapsuleClearButton) gVFCapsuleClearButton.hidden = NO;
    if (gVFCapsuleMemoryLabel) {
        gVFCapsuleMemoryLabel.hidden = !gShowCapsuleMemory;
        if (gShowCapsuleMemory && gVFCapsuleChromeShown) gVFCapsuleMemoryLabel.alpha = 1.0;
    }
    if (!wasVisible) {
        // Fresh show: keep chrome hidden until the native cards are actually on screen,
        // then fade bar / clear / memory / arrow in together with the cards.
        gVFCapsuleRevealGen++;
        gVFCapsuleChromeShown = NO;
        gVFCapsuleSnapChecked = [NSMutableSet set];
        gVFCapsuleBlankBIDs = [NSMutableSet set];
        VFCapsuleCancelChromeAnimations();
        VFCapsuleSetChromeAlpha(0.0);
        int gen = gVFCapsuleRevealGen;
        double st = CFAbsoluteTimeGetCurrent();
        __weak UIView *wh = hv;
        double revealDelay = VFCapsuleSideMode() ? 0.0 : 0.10; // 6.3.46: 侧栏立即揭示，与卡片同步
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(revealDelay * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            VFCapsuleRevealChrome(wh, gen, st);
        });
        // 6.2: one follow-up relayout once the switcher is on screen, so card frames
        // always match the freshly reset selection/model order.
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.06 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            UIView *h = wh;
            if (!h || !gVFCapsuleVisible || gen != gVFCapsuleRevealGen) return;
            VFCapsuleRequestRelayout(h);
        });
    } else if (gVFCapsuleChromeShown) {
        VFCapsuleScheduleSnapshotRefresh(hv);
    }
    VFAdaptiveThemeUpdate(hv, NO);
}

static void VFCapsuleHide(void) {
    VFCapsuleSideAnimReset();
    gVFCapsuleBottomBarSuspended = NO;
    VFCapsuleEmptyFadeResetVisuals();
    VFDragScrimReset();
    gVFCapsuleDeleteSettleGen++;
    gVFCapsuleLateLayoutGen++;
    VFStateSetCapsuleVisible(&gVFVisState, 0);
    gVFCapsuleRevealGen++;
    gVFCapsuleChromeShown = NO;
    VFCapsuleCancelChromeAnimations();
    if (gVFCapsuleBg) gVFCapsuleBg.hidden = YES;
    if (gVFCapsuleBar) gVFCapsuleBar.hidden = YES;
    if (gVFCapsuleHint) gVFCapsuleHint.hidden = YES;
    if (gVFCapsuleArrow) gVFCapsuleArrow.hidden = YES;
    if (gVFCapsuleClearButton) gVFCapsuleClearButton.hidden = YES;
    if (gVFCapsuleMemoryLabel) gVFCapsuleMemoryLabel.hidden = YES;
}

static void VFCapsuleRequestRelayout(UIView *host) {
    if (!host) return;
    [host setNeedsLayout];
    [host layoutIfNeeded];
    NSArray *scrolls = VFFindOuterScrolls(host);
    for (UIScrollView *sv in scrolls) {
        [sv setNeedsLayout];
        [sv layoutIfNeeded];
    }
    // Nudge the outer scroll view a hair so SpringBoard runs a modifier transaction
    // and re-queries frameForIndex: with the new selected/next pair.
    NSArray *ss0 = VFFindOuterScrolls(host);
    for (UIScrollView *sv in ss0) {
        CGPoint co = sv.contentOffset;
        sv.contentOffset = CGPointMake(0.0, co.y + 0.01);
        sv.contentOffset = CGPointMake(0.0, co.y);
    }
    VFCapsuleRebuildBar(host);
    VFCapsuleLayout(host);
    VFCapsuleApplyKnownFallbacks(host);
    __weak UIView *wh = host;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.03 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        UIView *h = wh;
        if (!h || !gVFCapsuleVisible || gVFExiting) return;
        [h setNeedsLayout];
        NSArray *ss = VFFindOuterScrolls(h);
        for (UIScrollView *sv in ss) [sv setNeedsLayout];
        VFCapsuleRebuildBar(h);
        VFCapsuleLayout(h);
        VFCapsuleApplyKnownFallbacks(h);
    });
}

// 6.4.9: 旋转/切模式/切停靠后补一次延迟重排，给 SpringBoard 已缓存的旧卡片容器
// 再一次按当前 modifier 几何落位的机会；不改动画顺序，也不直接操作卡片视图。
static void VFCapsuleScheduleLateRelayout(UIView *host) {
    UIView *hv = host ?: gVFHostView;
    if (!hv) return;
    NSInteger gen = ++gVFCapsuleLateLayoutGen;
    __weak UIView *wh = hv;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.20 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        UIView *h = wh;
        if (!h || gen != gVFCapsuleLateLayoutGen || !gVFCapsuleVisible || gVFExiting) return;
        if (gVFPanActive || gVFCapsuleBarDragging) return;
        VFCapsuleRequestRelayout(h);
    });
}

static void VFSelectIndex(NSInteger idx, BOOL logIt) {
    NSInteger n = (NSInteger)VFRecentAppCount();
    if (n <= 0) return;
    if (idx < 0) idx = 0;
    if (idx >= n) idx = n - 1;
    if (idx == gVFSelectedIndex) {
        VFCapsuleRebuildBar(gVFHostView);
        return;
    }
    gVFSelectedIndex = idx;
    VFCapsuleRequestRelayout(gVFHostView);
}

static void VFCapsuleAfterDelete(NSInteger oldIndex) {
    if (gVFMode != VF_MODE_CAPSULE) return;
    NSUInteger remain = VFRecentAppCount();
    // 6.3.19: 删除前抓一张旧图标栏快照，重建后叠在新图标栏上做短交叉淡出，
    // 盖住图标列表重建/选中框换位的一帧跳变。只做展示层，不改变 rebuild/布局顺序。
    UIView *deleteBarHost = gVFHostView;
    UIView *deleteBar = gVFCapsuleBar;
    UIView *oldBarGhost = nil;
    if (remain > 0 && deleteBarHost && deleteBar && deleteBar.window &&
        !deleteBar.hidden && deleteBar.alpha > 0.05 &&
        !UIAccessibilityIsReduceMotionEnabled()) {
        oldBarGhost = [deleteBar snapshotViewAfterScreenUpdates:NO];
    }
    VFCapsuleResetCaches(NO);
    if (remain == 0) {
        gVFSelectedIndex = 0;
        if (VFCapsuleFadeOutEmptyChrome()) return;
        // 减少动态效果/控件未显示时立即收尾；必须走 VFHideHUD，连同齿轮/设置面板/Toast 一起隐藏。
        VFHideHUD();
        return;
    }
    if ((NSUInteger)oldIndex >= remain) oldIndex = (NSInteger)remain - 1;
    if (oldIndex < 0) oldIndex = 0;
    gVFSelectedIndex = oldIndex;
    VFDiagLogf(@"CAP-DELETE old=%ld remain=%lu sel=%ld", (long)oldIndex, (unsigned long)remain, (long)gVFSelectedIndex);
    VFCapsuleScheduleDeleteSettle(gVFHostView);
    UIView *newBar = gVFCapsuleBar;
    if (oldBarGhost && newBar && newBar.superview) {
        UIView *stale = [newBar viewWithTag:7791];
        if (stale) [stale removeFromSuperview];
        oldBarGhost.tag = 7791;
        oldBarGhost.frame = newBar.bounds;
        oldBarGhost.autoresizingMask = (UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight);
        oldBarGhost.userInteractionEnabled = NO;
        oldBarGhost.alpha = 1.0;
        [newBar addSubview:oldBarGhost];
        BOOL side = VFCapsuleSideMode();
        // 旧图标条朝删除补位方向轻移一小段并淡出；新图标栏在下层直接接管交互。
        [UIView animateWithDuration:0.20 delay:0.0
             usingSpringWithDamping:0.94 initialSpringVelocity:0.15
                            options:(UIViewAnimationOptionCurveEaseOut |
                                     UIViewAnimationOptionBeginFromCurrentState |
                                     UIViewAnimationOptionAllowUserInteraction)
                         animations:^{
            oldBarGhost.alpha = 0.0;
            oldBarGhost.transform = CGAffineTransformMakeTranslation(side ? 0.0 : -10.0,
                                                                     side ? -10.0 : 0.0);
        } completion:^(BOOL finished) {
            [oldBarGhost removeFromSuperview];
        }];
    }
}

static void VFCapsuleDockChanged(UIView *host) {
    VFCapsuleCancelDeleteSettle();
    gVFCapsuleBarDragging = NO;
    gVFCapsuleSideRight = (gVFCapsuleDock != 2);
    gVFCapsuleLastBIDs = nil;
    gVFCapsuleBarBuiltSize = CGSizeMake(-1.0, -1.0);
    gVFCapsuleBarBuiltSide = !VFCapsuleSideMode();
    if (gVFCapsuleBarScroll) {
        BOOL sideCfg = VFCapsuleSideMode();
        gVFCapsuleBarScroll.alwaysBounceHorizontal = !sideCfg;
        gVFCapsuleBarScroll.alwaysBounceVertical = sideCfg;
        gVFCapsuleBarScroll.contentOffset = CGPointZero;
    }
    UIView *hv = host ?: gVFHostView;
    if (!hv) return;
    VFCapsuleLayout(hv);
    VFCapsuleRebuildBar(hv);
    if (gVFCapsuleVisible) {
        VFCapsuleRequestRelayout(hv);
        VFCapsuleScheduleLateRelayout(hv);
    }
    VFDiagLogf(@"CAP-DOCK dock=%ld sideMode=%d", (long)gVFCapsuleDock, (int)VFCapsuleSideMode());
}

static BOOL VFCapsulePointInBar(UIView *root, CGPoint p) {
    UIView *bar = gVFCapsuleBar;
    if (bar && !bar.hidden && bar.window && ([bar isDescendantOfView:root] || bar == root)) {
        CGRect r = [bar convertRect:bar.bounds toView:root];
        if (CGRectContainsPoint(CGRectInset(r, -4.0, -4.0), p)) return YES;
    }
    UIButton *btn = gVFCapsuleClearButton;
    if (btn && !btn.hidden && btn.window && ([btn isDescendantOfView:root] || btn == root)) {
        CGRect r = [btn convertRect:btn.bounds toView:root];
        if (CGRectContainsPoint(CGRectInset(r, -4.0, -4.0), p)) return YES;
    }
    return NO;
}

// Safe wrapper used by capsule layer before VFCard.inc is compiled.
static NSArray *VFRecentLayoutsSafe(void) {
    id coord = VFCoordinator();
    if (!coord) return @[];
    SEL s = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:s]) return @[];
    id a = ((id (*)(id, SEL))objc_msgSend)(coord, s);
    return [a isKindOfClass:[NSArray class]] ? a : @[];
}


#pragma mark - 6.3.9 Optional external capsule module API

// 给独立侧栏/其他胶囊模块用的轻量接口；VFlow 主包默认不启用任何侧栏 UI。
FOUNDATION_EXPORT BOOL VFlowCapsuleIsActive(void) {
    return (gVFMode == VF_MODE_CAPSULE && gVFCapsuleVisible && gEnabled && !gVFExiting);
}

FOUNDATION_EXPORT UIView *VFlowCapsuleHostView(void) {
    return gVFHostView;
}

FOUNDATION_EXPORT NSArray *VFlowCapsuleLayouts(void) {
    return VFRecentLayoutsSafe();
}

FOUNDATION_EXPORT NSString *VFlowCapsuleBundleID(id layout) {
    return VFLayoutBundleID(layout);
}

FOUNDATION_EXPORT NSString *VFlowCapsuleDisplayName(NSString *bid) {
    return VFCapsuleAppName(bid);
}

FOUNDATION_EXPORT UIImage *VFlowCapsuleIconImage(NSString *bid) {
    return VFCapsuleAppIcon(bid);
}

FOUNDATION_EXPORT NSInteger VFlowCapsuleSelectedIndex(void) {
    return gVFSelectedIndex;
}

FOUNDATION_EXPORT void VFlowCapsuleSelectIndex(NSInteger idx) {
    if (gVFMode != VF_MODE_CAPSULE || !gVFCapsuleVisible) return;
    VFSelectIndex(idx, NO);
}

FOUNDATION_EXPORT void VFlowCapsuleOpenIndex(NSInteger idx) {
    if (gVFMode != VF_MODE_CAPSULE || !gVFCapsuleVisible) return;
    if (idx >= 0 && idx < (NSInteger)VFRecentAppCount()) VFOpenCardAtIndex(idx);
}

FOUNDATION_EXPORT BOOL VFlowCapsuleHUDExpanded(void) {
    return gVFSettingsShown;
}

FOUNDATION_EXPORT void VFlowCapsuleSuspendBottomBar(BOOL suspended) {
    gVFCapsuleBottomBarSuspended = suspended;
    if (gVFCapsuleBar) {
        // 只有确实处于胶囊可见态时才允许恢复底栏；进入 App/退场后绝不把已隐藏底栏重新显示。
        BOOL canShow = (!suspended && gVFCapsuleVisible && gEnabled && !gVFExiting && gVFMode == VF_MODE_CAPSULE);
        gVFCapsuleBar.hidden = !canShow;
    }
}
