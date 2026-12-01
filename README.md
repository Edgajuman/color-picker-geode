# Color Picker for Geometry Dash

Match any visible color. Pick a pixel in the game, or pick a visible pixel from another Windows app, and apply it to the base or detail of selected editor objects.

## Download

Choose the package matching your game in [Releases](https://github.com/Edgajuman/color-picker-geode/releases/latest). Both are Windows x64 builds of the same mod:

- Geometry Dash **2.2091** with **Geode 6.1.0 or newer compatible 6.x**.
- Geometry Dash **2.2081** with **Geode 5.x**.

Put the matching `.geode` file in `geode/mods` and restart the game. Install only one package.

## Use the eyedroppers

1. Open **Color Picker** with **F7**, or use the eyedropper button in the editor. F7 also works from a game menu.
2. Choose **Gotero del juego** to temporarily hide the panel and pick a pixel in Geometry Dash. Choose **Gotero de Windows** to pick a visible window, then click a color inside that window. Press **Space** to pick anywhere on the visible desktop, or **Esc** / right-click to cancel.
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

The strip and rectangle planner includes [Paimbnails' editor optimizer](https://github.com/FlozWerDev/Paimbnails/tree/8eafb63714a6b7d558b884a109c44b824554c189/src/features/editor-optimizer) by FlozWerDev under the [MIT license](resources/Paimbnails-MIT.txt). Only the geometry planner is included; the editor adapter and commit workflow belong to Color Picker.

The eyedropper samples the displayed pixel, including its blending and effects. The applied channel is the exact recorded RGB; a sprite's texture, blending, transparency and level effects can make its final appearance differ. The Windows picker can't sample content hidden behind other windows or protected by Windows. There is no background recording, screenshot storage, network access, or telemetry.
