# VFlow 7.0.1 Architecture (Full Rewrite)

## Layers
- Tweak.x: Logos hook assembly only.
- src/core.inc: prefs/globals/diagnostics + pure state machine.
- src/session.inc: VF7Session invariants + visibility reducer adapter.
- src/switcher.inc: SpringBoard modifier adapter.
- src/geometry.inc: single source of truth for layout geometry.
- src/card.inc / src/cardlock.inc: card discovery, open, delete, lock.
- src/gesture.inc / src/overlay.inc: tap/swipe routing, overlays, scrim.
- src/hud.inc / src/hud_clear.inc: HUD controls, settings, clear pipeline.
- src/capsule*.inc: capsule bar, side dock, snapshots, chrome.
- src/theme.inc: adaptive contrast theme.
- src/haptic.inc: crisp tick + short haptic.

## Session invariants (7.0)
- Controls never hide on transient scroll/layout signals while the switcher session is
  still authoritative-visible or cards are visible.
- Only VC lifecycle / explicit dismiss / toggle transitions may end a session.
- HUD reassert is idempotent and bounded.
