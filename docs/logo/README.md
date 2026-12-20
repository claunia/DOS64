# DOS64's logo

DOS64 in chunky 3D pixel letters, D red, O purple, S yellow and 64 silver, before a window with the `C:\>` prompt, blue
streaks behind it and a bar under it.

| File             | What
|------------------|------
| `dos64.svg`      | The logo as vectors, 1645 by 724, on a transparent background: for documents and print.
| `dos64-2400.png` | The logo rendered 2400 pixels wide.
| `dos64-1200.png` | 1200 pixels wide: the README shows it at 600, sharp on high-density screens.
| `dos64-600.png`  | 600 pixels wide.
| `dos64-300.png`  | 300 pixels wide.
| `dos64-icon.svg` | The icon, 1024 by 1024: the logo's 64 and its streaks, cut out of `dos64.svg`, on a dark square.
| `dos64-icon-1024.png` to `dos64-icon-32.png` | The icon rendered at 1024, 512, 256, 128, 64 and 32 pixels.
| `dos64-icon-small.svg` | The icon drawn by hand on 16 by 16 pixels, as the vectors blur at that size.
| `dos64-icon-16.png` | The small icon rendered at 16 pixels.

`dos64.svg` was traced from the image the logo was drawn as: its colours reduced to 48 flat ones after a median
filter, each traced into curves by potrace and stacked, the largest first. Its gradients are bands of flat colour.
The PNGs are rendered with `rsvg-convert -w <width> <file>.svg -o <file>-<width>.png`.