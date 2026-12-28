// VFlow 5.0 module: VFCard.inc
// 职责：卡片业务层：卡片命中测试、打开 App、删除单卡与统一退出契约
// 注意：本文件由 Tweak.x 按依赖顺序包含，只通过共享契约与其它层交互。

#pragma mark - Card hit-testing / open / kill helpers

static BOOL VFIsCardContainerClass(NSString *cn) {
    if (!cn) return NO;
    if ([cn containsString:@"Header"] || [cn containsString:@"Icon"]) return NO;
    return [cn containsString:@"SnapshotItemContainer"] || [cn containsString:@"FluidSwitcherItemContainer"] ||
           [cn containsString:@"ItemContainer"];
}

// YES if v is a card container or is a descendant of one (within stop).
static BOOL VFViewIsInCard(UIView *v, UIView *stop) {
    UIView *a = v; int hops = 0;
    while (a && hops < 16) {
        if (VFIsCardContainerClass(NSStringFromClass([a class]))) return YES;
        if (a == stop) break;
        a = a.superview; hops++;
    }
    return NO;
}

// Climb to the switcher host view from any view a gesture may be attached to.
static UIView *VFHostForGestureView(UIView *v) {
    UIView *a = v; int hops = 0;
    while (a && hops < 16) {
        if ([NSStringFromClass([a class]) containsString:@"SBFluidSwitcherTouchPassThroughView"]) return a;
        a = a.superview; hops++;
    }
    return v.window ?: v;
}

// Live outer grid scroll offset. 6.3.7: 6.3.6 的命中判定优先用了 modifier 布局时缓存
// 的 gVFLastGridOffsetY；滚动停下来后这个缓存可能停留在中途位置，导致滑下去以后
// 仍按旧坐标命中卡片、点到空白也打开卡片。这里始终优先读取实际外层滚动视图的
// contentOffset；只有找不到滚动视图时才回退到缓存。
static UIScrollView *VFLiveOuterScrollForHost(UIView *host) {
    if (host) {
        NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
        int visited = 0;
        UIScrollView *best = nil;
        CGFloat bestH = -1.0;
        while (stack.count > 0 && visited < 2500) {
            UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
            if ([v isKindOfClass:[UIScrollView class]] && !VFViewIsInCard(v, host)) {
                NSString *cn = NSStringFromClass([v class]);
                if ([cn containsString:@"FluidSwitcherTouchPassThroughScrollView"] ||
                    [cn containsString:@"AppSwitcherScrollView"]) {
                    UIScrollView *sv = (UIScrollView *)v;
                    CGFloat h = sv.contentSize.height + (fabs(sv.contentOffset.y) > 0.5 ? 10000.0 : 0.0);
                    if (h > bestH) { bestH = h; best = sv; }
                }
            }
            for (UIView *sub in v.subviews) [stack addObject:sub];
        }
        if (best) return best;
    }
    return VFFindOuterScroll(host);
}

static CGFloat VFOuterScrollOffsetY(UIView *host) {
    UIScrollView *sv = VFLiveOuterScrollForHost(host);
    if (sv) {
        CGFloat oy = sv.contentOffset.y;
        gVFLastGridOffsetY = oy;
        gVFHasGridOffset = YES;
        return oy;
    }
    if (gVFHasGridOffset) return gVFLastGridOffsetY;
    return 0.0;
}

// Maps a card container view to its grid index (nearest cell center).
static NSInteger VFCardIndexForView(UIView *card, UIView *host) {
    if (!card || !host) return -1;
    NSUInteger count = VFRecentAppCount();
    if (count == 0) count = gVFCachedCount;
    if (count == 0) return -1;
    CGFloat oy = VFOuterScrollOffsetY(host);
    VFLayout L = VFLayoutMake(count, host.bounds, 26.0, gVFNativeScale);
    CGRect cr = [card convertRect:card.bounds toView:host];
    CGPoint q = CGPointMake(CGRectGetMidX(cr), CGRectGetMidY(cr));
    NSInteger best = -1;
    CGFloat bestD = CGFLOAT_MAX;
    for (NSUInteger i = 0; i < count; i++) {
        CGRect cell = VFCellFrame(L, i, oy);
        CGFloat d = hypot(q.x - CGRectGetMidX(cell), q.y - CGRectGetMidY(cell));
        if (d < bestD) { bestD = d; best = (NSInteger)i; }
    }
    if (bestD > 200.0) return -1;
    return best;
}

// 6.3.4: strict tap hit-test in host coordinates. Card containers may be larger
// than the visible scaled card (and can overlap in landscape), so a tap must be
// inside the rendered cell rect before it is allowed to open a card.
static NSInteger VFCardIndexAtVisiblePoint(UIView *host, CGPoint p, CGFloat inset) {
    if (!host) return -1;
    NSUInteger count = VFRecentAppCount();
    if (count == 0) count = gVFCachedCount;
    if (count == 0) return -1;
    CGFloat oy = VFOuterScrollOffsetY(host);
    VFLayout L = VFLayoutMake(count, host.bounds, 26.0, gVFNativeScale);
    NSInteger best = -1;
    CGFloat bestD = CGFLOAT_MAX;
    for (NSUInteger i = 0; i < count; i++) {
        CGRect cell = VFCellFrame(L, i, oy);
        if (cell.origin.x < -1000.0) continue; // capsule offscreen slots
        if (cell.size.width < 4.0 || cell.size.height < 4.0) continue;
        CGRect hit = CGRectInset(cell, inset, inset);
        if (hit.size.width <= 0.0 || hit.size.height <= 0.0) hit = cell;
        if (!CGRectContainsPoint(hit, p)) continue;
        CGFloat d = hypot(p.x - CGRectGetMidX(cell), p.y - CGRectGetMidY(cell));
        if (d < bestD) { bestD = d; best = (NSInteger)i; }
    }
    return best;
}

// 6.3.8: actual visible card views are the single source of truth for tap hit-testing.
static BOOL VFViewEffectivelyVisible(UIView *v, UIView *stop) {
    if (!v || !v.window) return NO;
    UIView *a = v; int hops = 0;
    while (a && hops < 24) {
        if (a.hidden || a.alpha <= 0.05) return NO;
        if (a == stop) break;
        a = a.superview; hops++;
    }
    return YES;
}

static id VFCardAppLayout(UIView *card) {
    if (!card) return nil;
    id lay = VFDiagIvarObject(card, "_appLayout");
    if (lay) return lay;
    @try { lay = [card valueForKey:@"appLayout"]; } @catch (__unused NSException *e) { lay = nil; }
    return lay;
}

static NSInteger VFIndexForAppLayout(id layout) {
    if (!layout) return -1;
    id coord = VFCoordinator();
    if (!coord) return -1;
    SEL sel = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:sel]) return -1;
    id obj = ((id (*)(id, SEL))objc_msgSend)(coord, sel);
    if (![obj isKindOfClass:[NSArray class]]) return -1;
    NSArray *arr = (NSArray *)obj;
    NSUInteger n = arr.count;
    for (NSUInteger i = 0; i < n; i++) {
        if (arr[i] == layout) return (NSInteger)i;
    }
    return -1;
}

// 删卡等破坏性操作优先用卡片真实 appLayout 映射到当前最近任务列表；几何估算只作兜底。
static NSInteger VFPreferredCardIndex(UIView *card, UIView *host) {
    if (!card) return -1;
    id layout = VFCardAppLayout(card);
    if (layout) {
        NSInteger idx = VFIndexForAppLayout(layout);
        if (idx >= 0) return idx;
    }
    return VFCardIndexForView(card, host);
}

static UIView *VFAncestorCardFromHit(UIView *hit, UIView *root);

static UIView *VFCardContainerAtVisiblePoint(UIView *host, CGPoint p) {
    if (!host) return nil;
    UIView *sysHit = [host hitTest:p withEvent:nil];
    UIView *hc = VFAncestorCardFromHit(sysHit, host);
    if (hc && VFViewEffectivelyVisible(hc, host)) {
        CGRect r = [hc convertRect:hc.bounds toView:host];
        if (r.size.width > 6.0 && r.size.height > 6.0 &&
            CGRectContainsPoint(r, p) && CGRectIntersectsRect(r, host.bounds)) return hc;
    }
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    UIView *best = nil;
    NSInteger bestZ = -1;
    while (stack.count > 0 && visited < 2200) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn) && VFViewEffectivelyVisible(v, host)) {
            CGRect r = [v convertRect:v.bounds toView:host];
            if (r.size.width > 6.0 && r.size.height > 6.0 &&
                CGRectContainsPoint(r, p) && CGRectIntersectsRect(r, host.bounds)) {
                NSInteger z = v.superview ? (NSInteger)[v.superview.subviews indexOfObject:v] : 0;
                if (best == nil || z >= bestZ) { best = v; bestZ = z; }
            }
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return best;
}

static UIView *VFAncestorCardFromHit(UIView *hit, UIView *root) {
    UIView *a = hit;
    while (a && a != root) {
        if (VFIsCardContainerClass(NSStringFromClass([a class])) && !a.hidden && a.alpha > 0.05) return a;
        a = a.superview;
    }
    return nil;
}

// Strict card-at-point lookup: the point must be inside a real visible card container.
// Blank space (including the gaps between cards and the header band above a card)
// returns -1 -> blank tap -> return to Home.
static UIView *VFCardContainerAtRoot(UIView *root, CGPoint p) {
    if (!root) return nil;
    // Prefer the system hit-test path: it respects orientation wrappers, transforms
    // and disabled interaction views that a manual frame scan can miss in landscape.
    UIView *systemHit = [root hitTest:p withEvent:nil];
    UIView *hitCard = VFAncestorCardFromHit(systemHit, root);
    if (hitCard) return hitCard;

    NSMutableArray *stack = [NSMutableArray arrayWithObject:root];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn) && !v.hidden && v.alpha > 0.05) {
            CGRect r = [v convertRect:v.bounds toView:root];
            if (r.size.width > 6.0 && r.size.height > 6.0 &&
                CGRectContainsPoint(CGRectInset(r, -1.0, -1.0), p)) {
                hitCard = v;
                break;
            }
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return hitCard;
}

static UIView *VFCardContainerAtPoint(UIView *host, CGPoint p) {
    if (!host) return nil;
    UIView *hitCard = VFCardContainerAtRoot(host, p);
    if (hitCard) return hitCard;
    UIWindow *win = host.window;
    if (win && win != host) {
        CGPoint wp = [host convertPoint:p toView:win];
        hitCard = VFCardContainerAtRoot(win, wp);
    }
    return hitCard;
}

// 6.2: app-icon/name header above a card. Tapping it should open that app instead of
// being treated as blank space (which used to exit the switcher by mistake).
static UIView *VFCardHeaderAtPoint(UIView *host, CGPoint p) {
    if (!host) return nil;
    UIView *hit = nil;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if ([cn containsString:@"ItemContainerHeaderView"] && !v.hidden && v.alpha > 0.05) {
            CGRect r = [v convertRect:v.bounds toView:host];
            if (r.size.width > 8.0 && r.size.height > 4.0 &&
                CGRectContainsPoint(CGRectInset(r, -6.0, -6.0), p)) {
                hit = v;
                break;
            }
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return hit;
}

// 6.3.6: 点击判定不再把整行图标+名称头部当成卡片，只认头部里的图标本体；
// 头部其余区域视为背景空白。
static UIView *VFCardHeaderAtPointExact(UIView *host, CGPoint p) {
    if (!host) return nil;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if ([cn containsString:@"ItemContainerHeaderView"] && VFViewEffectivelyVisible(v, host)) {
            CGRect r = [v convertRect:v.bounds toView:host];
            if (r.size.width > 8.0 && r.size.height > 4.0 &&
                CGRectContainsPoint(r, p) && CGRectIntersectsRect(r, host.bounds)) return v;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return nil;
}

static UIView *VFCardHeaderIconView(UIView *hdr) {
    if (!hdr) return nil;
    UIView *best = nil;
    CGFloat bestArea = 0.0;
    CGFloat hh = hdr.bounds.size.height;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:hdr];
    int visited = 0;
    while (stack.count > 0 && visited < 200) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        if (v != hdr && !v.hidden && v.alpha > 0.05 && v.window) {
            NSString *cn = NSStringFromClass([v class]);
            if (![cn containsString:@"Label"]) {
                BOOL iconClass = ([v isKindOfClass:[UIImageView class]] ||
                                  [cn containsString:@"Icon"] ||
                                  [cn containsString:@"ImageView"]);
                CGRect r = [v convertRect:v.bounds toView:hdr];
                CGFloat ar = (r.size.height > 0.1) ? (r.size.width / r.size.height) : 0.0;
                CGFloat minSide = MAX(6.0, hh * 0.35);
                if (iconClass && r.size.width >= minSide && r.size.height >= minSide &&
                    r.size.height <= hh * 1.15 &&
                    r.size.width <= hdr.bounds.size.width * 0.55 &&
                    CGRectGetMidX(r) < CGRectGetMidX(hdr.bounds) &&
                    ar >= 0.60 && ar <= 1.70) {
                    CGFloat area = r.size.width * r.size.height;
                    if (area > bestArea) { bestArea = area; best = v; }
                }
            }
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return best;
}

// 6.2.27: pan starting on the app icon/name header should drag the same single
// card, not be treated as a miss. Map the header's slot back to its visible card.
static UIView *VFCardContainerForHeader(UIView *host, UIView *hdr) {
    if (!host || !hdr) return nil;
    NSInteger idx = VFCardIndexForView(hdr, host);
    if (idx < 0) return nil;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn)) {
            CGRect r = [v convertRect:v.bounds toView:host];
            if (!v.hidden && v.alpha > 0.05 && r.size.width > 6.0 && r.size.height > 6.0 &&
                CGRectIntersectsRect(r, host.bounds) && VFCardIndexForView(v, host) == idx) {
                return v;
            }
            continue;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return nil;
}

static UIView *VFPanCardAtPoint(UIView *host, CGPoint p) {
    UIView *card = VFCardContainerAtPoint(host, p);
    if (card) return card;
    UIView *hdr = VFCardHeaderAtPoint(host, p);
    if (hdr) return VFCardContainerForHeader(host, hdr);
    return nil;
}

// Opens the app for the given card index through the coordinator's switcher->app
// selector. Our coordinator hook intercepts it and runs the unified exit engine.
static void VFOpenCardAtIndex(NSInteger idx) {
    if (idx < 0) return;
    id coord = VFCoordinator();
    if (!coord) return;
    SEL rsel = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:rsel]) return;
    NSArray *layouts = ((id (*)(id, SEL))objc_msgSend)(coord, rsel);
    if (![layouts isKindOfClass:[NSArray class]] || (NSUInteger)idx >= layouts.count) {
        
        return;
    }
    id layout = layouts[(NSUInteger)idx];
    SEL ds = NSSelectorFromString(@"_dismissSwitcherNoninteractivelyToAppLayout:dismissFloatingSwitcher:animated:");
    if (![coord respondsToSelector:ds]) {
        VFClearHideForLeave();
        VFCapsuleHide();
        return;
    }
    
    // vgrid18: leaving the switcher into an app — the ✕ must go with the switcher.
    NSString *bid = VFLayoutBundleID(layout);
    if (bid.length) VFStampAppLastUsed(bid, [NSDate date]);
    // 6.2: make the opened app the most recent one so the next switcher open puts
    // it first (grid/timeline index 0, capsule left card).
    // 6.2: move the opened app to recents index 0 through SBAppSwitcherModel so its
// delegate notifications also refresh the live switcher's layout list (calling
// _addAppLayoutToFront: directly could reorder the bar but leave card indexes stale).
SEL modelAddFront = NSSelectorFromString(@"addToFront:");
BOOL movedFront = NO;
id model = nil;
@try { model = [coord valueForKey:@"_mainSwitcherModel"]; } @catch (__unused NSException *e) { model = nil; }
if (!model) { @try { model = [coord valueForKey:@"mainSwitcherModel"]; } @catch (__unused NSException *e) { model = nil; } }
if (model && [model respondsToSelector:modelAddFront]) {
    @try { ((void (*)(id, SEL, id))objc_msgSend)(model, modelAddFront, layout); movedFront = YES; }
    @catch (__unused NSException *e) {}
}
if (!movedFront) {
    SEL frontSel = NSSelectorFromString(@"_addAppLayoutToFront:");
    if ([coord respondsToSelector:frontSel]) {
        @try { ((void (*)(id, SEL, id))objc_msgSend)(coord, frontSel, layout); movedFront = YES; }
        @catch (__unused NSException *e) {}
    }
}
if (!movedFront) {
    Class vcCls = NSClassFromString(@"SBMainSwitcherViewController");
    id vc = nil;
    if (vcCls && [vcCls respondsToSelector:@selector(sharedInstance)])
        vc = ((id (*)(id, SEL))objc_msgSend)(vcCls, @selector(sharedInstance));
    SEL frontSel = NSSelectorFromString(@"_addAppLayoutToFront:");
    if (vc && [vc respondsToSelector:frontSel]) {
        @try { ((void (*)(id, SEL, id))objc_msgSend)(vc, frontSel, layout); }
        @catch (__unused NSException *e) {}
    }
}
// Tell active switcher controllers to re-read the reordered layout list now, so the
// next open cannot pair the new bar order with stale card indexes.
SEL notifySel = NSSelectorFromString(@"_notifySwitcherControllersAppLayoutsDidChange");
if (movedFront && [coord respondsToSelector:notifySel]) {
    @try { ((void (*)(id, SEL))objc_msgSend)(coord, notifySel); }
    @catch (__unused NSException *e) {}
}
    VFClearHideForLeave();
    VFCapsuleHide();
    @try {
        ((void (*)(id, SEL, id, BOOL, BOOL))objc_msgSend)(coord, ds, layout, NO, YES);
    } @catch (NSException *e) {
        
    }
}

// ---- 4.15.0: contextual dismiss (opened from an app -> zoom its card to the app;
//      opened from Home -> shrink/fade away like app->home) ------------------------

// Bundle id of the app currently sitting behind the switcher, or nil when the
// switcher was opened from the Home screen / SpringBoard itself.

static NSString *VFDisplayItemBundleID(id it) {
    if (!it) return nil;
    for (NSString *key in @[@"bundleIdentifier", @"_bundleIdentifier"]) {
        SEL sel = NSSelectorFromString(key);
        @try {
            if ([it respondsToSelector:sel]) {
                id v = ((id (*)(id, SEL))objc_msgSend)(it, sel);
                if ([v isKindOfClass:[NSString class]] && [v length]) return v;
            }
        } @catch (NSException *e) {}
    }
    @try { id v = [it valueForKey:@"bundleIdentifier"]; if ([v isKindOfClass:[NSString class]] && [v length]) return v; } @catch (NSException *e) {}
    return nil;
}

static NSString *VFLayoutBundleID(id layout) {
    if (!layout) return nil;
    NSString *bid = VFDisplayItemBundleID(layout);
    if (bid) return bid;
    NSArray *items = nil;
    @try {
        SEL as = NSSelectorFromString(@"allItems");
        if ([layout respondsToSelector:as]) {
            id a = ((id (*)(id, SEL))objc_msgSend)(layout, as);
            if ([a isKindOfClass:[NSArray class]]) items = a;
        }
    } @catch (NSException *e) {}
    if (!items) {
        @try {
            SEL cs = NSSelectorFromString(@"centerItem");
            if ([layout respondsToSelector:cs]) {
                id c = ((id (*)(id, SEL))objc_msgSend)(layout, cs);
                if (c) items = @[c];
            }
        } @catch (NSException *e) {}
    }
    for (id it in items) {
        NSString *b = VFDisplayItemBundleID(it);
        if (b) return b;
    }
    return nil;
}

// Index of the current (frontmost) app's card in recentAppLayouts, or -1 when
// the switcher is over Home (or the app cannot be matched).

// Display item / layout deletion helpers. We capture the display item at swipe
// commit time so a delayed deletion (after the slide-out animation) never deletes
// the wrong card if SpringBoard shifts indices in between.
static id VFCardDisplayItemAtIndex(NSInteger idx) {
    if (idx < 0) return nil;
    id coord = VFCoordinator();
    if (!coord) return nil;
    SEL rsel = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:rsel]) return nil;
    NSArray *layouts = ((id (*)(id, SEL))objc_msgSend)(coord, rsel);
    if (![layouts isKindOfClass:[NSArray class]] || (NSUInteger)idx >= layouts.count) return nil;
    id layout = layouts[(NSUInteger)idx];
    id item = nil;
    SEL cSel = NSSelectorFromString(@"centerItem");
    if ([layout respondsToSelector:cSel]) item = ((id (*)(id, SEL))objc_msgSend)(layout, cSel);
    if (!item) {
        SEL aSel = NSSelectorFromString(@"allItems");
        if ([layout respondsToSelector:aSel]) {
            NSArray *all = ((id (*)(id, SEL))objc_msgSend)(layout, aSel);
            if ([all isKindOfClass:[NSArray class]] && all.count > 0) item = all.firstObject;
        }
    }
    return item;
}

// 6.3.26: 清空全部后台分段动画的单步辅助。找出当前可见、即将被删除的那张真实卡片，
// 先轻微缩小淡出，再调用原 bulk 删除接口；若删除失败恢复透明度/缩放。不截图、不建浮层。
static UIView *VFClearVisibleCardForBundle(NSString *bid) {
    if (!bid.length || !gVFHostView) return nil;
    id coord = VFCoordinator();
    if (!coord) return nil;
    SEL rsel = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:rsel]) return nil;
    id obj = ((id (*)(id, SEL))objc_msgSend)(coord, rsel);
    if (![obj isKindOfClass:[NSArray class]]) return nil;
    NSArray *layouts = (NSArray *)obj;
    NSInteger idx = -1;
    for (NSUInteger i = 0; i < layouts.count; i++) {
        if ([VFLayoutBundleID(layouts[i]) isEqualToString:bid]) { idx = (NSInteger)i; break; }
    }
    if (idx < 0) return nil;
    NSUInteger count = VFRecentAppCount();
    if (count == 0) return nil;
    UIView *host = gVFHostView;
    VFLayout L = VFLayoutMake(count, host.bounds, 26.0, gVFNativeScale);
    if ((NSUInteger)idx >= L.count) return nil;
    CGFloat oy = (gVFMode == VF_MODE_CAPSULE) ? 0.0 : VFOuterScrollOffsetY(host);
    CGRect cell = VFCellFrame(L, (NSUInteger)idx, oy);
    if (cell.origin.x < -1000.0 || cell.size.width < 4.0 || cell.size.height < 4.0) return nil;
    CGPoint p = CGPointMake(CGRectGetMidX(cell), CGRectGetMidY(cell));
    if (!CGRectContainsPoint(CGRectInset(host.bounds, 8.0, 8.0), p)) return nil;
    UIView *card = VFCardContainerAtPoint(host, p);
    if (!card || !card.window || VFPreferredCardIndex(card, host) != idx) return nil;
    return card;
}

static BOOL VFClearTryStageCardDelete(NSString *bid, id killer, SEL bulkSel, void (^completed)(void)) {
    if (!bid.length || !killer || !bulkSel || !gVFHostView || !gVFHostView.window ||
        gVFExiting || UIAccessibilityIsReduceMotionEnabled()) return NO;
    UIView *card = VFClearVisibleCardForBundle(bid);
    if (!card) return NO;
    UIWindow *win = card.window;
    UIView *hdr = win ? VFFindHeaderForCard(card, win) : nil;
    CGFloat oldCardAlpha = card.alpha;
    CGFloat oldHdrAlpha = hdr ? hdr.alpha : 1.0;
    CGAffineTransform oldCardT = card.transform;
    NSUInteger total = VFRecentAppCount();
    NSTimeInterval dur = (total > 8) ? 0.075 : 0.12;
    VFDiagLogf(@"CLEAR-STAGE bid=%@ dur=%.2f", bid, dur);
    __weak UIView *wc = card;
    __weak UIView *wh = hdr;
    __weak id wkiller = killer;
    SEL sel = bulkSel;
    [UIView animateWithDuration:dur delay:0.0
                        options:(UIViewAnimationOptionCurveEaseIn |
                                 UIViewAnimationOptionBeginFromCurrentState |
                                 UIViewAnimationOptionAllowUserInteraction)
                     animations:^{
        wc.alpha = 0.0;
        wc.transform = CGAffineTransformMakeScale(0.94, 0.94);
        wh.alpha = 0.0;
    } completion:^(BOOL finished) {
        NSUInteger before = VFRecentAppCount();
        id k = wkiller;
        if (k) {
            @try { ((void (*)(id, SEL, id))objc_msgSend)(k, sel, bid); } @catch (__unused NSException *e) {}
        }
        NSUInteger after = VFRecentAppCount();
        if (after >= before) {
            UIView *c = wc;
            UIView *h = wh;
            if (c && c.window) {
                c.alpha = oldCardAlpha;
                c.transform = oldCardT;
            }
            if (h && h.window) h.alpha = oldHdrAlpha;
        }
        if (completed) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.02 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                completed();
            });
        }
    }];
    return YES;
}

static BOOL VFKillCardItem(id item) {
    if (!item) return NO;
    id coord = VFCoordinator();
    if (!coord) return NO;
    SEL delSel = NSSelectorFromString(@"deleteAppLayoutForDisplayItem:");
    if (![coord respondsToSelector:delSel]) return NO;
    Method delMethod = class_getInstanceMethod(object_getClass(coord), delSel);
    const char *delEnc = delMethod ? method_getTypeEncoding(delMethod) : NULL;
    BOOL returnsBool = (delEnc && (delEnc[0] == 'B' || delEnc[0] == 'c' || delEnc[0] == 'i'));
    BOOL did = NO;
    NSInteger oldSel = gVFSelectedIndex;
    @try {
        if (returnsBool) {
            did = ((BOOL (*)(id, SEL, id))objc_msgSend)(coord, delSel, item);
        } else {
            ((void (*)(id, SEL, id))objc_msgSend)(coord, delSel, item);
            did = YES;
        }
    } @catch (NSException *e) { did = NO; }
    NSUInteger remain = VFRecentAppCount();
    gVFCachedCount = remain > 0 ? remain : 1;
    if (did) {
        // 6.3.12: 只有删除事务确实成功才启动胶囊收敛重排；失败时不触发 5 轮延时布局。
        VFCapsuleAfterDelete(oldSel);
    }
    return did;
}
