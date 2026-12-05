# Editor Tools for Geometry Dash

Pick pixels, reduce decorative builds, animate with native keyframes, and preview your level with a camera you control. Editor Tools keeps the existing Color Picker palette and settings when you update.

## Download

**Editor Tools 2.1 is a beta.** Choose the Editor Tools beta in [Releases](https://github.com/Edgajuman/color-picker-geode/releases) and download the package matching your game. Both are Windows x64 builds of the same mod:

- Geometry Dash **2.2091** with **Geode 6.1.0 or newer compatible 6.x**.
- Geometry Dash **2.2081** with **Geode 5.x**.

Put the matching `.geode` file in `geode/mods` and restart the game. Replace the old Color Picker package if you had it installed; don't keep both files. We recommend testing the beta on a copy of an important level.

## Use the eyedroppers

1. Open **Editor Tools** with **F7** or the four-square button near the editor's utility controls, then choose **Color Picker**. F7 in a game menu opens the picker directly. Hover over the editor button to see your pinned tools; edit the pins in the main panel.
2. Choose **Gotero del juego** to temporarily hide the panel and pick a pixel in Geometry Dash. Choose **Gotero de Windows** to pick a visible window, then click a color inside that window. Both eyedroppers show a magnified pixel grid and mark the exact pixel beneath the cursor. Press **Space** to pick anywhere on the visible desktop, or **Esc** / right-click to cancel. The magnifier can be turned off in the mod settings. Exclusive fullscreen can hide the Windows overlay; use windowed or borderless mode if that happens.
3. The panel shows the sampled HEX and RGB. Select objects in the editor, choose **Base** or **Detalle**, and press **Aplicar**:
   - **Canal RGB** creates a new unused native color channel with the sampled RGB, and assigns it only to the chosen part of the selection.
   - **HSV** keeps each object's existing channel and fits the native HSV values to that channel's current color. It reports when the underlying color is approximate.

The last sample remains available when moving from a menu into the editor. **Revertir** restores the latest change to objects still in the editor that have not since had their color changed. It does not delete the recorded channel.

## Color library and selection preview

Every capture goes to **Biblioteca → Recientes**. **Fijar** or **Favorito +** saves a color separately from the rotating history. Click any swatch in the library to load it and reuse it in RGB or HSV. The library is stored locally.

The selection viewport shows the editor sprites before and after applying a color. Drag to pan; use **−**, **+**, and **Ajustar** to zoom or refit. Large selections show a partial preview; editor changes still act on the entire selection. The preview does not simulate gameplay, shaders, or active triggers.

## Optimize a copy

Select a structure and open **Optimizar**. Enter a reduction target and compare **Original** and **Resultado**. The optimizer inspects the selected sprites, rather than requiring a list of Pixel IDs. **Modo fiel** can merge matching filled rectangles, remove exact opaque duplicates, and drop a filled round piece fully covered by another compatible piece. A protected object, an active group, differently colored pieces or a potential draw-order change can prevent a merge.

**Modo ajuste visual** can additionally combine overlapping decorative shapes with a closely matching sampled silhouette. It is approximate and never used for collision. A solid block keeps its native object type; rectangular solids are merged only when their visible and collision rectangles coincide. Other gameplay objects are copied without reshaping, and triggers are omitted with a notice.

The percentage is a goal, not a guarantee. **Reducir** replaces only verified merges in place and cannot increase the object count. GD must create the full replacement before removing any originals. **Crear copia** adds a separate copy on the right and intentionally increases the level total. Undo with **Ctrl+Z**; replacing originals may take two native undo steps.

The strip and rectangle planner includes [Paimbnails' editor optimizer](https://github.com/FlozWerDev/Paimbnails/tree/8eafb63714a6b7d558b884a109c44b824554c189/src/features/editor-optimizer) by FlozWerDev under the [MIT license](resources/Paimbnails-MIT.txt). Only the geometry planner is included; the editor adapter and commit workflow belong to Editor Tools.

## Animate and simulate

1. Select the objects and press **F6** to capture the first pose. Move, rotate or scale them with the standard editor, then press F6 again. The recorded markers stay where you captured them. The record button next to Editor Tools also captures a pose once a take is open.
2. Open **Keyframe Studio** to change segment durations, choose easing, preview, or close the path with a final segment back to its first pose.
3. Choose **Crear triggers** to restore the actors to the initial pose and place native keyframes and a Keyframe Animation trigger in the level. The starting trigger must be crossed by the player or activated through native triggers. The animation itself does not require the mod. See the [Geometry Dash Editor Guide](https://www.robtopgames.com/files/GDEditor.pdf#page=92) for native trigger options.

In **Physics Studio**, set gravity, launch velocity, bounce, friction, and duration. Ground, blocks and native ramps can each be enabled or disabled. The selection moves as one rectangular body; it can slide down slopes and roll if its objects allow free rotation and **Giro** is enabled. The results are baked into native keyframes. Moving obstacles and live physics are not simulated.

## Local objects and editor playback

- In **Objetos locales**, import PNG, JPEG or animated GIF up to 2048 × 2048 and 5 MB (up to 180 GIF frames). GIFs with transparency are supported. Edit, move, resize or delete each placed piece independently; use the editor's normal save to keep it with the level. Art and animations stay on your PC and do not ship with the level, even though its native collision objects do.
- During a playtest, click the lock beside the playtest controls for a camera that doesn't follow the player. Only objects outside the free camera's view are culled. Pan with the middle mouse button or **Ctrl + arrow keys**. Zoom with the wheel, **Ctrl +/−**, or the on-screen **+/−** controls.
- The amber preview button beside the play controls runs the level from the beginning with the editor interface open. An amber line marks the invisible player's progress. The preview uses native triggers and speed changes, skips hazards, gravity/vehicle portals and orbs, and supports pause and stop. Triggers that specifically require input or skipped events will not fire.
- While previewing the song in the editor, click the pause button near the music control. Resume there without starting the song over.

The eyedropper samples the displayed pixel, including its blending and effects. The applied channel is the exact recorded RGB; a sprite's texture, blending, transparency and level effects can make its final appearance differ. The Windows picker can't sample content hidden behind other windows or protected by Windows. There is no background recording, screenshot storage, network access, or telemetry.
