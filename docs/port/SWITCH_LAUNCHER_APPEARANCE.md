# Launcher appearance

Open the menu (**Y**), then **Appearance**. Changes apply at once and are saved to
`/switch/openrac/artwork/appearance.ini`, for the whole launcher.

- **Theme:** Dark, Light or Custom.
- **Colours** for the background, bars, panels, text, secondary text, accent and borders. **A** takes
  a colour as `#RRGGBB`, such as `#B890FF`; Left/Right tries suggested ones. Editing a colour makes
  the theme Custom; switching themes keeps the custom colours. Text on the accent colour is dark or
  white by itself.
- **Behind the games:** a plain colour, the selected game's artwork
  ([Artwork page](SWITCH_LAUNCHER_ARTWORK.md)), or your own picture.
- **Picture dimming:** 0 to 90%.
- **Reload your own picture:** `background.png` or `background.jpg` in `/switch/openrac/artwork/`, with
  the Artwork page's limits (8 MiB, 4096 pixels a side, 12 million pixels). It is cropped to the
  screen, not stretched.
- **Restore appearance defaults** keeps pictures and the API key.

The Play banner of earlier versions is gone, and its keys in the file (`title`, `heading`,
`subtitle`, `banner_color`, `banner_text`, `window_art`) are read over.

`port/tests/switch_appearance_test.cpp` checks colours, themes, the file's round trip, values out of
range and recovery from an interrupted write.
