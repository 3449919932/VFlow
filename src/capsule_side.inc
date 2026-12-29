// VFlow 7.0 module: capsule_side.inc

// VFlow 6.3.12: 胶囊侧栏/竖向双卡分支（从 VFCapsule.inc 拆出，保持可维护性）

// 不再按固定时间窗口放行，也不依赖时真时假的 isAnySwitcherVisible，避免正常上划时控件闪烁。
static BOOL VFClearLeaveSuppressed(void) {
    return VFStateSuppressed(&gVFVisState) != 0;
}

// 会整屏盖住卡片，只剩 HUD/侧栏悬浮，点击卡片区域被当成空白（TAP-BLANK-DISMISS）。
static void VFCapsuleEnsureBgOrder(UIView *host) {
    UIView *bg = gVFCapsuleBg;
    if (!host || !bg || bg.superview != host) return;
    UIView *scrollAnchor = nil;
    for (UIView *sub in host.subviews) {
        if (sub == bg) continue;
        NSString *cn = NSStringFromClass([sub class]);
        if ([cn isEqualToString:@"SBAppSwitcherScrollView"] ||
            [cn containsString:@"AppSwitcherScrollView"] ||
            [cn containsString:@"FluidSwitcherTouchPassThroughScrollView"]) {
            scrollAnchor = sub;
            break;
        }
    }
    if (!scrollAnchor || scrollAnchor == bg) return;
    NSArray *subs = host.subviews;
    NSInteger bi = [subs indexOfObjectIdenticalTo:bg];
    NSInteger si = [subs indexOfObjectIdenticalTo:scrollAnchor];
    BOOL fixed = NO;
    if (bi != NSNotFound && si != NSNotFound && bi > si) {
        [host insertSubview:bg belowSubview:scrollAnchor];
        fixed = YES;
    }
    UIView *scrim = gVFDragScrim;
    if (scrim && scrim.superview == host && scrim != bg) {
        subs = host.subviews;
        NSInteger s2 = [subs indexOfObjectIdenticalTo:scrim];
        NSInteger b2 = [subs indexOfObjectIdenticalTo:bg];
        NSInteger a2 = [subs indexOfObjectIdenticalTo:scrollAnchor];
        if (b2 != NSNotFound && a2 != NSNotFound && s2 != NSNotFound &&
            !(s2 > b2 && s2 < a2)) {
            [host insertSubview:scrim aboveSubview:bg];
            fixed = YES;
        }
    }
    if (fixed) VFDiagLogf(@"CAP-BG-ORDER bg-below-scroll fixed=1");
}

static void VFCapsuleRebuildBarSide(NSArray *bids, NSUInteger n, NSInteger sel, BOOL same) {
    UIScrollView *sc = gVFCapsuleBarScroll;
    if (!sc) return;
    if (!same) {
        for (UIView *v in sc.subviews) [v removeFromSuperview];
        gVFCapsuleLastBIDs = [bids copy];
        CGFloat barW = gVFCapsuleBar ? gVFCapsuleBar.bounds.size.width : kVFCapsuleSideBarW;
        if (barW < 1.0) barW = kVFCapsuleSideBarW;
        CGFloat itemW = 56.0, itemH = 68.0, iconSize = 44.0;
        CGFloat xInset = MAX(3.0, (barW - itemW) * 0.5);
        CGFloat sideInset = MAX(3.0, (sc.bounds.size.height - itemH) * 0.5);
        CGFloat y = sideInset;
        VFCapsuleTarget *target = VFCapsuleTargetShared();
        for (NSUInteger i = 0; i < n; i++) {
            NSString *bid = bids[i];
            if (!bid.length) continue;
            UIButton *b = [UIButton buttonWithType:UIButtonTypeCustom];
            b.frame = CGRectMake(xInset, y, itemW, itemH);
            b.accessibilityIdentifier = bid;
            b.tag = (NSInteger)i;
            b.backgroundColor = [UIColor clearColor];
            NSString *name = VFCapsuleAppName(bid);
            UIView *box = [[UIView alloc] initWithFrame:CGRectMake((itemW - iconSize - 8.0) * 0.5, 0.0, iconSize + 8.0, iconSize + 8.0)];
            box.tag = 7701;
            box.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.12];
            box.layer.cornerRadius = 15.0;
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
            y += itemH + 6.0;
        }
        sc.contentSize = CGSizeMake(barW, MAX(y + sideInset - 6.0, sc.bounds.size.height));
    } else {
        CGFloat maxY = 0.0;
        for (UIView *v in sc.subviews) {
            if ([v isKindOfClass:[UIButton class]]) maxY = MAX(maxY, CGRectGetMaxY(v.frame));
        }
        CGFloat padY = MAX(3.0, (sc.bounds.size.height - 68.0) * 0.5);
        sc.contentSize = CGSizeMake(sc.bounds.size.width, MAX(maxY + padY - 6.0, sc.bounds.size.height));
    }
}

static void VFCapsuleLayoutSide(UIView *host, VFLayout L, CGFloat W, CGFloat H, CGFloat safeTop, CGFloat hintY, CGFloat sb) {
    UIView *bar = gVFCapsuleBar;
    UIView *hint = gVFCapsuleHint;

    // ---- 6.3.12 侧栏胶囊：竖向双卡 + 左/右侧图标栏 + 走廊内竖排内存/✕ ----
    CGFloat cardBottom = L.topInset + L.headerH + L.cellH;
    NSUInteger capCount = VFRecentAppCount();
    NSInteger capSel = VFClampedSelected(capCount);
    NSUInteger capShown = VFDisplayedCountFor(capCount, capSel);
    if (capShown > 1) cardBottom += L.gapY + L.cellH;
    CGFloat bottomGap = MAX(10.0, H * 0.016);
    CGFloat barW = kVFCapsuleSideBarW;
    CGFloat gearTopY = (safeTop > 20.5) ? (safeTop + 6.0) : 22.0;
    CGFloat gearBottom = gearTopY + 32.0;
    CGFloat barTop = MAX(MAX(hintY + 24.0, 34.0), gearBottom + 10.0);
    CGFloat barBottom = H - sb - bottomGap;
    if (barBottom - barTop < 180.0) barTop = MAX(gearBottom + 6.0, barBottom - 180.0);
    BOOL sideRight = (gVFCapsuleDock != 2);
    CGFloat barX = sideRight ? (W - kVFCapsuleSideBarEdge - barW) : kVFCapsuleSideBarEdge;
    CGFloat cardLeft = L.marginX;
    CGFloat cardRight = L.marginX + L.cellW;
    CGFloat colCenterX, corridorW;
    if (sideRight) {
        colCenterX = (cardRight + barX) * 0.5;
        corridorW = barX - cardRight;
    } else {
        colCenterX = ((barX + barW) + cardLeft) * 0.5;
        corridorW = cardLeft - (barX + barW);
    }
    CGFloat clearD = 34.0;
    CGFloat memThick = 30.0;
    CGFloat vGap = 14.0;
    NSString *memPlain = VFMemoryString() ?: @"";
    BOOL showMem = (gShowCapsuleMemory && gVFCapsuleMemoryLabel && memPlain.length > 0);
    NSMutableString *memCompact = [NSMutableString string];
    for (NSUInteger i = 0; i < memPlain.length; i++) {
        unichar ch = [memPlain characterAtIndex:i];
        if (ch == ' ') continue;
        [memCompact appendFormat:@"%C", ch];
    }
    NSUInteger memChars = memCompact.length;
    CGFloat memLineH = 10.8;
    CGFloat pillLen = 0.0;
    UIFont *mf = [UIFont monospacedDigitSystemFontOfSize:10.0 weight:UIFontWeightMedium];
    NSMutableParagraphStyle *mps = [[NSMutableParagraphStyle alloc] init];
    mps.alignment = NSTextAlignmentCenter;
    mps.minimumLineHeight = memLineH;
    mps.maximumLineHeight = memLineH;
    if (showMem && memChars > 0) {
        CGFloat capLen = MAX(90.0, H * 0.42);
        if ((CGFloat)memChars * memLineH + 16.0 > capLen) {
            memLineH = MAX(8.0, (capLen - 16.0) / (CGFloat)memChars);
            mps.minimumLineHeight = memLineH;
            mps.maximumLineHeight = memLineH;
        }
        pillLen = ceil((CGFloat)memChars * memLineH + 16.0);
    }
    CGFloat stackH = (showMem ? (pillLen + vGap) : 0.0) + clearD;
    CGFloat stackY = MAX(barTop, (H - stackH) * 0.5);
    if (stackY + stackH > barBottom) stackY = MAX(barTop, barBottom - stackH);
    if (gVFCapsuleMemoryLabel) {
        if (gShowCapsuleMemory) {
            BOOL wasNotSide = (gVFCapsuleMemoryLabel.numberOfLines != 0 ||
                               gVFCapsuleMemoryLabel.lineBreakMode != NSLineBreakByCharWrapping ||
                               fabs(gVFCapsuleMemoryLabel.layer.cornerRadius - memThick * 0.5) > 0.01);
            if (!gVFCapsuleSideAnimating) gVFCapsuleMemoryLabel.transform = CGAffineTransformIdentity;
            gVFCapsuleMemoryLabel.font = mf;
            gVFCapsuleMemoryLabel.adjustsFontSizeToFitWidth = NO;
            gVFCapsuleMemoryLabel.minimumScaleFactor = 1.0;
            gVFCapsuleMemoryLabel.numberOfLines = 0;
            gVFCapsuleMemoryLabel.lineBreakMode = NSLineBreakByCharWrapping;
            gVFCapsuleMemoryLabel.textAlignment = NSTextAlignmentCenter;
            gVFCapsuleMemoryLabel.layer.cornerRadius = memThick * 0.5;
            NSMutableString *vtext = [NSMutableString string];
            for (NSUInteger i = 0; i < memCompact.length; i++) {
                if (i > 0) [vtext appendString:@"\n"];
                [vtext appendFormat:@"%C", [memCompact characterAtIndex:i]];
            }
            CGSize wantBounds = CGSizeMake(memThick, pillLen);
            CGPoint wantCenter = CGPointMake(colCenterX, stackY + pillLen * 0.5);
            BOOL needText = (![gVFCapsuleMemoryLabel.attributedText.string isEqualToString:vtext]);
            BOOL needGeom = (!CGSizeEqualToSize(gVFCapsuleMemoryLabel.bounds.size, wantBounds) ||
                             !CGPointEqualToPoint(gVFCapsuleMemoryLabel.center, wantCenter));
            if (needText || needGeom || wasNotSide) {
                int sideThemeRegion = (gVFCapsuleDock == 2) ? VFThLeft : VFThRight;
                NSAttributedString *newAttr = [[NSAttributedString alloc] initWithString:vtext attributes:@{
                    NSFontAttributeName: mf,
                    NSForegroundColorAttributeName: VFThemeFg(sideThemeRegion),
                    NSParagraphStyleAttributeName: mps
                }];
                if (needText) {
                    VFAnimateMemoryTextChange(gVFCapsuleMemoryLabel, ^{ gVFCapsuleMemoryLabel.attributedText = newAttr; });
                } else {
                    gVFCapsuleMemoryLabel.attributedText = newAttr;
                }
            }
            if (needGeom) {
                if (!CGSizeEqualToSize(gVFCapsuleMemoryLabel.bounds.size, wantBounds)) {
                    gVFCapsuleMemoryLabel.bounds = CGRectMake(0.0, 0.0, wantBounds.width, wantBounds.height);
                }
                if (!CGPointEqualToPoint(gVFCapsuleMemoryLabel.center, wantCenter)) {
                    gVFCapsuleMemoryLabel.center = wantCenter;
                }
            }
        }
    }
    if (gVFCapsuleClearButton) {
        CGFloat clearY = stackY + (showMem ? (pillLen + vGap) : 0.0);
        VFCapsuleSetFrameIfChanged(gVFCapsuleClearButton, CGRectMake(colCenterX - clearD * 0.5, clearY, clearD, clearD));
    }
    if (bar) {
        CGFloat barH = MAX(0.0, barBottom - barTop);
        VFCapsuleSetFrameIfChanged(bar, CGRectMake(barX, barTop, barW, barH));
        VFCapsuleSetFrameIfChanged(gVFCapsuleBarScroll, CGRectMake(0.0, 40.0, barW, MAX(0.0, barH - 42.0)));
        if (gVFCapsuleSideToggle) {
            VFCapsuleSetHiddenIfChanged(gVFCapsuleSideToggle, NO);
            CGFloat toggleS = kVFHUDGearSize;
            CGFloat toggleX = (barW - toggleS) * 0.5;
            if (sideRight) {
                CGFloat gearCenterX = W - kVFHUDGearRightInset - toggleS * 0.5;
                toggleX = gearCenterX - barX - toggleS * 0.5;
            }
            VFCapsuleSetFrameIfChanged(gVFCapsuleSideToggle, CGRectMake(toggleX, 3.0, toggleS, toggleS));
            if (gVFCapsuleSideToggle.superview != bar ||
                bar.subviews.lastObject != gVFCapsuleSideToggle) {
                [bar bringSubviewToFront:gVFCapsuleSideToggle];
            }
        }
    }
    if (gVFCapsuleArrow) { VFCapsuleSetHiddenIfChanged(gVFCapsuleArrow, YES); VFCapsuleSetFrameIfChanged(gVFCapsuleArrow, CGRectZero); }
    if (VFDiagActive()) {
        NSString *layoutKey = [NSString stringWithFormat:@"%ld|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f",
                               (long)gVFCapsuleDock, W, H, L.cellW, L.cellH, L.topInset, cardBottom,
                               stackY, colCenterX, barTop, barBottom - barTop];
        if (VFDiagThrottleKey(layoutKey, 2.0)) {
            VFDiagLogf(@"CAP-LAYOUT side dock=%ld host=(%.1fx%.1f) cell=(%.1fx%.1f) top=%.1f bottom=%.1f stackY=%.1f colX=%.1f corridor=%.1f barX=%.1f barY=%.1f barH=%.1f gap=%.1f",
                      (long)gVFCapsuleDock, W, H, L.cellW, L.cellH, L.topInset, cardBottom,
                      stackY, colCenterX, corridorW, barX, barTop, barBottom - barTop, L.gapY);
        }
    }
    VFCapsuleBringToFrontIfNeeded(host, bar);
    VFCapsuleSetHiddenIfChanged(bar, (!gVFCapsuleVisible || gVFCapsuleBottomBarSuspended));
    VFCapsuleBringToFrontIfNeeded(host, hint);
    VFCapsuleBringToFrontIfNeeded(host, gVFCapsuleClearButton);
    VFCapsuleBringToFrontIfNeeded(host, gVFCapsuleMemoryLabel);
    if (bar && gVFCapsuleBarScroll && bar.bounds.size.height > 1.0) {
        // 仅当图标栏尺寸/方向与已建内容不一致时补一次重建，避免 RequestRelayout 里重复重建。
        if (!gVFCapsuleBarBuiltSide || !CGSizeEqualToSize(gVFCapsuleBarBuiltSize, gVFCapsuleBarScroll.bounds.size)) {
            VFCapsuleRebuildBar(host);
        }
    }
}

static void VFCapsuleCancelDeleteSettle(void) {
    gVFCapsuleDeleteSettleGen++;
}

static BOOL VFCapsuleSettlePass(UIView *host) {
    if (!host || !gVFCapsuleVisible) return NO;
    if (gVFPanActive || gVFCapsuleBarDragging) return NO;
    [host setNeedsLayout];
    [host layoutIfNeeded];
    NSArray *scrolls = VFFindOuterScrolls(host);
    for (UIScrollView *sv in scrolls) {
        [sv setNeedsLayout];
        [sv layoutIfNeeded];
    }
    for (UIScrollView *sv in scrolls) {
        CGPoint co = sv.contentOffset;
        sv.contentOffset = CGPointMake(0.0, co.y + 0.01);
        sv.contentOffset = CGPointMake(0.0, co.y);
    }
    VFCapsuleRebuildBar(host);
    VFCapsuleLayout(host);
    VFCapsuleApplyKnownFallbacks(host);
    VFDiagLogf(@"CAP-SETTLE count=%lu sel=%ld", (unsigned long)VFRecentAppCount(), (long)gVFSelectedIndex);
    return YES;
}

// 7.0.7 perf P0-4: 删卡 settle 的轻量状态签名。
// 仅包含会决定胶囊布局/图标栏/卡片槽位的状态；任一变化都会让后续探针重新执行完整 settle，
// 避免系统延迟布局、应用数量变化、选中项夹紧或尺寸/方向变化被提前结束漏掉。
static uint64_t VFCapsuleSettleMix(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
}

static uint64_t VFCapsuleSettleSignature(UIView *host) {
    uint64_t h = 1469598103934665603ULL;
    if (!host) return 0;
    CGRect hb = host.bounds;
    h = VFCapsuleSettleMix(h, (uint64_t)gVFMode);
    h = VFCapsuleSettleMix(h, (uint64_t)gVFCapsuleDock);
    h = VFCapsuleSettleMix(h, (uint64_t)(int64_t)gVFSelectedIndex);
    h = VFCapsuleSettleMix(h, (uint64_t)llround(gVFNativeScale * 10000.0));
    h = VFCapsuleSettleMix(h, (uint64_t)llround(hb.size.width * 100.0));
    h = VFCapsuleSettleMix(h, (uint64_t)llround(hb.size.height * 100.0));
    h = VFCapsuleSettleMix(h, (uint64_t)llround(gVFSafeTopInset * 100.0));
    h = VFCapsuleSettleMix(h, (uint64_t)llround(gVFSafeBottomInset * 100.0));
    NSArray *layouts = VFRecentLayoutsSafe();
    h = VFCapsuleSettleMix(h, (uint64_t)layouts.count);
    for (id l in layouts) {
        NSString *bid = VFLayoutBundleID(l);
        h = VFCapsuleSettleMix(h, (uint64_t)(bid ? bid.hash : 0));
    }
    if (gVFCapsuleBar) {
        CGSize bs = gVFCapsuleBar.bounds.size;
        h = VFCapsuleSettleMix(h, (uint64_t)llround(bs.width * 100.0));
        h = VFCapsuleSettleMix(h, (uint64_t)llround(bs.height * 100.0));
    }
    if (gVFCapsuleBarScroll) {
        CGSize cs = gVFCapsuleBarScroll.contentSize;
        CGSize fs = gVFCapsuleBarScroll.bounds.size;
        h = VFCapsuleSettleMix(h, (uint64_t)llround(cs.width * 100.0));
        h = VFCapsuleSettleMix(h, (uint64_t)llround(fs.width * 100.0));
        h = VFCapsuleSettleMix(h, (uint64_t)llround(fs.height * 100.0));
    }
    return h;
}

// 多补几次幂等重排，避免下一张卡停在旧槽位不整体上移。
static void VFCapsuleScheduleDeleteSettle(UIView *host) {
    UIView *hv = host ?: gVFHostView;
    if (!hv) return;
    NSInteger gen = ++gVFCapsuleDeleteSettleGen;
    uint32_t sess = gVFVisState.session;
    VFCapsuleRequestRelayout(hv);
    const double delays[] = {0.08, 0.18, 0.32, 0.52, 0.80};
    __block uint64_t lastSig = 0;
    __block NSUInteger fullPasses = 0;
    for (unsigned i = 0; i < sizeof(delays) / sizeof(delays[0]); i++) {
        __weak UIView *wh = hv;
        double t = delays[i];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(t * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            UIView *h = wh;
            if (!VF7SessionValidForMode(sess, h, VF_MODE_CAPSULE)) return;
            if (gen != gVFCapsuleDeleteSettleGen || !gVFCapsuleVisible) return;
            NSInteger n = (NSInteger)VFRecentAppCount();
            if (n > 0) {
                if (gVFSelectedIndex >= n) gVFSelectedIndex = n - 1;
                if (gVFSelectedIndex < 0) gVFSelectedIndex = 0;
            }
            uint64_t sig = VFCapsuleSettleSignature(h);
            // 前 3 个时间点（0.08/0.18/0.32s）始终执行完整 settle，覆盖系统延迟布局窗口；
            // 之后的探针仍保留（不提前拆除定时点），仅当状态与上一次完整 settle 完全一致时跳过重活。
            if (t >= 0.5 && fullPasses >= 3 && lastSig != 0 && sig == lastSig) {
                VFDiagLogf(@"CAP-SETTLE-SKIP t=%.2f count=%lu sel=%ld",
                          t, (unsigned long)VFRecentAppCount(), (long)gVFSelectedIndex);
                return;
            }
            if (!VFCapsuleSettlePass(h)) return;
            lastSig = VFCapsuleSettleSignature(h);
            fullPasses += 1;
        });
    }
}
