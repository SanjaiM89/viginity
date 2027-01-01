# Viginity branding

The Viginity mark is water waves: a gradient disc carrying three layered swells,
each crest–trough–crest, narrowing downward so their crests trace a V. Flat,
geometric and legible from the 16 px favicon up to the installer and About page,
on light and dark backgrounds.

## Files

| File | What it is |
|---|---|
| `viginity-mark.svg` | Primary mark, 512 × 512. Cyan-to-indigo disc (`#00C0FF` → `#3385FF` → `#5558FF`) with three white swells. |
| `viginity-lockup.svg` | Horizontal lockup, viewBox `0 0 128 60`: mark plus the "Viginity" wordmark in `#3385FF`. The wordmark is Inter SemiBold converted to outlines, so it needs no font installed. |
| `viginity-mark-mono.svg` | Single-colour mark: the three swells alone in `currentColor`, for one-colour print or icon use. |
| `viginity-lockup-mono.svg` | Single-colour lockup: swells and wordmark in `currentColor`. |

## Palette

- `#00C0FF` — surface cyan (top of the disc)
- `#3385FF` — accent blue (middle of the disc, the wordmark, the Settings About label and the website highlight)
- `#5558FF` — deep water indigo (bottom of the disc)

The mark uses only a circle, stroked paths and one linear gradient, so Skia's
SVG renderer in the toolkit draws it as-is.

## Where the assets live in the tree

- `settings/src/images/logo.svg` — `viginity-mark.svg`. The About page draws the
  "Viginity" label directly under the picture, so the slot takes the mark.
- `viginity-installer/data/logo.svg` — `viginity-mark.svg`, for the same reason:
  the welcome and progress pages draw their own "Viginity" title below it.
- `plymouth-theme/viginity-logo/logo.png` — `viginity-lockup.svg` rendered at
  256 × 120 on transparency (the boot splash carries no other text).
- `plymouth-theme/screenshots/plymouth.png` — the boot splash screenshot, updated
  to match.
- `packaging/web/favicon.svg` — `viginity-mark.svg`.
- `packaging/iso/config/includes.chroot/usr/share/viginity/fastfetch/logo.txt` —
  7-line, 37-column ASCII V of waves using the fastfetch `$1`, `$3` and `$5`
  colour placeholders from the fastfetch config.
- `README.md` — `viginity-lockup.svg` at the top.
