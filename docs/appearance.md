# UI theming and cover art

Put optional theme files in the `theme/` directory next to NHDDL.

- `font.ttf` — replaces the embedded font
- `bg.png` — adds a custom background
- `theme.cnf` — configures the UI colors

```ini
bg_screen=101418
bg_popup=202832
text_primary=808080
text_secondary=505050
text_selected=0072A0
bg_overlay=00000080
```

|                  |                                                                         | Format                                                      |
| ---------------- | ----------------------------------------------------------------------- | ----------------------------------------------------------- |
| `bg_screen`      | Solid screen background                                                 | Hexadecimal RGB                                             |
| `bg_popup`       | Background of menus, dialogs, and on-screen messages                    | Hexadecimal RGB                                             |
| `text_primary`   | Regular text, such as unselected list entries and option values         | Hexadecimal RGB                                             |
| `text_secondary` | Screen titles, game details, button prompt labels, and button icon tint | Hexadecimal RGB                                             |
| `text_selected`  | Text of the selected item                                               | Hexadecimal RGB                                             |
| `bg_overlay`     | Tint over the screen behind a popup                                     | Hexadecimal RGBA (with A `00` — transparent, `FF` — opaque) |

RGB colors use six hexadecimal digits while RGBA colors use eight.
Missing or invalid values use the built-in colors. The splash and visual Game ID always use a fixed black background.

Use a **640×480, 8-bit indexed PNG** for `theme/bg.png`. With widescreen enabled, NHDDL uses the center 640×360 pixels. A missing or incompatible image falls back to the solid background color.

## Displaying cover art

NHDDL uses the same file naming convention and file format used by OPL.
Cover art requires **140×200, 8-bit indexed PNG** files.
Name each cover `<title ID>_COV.png` (e.g. `SLUS_200.02_COV.png`) and put it in the `ART` directory at the root of your device.
For HD Loader, use the `ART` directory in the [OPL metadata location](storage.md#hd-loader).
If unsure where to get your cover art from, check out the latest version of [OPL Manager](https://oplmanager.com).

## Converting images with ImageMagick

```sh
$ magick background.jpg -auto-orient -resize '640x480^' -gravity center -extent 640x480 PNG8:bg.png
$ magick cover.jpg PNG8:cover.png
```

The cover art command assumes the source image is 140×200. Put the converted background in `theme/` and name and place the cover as described above.

[Back to the README](../README.md)
