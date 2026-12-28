# Loot Picker 0.2.4

A POEFixer plugin for collecting nearby items with visible ground labels. Install Tenneteu/poe_lootPicker via Add from GitHub or extract the release ZIP into the POEFixer root with the host closed. Disable other pickup tools, especially Pick My Loot, which also uses F5.

![Simulated demo: choosing what to pick in the Loot Picker menu, previewing the next item, then picking up the chosen items one by one](docs/lootpicker.gif)

## Controls

| Default | Action |
| --- | --- |
| Hold Mouse 5 | Loot while held, even with enemies nearby. |
| Press F5 | Toggle automatic pickup. It pauses for nearby hostile monsters and resumes when clear. The default enemy radius is 60 grid cells. |

Assign distinct keys in the plugin settings. Hold temporarily takes priority. Release it to restore the previous auto state. Auto starts off on every plugin load. Check the on-screen status or use Stop auto loot in settings. Both modes respect the other configured pauses and share attempt counts.

Preview only is on for fresh installs. Check the green marker before turning it off. Preview never spends attempts. Existing 0.1 settings migrate from picker.ini on first load, including the preview choice. If F5 was already your hold key, auto defaults to F6. New settings and learned items stay in the plugin's config folder.

## What to pick

Leave **Use What to pick rules** off to consider every confirmed visible label in range. Turning it on restricts pickup to checked items **or** items meeting the enabled minimum price. An empty selection with value pick disabled picks nothing. The checklist supports category search, selecting or clearing shown results, and learning priced bases. POEFixer supplies unit prices in Divine, Exalted or Chaos Orbs. A threshold of 10 with 10% tolerance accepts 9. Unknown prices require an explicit selection.

## Timing and display

Choose a preset or Custom to adjust scan interval, pause and hover time. Random delay adds a uniformly sampled interval after each click. Range is measured in grid cells. Click height adjusts the vertical offset from the detected label centre. Keep it inside the label. Pickup starts with the eligible item nearest to your character. Each following click goes to the label closest on screen to the last clicked one. It starts at your character again after a pause of about two seconds, on a new key press or in a new area. Rules and the minimum price only decide which items are eligible, not their order. Preview marks the starting item. The default two-click limit applies per item ID until area change or plugin reload. Remaining drops require manual pickup. Increasing the limit allows more tries.

**Humanizer** under Speed and range controls movement toward an item in both modes. The default 0 keeps instant pickup movement and the existing click height. Levels 1–5 ease the cursor into position over increasing travel times based on distance. Level 5 takes about 238 ms for 500 pixels. Each approach samples a small horizontal and vertical offset of up to 4 pixels, reduced near label edges. The hover delay begins after arrival. Moving the mouse yourself interrupts the approach. Preview and cursor restoration retain their previous behavior.

Configure panel, town and left-click pauses, cursor restoration, status corner, size, opacity, and coloured range rings. English equipment labels with a trailing (Tier N) are matched to their base type. Diagnostics retain the last completed scan and report inactive, hidden, unnamed and unmatched drops along with rule decisions, labels and attempts. Counts reflect sent clicks. Successful pickups cannot be confirmed directly.

## Limitations

Labels are matched by visible text, stack count and proximity. The SDK has no direct ground-item filter flag. Missing UI text, modified names, identical drops or overlapping labels may cause misses or mismatches. Game state is sampled and may change between scans. Verify both modes in preview before enabling input. Gameplay automation can put your account at risk.

## Source and credits

Run build.ps1 with MSVC x64 and the Windows SDK installed. It verifies the pinned POEFixer ExamplePlugin SDK archive, builds and tests the DLL and creates poe_lootPicker.zip. Version tags run the same checks on GitHub Actions. Corresponding source is available under the matching tag at https://github.com/Tenneteu/poe_lootPicker.

Licensed under GPL-3.0, see LICENSE. Adapted by Tenneteu from Pick My Loot 1.2.8, originally by Omer Faruk ARPA (https://github.com/omrfarukarpa/poefixer-pickmyloot) and maintained by POEFixer. Changes include hold and auto modes, visibility checks, optional rules, preview, delay and attempt controls, and settings migration. This project is provided without warranty.

The bundled nlohmann/json 3.12.0 header is distributed under the MIT license. See lib/nlohmann/LICENSE.MIT.
