# UI

**Namespace**  `Lightsteam.UI`

Every type for menus and other game interfaces. Read [Build a game interface](../Editor/Game-UI.md) first for the editor steps, units, stylesheets and asset formats.

## Interface

`static GameObject Create(string preset, GameObject parent = null)`

Creates a UI object with everything it needs, such as the label of a button, and returns it. Without a Canvas above it, a control joins the first active **Overlay** or **Camera** Canvas in the scene, or gets a new one if there is none. To use a **World** or **Texture** Canvas, pass it or a node under it as the parent. An unknown preset throws `InvalidOperationException`. The Hierarchy lists these presets in the same groups under **New > UI**.

| Group | Presets |
| --- | --- |
| Top of the menu | `Canvas`, `UI Node` |
| Canvases | `Camera Canvas`, `Texture Canvas`, `World Canvas` |
| Containers | `Inventory Grid`, `List View`, `Modal`, `Scroll View`, `Tab Group`, `Tooltip`, `Window` |
| Controls | `Button`, `Checkbox`, `Dropdown`, `Input Field`, `Radio Button`, `Scrollbar`, `Slider`, `Toggle` |
| Graphics | `Health Bar`, `Image`, `Panel`, `Progress Bar`, `Separator`, `Shape`, `Text` |
| Layout | `Grid Group`, `Horizontal Group`, `Spacer`, `Vertical Group` |

```csharp
using Lightsteam;
using Lightsteam.UI;

public class Menu : Behaviour
{
    public override void Start()
    {
        var hud = Interface.Create("Canvas");
        hud.GetComponent<Canvas>().Backend = "GPU";
        var play = Interface.Create("Button", hud);
        play.GetComponent<RectTransform>().Width = 280;
        play.GetComponent<Button>().OnClick += () => Debug.Log("Play clicked");
    }
}
```

## Values

Read this before you set a property from a script:

- **Names** such as `"Overlay"` are strings. Write them exactly as in the tables. The engine does not report a misspelled name.
- **Colors** are `#RRGGBB` or `#RRGGBBAA`. An empty color uses the default of the graphic.
- **References** are IDs. Use [GameObject.Id](GameObject.md#id) for an object and [Resource.Id](Resource.md#id) for an asset. An empty string means none.
- **Sizes** are reference pixels, which the [CanvasScaler](#canvasscaler) converts to the pixels of the screen.
- A value that you set in a script raises no event and is not limited to the range of the control.

Text properties do not accept null. Numbers must be between -10,000,000 and 10,000,000. Other values throw an exception.

## UIComponent

**Inherits**  [Component](Component.md)

Base class of every type below. `GetComponent` needs the exact type, such as `GetComponent<Button>()`. It returns null for `UIComponent` and `Selectable`.

`T Get<T>(string property)`

`void Set<T>(string property, T value)`

Read or write a property by the name that the Inspector shows, such as `fontSize`. `Set` throws `InvalidOperationException` when the name does not exist or the type is wrong.

`float[] Bounds { get; }`

X, Y, width and height in pixels from the top left of the Canvas, before rotation. Null for a hidden object, for the Canvas itself and until the first layout after creation.

`void Focus()`

Gives this control the keyboard and gamepad.

`void CapturePointer()`

`void ReleasePointer()`

Send a held press to this control until you release it or the player lets go of the button.

`event Action<UIEvent> OnEvent`

Reports every event of this control and of the controls inside it. See [UIEvent](#uievent).

## Selectable

Assign AudioClip properties ClickSound, SubmitSound, HoverSound, SelectSound or ChangeSound to override the corresponding [menu sounds](../Editor/Audio-Mixer.md#menu-sounds).

**Inherits**  [UIComponent](#uicomponent)

Base class of [Button](#button), [Toggle](#toggle), [Slider](#slider), [Scrollbar](#scrollbar), [ScrollView](#scrollview), [InputField](#inputfield), [Dropdown](#dropdown), [Draggable](#draggable) and [DropTarget](#droptarget). They all have these properties.

| Property | Default | Meaning |
| --- | --- | --- |
| `bool Interactable` | `true` | `false` disables the control and shows the Disabled color |
| `bool PassThrough` | `false` | `true` lets the game see mouse presses on this control too |
| `string Normal` | none | Color without any other state. Empty: the color of the graphic. |
| `string Hover` | `#4774ac` | Color under the pointer |
| `string Pressed` | `#204370` | Color while pressed |
| `string Disabled` | `#586174` | Color while Interactable is `false` |
| `string Focused` | `#578fcf` | Color while it has the focus |
| `string Selected` | `#258273` | Color of a checked [Toggle](#toggle) |
| `float Fade` | `0.1` | Seconds to change between the colors |
| `string Navigation` | `Automatic` | How the arrow keys and gamepad leave this control. `Automatic` finds the nearest one. `Horizontal` and `Vertical` allow one axis. `Explicit` uses the four properties below. `None` skips this control. |
| `string Up` | none | Object to focus next with `Explicit` |
| `string Down` | none | The same for down |
| `string Left` | none | The same for left |
| `string Right` | none | The same for right |

The colors tint the Image or Shape of the control. If several states apply, the first of disabled, pressed, hovered, focused and selected wins. If you set the color of that Image or Shape yourself, it stays the same in every state. To change it for each state, use these properties or a [stylesheet](../Editor/Game-UI.md#style-controls).

## UIEvent

`string Name { get; }`

`GameObject Source { get; }`

`JsonNode Value { get; }`

`bool Handled { get; set; }`

Name identifies the event, Source is the original GameObject and Value is a JSON node. The control receives the event before its ancestors. Set Handled to stop delivery to the remaining ancestors and to stop the action of the control. Inspector bindings call a public parameterless void method. Use OnClick on Button or OnValueChanged on a value control for typed subscriptions.

| Event | When | Value |
| --- | --- | --- |
| OnPointerEnter, OnPointerExit | The pointer moves onto or off the control | |
| OnPointerDown, OnPointerUp | The left button is pressed on the control, then released | |
| OnClick, OnDoubleClick | A press and release on the same control, and a second one within 0.35 seconds | |
| OnBeginDrag, OnDrag, OnEndDrag | A [Draggable](#draggable) moves | |
| OnDrop | A Draggable is released on a [DropTarget](#droptarget) | ID of the dragged object |
| OnScroll | The wheel turns over a [ScrollView](#scrollview) | Wheel steps |
| OnFocus and OnSelect, OnBlur and OnDeselect | The control gets or loses the focus | |
| OnNavigate | A key or the gamepad moves the focus here | |
| OnSubmit, OnCancel | Enter, Space or gamepad south, and Escape or gamepad east. Space types a space in an [InputField](#inputfield). | |
| OnValueChanged | The player changes a value | The new value |
| OnTextChanged, OnEndEdit | The player edits a text, and finishes with Enter or by leaving the field | The text |
| OnLink | A link in a [Text](#text) is clicked | Name of the link |
| OnBind | A [ListView](#listview) needs a row | `index` and `item` |

The events below arrive before the control acts, so Handled can stop the action. At that moment, properties such as Checked still hold the old value.

| Event | Action that Handled stops |
|---|---|
| OnPointerDown | Moving a Slider or Scrollbar and dragging a Draggable. The control still takes the focus and can be clicked. |
| OnClick | Changing a Toggle, or opening a Dropdown and choosing an option. |
| OnScroll | Moving a Scroll View or List View. |
| OnSubmit | Clicking the focused control. |
| OnCancel | Removing the focus. |

All other events report something that already happened. Use OnValueChanged to read a new value.

```csharp
var toggle = Interface.Create("Toggle").GetComponent<Toggle>();
var locked = true;
toggle.OnEvent += e =>
{
    if (e.Name == "OnClick" && locked)
        e.Handled = true;
};
```

An exception in an event handler appears in the Console and does not stop the behaviour.

## Spatial pointers

`void SetPointerRay(Ray ray, float distance = 1000)`

`void ResetPointerRay()`

Methods of [Canvas](#canvas). SetPointerRay replaces the ray of the camera on a World or Texture Canvas, for example for a laser pointer in the scene. Origin and direction use world coordinates. A distance of zero or less throws `ArgumentOutOfRangeException`. The override uses the existing pointer buttons and persists until you call ResetPointerRay or destroy the Canvas. For a Texture Canvas the nearest mesh hit must have a [UISurface](#uisurface) linked to that Canvas.

```csharp
var display = Interface.Create("World Canvas").GetComponent<Canvas>();
display.SetPointerRay(new Ray(new Vector3(0, 0, 4), new Vector3(0, 0, -1)), 8);
// Return to the camera pointer when the interaction ends.
display.ResetPointerRay();
```

## List binding

Subscribe in Start before scrolling. The OnBind payload contains `item`, the ID of the reusable object, and `index`, the zero-based data index. Without a prefab each item is a Text node.

```csharp
var list = Interface.Create("List View").GetComponent<ListView>();
list.Count = 10000;
list.OnBind += e =>
{
    var item = GameObject.FindById((string)e.Value["item"]);
    item.GetComponent<Lightsteam.UI.Text>().Content = $"Row {(int)e.Value["index"] + 1}";
};
```

## Component reference

The tables list each property with its default. The types follow in groups: canvas and position, graphics, controls, layout, and the 3D world.

## Canvas

**Inherits**  [UIComponent](#uicomponent)

The root of one interface. See [Choose a Canvas](../Editor/Game-UI.md#choose-a-canvas) for the modes and [Spatial pointers](#spatial-pointers) for its methods.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Mode` | `Overlay` | `Overlay`, `Camera`, `World` or `Texture`. Changing to `World` adds a Transform. |
| `string Backend` | `Project` | `GPU` or `CPU` drawing. `Project` follows [Project Settings](../Editor/Project-Settings.md#game-ui). |
| `string Camera` | none | Object of the camera for `Camera`. Empty: the Game view. |
| `string Target` | none | [RenderTexture](RenderTexture.md) for `Texture` |
| `bool OverlayCamera` | false | Draw the Texture Canvas over an active [camera feed](../Editor/Game.md#camera-feeds) when it refreshes |
| `string Style` | none | Stylesheet for everything on the Canvas |
| `int Layer` | `0` | Higher layers draw later. `Overlay` always draws after the other modes. |
| `int Order` | `0` | Order within a layer |
| `bool ReceiveInput` | `true` | `false` makes it display only |
| `bool PassThrough` | `false` | `true` lets the game see mouse presses on this Canvas too |
| `bool Modal` | `false` | `true` blocks the canvases below it and keeps keys and mouse buttons from the game |
| `bool PixelPerfect` | `false` | Rounds positions and sizes to whole pixels |
| `bool DepthTest` | `true` | `World`: objects in front hide the Canvas |
| `bool DoubleSided` | `false` | `World`: also visible and usable from behind |
| `float PixelsPerUnit` | `100` | `World`: pixels for each metre |
| `float Width` | `1920` | `World`: width in pixels, from 1 to 16,384 |
| `float Height` | `1080` | `World`: height in pixels, from 1 to 16,384 |

## CanvasScaler

**Inherits**  [UIComponent](#uicomponent)

Converts reference pixels to Canvas pixels. **UI scale** in Project Settings multiplies the result.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Scaling` | `Screen` | `Screen` compares the Canvas with the reference size. `Physical` follows the scale of the display. `Constant` and `Custom` use only Factor. |
| `float ReferenceWidth` | `1920` | Width that you design for |
| `float ReferenceHeight` | `1080` | Height that you design for |
| `float Match` | `0.5` | `Screen`: 0 follows the width, 1 the height. Values between blend both. |
| `float Factor` | `1` | Multiplies the scale in every method |
| `float Dpi` | `96` | `Physical`: dots per inch at which the scale is 1 |

## RectTransform

**Inherits**  [UIComponent](#uicomponent)

Position and size of a UI object. [Position elements](../Editor/Game-UI.md#position-elements) explains anchors and pivots.

| Property | Default | Meaning |
| --- | --- | --- |
| `float X` | `0` | Distance to the right of the anchor |
| `float Y` | `0` | Distance above the anchor |
| `float Width` | `200` | Width, added to the distance between the anchors |
| `float Height` | `52` | Height, added to the distance between the anchors |
| `float MinX` | `0.5` | Left anchor, from 0 at the left edge of the parent to 1 at the right |
| `float MinY` | `0.5` | Lower anchor, from 0 at the bottom edge to 1 at the top |
| `float MaxX` | `0.5` | Right anchor |
| `float MaxY` | `0.5` | Upper anchor |
| `float PivotX` | `0.5` | Point of the object that sits at the position, from 0 at the left to 1 |
| `float PivotY` | `0.5` | The same from the bottom |
| `float ScaleX` | `1` | Multiplies the width |
| `float ScaleY` | `1` | Multiplies the height |
| `float Rotation` | `0` | Degrees counterclockwise around the centre. Children turn too, each around its own centre. |
| `string Id` | none | Name for `#id` in a stylesheet |
| `string Classes` | none | Names for `.class` in a stylesheet, separated by spaces |
| `string Style` | none | Stylesheet for this object and its children |
| `string Animation` | none | [Animation](../Editor/Game-UI.md#assets) that plays on this object |
| `bool Visible` | `true` | `false` hides the object and its children |

## CanvasGroup

**Inherits**  [UIComponent](#uicomponent)

Changes all children at once. The graphic of the object itself is not affected.

| Property | Default | Meaning |
| --- | --- | --- |
| `float Opacity` | `1` | Multiplies the opacity of the children |
| `bool Interactable` | `true` | `false` stops input for the children |
| `bool BlocksInput` | `true` | `false` has the same effect, so presses reach what is behind the children |
| `bool Modal` | `false` | `true` blocks everything that draws before this object |

## RectMask

**Inherits**  [UIComponent](#uicomponent)

Hides the parts of the children outside this rectangle.

| Property | Default | Meaning |
| --- | --- | --- |
| `float Padding` | `0` | Moves the edges inward |

## Mask

**Inherits**  [UIComponent](#uicomponent)

Multiplies the opacity of the children by a texture.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Texture` | none | Texture with the shape |
| `bool Invert` | `false` | Swaps the visible and hidden parts |

## Image

**Inherits**  [UIComponent](#uicomponent)

Draws a texture, a sprite, a live [RenderTexture](RenderTexture.md) or a plain color.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Texture` | none | Texture or RenderTexture |
| `string Atlas` | none | Sprite atlas. It replaces Texture. |
| `string Sprite` | none | Name of a region in the atlas or texture |
| `string Material` | none | Material with a custom shader |
| `string Color` | none | Tint. Empty: white with a texture, dark blue without. |
| `string ImageType` | `Simple` | `Simple`, `Sliced` with fixed borders, `Tiled` or `Filled` |
| `bool Aspect` | `false` | Keeps the proportions of the picture |
| `float U` | `0` | Left edge of the visible part, as a fraction of the texture |
| `float V` | `0` | Top edge of the visible part |
| `float Uw` | `1` | Width of the visible part |
| `float Vh` | `1` | Height of the visible part |
| `float Slice` | `8` | `Sliced`: border in pixels of the texture |
| `float FillAmount` | `1` | `Filled`: visible share, from 0 to 1 |
| `string Direction` | `Horizontal` | `Filled`: `Horizontal` from the left, `Vertical` from the bottom, or `Radial` |

## Text

**Inherits**  [UIComponent](#uicomponent)

Draws a text.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Content` | `Text` | The text. See [Assets](../Editor/Game-UI.md#assets) for the rich text tags. |
| `string Font` | none | Font asset. Empty: Roboto Medium. |
| `string Fallback` | none | Font for characters that Font does not have |
| `float FontSize` | `24` | Size in reference pixels |
| `string Color` | none | Empty: white. |
| `string Align` | `Center` | `Left`, `Center` or `Right` |
| `string Vertical` | `Center` | `Top`, `Center` or `Bottom` |
| `bool Wrap` | `true` | Starts a new line at the edge |
| `bool AutoSize` | `false` | Shrinks plain text until it fits |
| `float MinSize` | `10` | Smallest size with AutoSize |
| `bool RichText` | `true` | Reads tags such as `<b>` |
| `string Overflow` | `Clip` | `Visible` draws outside the box, `Clip` cuts the text off and `Ellipsis` ends plain text with three dots |
| `int MaxCharacters` | `-1` | Shows only the first characters, for a typewriter effect. -1 shows all. |
| `float Spacing` | `0` | Extra space after each letter |
| `float WordSpacing` | `0` | Extra space between words |
| `float LineSpacing` | `0` | Extra space between lines |
| `bool Sdf` | `false` | Draws the letters from a signed distance field |

## Shape

**Inherits**  [UIComponent](#uicomponent)

Draws a rectangle or circle.

| Property | Default | Meaning |
| --- | --- | --- |
| `string ShapeType` | `Rectangle` | `Rectangle` or `Circle`. A circle needs equal width and height. |
| `string Color` | none | Fill. Empty: dark blue. |
| `float Radius` | `0` | Radius of the corners |
| `float Border` | `0` | Thickness of the border, which is drawn outside the box |
| `string BorderColor` | `#ffffff` | Color of the border |

## Outline

**Inherits**  [UIComponent](#uicomponent)

Draws an edge around a Shape, Image or Text. On a Shape, it replaces Border.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Color` | `#000000` | Color of the edge |
| `float Size` | `1` | Thickness |

## Shadow

**Inherits**  [UIComponent](#uicomponent)

Draws a tinted copy behind a Shape, Image or Text.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Color` | `#00000088` | Color of the shadow |
| `float OffsetX` | `2` | Distance to the right |
| `float OffsetY` | `3` | Distance down |
| `float Blur` | `0` | Has no effect yet. Shadows have a sharp edge. |

## Gradient

**Inherits**  [UIComponent](#uicomponent)

Blends a Shape, Image or Text from its own color to a second one.

| Property | Default | Meaning |
| --- | --- | --- |
| `string EndColor` | `#000000` | Color at the end |
| `string Direction` | `Vertical` | `Vertical` from top to bottom or `Horizontal` from left to right |

## Button

**Inherits**  [Selectable](#selectable)

A control to click. Enter, Space or the south button of a gamepad also click it when it has the focus.

`event Action OnClick`

Runs when a press and release hit the same button.

## Toggle

**Inherits**  [Selectable](#selectable)

A check box or radio button. A child named `Checkmark` appears while it is checked.

| Property | Default | Meaning |
| --- | --- | --- |
| `bool Checked` | `false` | Whether it is on. Setting it in a script does not uncheck the others of the group. |
| `string Group` | none | Object with a [ToggleGroup](#togglegroup) |

`event Action<bool> OnValueChanged`

Reports the new state when the player changes it.

## ToggleGroup

**Inherits**  [UIComponent](#uicomponent)

Makes toggles exclusive. Set their Group to this object.

| Property | Default | Meaning |
| --- | --- | --- |
| `bool AllowNone` | `false` | `true` lets the player turn off the last one |

## Slider

**Inherits**  [Selectable](#selectable)

Lets the player choose a number by dragging or with the left and right keys. The children `Fill` and `Handle` show the value.

| Property | Default | Meaning |
| --- | --- | --- |
| `float Minimum` | `0` | Lowest value |
| `float Maximum` | `1` | Highest value |
| `float Value` | `0.5` | Current value |
| `float Step` | `0` | Distance between allowed values. 0 allows all. A key moves one step, or 10% of the range if that is more. |
| `string Direction` | `Horizontal` | `Horizontal` from the left or `Vertical` from the bottom |

`event Action<float> OnValueChanged`

Reports the new value when the player changes it.

## ProgressBar

**Inherits**  [UIComponent](#uicomponent)

Shows a number with a child named `Fill`. It takes no input.

| Property | Default | Meaning |
| --- | --- | --- |
| `float Minimum` | `0` | Lowest value |
| `float Maximum` | `1` | Highest value |
| `float Value` | `0.5` | Current value |
| `float Step` | `0` | Has no effect on a progress bar |
| `string Direction` | `Horizontal` | `Horizontal` from the left or `Vertical` from the bottom |

## Scrollbar

**Inherits**  [Selectable](#selectable)

A [Slider](#slider) under another name. It does not move a [ScrollView](#scrollview) by itself. Set its Offset in OnValueChanged.

| Property | Default | Meaning |
| --- | --- | --- |
| `float Minimum` | `0` | Lowest value |
| `float Maximum` | `1` | Highest value |
| `float Value` | `0.5` | Current value |
| `float Step` | `0` | As for Slider |
| `string Direction` | `Horizontal` | `Horizontal` from the left or `Vertical` from the bottom |

`event Action<float> OnValueChanged`

Reports the new value when the player changes it.

## ScrollView

**Inherits**  [Selectable](#selectable)

Moves its children with the mouse wheel. Add a [RectMask](#rectmask) to hide what is outside, as the preset does.

| Property | Default | Meaning |
| --- | --- | --- |
| `float Offset` | `0` | Scrolled distance in reference pixels |
| `float Speed` | `38` | Distance for each wheel step |
| `string Direction` | `Vertical` | `Vertical` or `Horizontal` |

## InputField

**Inherits**  [Selectable](#selectable)

A line of text that the player can edit. A child named `Label` shows it.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Content` | none | The text |
| `string Placeholder` | `Enter text` | Shown while Content is empty |
| `int Limit` | `256` | Most characters that the player can type |
| `bool Password` | `false` | Shows asterisks and turns off copying and cutting |
| `string Validation` | `Text` | `Text`, or `Integer` for the digits 0 to 9. A minus sign is not accepted. |

`event Action<string> OnValueChanged`

Reports the text after each edit by the player.

## Dropdown

**Inherits**  [Selectable](#selectable)

A list that opens on click and shows up to 10 rows at once. A child named `Label` shows the choice.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Options` | three samples | The choices in one string, separated by vertical bars |
| `int Index` | `0` | Current choice, counted from 0 |

`event Action<int> OnValueChanged`

Reports the new index when the player changes it.

```csharp
var quality = Interface.Create("Dropdown").GetComponent<Dropdown>();
quality.Options = "Low|Medium|High";
quality.OnValueChanged += index => Debug.Log($"Quality {index}");
```

## Tooltip

**Inherits**  [UIComponent](#uicomponent)

Shows a text below the object after the pointer rests on it. You can add it to a control such as a Button.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Content` | `Tooltip` | The text |
| `float Delay` | `0.4` | Seconds before it appears |

## Draggable

**Inherits**  [Selectable](#selectable)

Lets the player move the object with the left button. The drag starts after 3 pixels. A layout group keeps its children in place, unless a child ignores it with [LayoutElement](#layoutelement).

## DropTarget

**Inherits**  [Selectable](#selectable)

Receives OnDrop when a [Draggable](#draggable) is released on it.

```csharp
var slot = Interface.Create("Panel").AddComponent<DropTarget>();
slot.OnEvent += e =>
{
    if (e.Name == "OnDrop")
        GameObject.FindById((string)e.Value).Parent = e.Source;
};
```

## LayoutGroup

**Inherits**  [UIComponent](#uicomponent)

Places the children in a row or column. It sets their position, so X and Y have no effect.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Direction` | `Vertical` | `Vertical` or `Horizontal` |
| `float Padding` | `8` | Space inside the edges |
| `float Spacing` | `8` | Space between children |
| `string Align` | `Center` | `Start`, `Center` or `End`, on both axes |
| `bool Expand` | `true` | Stretches the children across the group: their width in a column, their height in a row |

## GridLayoutGroup

**Inherits**  [UIComponent](#uicomponent)

Places the children in rows of equal cells.

| Property | Default | Meaning |
| --- | --- | --- |
| `int Columns` | `4` | Cells in each row |
| `float CellWidth` | `64` | Width of a cell |
| `float CellHeight` | `64` | Height of a cell |
| `float Spacing` | `4` | Space between cells |
| `float Padding` | `4` | Space inside the edges |

## LayoutElement

**Inherits**  [UIComponent](#uicomponent)

Changes how a [LayoutGroup](#layoutgroup) treats this child.

| Property | Default | Meaning |
| --- | --- | --- |
| `bool Ignore` | `false` | Leaves this object where it is. Works in a grid too. |
| `bool GrowWidth` | `false` | Takes the free width |
| `bool GrowHeight` | `false` | Takes the free height |
| `float MinWidth` | `0` | Smallest width while growing or expanded |
| `float MinHeight` | `0` | Smallest height while growing or expanded |
| `float MaxWidth` | `0` | Largest width while growing or expanded. 0 means no limit. |
| `float MaxHeight` | `0` | Largest height while growing or expanded. 0 means no limit. |

## ContentSizeFitter

**Inherits**  [UIComponent](#uicomponent)

Fits an object to the size of its own [Text](#text).

| Property | Default | Meaning |
| --- | --- | --- |
| `bool Horizontal` | `true` | Fits the width |
| `bool Vertical` | `true` | Fits the height |

## AspectRatioFitter

**Inherits**  [UIComponent](#uicomponent)

Keeps the proportions of an object.

| Property | Default | Meaning |
| --- | --- | --- |
| `float Ratio` | `1` | Width divided by height |
| `bool FitWidth` | `true` | Sets the height from the width. `false` sets the width from the height. |

## SafeArea

**Inherits**  [UIComponent](#uicomponent)

Moves the area for the children inward. Set the distances yourself. The engine does not read them from the display.

| Property | Default | Meaning |
| --- | --- | --- |
| `float Left` | `0` | Distance from the left edge |
| `float Top` | `0` | Distance from the top edge |
| `float Right` | `0` | Distance from the right edge |
| `float Bottom` | `0` | Distance from the bottom edge |

## Billboard

**Inherits**  [UIComponent](#uicomponent)

Turns a World Canvas toward the camera. Put it on the Canvas.

| Property | Default | Meaning |
| --- | --- | --- |
| `bool VerticalOnly` | `false` | `true` turns it only around the vertical axis |

## WorldAnchor

**Inherits**  [UIComponent](#uicomponent)

Makes a UI object follow an object of the scene, for example for a health bar. X and Y of the RectTransform are added in reference pixels. It is hidden while the target is behind the camera.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Target` | none | Object to follow. It needs a Transform. |
| `float Offset` | `0` | Metres above the target |

## UISurface

**Inherits**  [UIComponent](#uicomponent)

Sends the pointer from a mesh to a Texture Canvas. Put it on the object with the mesh, which needs texture coordinates.

| Property | Default | Meaning |
| --- | --- | --- |
| `string Canvas` | none | Object of the Canvas |

## DistanceScaler

**Inherits**  [UIComponent](#uicomponent)

Keeps a World Canvas the same size on the screen at any distance. Put it on the Canvas.

| Property | Default | Meaning |
| --- | --- | --- |
| `float Distance` | `10` | Distance to the camera in metres at which the Canvas has its normal size |

## ListView

**Inherits**  [UIComponent](#uicomponent)

Shows a long list with only as many objects as fit. It needs a [ScrollView](#scrollview) on the same object, which the preset includes. See [List binding](#list-binding).

| Property | Default | Meaning |
| --- | --- | --- |
| `string Prefab` | none | Prefab for each cell, with only UI components and a RectTransform at the root. Empty: a Text. |
| `int Count` | `0` | Number of entries, up to 10,000,000 |
| `float CellWidth` | `120` | Width of a cell |
| `float CellHeight` | `40` | Height of a cell |
| `int Columns` | `1` | Cells in each row, or in each column of a horizontal list. Up to 256. |
| `string Direction` | `Vertical` | `Vertical` or `Horizontal` |

`event Action<UIEvent> OnBind`

Runs when a cell must show another entry.

## See also

[Build a game interface](../Editor/Game-UI.md) · [GameObject](GameObject.md) · [C# behaviours](../Scripting/Behaviours.md)
