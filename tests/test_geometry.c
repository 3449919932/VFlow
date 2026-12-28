// VFlow pure geometry host tests (pure C, no UIKit/CoreGraphics).
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "../VFGeometryPure.inc"

static int close_to(double a, double b) { return fabs(a - b) < 1e-9; }

int main(void) {
    // Clamp index: count=0, negatives, overflow.
    assert(VFGeoClampIndex(0, 5) == 0);
    assert(VFGeoClampIndex(5, -2) == 0);
    assert(VFGeoClampIndex(5, 0) == 0);
    assert(VFGeoClampIndex(5, 4) == 4);
    assert(VFGeoClampIndex(5, 99) == 4);

    // Displayed capsule cards: 0 / single / two / last selected.
    assert(VFGeoDisplayedCount(0, 0) == 0);
    assert(VFGeoDisplayedCount(1, 0) == 1);
    assert(VFGeoDisplayedCount(2, 0) == 2);
    assert(VFGeoDisplayedCount(3, 1) == 2);
    assert(VFGeoDisplayedCount(3, 2) == 1);

    // Landscape normalization: portrait unchanged, landscape swap + height clamp.
    double w = 375.0, h = 667.0;
    VFGeoNormalizeLandscapeSize(&w, &h, 375.0, 667.0, 1);
    assert(close_to(w, 667.0) && close_to(h, 375.0));
    VFGeoNormalizeLandscapeSize(&w, &h, 375.0, 667.0, 0);
    assert(close_to(w, 667.0) && close_to(h, 375.0));
    w = 375.0; h = 667.0;
    VFGeoNormalizeLandscapeSize(&w, &h, 375.0, 667.0, 0);
    assert(close_to(w, 375.0) && close_to(h, 667.0));
    w = 900.0; h = 420.0;
    VFGeoNormalizeLandscapeSize(&w, &h, 375.0, 667.0, 1);
    assert(close_to(w, 900.0) && close_to(h, 375.0));

    // Gap/margin: normal gap unchanged; tight gap clamps and recenters.
    double marginOut = 0.0;
    double gap = VFGeoGapForWidth(375.0, 140.0, 27.5, 22.0, &marginOut);
    assert(close_to(gap, 40.0) && close_to(marginOut, 27.5));
    gap = VFGeoGapForWidth(375.0, 170.0, 12.0, 24.0, &marginOut);
    assert(close_to(gap, 24.0) && close_to(marginOut, 5.5));
    gap = VFGeoGapForWidth(375.0, 140.0, 12.0, 24.0, &marginOut);
    assert(close_to(gap, 71.0) && close_to(marginOut, 12.0));

    // Grid content height: empty uses viewport min, content taller/shorter clamp.
    assert(close_to(VFGeoGridContentHeight(0, 80.0, 200.0, 20.0, 34.0, 667.0), 667.0));
    assert(close_to(VFGeoGridContentHeight(1, 80.0, 100.0, 20.0, 34.0, 667.0), 667.0));
    assert(close_to(VFGeoGridContentHeight(5, 80.0, 200.0, 20.0, 34.0, 667.0), 1094.0));

    // Off-screen placeholder X tracks cell width.
    assert(close_to(VFGeoPlaceholderX(143.0), -4143.0));

    printf("OK vflow-geometry tests: 6 scenarios passed\n");
    return 0;
}