# Menu rows

OpenRAC adds pages to the game's own menus: **Video**, and the pages of mods, in the title's and
the pause menu. It also puts a small "MODS" label on each save made with mods. A native mod can
read their rows and draw them in its own look (interface 1.43).

Your mod only draws. OpenRAC keeps the input, the sounds, the values and saving them, and the
page's frame, title and hints stay as they are.

| Menu | What its rows are |
|---|---|
| `OPENRAC_MENU_PAGES` | the rows of the Video page or the mod's page on the screen |
| `OPENRAC_MENU_SAVE_MARKS` | one row for each "MODS" label on the Load and Save pages; `item` is the save's slot |

## Drawing them

Ask for an overlay over the menus, and take the rows:

```cpp
static openrac::Mod* g_mod;

static void draw(void*, const openrac_overlay* overlay) {
    const std::optional<openrac::MenuView> menu = g_mod->menu(OPENRAC_MENU_PAGES);

    if (!menu) {
        return; /* the page is not on the screen */
    }

    float y = 130.0f;

    for (const openrac_menu_row& row : menu->rows) {
        const bool selected = (row.flags & OPENRAC_MENU_ROW_SELECTED) != 0;
        const bool disabled = (row.flags & OPENRAC_MENU_ROW_DISABLED) != 0;
        const std::uint32_t colour = disabled   ? OPENRAC_RGBA(120, 120, 120, 255)
                                     : selected ? OPENRAC_RGBA(255, 210, 60, 255)
                                                : OPENRAC_RGBA(255, 255, 255, 255);

        overlay->text(overlay->context, 100.0f, y, 16.0f, colour, row.label);
        overlay->text(overlay->context, 300.0f, y, 16.0f, colour, row.value);
        y += 24.0f;
    }
}

/* During load: */
if (mod.has_menu_rows()) {
    g_mod = &mod; /* your openrac::Mod, which lives as long as the mod */
    mod.on_overlay_phases(draw, nullptr, OPENRAC_OVERLAY_MENU | OPENRAC_OVERLAY_TITLE);
    mod.take_menu_rows(OPENRAC_MENU_PAGES | OPENRAC_MENU_SAVE_MARKS);
}
```

`menu()` works without taking the rows too, for a mod that only reads them.

In C: `menu_view`, `menu_row` and `menu_rows_take`.

## Showing the list of mods

In Going Commando the pause menu's Options has room for two rows of mods, and **Keyb. and Mouse**
has one. One more mod gets the other. With several, they share one row, **Mods**, which opens a
list of them. A mod with a menu of its own can show that list on its page instead, and hand over to
the mod the player picks:

```cpp
static openrac::Mod* g_mod;
static std::vector<openrac::PauseListItem> g_items; /* what each row of the page opens */

static void list_page(const openrac::UiPage& page, const openrac::UiEvent& e) {
    if (e.is(OPENRAC_UI_SHOW)) {
        openrac::UiContent content;

        g_items = g_mod->pause_list_items();
        content.title = "My menu";

        for (const openrac::PauseListItem& item : g_items) {
            content.items.push_back(openrac::UiItem::button(item.label));
        }

        page.set(content);
    } else if (e.is(OPENRAC_UI_CHOOSE)) {
        g_mod->open_pause_item(g_items[static_cast<std::size_t>(e.item())].index);
    }
}

/* During load: */
if (mod.has_pause_list()) {
    g_mod = &mod;
    mod.take_pause_list(mod.ui_page(list_page));
}
```

In C: `ui_pause_list_take`, `ui_pause_item_info` and `ui_pause_item_open`.

- The other mod notices nothing: its page gets `OPENRAC_UI_SHOW`, has the input, opens its own
  pages and handles its own Back. Going back from its first page brings yours back with
  `OPENRAC_UI_SHOW`, with the cursor where it was.
- If your mod took the rows, OpenRAC draws them while the other mod's page is open, and `menu()`
  gives your mod nothing.
- The **Mods** row is there even with one item, or none. Your own `ui_pause_item`, if you add one,
  is in the list too: leave it out by its `mod`.
- One mod has the list. `take_pause_list` answers no when another mod has it, and in other games.

## What to know

- **One mod per menu.** `take_menu_rows` answers no when another mod has it. Give the rows back
  with `take_menu_rows(0)`; OpenRAC also takes them back when your mod unloads.
- **Draw in both phases.** `OPENRAC_OVERLAY_MENU` is the pause menu, `OPENRAC_OVERLAY_TITLE` the
  title. Where your overlay does not draw, OpenRAC draws the rows itself.
- **Long pages scroll.** The rows are the ones on the screen; `view.first` and `view.total` say
  where they are in the page.
- **Questions.** While a page asks something, `view.question` has its text and OpenRAC draws it.
  The rows are then its answers, or none where Cross and Triangle answer it.
- **Places.** `x`, `y`, `width` and `height` are in the overlay's 512 x 448 picture, on a wide
  picture too, and count only with `OPENRAC_MENU_ROW_PLACED`: Going Commando's pages, and the
  "MODS" labels in Going Commando and Up Your Arsenal. Elsewhere the game's own widgets place the
  rows, so choose the place yourself.
- **Not covered:** the game's own rows, the items OpenRAC and mods add to the game's lists,
  OpenRAC's overlay menu, and Up Your Arsenal's online menus.
