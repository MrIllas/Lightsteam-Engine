# Interface

**Namespace**  `Lightsteam.UI`

## Create

`static GameObject Create(string preset, GameObject parent = null)`

Creates a UI subtree and returns its root. If no ancestor Canvas exists for a control, the engine creates one at scene level. Use [Game UI](../Editor/Game-UI.md) for editor steps, units and asset formats.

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

## UIComponent

All UI components inherit Component. Use GetComponent<T>() to access one by type. Asset and node references use UUID strings. Get<T>(property) reads a field by its lower camel case name. Set<T>(property, value) checks the property name and value type before writing. Bounds returns x, y, width and height in the current Canvas layout, or null before layout. Focus() sets keyboard focus. CapturePointer() routes a held press to this control until ReleasePointer() or pointer up. Subscribe to OnEvent to receive a UIEvent.

## Spatial pointers

Call Canvas.SetPointerRay(Ray ray, float distance = 1000) to override the camera ray for a World or Texture Canvas. Origin and direction use world coordinates. The distance must be positive. The override uses the existing pointer buttons and persists until you call ResetPointerRay() or destroy the Canvas. For a Texture Canvas the nearest mesh hit must have a UISurface linked to that Canvas.

```csharp
var display = Interface.Create("World Canvas").GetComponent<Canvas>();
display.SetPointerRay(new Ray(new Vector3(0, 0, 4), new Vector3(0, 0, -1)), 8);
// Return to the camera pointer when the interaction ends.
display.ResetPointerRay();
```

## UIEvent

Name identifies the event, Source is the original GameObject and Value is a JSON node. Set Handled to stop delivery to parent controls. The control receives the event before its ancestors. Inspector bindings call a public parameterless void method. Use OnClick on Button or OnValueChanged on a value control for typed subscriptions.

Pointer events include OnPointerEnter, OnPointerExit, OnPointerDown, OnPointerUp, OnClick, OnDoubleClick, OnBeginDrag, OnDrag, OnEndDrag, OnDrop and OnScroll. Focus and editing events include OnSelect, OnDeselect, OnFocus, OnBlur, OnNavigate, OnSubmit, OnCancel, OnTextChanged and OnEndEdit.

## List binding

Subscribe in Start before scrolling. The OnBind payload contains item, the reusable node UUID, and index, the zero-based data index. Without a prefab each item is a Text node.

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

## Canvas

PassThrough allows gameplay to see mouse input on this Canvas. Root for one interface. Select Overlay, Camera, World or Texture and a Project, GPU or CPU backend.

`string Mode` | `string Backend` | `string Camera` | `string Target` | `string Style` | `int Layer` | `int Order` | `bool ReceiveInput` | `bool Modal` | `bool PixelPerfect` | `bool DepthTest` | `bool DoubleSided` | `float PixelsPerUnit` | `float Width` | `float Height`

## CanvasScaler

Converts reference pixels to Canvas pixels. Screen uses a logarithmic width and height blend.

`string Scaling` | `float ReferenceWidth` | `float ReferenceHeight` | `float Match` | `float Factor` | `float Dpi`

## RectTransform

Positions a node using anchors, pivot, size, scale and rotation. Classes contains space-separated stylesheet names.

`float X` | `float Y` | `float Width` | `float Height` | `float MinX` | `float MinY` | `float MaxX` | `float MaxY` | `float PivotX` | `float PivotY` | `float ScaleX` | `float ScaleY` | `float Rotation` | `string Id` | `string Classes` | `string Style` | `string Animation` | `bool Visible`

## CanvasGroup

Modal blocks earlier controls. Multiplies opacity for descendants and gates their input.

`float Opacity` | `bool Interactable` | `bool BlocksInput`

## RectMask

Clips descendants to a rectangle with an optional inset.

`float Padding`

## Mask

Multiplies descendant alpha by the selected texture. Invert reverses the coverage.

`string Texture` | `bool Invert`

## Image

Draws a tinted image, atlas sprite or live Render Texture. Fill ranges from zero to one.

`string Texture` | `string Atlas` | `string Sprite` | `string Material` | `string Color` | `string ImageType` | `bool Aspect` | `float U` | `float V` | `float Uw` | `float Vh` | `float Slice` | `float FillAmount` | `string Direction`

## Text

Draws a string with a font asset or the default font. MaxCharacters of -1 displays all characters.

`string Content` | `string Font` | `string Fallback` | `float FontSize` | `string Color` | `string Align` | `string Vertical` | `bool Wrap` | `bool AutoSize` | `float MinSize` | `bool RichText` | `string Overflow` | `int MaxCharacters` | `float Spacing` | `float WordSpacing` | `float LineSpacing` | `bool Sdf`

## Shape

Draws a rectangle with rounded corners or a circle in a square box.

`string ShapeType` | `string Color` | `float Radius` | `float Border` | `string BorderColor`

## Outline

Adds an outer edge to the graphic.

`string Color` | `float Size`

## Shadow

Offsets a tinted copy behind the graphic.

`string Color` | `float OffsetX` | `float OffsetY` | `float Blur`

## Gradient

Blends the graphic tint toward EndColor.

`string EndColor` | `string Direction`

## Button

Invokes OnClick when a press and release hit the same button or the focused button is submitted.

Subscribe to `Action OnClick`.

`bool Interactable` | `bool PassThrough` | `string Normal` | `string Hover` | `string Pressed` | `string Disabled` | `string Focused` | `string Selected` | `float Fade` | `string Navigation` | `string Up` | `string Down` | `string Left` | `string Right`

## Toggle

Changes Checked when activated and reports the new boolean value.

Subscribe to `Action<bool> OnValueChanged`.

`bool Checked` | `string Group` | `bool Interactable` | `bool PassThrough` | `string Normal` | `string Hover` | `string Pressed` | `string Disabled` | `string Focused` | `string Selected` | `float Fade` | `string Navigation` | `string Up` | `string Down` | `string Left` | `string Right`

## ToggleGroup

Controls whether radio buttons referencing this group may all be unchecked.

`bool AllowNone`

## Slider

Maps a pointer or arrow key adjustment onto a numeric range. A positive Step quantizes changes.

Subscribe to `Action<float> OnValueChanged`.

`float Minimum` | `float Maximum` | `float Value` | `float Step` | `string Direction` | `bool Interactable` | `bool PassThrough` | `string Normal` | `string Hover` | `string Pressed` | `string Disabled` | `string Focused` | `string Selected` | `float Fade` | `string Navigation` | `string Up` | `string Down` | `string Left` | `string Right`

## ProgressBar

Displays Value within the configured range. The Fill child shows the fraction.

`float Minimum` | `float Maximum` | `float Value` | `float Step` | `string Direction`

## Scrollbar

Provides a draggable range with a Handle child.

Subscribe to `Action<float> OnValueChanged`.

`float Minimum` | `float Maximum` | `float Value` | `float Step` | `string Direction` | `bool Interactable` | `bool PassThrough` | `string Normal` | `string Hover` | `string Pressed` | `string Disabled` | `string Focused` | `string Selected` | `float Fade` | `string Navigation` | `string Up` | `string Down` | `string Left` | `string Right`

## ScrollView

Offsets children by Offset in the selected direction. Speed is measured per wheel step.

`float Offset` | `float Speed` | `string Direction` | `bool Interactable` | `bool PassThrough` | `string Normal` | `string Hover` | `string Pressed` | `string Disabled` | `string Focused` | `string Selected` | `float Fade` | `string Navigation` | `string Up` | `string Down` | `string Left` | `string Right`

## InputField

Edits Content. Password hides characters and disables clipboard copy. Integer accepts decimal digits.

Subscribe to `Action<string> OnValueChanged`.

`string Content` | `string Placeholder` | `int Limit` | `bool Password` | `string Validation` | `bool Interactable` | `bool PassThrough` | `string Normal` | `string Hover` | `string Pressed` | `string Disabled` | `string Focused` | `string Selected` | `float Fade` | `string Navigation` | `string Up` | `string Down` | `string Left` | `string Right`

## Dropdown

Presents pipe-separated Options. Index is zero-based.

Subscribe to `Action<int> OnValueChanged`.

`string Options` | `int Index` | `bool Interactable` | `bool PassThrough` | `string Normal` | `string Hover` | `string Pressed` | `string Disabled` | `string Focused` | `string Selected` | `float Fade` | `string Navigation` | `string Up` | `string Down` | `string Left` | `string Right`

## Tooltip

Shows Content after the hover Delay in seconds.

`string Content` | `float Delay`

## Draggable

Moves a free RectTransform while the primary pointer is held.

`bool Interactable` | `bool PassThrough` | `string Normal` | `string Hover` | `string Pressed` | `string Disabled` | `string Focused` | `string Selected` | `float Fade` | `string Navigation` | `string Up` | `string Down` | `string Left` | `string Right`

## DropTarget

Receives OnDrop with the dragged node UUID.

`bool Interactable` | `bool PassThrough` | `string Normal` | `string Hover` | `string Pressed` | `string Disabled` | `string Focused` | `string Selected` | `float Fade` | `string Navigation` | `string Up` | `string Down` | `string Left` | `string Right`

## LayoutGroup

Uses Clay to position active children horizontally or vertically. Set child LayoutElement to ignore a layout.

`string Direction` | `float Padding` | `float Spacing` | `string Align` | `bool Expand`

## GridLayoutGroup

Arranges fixed-size cells in rows with Columns entries each.

`int Columns` | `float CellWidth` | `float CellHeight` | `float Spacing` | `float Padding`

## LayoutElement

Provides constraints, growth and an opt-out for automatic positioning.

`bool Ignore` | `bool GrowWidth` | `bool GrowHeight` | `float MinWidth` | `float MinHeight` | `float MaxWidth` | `float MaxHeight`

## ContentSizeFitter

Uses measured Text size on the chosen axes.

`bool Horizontal` | `bool Vertical`

## AspectRatioFitter

Maintains a width-to-height ratio. FitWidth drives height from width.

`float Ratio` | `bool FitWidth`

## SafeArea

Insets the child area from each edge.

`float Left` | `float Top` | `float Right` | `float Bottom`

## Billboard

Faces a world Canvas toward the viewer.

`bool VerticalOnly`

## WorldAnchor

Projects a Transform target onto a screen Canvas. Offset raises the world point.

`string Target` | `float Offset`

## UISurface

Routes mesh triangle UV hits to a Texture Canvas.

`string Canvas`

## DistanceScaler

Scales a world Canvas relative to camera distance.

`float Distance`

## ListView

Virtualizes vertical or horizontal rows. Columns determines the number of cells per row or column.

Subscribe to `Action<UIEvent> OnBind`.

`string Prefab` | `int Count` | `float CellWidth` | `float CellHeight` | `int Columns` | `string Direction`
