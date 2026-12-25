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

// Offset of the outer grid scroll view: prefer the authoritative offset captured in the
// modifier's layout pass, fall back to the scroll view with the tallest content.
static CGFloat VFOuterScrollOffsetY(UIView *host) {
    if (gVFHasGridOffset) return gVFLastGridOffsetY;
    UIScrollView *sv = VFFindOuterScroll(host);
    return sv ? sv.contentOffset.y : 0.0;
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

// 6.2: guard band around cards so a slightly-off tap near a card edge does not
// accidentally dismiss the whole switcher.
static BOOL VFPointNearCard(UIView *host, CGPoint p, CGFloat margin) {
    if (!host) return NO;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn) && !v.hidden && v.alpha > 0.05) {
            CGRect r = [v convertRect:v.bounds toView:host];
            if (r.size.width > 6.0 && r.size.height > 6.0 &&
                CGRectContainsPoint(CGRectInset(r, -margin, -margin), p)) return YES;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return NO;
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
        VFDiagScheduleDump(@"delete:0.15", 0.15, NO);
        VFDiagScheduleDump(@"delete:0.45", 0.45, YES);
    }
    VFCapsuleAfterDelete(oldSel);
    return did;
}

#pragma mark - Unified exit engine
//
//  VFlow 4.15.0 — native card->app zoom + fast transaction settle (fix quick re-open bounce-back)
//
//  SpringBoard's own animated switcher transitions sample the layout modifier's card
//  frames (wrong for our 2-column grid -> stranded cards / flash), so VFlow always
//  tears the switcher down synchronously with the NON-animated native dismiss and plays
//  the visible transition itself on a screenshot overlay (zero residue on SpringBoard's
//  own views -> no grey screen, no leftover, next open is pristine).
//
//  4.3 transitions (smooth iOS-style easing, no spring / no overshoot):
//
//    Card tap -> App   continuous zoom from the tapped card:
//        the tapped card is cropped out of the snapshot and moves + scales directly
//        to the screen centre in one ease-in-out animation. Its corner radius stays
//        untouched; there is no independent rounded-to-square animation. The rest of
//        the switcher fades away and the enlarged card dissolves into the live app.
//
//    Blank tap / Home / clear-all -> Home   smooth retreat:
//        the whole frozen frame eases to 90% and fades in ONE animation, revealing
//        the Home Screen behind. No spring, no rebound, no velocity kick.
//
//  Triggers:
//    Main  = dismissMainSwitcherNoninteractivelyAnimated:
//    ToApp = _dismissSwitcherNoninteractivelyToAppLayout:dismissFloatingSwitcher:animated:
//            (our own card tap -> zoom style; any other call such as the Home button
//             -> retreat style)
//    All   = dismissAllSwitchersNoninteractivelyAnimated:
//



