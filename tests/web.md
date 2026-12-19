# Browser play smoke test

Follow the [browser build instructions](../README.md#play-in-a-browser-optional) to build both games and serve `build/web`. Use a desktop browser with WebGL and normal autoplay restrictions. Check the console for errors throughout.

1. Load `/drift/?seed=86`. The launch screen should be silent and show a stationary field under **Play Drift Salvage**. Click Play. Hold **W + Space**: the ship accelerates, shots break the violet asteroid into fragments and collecting the core gives **300** haul. Repeat with **R** and **Up + Space**. **N** should change the seed.
2. Toggle **M** while firing. Sound should stop, then return without replaying queued shots. Switch tabs with thrust and fire held, release them in the other tab and come back. Expect **PAUSED**, not catch-up. Refocus and press **Esc**: the ship can coast but should not keep firing or thrusting. **Q** should return to Play; start again without reloading.
3. Load `/dungeon/` and wait before pressing Play. The room should not advance behind the button. Hold **D** while aiming and firing with the left mouse button. The player moves right and bolts travel toward the in-game crosshair. Resize the window and change browser zoom; the crosshair should track the pointer, with no second cursor or stretched world.
4. Lose focus with fire held. Check for the pause overlay and system cursor. Release, refocus and resume with **P**. No more shots should fire until a fresh click. **R** resets the room and **Q** returns to Play.
