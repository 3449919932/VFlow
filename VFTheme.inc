// VFlow 6.3.29: 自适应明暗主题
// 职责：按背景分区亮度（上/下/左/右/整体）决定图标与文字使用浅色还是深色；
// 只在进入后台、切换背景/模式/横竖屏时计算并缓存，不在拖动动画每帧采样。

static BOOL VFIsCardContainerClass(NSString *cn);

typedef NS_ENUM(NSInteger, VFThemeRegion) {
    VFThFull = 0,
    VFThTop = 1,
    VFThBottom = 2,
    VFThLeft = 3,
    VFThRight = 4,
    VFThCount = 5
};

static BOOL gVFThemeValid = NO;
static BOOL gVFThemeLight[VFThCount] = { NO, NO, NO, NO, NO };
static NSString *gVFThemeKey = nil;
static NSString *gVFThemeBgRevCache = nil;
static UIImage *gVFThemeBgImgCache = nil;
static NSString *gVFThemeBgRevCached = nil;

static void VFThemeInvalidateBgRev(void) {
    gVFThemeBgRevCached = nil;
    gVFThemeBgRevCache = nil;
    gVFThemeBgImgCache = nil;
}

// 每次离开后台会话后失效一次主题判定，下次呼出重新取样当前壁纸/背景，避免用户换壁纸后沿用旧明暗结果。
static void VFThemeInvalidateForNewSession(void) {
    gVFThemeValid = NO;
    gVFThemeKey = nil;
}
static UIColor *gVFThFgCol[VFThCount] = { nil, nil, nil, nil, nil };
static UIColor *gVFThSurfaceCol[VFThCount] = { nil, nil, nil, nil, nil };
static UIColor *gVFThBorderCol[VFThCount] = { nil, nil, nil, nil, nil };

static BOOL VFThemeIsLight(int r) {
    if (r < 0 || r >= VFThCount) r = VFThFull;
    return gVFThemeValid ? gVFThemeLight[r] : NO;
}
static void VFThemeBuildPalette(void) {
    for (int r = 0; r < VFThCount; r++) {
        BOOL light = gVFThemeValid ? gVFThemeLight[r] : NO;
        gVFThFgCol[r] = light ? [UIColor colorWithWhite:0.08 alpha:0.96]
                              : [UIColor colorWithWhite:1.0 alpha:0.96];
        gVFThSurfaceCol[r] = light ? [UIColor colorWithWhite:1.0 alpha:0.82]
                                   : [UIColor colorWithWhite:0.0 alpha:0.55];
        gVFThBorderCol[r] = light ? [UIColor colorWithWhite:0.0 alpha:0.16]
                                  : [UIColor colorWithWhite:1.0 alpha:0.18];
    }
}
static UIColor *VFThemeFg(int r) {
    if (r < 0 || r >= VFThCount) r = VFThFull;
    if (!gVFThFgCol[r]) VFThemeBuildPalette();
    return gVFThFgCol[r];
}
static UIColor *VFThemeSurface(int r) {
    if (r < 0 || r >= VFThCount) r = VFThFull;
    if (!gVFThSurfaceCol[r]) VFThemeBuildPalette();
    return gVFThSurfaceCol[r];
}
static UIColor *VFThemeBorder(int r) {
    if (r < 0 || r >= VFThCount) r = VFThFull;
    if (!gVFThBorderCol[r]) VFThemeBuildPalette();
    return gVFThBorderCol[r];
}

static int VFThemeRegionForView(UIView *v, UIView *root, int fallback) {
    if (!v || !root || !v.window) return fallback;
    if (![v isDescendantOfView:root] && v != root) return fallback;
    CGRect r = [v convertRect:v.bounds toView:root];
    if (r.size.width < 0.5 || r.size.height < 0.5) return fallback;
    CGSize sz = root.bounds.size;
    if (sz.width < 1.0 || sz.height < 1.0) return fallback;
    CGFloat nx = CGRectGetMidX(r) / sz.width;
    CGFloat ny = CGRectGetMidY(r) / sz.height;
    if (ny < 0.28) return VFThTop;
    if (ny > 0.72) return VFThBottom;
    if (nx < 0.36) return VFThLeft;
    if (nx > 0.64) return VFThRight;
    return VFThFull;
}

static NSString *VFThemeCustomBgRev(void) {
    if (gVFThemeBgRevCached) return gVFThemeBgRevCached;
    NSArray *paths = @[@"/var/mobile/Library/Preferences/com.vflow.capsule.bg.jpg",
                       @"/var/mobile/Library/Preferences/com.vflow.capsule.bg.png",
                       @"/var/mobile/Documents/VFlowCapsule/bg.jpg",
                       @"/var/mobile/Documents/VFlowCapsule/bg.png"];
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *rev = @"none";
    for (NSString *p in paths) {
        NSDictionary *a = [fm attributesOfItemAtPath:p error:nil];
        if (!a) continue;
        double size = [a[NSFileSize] doubleValue];
        double mt = [a[NSFileModificationDate] timeIntervalSince1970];
        rev = [NSString stringWithFormat:@"%@|%.0f|%.0f", p, size, mt];
        break;
    }
    gVFThemeBgRevCached = rev;
    return rev;
}

static UIImage *VFThemeCustomBgImage(NSString *rev) {
    if (!rev.length || [rev isEqualToString:@"none"]) return nil;
    NSString *p = [[rev componentsSeparatedByString:@"|"] firstObject];
    if (gVFThemeBgImgCache && gVFThemeBgRevCache && [gVFThemeBgRevCache isEqualToString:rev])
        return gVFThemeBgImgCache;
    UIImage *img = p.length ? [UIImage imageWithContentsOfFile:p] : nil;
    gVFThemeBgRevCache = rev;
    gVFThemeBgImgCache = img;
    return img;
}

// 将图片按目标画面比例 aspect-fill 压到小图后按区域统计平均亮度；
// exclude 为归一化(0~1, top-left)卡片遮罩；系统快照本身已按全屏归一化，传 1:1 即可。
static BOOL VFThemeSampleUIImage(UIImage *img, NSArray *exclude, CGFloat out[VFThCount], CGSize targetAspect) {
    if (!img || !out) return NO;
    CGImageRef cg = img.CGImage;
    if (!cg) return NO;
    CGSize isz = img.size;
    if (isz.width < 1.0 || isz.height < 1.0) return NO;
    int Wp = 24;
    CGFloat ar = (targetAspect.width > 0.5 && targetAspect.height > 0.5)
        ? targetAspect.height / targetAspect.width : 1.0;
    int Hp = (int)llround((CGFloat)Wp * ar);
    if (Hp < 8) Hp = 8;
    if (Hp > 64) Hp = 64;
    uint8_t buf[24 * 64 * 4];
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(buf, (size_t)Wp, (size_t)Hp, 8, (size_t)Wp * 4, cs,
                                             kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) return NO;
    CGContextSetFillColorWithColor(ctx, [UIColor blackColor].CGColor);
    CGContextFillRect(ctx, CGRectMake(0, 0, Wp, Hp));
    CGFloat scale = MAX((CGFloat)Wp / isz.width, (CGFloat)Hp / isz.height);
    CGFloat dw = isz.width * scale, dh = isz.height * scale;
    CGFloat ox = ((CGFloat)Wp - dw) * 0.5, oy = ((CGFloat)Hp - dh) * 0.5;
    // UIKit 顶左坐标系：翻转后 buffer 第 0 行对应画面顶部。
    CGContextTranslateCTM(ctx, 0.0, (CGFloat)Hp);
    CGContextScaleCTM(ctx, 1.0, -1.0);
    CGContextDrawImage(ctx, CGRectMake(ox, oy, dw, dh), cg);
    CGContextRelease(ctx);

    double sum[VFThCount] = {0, 0, 0, 0, 0};
    int cnt[VFThCount] = {0, 0, 0, 0, 0};
    for (int y = 0; y < Hp; y++) {
        for (int x = 0; x < Wp; x++) {
            CGFloat nx = ((CGFloat)x + 0.5) / (CGFloat)Wp;
            CGFloat ny = ((CGFloat)y + 0.5) / (CGFloat)Hp;
            BOOL skip = NO;
            for (id obj in exclude) {
                if (![obj isKindOfClass:[NSValue class]]) continue;
                if (CGRectContainsPoint([(NSValue *)obj CGRectValue], CGPointMake(nx, ny))) { skip = YES; break; }
            }
            if (skip) continue;
            const uint8_t *px = buf + (y * Wp + x) * 4;
            CGFloat R = px[0] / 255.0, G = px[1] / 255.0, B = px[2] / 255.0;
            CGFloat lum = 0.299 * R + 0.587 * G + 0.114 * B;
            sum[VFThFull] += lum; cnt[VFThFull]++;
            if (ny <= 0.28) { sum[VFThTop] += lum; cnt[VFThTop]++; }
            if (ny >= 0.72) { sum[VFThBottom] += lum; cnt[VFThBottom]++; }
            if (nx <= 0.36) { sum[VFThLeft] += lum; cnt[VFThLeft]++; }
            if (nx >= 0.64) { sum[VFThRight] += lum; cnt[VFThRight]++; }
        }
    }
    if (cnt[VFThFull] < (Wp * Hp) / 20) return NO;
    CGFloat full = (CGFloat)(sum[VFThFull] / cnt[VFThFull]);
    for (int r = 0; r < VFThCount; r++) {
        CGFloat v = (cnt[r] > 0) ? (CGFloat)(sum[r] / cnt[r]) : full;
        if (v < 0.0) v = 0.0;
        if (v > 1.0) v = 1.0;
        out[r] = v;
    }
    return YES;
}

static BOOL VFThemeSampleSystem(UIView *host, CGFloat out[VFThCount]) {
    UIWindow *w = host.window;
    if (!w || w.bounds.size.width < 1.0 || w.bounds.size.height < 1.0) return NO;
    const int N = 24;
    UIImage *snap = nil;
    @try {
        UIGraphicsBeginImageContextWithOptions(CGSizeMake(N, N), YES, 1.0);
        BOOL ok = [w drawViewHierarchyInRect:CGRectMake(0, 0, N, N) afterScreenUpdates:NO];
        snap = UIGraphicsGetImageFromCurrentImageContext();
        UIGraphicsEndImageContext();
        if (!ok || !snap) return NO;
    } @catch (__unused NSException *e) {
        UIGraphicsEndImageContext();
        return NO;
    }
    // 遮掉可见卡片区域，尽量只取后台壁纸/底层背景。
    NSMutableArray *ex = [NSMutableArray array];
    NSMutableArray *stack = [NSMutableArray arrayWithObject:host];
    int visited = 0;
    while (stack.count && visited++ < 900) {
        UIView *v = stack.lastObject; [stack removeLastObject];
        NSString *cn = NSStringFromClass([v class]);
        if (VFIsCardContainerClass(cn)) {
            if (!v.hidden && v.alpha > 0.05 && v.window) {
                CGRect r = [v convertRect:v.bounds toView:w];
                if (r.size.width > 20.0 && r.size.height > 20.0) {
                    CGFloat x0 = MAX(0.0, MIN(1.0, CGRectGetMinX(r) / w.bounds.size.width));
                    CGFloat y0 = MAX(0.0, MIN(1.0, CGRectGetMinY(r) / w.bounds.size.height));
                    CGFloat x1 = MAX(0.0, MIN(1.0, CGRectGetMaxX(r) / w.bounds.size.width));
                    CGFloat y1 = MAX(0.0, MIN(1.0, CGRectGetMaxY(r) / w.bounds.size.height));
                    if (x1 > x0 && y1 > y0)
                        [ex addObject:[NSValue valueWithCGRect:CGRectMake(x0, y0, x1 - x0, y1 - y0)]];
                }
            }
            continue;
        }
        for (UIView *sub in v.subviews) [stack addObject:sub];
    }
    return VFThemeSampleUIImage(snap, ex, out, CGSizeMake(1.0, 1.0));
}

static void VFThemeApplyChip(UIView *v, int region, BOOL isButton) {
    if (!v) return;
    UIColor *surface = VFThemeSurface(region);
    UIColor *border = VFThemeBorder(region);
    UIColor *fg = VFThemeFg(region);
    if (![v.backgroundColor isEqual:surface]) v.backgroundColor = surface;
    if (fabs(v.layer.borderWidth - 1.0) > 0.001) v.layer.borderWidth = 1.0;
    if (!v.layer.borderColor || !CGColorEqualToColor(v.layer.borderColor, border.CGColor)) v.layer.borderColor = border.CGColor;
    CGColorRef blackCG = [UIColor blackColor].CGColor;
    if (!v.layer.shadowColor || !CGColorEqualToColor(v.layer.shadowColor, blackCG)) v.layer.shadowColor = blackCG;
    CGFloat sh = VFThemeIsLight(region) ? 0.20 : 0.34;
    if (fabs(v.layer.shadowOpacity - sh) > 0.01) v.layer.shadowOpacity = (float)sh;
    if ([v isKindOfClass:[UIButton class]]) {
        UIButton *b = (UIButton *)v;
        if (![b.tintColor isEqual:fg]) b.tintColor = fg;
        if (![[b titleColorForState:UIControlStateNormal] isEqual:fg]) {
            [b setTitleColor:fg forState:UIControlStateNormal];
            [b setTitleColor:fg forState:UIControlStateHighlighted];
        }
    }
}

static void VFThemeApplyFloatingLabel(UILabel *l, int region, CGFloat alpha) {
    if (!l) return;
    UIColor *fg = [VFThemeFg(region) colorWithAlphaComponent:alpha];
    if (![l.textColor isEqual:fg]) l.textColor = fg;
    BOOL light = VFThemeIsLight(region);
    l.layer.shadowColor = (light ? [UIColor whiteColor] : [UIColor blackColor]).CGColor;
    l.layer.shadowOpacity = light ? 0.65f : 0.55f;
}

static void VFThemeApplyPanel(UIView *root) {
    UIView *sv = gVFSettingsView;
    if (!sv) return;
    BOOL light = VFThemeIsLight(VFThFull);
    UIColor *panelBg = light ? [UIColor colorWithWhite:1.0 alpha:0.94]
                              : [UIColor colorWithWhite:0.08 alpha:0.92];
    UIColor *panelFg = light ? [UIColor colorWithWhite:0.08 alpha:1.0]
                              : [UIColor colorWithWhite:0.92 alpha:1.0];
    UIColor *secondary = light ? [UIColor colorWithWhite:0.28 alpha:1.0]
                                : [UIColor colorWithWhite:0.70 alpha:1.0];
    UIColor *inactive = light ? [UIColor colorWithWhite:0.0 alpha:0.08]
                               : [UIColor colorWithWhite:1.0 alpha:0.14];
    if (![sv.backgroundColor isEqual:panelBg]) sv.backgroundColor = panelBg;
    for (UIView *sub in sv.subviews) {
        NSInteger tag = sub.tag;
        if ([sub isKindOfClass:[UILabel class]]) {
            UILabel *l = (UILabel *)sub;
            UIColor *c = (tag == 250 || tag == 251) ? secondary : panelFg;
            if (![l.textColor isEqual:c]) l.textColor = c;
        } else if ([sub isKindOfClass:[UIButton class]]) {
            UIButton *b = (UIButton *)sub;
            BOOL modeDock = (tag >= 301 && tag <= 303) || (tag >= 320 && tag <= 322);
            BOOL active = NO;
            if (tag >= 301 && tag <= 303) active = (gVFMode == tag - 301);
            else if (tag >= 320 && tag <= 322) active = (gVFCapsuleDock == tag - 320);
            UIColor *title = (modeDock && active) ? [UIColor whiteColor] : panelFg;
            UIColor *bg = (modeDock && active) ? [UIColor systemGreenColor] : inactive;
            if (![[b titleColorForState:UIControlStateNormal] isEqual:title])
                [b setTitleColor:title forState:UIControlStateNormal];
            if (![b.backgroundColor isEqual:bg]) b.backgroundColor = bg;
        }
    }
    if (gVFHintLabel) {
        if (![gVFHintLabel.textColor isEqual:secondary]) gVFHintLabel.textColor = secondary;
    }
}

static void VFThemeApply(UIView *host) {
    if (!host) return;
    // ✕ / 内存 / 齿轮 / ⇄ 统一成同一套深底浅字或浅底深字，浅色背景时一起反转。
    if (gVFClearButton) {
        int r = VFThemeRegionForView(gVFClearButton, host, VFThBottom);
        VFThemeApplyChip(gVFClearButton, r, YES);
    }
    if (gVFCapsuleClearButton) {
        int r = VFThemeRegionForView(gVFCapsuleClearButton, host, VFThBottom);
        VFThemeApplyChip(gVFCapsuleClearButton, r, YES);
    }
    if (gVFMemoryLabel) {
        int r = VFThemeRegionForView(gVFMemoryLabel, host, VFThTop);
        VFThemeApplyChip(gVFMemoryLabel, r, NO);
        UIColor *fg = VFThemeFg(r);
        if (![gVFMemoryLabel.textColor isEqual:fg]) gVFMemoryLabel.textColor = fg;
    }
    if (gVFGearButton) {
        int r = VFThemeRegionForView(gVFGearButton, host, VFThTop);
        VFThemeApplyChip(gVFGearButton, r, YES);
    }
    if (gVFCapsuleSideToggle) {
        int r = VFThemeRegionForView(gVFCapsuleSideToggle, host, VFThTop);
        VFThemeApplyChip(gVFCapsuleSideToggle, r, YES);
    }
    if (gVFCapsuleMemoryLabel) {
        int r = VFThemeRegionForView(gVFCapsuleMemoryLabel, host, VFThBottom);
        VFThemeApplyChip(gVFCapsuleMemoryLabel, r, NO);
        UIColor *fg = VFThemeFg(r);
        if (gVFCapsuleMemoryLabel.attributedText.length > 0) {
            UIColor *cur = [gVFCapsuleMemoryLabel.attributedText attribute:NSForegroundColorAttributeName
                                                                     atIndex:0 effectiveRange:NULL];
            if (![cur isEqual:fg]) {
                NSMutableAttributedString *m = [gVFCapsuleMemoryLabel.attributedText mutableCopy];
                [m addAttribute:NSForegroundColorAttributeName value:fg range:NSMakeRange(0, m.length)];
                gVFCapsuleMemoryLabel.attributedText = m;
            }
        } else if (![gVFCapsuleMemoryLabel.textColor isEqual:fg]) {
            gVFCapsuleMemoryLabel.textColor = fg;
        }
    }
    if (gVFCapsuleHint) {
        int r = VFThemeRegionForView(gVFCapsuleHint, host, VFThTop);
        VFThemeApplyFloatingLabel(gVFCapsuleHint, r, 0.72);
    }
    if (gVFCapsuleArrow) {
        int r = VFThemeRegionForView(gVFCapsuleArrow, host, VFThBottom);
        VFThemeApplyFloatingLabel(gVFCapsuleArrow, r, 0.90);
    }
    if (gVFTimelineLabels) {
        for (UIView *lv in gVFTimelineLabels) {
            if (![lv isKindOfClass:[UILabel class]]) continue;
            int r = VFThemeRegionForView(lv, host, VFThFull);
            UIColor *fg = VFThemeFg(r);
            UILabel *l = (UILabel *)lv;
            if (![l.textColor isEqual:fg]) l.textColor = fg;
            BOOL light = VFThemeIsLight(r);
            l.shadowColor = [UIColor colorWithWhite:(light ? 1.0 : 0.0) alpha:(light ? 0.75 : 0.72)];
        }
    }
    if (gVFTimelineAxisSegments) {
        UIColor *segCol = [VFThemeFg(VFThFull) colorWithAlphaComponent:0.34];
        for (UIView *seg in gVFTimelineAxisSegments) {
            if (seg.backgroundColor != segCol) seg.backgroundColor = segCol;
        }
    }
    if (gVFCapsuleBarScroll) {
        int barRegion = VFCapsuleSideMode() ? (gVFCapsuleDock == 2 ? VFThLeft : VFThRight)
                                            : VFThBottom;
        UIColor *fg = VFThemeFg(barRegion);
        UIColor *boxBg = [fg colorWithAlphaComponent:0.12];
        UIColor *boxBorder = [fg colorWithAlphaComponent:0.82];
        UIColor *nameColor = [fg colorWithAlphaComponent:0.88];
        for (UIView *b in gVFCapsuleBarScroll.subviews) {
            if (![b isKindOfClass:[UIButton class]]) continue;
            UIView *box = [b viewWithTag:7701];
            if (box) {
                if (![box.backgroundColor isEqual:boxBg]) box.backgroundColor = boxBg;
                if (!box.layer.borderColor || !CGColorEqualToColor(box.layer.borderColor, boxBorder.CGColor)) box.layer.borderColor = boxBorder.CGColor;
            }
            for (UIView *sub in b.subviews) {
                if ([sub isKindOfClass:[UILabel class]]) {
                    UILabel *l = (UILabel *)sub;
                    if (![l.textColor isEqual:nameColor]) l.textColor = nameColor;
                }
            }
        }
    }
    if (gVFToastLabel) {
        int r = VFThemeRegionForView(gVFToastLabel, host, VFThBottom);
        VFThemeApplyChip(gVFToastLabel, r, NO);
        UIColor *fg = VFThemeFg(r);
        if (![gVFToastLabel.textColor isEqual:fg]) gVFToastLabel.textColor = fg;
    }
    VFThemeApplyPanel(host);
}

static void VFAdaptiveThemeUpdate(UIView *host, BOOL force) {
    if (!host) host = gVFHostView;
    if (!host) return;
    CGFloat W = host.bounds.size.width, H = host.bounds.size.height;
    if (W < 1.0 || H < 1.0) return;
    NSString *bgRev = VFThemeCustomBgRev();
    NSString *key = [NSString stringWithFormat:@"%ld|%.0fx%.0f|%d|%ld|%@",
                     (long)gVFMode, W, H, (int)gShowCustomBg, (long)gVFCapsuleDock,
                     gShowCustomBg ? bgRev : @"sys"];
    if (!force && gVFThemeValid && gVFThemeKey && [gVFThemeKey isEqualToString:key]) {
        VFThemeApply(host);
        return;
    }
    CGFloat lum[VFThCount] = { 0.2, 0.2, 0.2, 0.2, 0.2 };
    BOOL ok = NO;
    BOOL usedCustom = NO;
    if (gShowCustomBg && ![bgRev isEqualToString:@"none"]) {
        UIImage *img = VFThemeCustomBgImage(bgRev);
        if (img) ok = VFThemeSampleUIImage(img, nil, lum, host.bounds.size);
        if (ok) usedCustom = YES;
    }
    if (!ok) ok = VFThemeSampleSystem(host, lum);
    if (!ok) {
        for (int r = 0; r < VFThCount; r++) lum[r] = 0.2;
    }
    for (int r = 0; r < VFThCount; r++) {
        if (lum[r] < 0.0) lum[r] = 0.0;
        if (lum[r] > 1.0) lum[r] = 1.0;
        gVFThemeLight[r] = (lum[r] > 0.58);
    }
    gVFThemeValid = YES;
    gVFThemeKey = [key copy];
    VFThemeBuildPalette();
    VFThemeApply(host);
    VFDiagLogf(@"THEME src=%@ lum=(%.2f,%.2f,%.2f,%.2f,%.2f) light=(%d,%d,%d,%d,%d)",
              usedCustom ? @"custom" : @"system",
              lum[0], lum[1], lum[2], lum[3], lum[4],
              (int)gVFThemeLight[0], (int)gVFThemeLight[1], (int)gVFThemeLight[2],
              (int)gVFThemeLight[3], (int)gVFThemeLight[4]);
}
