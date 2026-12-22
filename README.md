# Loot Picker 0.1.0

A standalone POEFixer plugin. Extract the ZIP into the POEFixer root with the host closed. The DLL belongs in Plugins/poe_lootPicker. Disable other pickup tools before testing.

1. Enable Loot Picker and leave **Preview only** checked. Close the menu and hold Mouse 5 near a visible drop. The green circle should sit on the label. Release to stop.
2. Check a hidden item and a stack. If the marker is missing or misplaced, keep preview enabled. The settings panel reports nearby drops and label matches from the last scan.
3. Turn off preview to allow cursor movement and repeated left clicks while held. Release the key or move the mouse to interrupt. Use an unbound key. Click the key button to rebind to a letter, F1–F12, middle mouse, Mouse 4 or Mouse 5.

Range is measured in grid units (1–100, default 25). The minimum interval is 100–2000 ms (default 250). Optional extra delay is sampled uniformly between the two sliders (0–1500 ms, default 0–100). Scanning and a 50 ms hover check add time. Failed items are temporarily skipped. Counts describe clicks, not successful pickups.

## Limits

This experimental build matches nearby projected ground items to visible UI text by base name, including stack counts. It has no price or category threshold. POEFixer does not expose a ground-item filter flag in the pinned SDK. Missing UI text, modified names, crowded piles, identical names and shifted labels can cause misses or mismatches. It skips unconfirmed targets. Keep the game focused and panels closed. Live game behaviour still requires verification. Gameplay automation can put your account at risk.

## Build

Run build.ps1 with MSVC x64 and the Windows SDK installed. The build verifies its pinned POEFixer SDK, tests the DLL and creates poe_lootPicker.zip. Settings stay in picker.ini in the local plugin directory.
