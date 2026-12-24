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
    NSRange vis = VFDisplayedRange(count);
    NSInteger best = -1;
    CGFloat bestD = CGFLOAT_MAX;
    for (NSUInteger i = vis.location; i < vis.location + vis.length; i++) {
        CGRect cell = VFCellFrame(L, i, oy);
        CGFloat d = hypot(q.x - CGRectGetMidX(cell), q.y - CGRectGetMidY(cell));
        if (d < bestD) { bestD = d; best = (NSInteger)i; }
    }
    if (bestD > 200.0) return -1;
    return best;
}

// Strict card-at-point lookup: the point must be inside a real visible card container.
// Blank space (including the gaps between cards and the header band above a card)
// returns -1 -> blank tap -> return to Home.
static UIView *VFCardContainerAtPoint(UIView *host, CGPoint p) {
    if (!host) return nil;
    UIView *hitCard = nil;
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count > 0 && visited < 1500) {
        UIView *v = stack.lastObject; [stack removeLastObject]; visited++;
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn) && !v.hidden && v.alpha > 0.05) {
            CGRect r = [v convertRect:v.bounds toView:host];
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
    
    // vgrid18: leaving the switcher into an app — overlay chrome must go with it.
    NSString *bid = VFLayoutBundleID(layout);
    if (bid.length) VFStampAppLastUsed(bid, [NSDate date]);
    VFCapsuleLog(@"open idx=%ld bid=%@", (long)idx, bid ?: @"?");
    VFClearHideForLeave();
    VFCapsuleHide();
    @try {
        BOOL ok = ((BOOL (*)(id, SEL, id, BOOL, BOOL))objc_msgSend)(coord, ds, layout, NO, YES);
        VFCapsuleLog(@"open dismiss ret=%d", ok ? 1 : 0);
    } @catch (NSException *e) {
        VFCapsuleLog(@"open exception %@", e);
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

// Recent-app layout access is the single source used by card selection, HUD and
// capsule chrome. Other layers must not query coordinator.recentAppLayouts again.
static NSArray *VFRecentLayoutsSafe(void) {
    id coord = VFCoordinator();
    if (!coord) return @[];
    SEL sel = NSSelectorFromString(@"recentAppLayouts");
    if (![coord respondsToSelector:sel]) return @[];
    id obj = nil;
    @try {
        obj = ((id (*)(id, SEL))objc_msgSend)(coord, sel);
    } @catch (NSException *e) { return @[]; }
    return [obj isKindOfClass:[NSArray class]] ? (NSArray *)obj : @[];
}

static NSString *VFFrontmostBundleID(void) {
    id (*msg)(id, SEL) = (id (*)(id, SEL))objc_msgSend;
    id front = nil;

    @try {
        Class acCls = NSClassFromString(@"SBApplicationController");
        id ac = acCls ? ((id (*)(id, SEL))msg)(acCls, @selector(sharedInstance)) : nil;
        if (ac && [ac respondsToSelector:@selector(frontmostApplication)]) {
            front = msg(ac, @selector(frontmostApplication));
        }
    } @catch (NSException *e) {}

    if (!front) {
        @try {
            Class wsCls = NSClassFromString(@"SBMainWorkspace");
            id ws = wsCls ? ((id (*)(id, SEL))msg)(wsCls, @selector(sharedInstance)) : nil;
            if (ws && [ws respondsToSelector:@selector(frontmostApplication)]) {
                front = msg(ws, @selector(frontmostApplication));
            }
        } @catch (NSException *e) {}
    }

    if (!front) {
        @try {
            UIApplication *app = [UIApplication sharedApplication];
            SEL sel = @selector(_accessibilityFrontMostApplication);
            if (app && [app respondsToSelector:sel]) front = msg(app, sel);
        } @catch (NSException *e) {}
    }

    NSString *bid = VFDisplayItemBundleID(front);
    if (!bid && front) bid = NSStringFromClass([front class]);
    if ([bid isEqualToString:@"com.apple.springboard"]) return nil;
    return bid.length ? bid : nil;
}

static NSInteger VFLayoutIndexForBundleID(NSArray *layouts, NSString *bid) {
    if (!bid.length || !layouts.count) return -1;
    for (NSUInteger i = 0; i < layouts.count; i++) {
        NSString *layoutBid = VFLayoutBundleID(layouts[i]);
        if ([layoutBid isEqualToString:bid]) return (NSInteger)i;
    }
    return -1;
}

// Selection resolution belongs to the card layer: the capsule left card should
// follow the app actually behind the switcher, not a hard-coded index zero.
static NSInteger VFSelectedLayoutIndex(void) {
    NSString *bid = VFFrontmostBundleID();
    if (!bid) return -1;
    return VFLayoutIndexForBundleID(VFRecentLayoutsSafe(), bid);
}

static void VFResolveSelectedIndex(void) {
    NSArray *layouts = VFRecentLayoutsSafe();
    NSUInteger count = layouts.count;
    if (count == 0) {
        gVFSelectedIndex = 0;
        return;
    }

    NSInteger resolved = VFSelectedLayoutIndex();
    if (resolved < 0) resolved = gVFSelectedIndex;
    if (resolved < 0) resolved = 0;
    if ((NSUInteger)resolved >= count) resolved = (NSInteger)count - 1;
    gVFSelectedIndex = resolved;
    NSString *bid = VFLayoutBundleID(layouts[(NSUInteger)resolved]);
    VFCapsuleLog(@"resolve selected idx=%ld/%lu bid=%@", (long)resolved, (unsigned long)count, bid ?: @"?");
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
    BOOL did = YES;
    NSInteger oldSel = gVFSelectedIndex;
    @try { ((void (*)(id, SEL, id))objc_msgSend)(coord, delSel, item); }
    @catch (NSException *e) { did = NO; }
    NSUInteger remain = VFRecentAppCount();
    gVFCachedCount = remain > 0 ? remain : 1;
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
