# Easter-egg wave design

Status: approved design contract for the implementation card. This extends the v2.1 credits page and SD asset manifest in `feature_design_v21.md`; it does not add another page entry or another browse-list trigger.

## Decisions

1. Keep the existing silent L3+R3 hold of at least 1.0 second on the main browse list exclusively for opening hidden credits. Neither reveal is armed on the browse list.
2. Put both new reveals behind deliberate, simultaneous hold chords while the existing credits page is open. Studio Shigeki uses ZL+ZR held together for at least 1.0 second, then released. The photo reveal uses L3+R3 held together for at least 1.0 second, then released. The credits page's existing A, Y, B, Plus, and Minus behavior is unchanged.
3. Both chords are one-shot per hold. Any other button-down during the hold cancels it; losing either chord bit before timeout cancels it; after firing, require both bits released before rearming. Measure elapsed wall-clock time, not frames. Do not show hints, add menu items, or emit activation sounds. Optional single short rumble only on successful activation.
4. The easter-egg content is shown in a dedicated full-screen reveal state in the existing credits renderer, not in a new menu or modal. Preserve the existing theme, text, image decode and layout facilities. B returns to credits. Never auto-show either reveal.
5. The two supplied JPEG candidates are sensitive owner imagery. Do not commit, embed, log, thumbnail in ordinary UI, or show them except after the explicit photo chord. Present a neutral opt-in confirmation before loading the photo slot, with a clear Cancel/default action and a content warning: "Sensitive owner-provided imagery. Continue?" The confirmation must not itself load or preview the image. This confirmation is required on every attempt and is not remembered. On accept, show the photo reveal; B returns to credits. Implementation must not identify or infer anything about people in the photos.
6. The Sheikah SHIGEKI cipher-key pun is flavor, not an additional trigger. On Studio reveal, show the decoded word SHIGEKI in plain text and a short optional caption explaining the cipher pun. Do not fabricate or commit the assembled cipher key: the implementation owner must copy the exact key from project memory if that display is retained. The reveal trigger is the explicit Studio chord, independent of key spelling.

## Presentation and asset routing

Use the existing credits renderer and theme colors. Each reveal replaces the credits content area with a centered, aspect-preserving image and a small title/caption; retain safe margins and a text-only fallback. Do not stretch images. Studio reveal title is "Studio Shigeki"; caption may say "SHIGEKI, decoded with the Sheikah alphabet". The photo reveal uses a generic title such as "Hidden photo" and no sexualized commentary. It must not be included in credits art, badges, or a default preview.

Add these IDs to the existing manifest v1 closed allowlist, retaining `sdmc:/switch/ComicNX/assets/manifest.json` and all existing validation, caching, precedence, and fail-open behavior:

| Slot ID | Use | SD asset | Embedded fallback | Missing / invalid behavior |
|---|---|---|---|---|
| `easter_studio_shigeki` | Studio reveal centerpiece | owner-supplied backgroundless PNG or banner/promo artwork | none | text-only Studio Shigeki title and caption |
| `easter_photo_1` | first photo choice, if owner approves it | SD-only JPEG | none | unavailable choice, no image |
| `easter_photo_2` | second photo choice, if owner approves it | SD-only JPEG | none | unavailable choice, no image |

The two JPEG candidates are alternatives, not a sequence or composite. Use only paths and selection approved by the owner; keep filenames as opaque manifest paths. The app may offer a small numbered choice only after the sensitive-content confirmation. If no candidate is approved, disable the photo reveal and show no imagery. No owner imagery outside the four already approved owner brand-art files may become a romfs fallback. A manifest missing, malformed, invalid, absent, or pointing to an undecodable image must never block startup, credits, or a trigger; log the existing per-session diagnostic policy and degrade as above.

Example additions (paths are placeholders):

```json
{ "id": "easter_studio_shigeki", "path": "art/studio-shigeki.png", "note": "owner art, SD only" }
{ "id": "easter_photo_1", "path": "private/photo-1.jpeg", "note": "sensitive owner image, SD only" }
{ "id": "easter_photo_2", "path": "private/photo-2.jpeg", "note": "sensitive owner image, SD only" }
```

## Host-testable implementation contract

Add pure trigger state machines with injected monotonic time and button bitsets, testable without Switch or Plutonium:

- Main-list L3+R3 behavior remains byte-for-byte equivalent in observable semantics: fires once at elapsed >= 1000 ms, only on the main browse list, cancels on any other button-down, and requires release to rearm.
- Credits page ZL+ZR fires Studio once at >= 1000 ms, and credits page L3+R3 fires the photo-confirmation request once at >= 1000 ms. Each ignores input on other screens, never fires on exactly one stick/shoulder, cancels on extra button-down or early release, and cannot fire twice until release/rearm.
- Chords are context-gated and mutually distinct. Opening credits consumes the main-list chord; it must not also fire Studio. Closing credits resets all timers. No trigger is evaluated during a dialog. Existing A reveal, Y toggle, B exit, and Plus/Minus quit paths keep their current behavior.
- Photo chord opens confirmation only. Cancel/B returns to credits without resolving/decoding photo slots. Accept then presents a choice of available candidates; unavailable or decode-failed choice never crashes and offers no blank frame. Confirm before any image decode/render.
- Manifest parser tests accept the three new IDs and reject unknown IDs using the existing all-or-nothing and per-entry rules. Resolver tests prove valid SD entries are used, none of these slots has an embedded fallback, invalid/missing/decode-failed assets reach the defined degraded state, and existing four embedded fallbacks are unchanged.
- Renderer wiring tests prove each reveal route requests only its own slot, preserves aspect ratio and theme, retains title/text fallback, and has no default or browse-list exposure. Privacy tests prove candidate filenames and image bytes are absent from repository/romfs and diagnostics.

Run the full existing host runner plus focused trigger, manifest-resolution, and renderer-bridge tests. Switch hardware acceptance is separate and must be reported as such.
