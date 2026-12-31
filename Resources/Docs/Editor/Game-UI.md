# Build a game interface

## Make a menu

1. Right-click in the Hierarchy and choose **New > UI > Canvas**. Choose **Overlay** for a menu that can run without a camera.
2. Under that Canvas create a **Vertical Group** and two **Button** nodes. Rename the buttons and edit **Text > content** on each Label child. Keep the child names when using the supplied controls. The slider, toggle, dropdown and input field look up their visual parts by name.
3. Switch the Scene toolbar to **2D / Rect**. Use the middle button to pan, the wheel to zoom and **F** to frame the selection. Use the handles to resize a free element or change its anchors. Turn on Snap to align edges and centers with the parent or siblings. Hold Shift to bypass snapping. Press Escape during a drag to cancel it. Moving a free control to a new parent preserves its on-screen bounds when both rectangles are available. Isolate shows just the selected Canvas. In a layout group, adjust padding, spacing and child size instead of dragging a driven position.
4. Press **F3** and choose **Game Aspect Ratio** to try different [aspect ratios](Game.md#aspect-ratio). A fixed resolution uses that many pixels for rendering even if the panel is smaller. **Free Aspect** follows the available space.
5. In Button, add an event. Choose OnClick, select a node with a behaviour and enter its public parameterless method name. An empty target uses the control itself. In Play, click the button or use Tab and Enter.
6. Changes to ordinary components revert on Stop unless you choose **Keep** in the Inspector. A stylesheet is an independent document. Its unsaved edits, history and modified marker survive Stop. Use **Ctrl+S** to write it to disk.

## Choose a Canvas

| Mode | Setup |
| --- | --- |
| Overlay | Draw above the scene. The default scaler uses 1920 by 1080 and blends width and height ratios equally. |
| Camera | Set camera to a camera node UUID to use its viewport. An empty reference uses the Game view. |
| World | Position the Canvas Transform in the scene. Its local positive Z side faces the player. Set pixelsPerUnit to control physical size. Depth testing starts enabled. |
| Texture | Assign a Render Texture as target. Display that texture on a mesh and attach UISurface with the Canvas node UUID for pointer interaction. The mesh needs UVs. Enable **Overlay Camera** to add UI to an active [camera feed](Game.md#camera-feeds). |

Project Settings > Game UI sets GPU or CPU rendering, a theme, scale and reduced motion. Leave backend on Project to inherit it or override it on one Canvas. Both paths use CPU layout. CPU draws to a software buffer and uploads the result for Vulkan presentation. Live Render Textures and custom shader materials require GPU drawing. A CPU Canvas still needs Vulkan.

Higher layer and order values draw later within the same group of Canvases. Overlay draws last. Turn on modal to block controls behind that Canvas. Disable receiveInput for a display-only Canvas. Mouse, keyboard and gamepad share focus. Set navigation to Explicit and choose adjacent nodes to control the order.

## Position elements

RectTransform anchors run from 0 to 1 from the lower left of the parent. X increases to the right and Y increases upward. With coincident anchors, width and height are sizes. With separated anchors they are added to the stretched extent. Set all four anchors to the edges and width and height to zero to fill the parent. Pivot coordinates use the same lower-left convention. Calculated Bounds and mouse coordinates use pixels from the top left.

Use an ordinary prefab for a reusable control. A single RectTransform root can be previewed in the 2D tool without saving an extra Canvas. For a virtualized inventory, choose List View, set Count and Columns and assign a UI-only prefab with a RectTransform root. Bind data in OnBind. A pooled row can represent many different indices over its lifetime.

## Style controls

Create a Stylesheet in the Library UI menu. Select the file in the Library and choose **Edit style properties** in the Inspector. Use the color pickers and number fields, or enter a selector, choose a property and click **Add rule**. The Inspector and Code Editor share a document and undo history. Use Save or **Ctrl+S** to write the changes. If another program changes the file, the editor blocks a conflicting save. Copy your edits before reopening the file.

Assign the asset in Canvas or RectTransform style. Enter class names separated by spaces in classes. Do not include the dot. Set id for a unique selector.

```css
:root { --ink: #eaf3ff; }
Button.primary {
    background-color: #24405a;
    border-radius: 8px;
    transition: 0.12;
}
Button.primary:hover { background-color: #306691; }
Button > Text { color: var(--ink); font-size: 24px; }
@media (max-width: 720px) {
    #inventory { width: 320px; }
}
```

Use a type name, .class, #id, * or a comma-separated selector list. Spaces match descendants and > matches direct children. Control states include :normal, :hover, :pressed, :selected, :focused and :disabled. Use `@import "Common.lssui";` to load another sheet. Theme files use the same syntax. A project theme applies first, followed by Canvas and nested node styles. Within a sheet IDs take precedence over classes and states, then types. The last matching declaration wins a tie. Use Reset property on an Inspector field to remove its local override. An invalid edit leaves the previous valid preview visible.

| Property | Meaning |
| --- | --- |
| background-color, background | Shape or image tint in #RRGGBB or #RRGGBBAA |
| color, font-size | Text tint and size |
| border-color, border-width, border-radius | Outline tint, thickness and corner radius |
| padding, gap | Layout group inset and space between children |
| x, y, width, height | RectTransform offsets and size in reference pixels |
| scale, rotation | Uniform multiplier and angle in degrees |
| opacity, fill | Alpha multiplier and filled image fraction from 0 to 1 |
| transition | State change duration in seconds |

## Assets

Select a texture in the Library and expand **Sprite editor** in the Inspector. Add a region, set its normalized bounds and pivot, and set slice in source pixels. Use the generated region name in Image sprite. The region and pivot markers appear over the texture preview.

Import .ttf or .otf files and choose them on Text. An empty font uses the bundled Roboto Medium font. In rich text use <b>, <i>, <u>, <size=32>, <color=#00ff00> and <link=help> with matching closing tags. Use <sprite=texture-uuid> for an inline image. Subscribe to OnEvent and handle OnLink to receive the link identifier.

Use a .spriteatlas document to map a texture asset UUID to normalized regions. Coordinates start at the upper left.

```json
{"texture":"texture-uuid","sprites":{"heart":{"u":0,"v":0,"width":0.25,"height":0.25}}}
```

Assign the atlas and type heart in Image sprite. Use Sliced for a panel with fixed corner widths, Tiled to repeat the image, or Filled with a horizontal, vertical or radial direction.

Assign a .uianim document to RectTransform animation. Game time drives it by default. Set scaled to true for world time. Setting loop to true repeats the clip. Reduced motion skips playback and transitions.

```json
{
    "duration": 0.3,
    "tracks": [
        {"property":"opacity","from":0,"to":1},
        {"property":"scale","from":0.9,"to":1,"easing":"ease-out"}
    ]
}
```

Use x, y, width, height, rotation, fontSize, opacity, radius, scale, fill, background, color, shadowColor, shadowX or shadowY. Shadow tracks require a Shadow component. Each track can override duration, delay and easing. Tracks start together by default. To animate a property in sequence, list its tracks in order and set each delay to its start time in seconds. Set the clip duration to include the final track. Available easing names are linear, ease-in, ease-out and ease-in-out.

## Check performance

Hover the UI count in Game to see layout time, drawing time, CPU layers and cached text memory. The times measure CPU work, including draw submission. The batch count measures draw calls. A CPU Canvas can produce several layers when a live texture or shader interrupts software drawing. Repeated layouts reuse a group's calculated positions when the bounds, child sizes and layout settings are unchanged. Use List View to limit the number of active rows in large inventories.

## Test a control with Ember

Use create_node with kind ui and preset Canvas. Create a Button with that parent. Use the ui action with a node UUID, component name and properties object to configure it. Inspect the node for bounds, clipping and sibling overlap. Use create_text with an Assets path ending in .lssui or .uitheme. Use read_code, edit_code and save_code to revise it. To reuse a control, call create_ui_prefab with its node UUID and an unused path such as Assets/Start.prefab. Approval links the original control to the new prefab. Locked branches remain protected. With Auto-testing enabled, send input containing ui set to the control UUID and mouse set to {"1":1}, then {"1":3} in a later step. Use text for a focused field and pad for a gamepad button code. For checks, visible and checked take a boolean expected value. Index and value use numeric min and max. Use the Game panel capture to see the rendered result.

See [Interface.Create](../API/Interface.md) for the C# examples and component reference.
