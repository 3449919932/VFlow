// VFlow 6.4.4: pure-C geometry math shared by VFGeometry and host tests.
// 不依赖 UIKit / CoreGraphics，可直接用 cc 在主机编译测试。
#ifndef VF_GEOMETRY_PURE_INC
#define VF_GEOMETRY_PURE_INC

static inline long long VFGeoClampIndex(long long count, long long sel) {
    if (count <= 0) return 0;
    if (sel < 0) return 0;
    if (sel >= count) return count - 1;
    return sel;
}

// 胶囊在指定选中项下实际显示 1 或 2 张卡片。
static inline long long VFGeoDisplayedCount(long long count, long long sel) {
    if (count <= 0) return 0;
    long long s = VFGeoClampIndex(count, sel);
    return (s + 1 < count) ? 2 : 1;
}

// 横屏包装层 bounds 修正：竖屏宽高先互换；若高度超过物理竖屏宽则收紧。
static inline void VFGeoNormalizeLandscapeSize(double *w, double *h, double screenW, double screenH, int landscape) {
    if (!w || !h) return;
    double W = *w, H = *h;
    if (landscape && W < H) {
        double t = W;
        W = H;
        H = t;
    }
    if (landscape && screenW < screenH && H > screenW) H = screenW;
    *w = W;
    *h = H;
}

// 双列/时间线通用：先按左右留白算卡片间距；不足最小间距时固定间距并重新居中。
static inline double VFGeoGapForWidth(double width, double cellW, double margin, double minGap, double *marginOut) {
    double gap = width - 2.0 * margin - 2.0 * cellW;
    double m = margin;
    if (gap < minGap) {
        gap = minGap;
        m = (width - 2.0 * cellW - gap) * 0.5;
    }
    if (marginOut) *marginOut = m;
    return gap;
}

static inline double VFGeoGridContentHeight(long long rows, double topInset, double rowPitch,
                                            double gapY, double bottomInset, double minHeight) {
    if (rows <= 0) return minHeight;
    double h = topInset + (double)rows * rowPitch - gapY + bottomInset;
    return (h < minHeight) ? minHeight : h;
}

// 胶囊/侧栏不参与当前显示的卡片统一移到屏外固定占位位置。
static inline double VFGeoPlaceholderX(double cellW) {
    return -4000.0 - cellW;
}

#endif