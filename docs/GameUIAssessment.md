# Lightsteam UI implementation assessment

**26 December 2026** / Windows x64 / Branch `Lightsteam-Polyx` (including uncommitted UI changes)

**Functional alpha.** Keep Clay and the native Canvas architecture. All 11 phases have
working code. The most urgent risks are gameplay input leaking through menus and
players activating spatial controls through walls. Fix these before relying on the
UI for gameplay. Measure full interfaces before setting performance budgets.

[46 decisions](#2-assessment-against-all-46-questions) | [Priority fixes](#3-most-important-problems-to-fix) |
[Performance](#4-performance-assessment) | [Validation](#9-automated-validation) |
[Roadmap](#10-recommended-completion-roadmap)

## 1. Overall results

| Status | Questions |
|---|---:|
| Meets the agreed requirement | 16 |
| Partially implemented | 29 |
| Implementation authorization | 1 |
| **Total** | **46** |

**Met** means the implementation covers the agreed scope. **Partial** means a capability
is missing or its behavior has significant limitations. Q46 records authorization and
is excluded from feature ratings. Each row summarizes the agreed decision. The
review includes the Play mode persistence rule for stylesheets and the explicit
exclusion of touch and multitouch.

| Area | Assessment |
|---|---|
| Core architecture | Strong |
| Canvas and RectTransform | Good foundation |
| Visual Scene editing | Needs refinement |
| GPU rendering | Functional, optimization needed |
| CPU rendering | Functional, optimization needed |
| Spatial UI | Important correctness gaps |
| Text rendering | Broad functionality, incomplete advanced behavior |
| Controls and interaction | Needs refinement |
| Stylesheets and themes | Good foundation |
| Animation | Basic implementation |
| Prefabs | Needs integration testing and fixes |
| C# API | Broad coverage, insufficient type safety |
| Ember integration | Authoring works better than automated testing |
| Performance | Insufficient optimization and measurement |
| Documentation | Useful, incomplete |

---

## 2. Assessment against all 46 questions

### Round 1 — Architecture

| Q | Requirement | Status | Assessment |
|---|---|---|---|
| 1 | Entire UI system | Partial | Every phase has implementation work, but several advanced requirements remain unfinished. |
| 2 | Canvas Node and UI Node | Met | Both foundational presets exist, among 31 creation presets. |
| 3 | Independent RectTransform | Met | UI elements use RectTransform independently of 3D Transform. World Canvases use both where needed. |
| 4 | Four Canvas rendering modes | Partial | All four exist. Camera Space currently uses the selected camera's viewport but renders after the camera stack. |
| 5 | Camera-independent UI | Met | Overlay menus work without a camera, including standalone game builds. |
| 6 | Clay integration | Partial | Clay handles automatic linear layouts through an isolated adapter. Grid layout is custom, and Clay rendering commands are discarded. |
| 7 | Editor, C# and Ember creation | Partial | All three workflows exist, with differences in capabilities and validation. |
| 8 | Visual and text-based styling | Met | Inspector and Code Editor operate on the same stylesheet document. |
| 9 | Gizmos compatibility | Met | Existing Gizmos functionality is preserved. Regression tests passed. |
| 10 | Performance-first architecture | Partial | Layout caching, batching, text caching and virtualization exist. Geometry caching and comprehensive dirty tracking are missing. |

Keep Clay for automatic layout. The most pressing problems are in engine input, rendering and editor integration.

Relevant implementation — [ComponentUI.cpp](../Source/ComponentUI.cpp), [ModuleUI.cpp](../Source/ModuleUI.cpp), [ClayUtilities.cpp](../Source/Tools/ClayUtilities.cpp).

### Round 2 — Rendering and visual editing

| Q | Requirement | Status | Assessment |
|---|---|---|---|
| 11 | CPU and GPU rendering | Partial | Both work. GPU mode falls back to software rasterization for texture masks, which can be expensive. |
| 12 | Global and per-Canvas processing | Met | Project configuration, individual overrides and runtime switching are implemented. |
| 13 | Four scaling modes | Partial | All four options exist. Physical scaling estimates DPI from display scaling, and Custom uses the existing multiplier. |
| 14 | Unity-style coordinates | Met | Bottom-left anchors, positive upward Y and configurable pivots are implemented. |
| 15 | Parenting and hierarchy | Partial | Automatic Canvas creation and editor reparenting exist. Nested Canvases and standalone UI prefab hierarchies have limitations. |
| 16 | Scene visual editing | Partial | Rect Tool, handles, anchors, pivot, snapping, guides, isolation, pan, zoom and framing exist. Rotated selection, overlapping handles and editing reliability need work. |
| 17 | Game resolution preview | Met | All requested aspect ratios, fixed resolutions and custom dimensions are present. |
| 18 | Spatial UI | Partial | World geometry, depth testing, double-sided rendering, billboards and Render Textures exist. Spatial interaction has occlusion problems. |
| 19 | Canvas sorting | Partial | Integer layer, order and hierarchy sorting work. Named sorting layers and depth-aware interaction ordering are missing. |
| 20 | Editing during Play | Met | Component changes are isolated, with the original authored scene preserved on Stop. |

#### Camera Space ordering

Currently, Camera Space calculates a rectangle using the selected camera's viewport. The UI rendering pass happens after the entire camera stack has rendered.

The following scenarios depend on correct per-camera ordering.

- Split-screen games.
- Multiple cameras rendering into overlapping regions.
- Camera-specific menus.
- Camera stacking.
- Interfaces that should appear inside an individual camera feed.

Camera Space should participate in the corresponding camera's rendering pass.

See [ModuleRenderer3D.cpp](../Source/ModuleRenderer3D.cpp#L165) and [ModuleUI.cpp](../Source/ModuleUI.cpp#L347).

### Round 3 — Styling, input and scripting

| Q | Requirement | Status | Assessment |
|---|---|---|---|
| 21 | `.lssui` language | Met | CSS-inspired syntax, highlighting, autocomplete, validation and live previews exist. Diagnostics could be more precise. |
| 22 | Selectors and variables | Partial | Requested selector categories are implemented. Ancestor interaction states, variable resolution and import handling have limitations. |
| 23 | Style priority | Partial | The cascade and property overrides exist. Runtime and Inspector overrides share storage, and some properties bypass the cascade. |
| 24 | Live stylesheet editing | Met | Shared edits update the preview and survive Stop and retain their undo history. |
| 25 | Keep on Stop | Met | Components support opt-in retention. Stylesheets persist independently, including unsaved edits and undo history. |
| 26 | Animation system | Partial | Tracks, easing, delays, looping and two clocks exist. Playback controls, sequencing and transition behavior need improvement. |
| 27 | Input devices | Partial | Mouse, keyboard, gamepad buttons and custom rays exist. Analog navigation, repeat handling and explicit device switching are incomplete. Touch is correctly excluded. |
| 28 | Event system | Partial | The requested event names, bindings, subscriptions and propagation exist. Cancellation and pointer capture have incomplete semantics. |
| 29 | Gameplay input blocking | Partial | Left-click and keyboard consumption work in common cases. Modal blocking and configurable pass-through are inconsistent. |
| 30 | C# API | Partial | All 35 component classes have managed wrappers. Many settings use raw strings and UUIDs, with limited animation and event APIs. |
| 31 | Font rendering | Partial | SDL_ttf, FreeType, HarfBuzz, fallback fonts, Unicode and SDF support exist. Advanced bidirectional text and glyph caching remain incomplete. |
| 32 | CPU rendering with GPU assets | Met | Live Render Textures and GPU materials can be composited on CPU Canvases. Mixed backend tests passed. |

#### Stylesheet persistence during Play

The automated tests verified the following behavior.

- Editing a stylesheet during Play updates the preview.
- Pausing and stopping preserves the document.
- Unsaved changes remain marked as modified.
- Undo remains available.
- Saving explicitly writes the document.
- Ordinary UI component changes revert unless retained.

Preserve this behavior when changing the editor or scene lifecycle.

See [UIValidation.cpp](../Source/UIValidation.cpp#L350) and [WindowCodeEditor.cpp](../Source/WindowCodeEditor.cpp#L510).

### Round 4 — Components, assets and integration

| Q | Requirement | Status | Assessment |
|---|---|---|---|
| 33 | Image component | Partial | Simple, sliced, tiled, filled, radial, UV and material support exist. Sprite pivots and custom material compatibility need work. |
| 34 | Advanced Text component | Partial | Most requested features exist individually. Combining rich text, wrapping, auto-sizing, bidirectional text and ellipsis is unreliable. |
| 35 | Editable control templates | Met | Requested presets use composable components and editable children. Internal references should be more robust. |
| 36 | Virtualized ListView | Partial | Vertical, horizontal and grid virtualization exist. Pool management, complex prefab support and binding behavior need work. |
| 37 | Navigation and accessibility | Partial | Navigation modes, scaling and reduced motion exist. Focus visibility, scrolling to selection and controller behavior need improvement. |
| 38 | UI asset types | Partial | All requested extensions are registered. Several asset editors and import settings remain basic. |
| 39 | Stylesheet saving | Met | Persistent documents, explicit saving, conflict protection and last-valid preview are implemented. |
| 40 | UI prefabs | Partial | Existing prefab infrastructure and temporary preview support are integrated. Editing standalone UI prefabs has a hierarchy defect. |
| 41 | Default resources | Met | Default font, UI shader, white texture, control graphics, shapes and presets are available. |
| 42 | Ember authoring | Partial | UI creation, editing, stylesheet operations, inspection and prefab creation exist. Asset handling and layout inspection have limitations. |
| 43 | Ember automated testing | Partial | Simulated input and control assertions exist. Simulation fidelity, spatial interaction and visibility checks are incomplete. |
| 44 | Performance and automated testing | Partial | Substantial tests exist. Representative performance, memory, editor manipulation and advanced interaction coverage are missing. |
| 45 | Integrated documentation | Partial | A guide and API reference exist. They need complete behavioral documentation, examples and limitations. |
| 46 | Implementation authorization | Authorized | Confirmed and followed. The implementation remains on `Lightsteam-Polyx`. Existing third-party source files were preserved. |

---

## 3. Most important problems to fix

### Critical — Gameplay input can leak through the UI

The current implementation uses broad `consumeMouse` and `consumeKeys` flags.

The scripting runtime primarily suppresses the left mouse button, keyboard states and wheel input. That leaves important gaps.

For example, opening a modal inventory could still allow a right-click gameplay action. Conversely, navigating a menu can suppress unrelated gameplay keys.

Pass-through behavior also applies inconsistently across input categories.

**Recommended solution**

Track consumption separately for each input category.

- Individual mouse buttons.
- Individual keyboard keys.
- Mouse wheel.
- Gamepad buttons and axes.
- Pointer movement.
- Gameplay action mappings.

A modal interface should have an explicit option to block all gameplay input.

[ModuleUI.cpp](../Source/ModuleUI.cpp#L544) · [ScriptRuntime.cpp](../Source/ScriptRuntime.cpp#L899)

### Critical — World Space UI can be clicked through walls

World Space rendering supports depth testing, but its pointer interaction calculates a ray intersection against the Canvas plane without checking whether scene geometry blocks that intersection.

Consider a terminal behind a closed door.

| Behavior | Current implementation | Expected |
|---|---|---|
| Terminal hidden behind door | Yes, with depth testing | Yes |
| Terminal rejects clicks through door | Not guaranteed | Yes |
| Nearest overlapping spatial control wins | Not guaranteed | Yes |

This creates an interaction problem even when the graphics look correct.

I would introduce spatial raycasting with configurable occlusion, layer masks, maximum interaction distance and nearest-hit selection.

[ModuleUI.cpp](../Source/ModuleUI.cpp#L600)

### High — UI prefab editing can create an unwanted Canvas

The temporary prefab preview is implemented, but the generic creation function still automatically creates a real Canvas whenever it cannot find one in the ancestry.

That means adding a child to an isolated Button prefab can create an additional Canvas at the scene root instead of placing the child beneath the Button.

This conflicts with the agreed standalone UI prefab workflow.

[ComponentUI.cpp](../Source/ComponentUI.cpp#L235) · [UIEditor.cpp](../Source/UIEditor.cpp#L318)

### High — Event cancellation is incomplete

The C# API exposes `UIEvent.Handled`, but control behavior is generally executed before managed event callbacks are dispatched.

For example, a Toggle changes its value before a script receives the corresponding click event.

Setting `Handled` can stop propagation to ancestors. It cannot reliably prevent the control's default behavior.

Separate event dispatch from default control actions and provide the following capabilities.

- Event capture.
- Target handling.
- Event bubbling.
- `StopPropagation()`.
- `PreventDefault()`.
- Persistent pointer capture.
- Reliable focus ownership.

There is also a separate issue where calling `Focus()` through C# directly changes the stored focus identifier without following the normal focus-change event path.

[UI.cs](../Managed/Lightsteam/UI.cs#L16) · [ModuleUI.cpp](../Source/ModuleUI.cpp#L750)

### High — Ember can incorrectly report that UI is visible

The current visibility assertion largely examines hierarchy activity, RectTransform visibility and CanvasGroup opacity.

The following conditions can affect what the player sees.

- Whether the control is outside the viewport.
- Complete clipping by a Scroll View.
- Final stylesheet opacity.
- Occlusion by another interface.
- Spatial occlusion.
- Actual rendered pixels.

Consequently, an automated test could pass while a player cannot see the requested control.

Additionally, Ember's isolated simulation settings omit the project's UI scaling, theme and reduced-motion settings. The background worker also lacks the complete set of UI assets loaded by the editor.

Private simulated captures explicitly skip Texture Canvases during UI preview rendering.

**Ember testing needs to reproduce the actual game UI environment more faithfully.**

[EmberPlayChecks.cpp](../Source/EmberPlayChecks.cpp#L37) · [EmberBackground.cpp](../Source/EmberBackground.cpp#L249) · [EmberCapture.cpp](../Source/EmberCapture.cpp#L382)

---

## 4. Performance assessment

This is the area I would invest in most heavily after resolving the correctness issues.

### What is already implemented

- Clay layout caching.
- GPU draw batching.
- Cached text surfaces.
- Dynamic texture atlas packing.
- Texture resource leases.
- List virtualization.
- Clipping.
- CPU/GPU processing selection.
- Basic performance statistics.

### What is missing

| Optimization | Current behavior | Recommendation |
|---|---|---|
| Dirty tracking | Layout traverses the hierarchy repeatedly. | Recalculate affected subtrees. |
| Geometry caching | UI vertices are regenerated during rendering. | Retain geometry for unchanged elements. |
| Static Canvases | Rebuilt through the normal rendering path. | Reuse unchanged Canvas geometry. |
| Layout execution | Can run during input processing and again during rendering. | Share layout results until invalidated. |
| Property access | Frequent JSON copies and string lookups. | Use typed runtime data. |
| CPU rendering | Allocates software surfaces and uploads textures. | Reuse persistent buffers and update dirty regions. |
| GPU masking | Can rasterize each masked descendant into a full software surface. | Implement GPU-native masking. |
| Text caching | Caches rendered strings and runs. | Introduce a reusable glyph atlas. |
| Hit testing | Searches Canvas elements sequentially. | Use spatial indexing where beneficial. |
| Profiling | Reports CPU-side timings and partial memory usage. | Add GPU timestamps and complete memory accounting. |

#### Runtime property access

All 35 UI component types currently share much of their implementation through `ComponentUI`, with properties stored in JSON.

Layout repeatedly looks up properties by name, including the following values.

```cpp
p.value("width", 0.f)
p.value("height", 0.f)
p.value("rotation", 0.f)
```

It also copies property collections while calculating layouts.

For a performance-oriented game engine, I would introduce typed runtime structures for the frequently accessed properties while retaining JSON for serialization, Inspector integration and Ember communication.

[ComponentUI.h](../Source/ComponentUI.h) · [ModuleUI.cpp](../Source/ModuleUI.cpp#L91)

#### GPU masking cost

The current GPU path can allocate a complete CPU surface for each masked element.

At 1920 × 1080, a single RGBA8 surface contains approximately **7.9 MiB** of pixel data.

If 100 masked elements independently clear and upload such surfaces, that could involve approximately **791 MiB of surface data per frame**, before accounting for other rendering costs.

This is a theoretical worst-case calculation derived from the implementation. It has not been benchmarked.

[UIRenderer.cpp](../Source/UIRenderer.cpp#L798)

### Reassessment of previous benchmarks

The Release measurements below come from a small rendering fixture and a separate layout test. Frame times include work outside UI rendering. The submission measurements use CPU timers.

| Test | Release result |
|---|---:|
| GPU mode, median frame | 1.742 ms |
| CPU mode, median frame | 1.957 ms |
| GPU path, CPU-side submission | 0.164 ms |
| CPU drawing and submission | 0.823 ms |
| Clay layout, 10,000 cells | 2.034 ms |
| Cached layout, 10,000 cells | 0.103 ms |

However, the rendering benchmark uses a **320 × 240 interface containing a small number of graphics and labels**, measured over 12 warmed frames.

The 10,000-element test measures Clay layout cells independently of the complete engine UI hierarchy.

These results do not establish the performance of a real 10,000-element interface.

#### Proposed benchmark matrix

| Scenario | 100 elements | 1,000 elements | 10,000 elements |
|---|:---:|:---:|:---:|
| Static interface | Planned | Planned | Planned |
| Animated interface | Planned | Planned | Planned |
| Text-heavy interface | Planned | Planned | Planned |
| Dynamic layout | Planned | Planned | Planned |
| Scrollable inventory | Planned | Planned | Planned |
| Masked graphics | Planned | Planned | Planned |
| Multiple Canvases | Planned | Planned | Planned |
| World Space UI | Planned | Planned | Planned |

Run these at 1080p, 1440p and 4K, individually for CPU and GPU processing.

Measure median, P95 and P99 frame times, CPU time, actual GPU time, allocations, RAM, VRAM and draw calls.

---

## 5. Visual editing assessment

The current Scene editing implementation establishes a useful workflow.

| Feature | Status |
|---|---|
| 2D Scene mode | Met |
| Canvas boundaries | Met |
| Pan and zoom | Met |
| Frame selected element | Met |
| Rect resizing | Met |
| Anchor presets | Met |
| Canvas isolation | Met |
| Alignment guides | Met |
| Anchor manipulation | Partial |
| Pivot manipulation | Partial |
| Smart snapping | Partial |
| Rotated element selection | Partial |
| Undo and redo during manipulation | Insufficiently tested |
| Distance guides | Missing |
| Multi-element Rect manipulation | Missing |

The Rect Tool currently relies heavily on axis-aligned rectangles. Rotated graphics can therefore disagree with their visual editing bounds.

Another usability problem is that anchors and pivots can occupy the same screen position, making individual handles difficult to select.

#### Improvements I recommend

- Eight resize handles.
- Dedicated rotation handle.
- Visually distinct anchor and pivot handles.
- Anchor presets with graphical representations.
- Parent and sibling distance measurements.
- Multi-selection movement, scaling and alignment.
- Horizontal and vertical distribution tools.
- Accurate rotated selection outlines.
- A single undo operation per completed manipulation.

Some of these are enhancements beyond the original minimum requirements.

[UIEditor.cpp](../Source/UIEditor.cpp#L295)

---

## 6. Components requiring more development

### Text

The current Text component provides an impressive breadth of functionality, but advanced combinations need work.

| Capability | Assessment |
|---|---|
| TTF and OTF | Implemented |
| Font fallback | Implemented with limitations |
| Rich text | Implemented |
| Inline sprites | Implemented |
| Hyperlinks | Implemented |
| Typewriter effects | Implemented |
| SDF rendering | Implemented |
| Bidirectional text | Partial |
| Multiline RTL | Incomplete |
| Rich text automatic sizing | Partial |
| Rich text ellipsis | Partial |
| Glyph-level caching | Missing |
| Accurate rich text measurement | Incomplete |
| Shadow blur | Missing |

One concrete issue is that the public `Shadow.Blur` property exists in C# and native component data, but the renderer never uses it.

The bidirectional text implementation also explicitly bypasses text containing markup or newlines.

[UIRenderer.cpp](../Source/UIRenderer.cpp#L834)

### Image and sprites

The Sprite Editor stores region, pivot and slice information.

The renderer and editor still have several limitations.

- Sprite pivots are stored and visualized but are not consumed by Image rendering.
- Nine-slicing uses one shared border width.
- Independent left, right, top and bottom borders are missing.
- Custom material compatibility needs explicit validation.
- Atlas editing is primarily JSON-based.

I would also add graphical region creation and resizing directly over the texture preview.

### InputField

The current implementation supports UTF-8 editing, keyboard navigation, selection, clipboard operations, passwords and basic integer validation.

InputField still needs work in the following areas.

- Mouse-based caret placement.
- Mouse drag selection.
- Proper visual selection highlighting.
- IME composition.
- Multiline input.
- Automatic scrolling to the caret.
- Decimal and custom validation.
- Text editing undo and redo.

Selection is currently represented through inserted visual bracket characters, and the caret through a vertical bar.

That is sufficient for an initial functional implementation but needs refinement for shipped games.

### Buttons, sliders and other controls

Several controls locate their editable visual children through their names.

The supplied templates depend on names like these.

```text
Label
Fill
Handle
Checkmark
```

Renaming these children can silently break control behavior.

I would replace these implicit naming dependencies with serialized component or node references.

```text
Slider
    Fill      → Image reference
    Handle    → RectTransform reference
    Background → Image reference
```

This would also improve prefab editing, customization and Ember reliability.

### ListView

Virtualization works, including the tested recycling of rows in a 10,000-item list.

The main limitations affect templates, sizing and focus.

- Item templates reject non-UI components, including scripts.
- Switching templates can leave old inactive pools allocated.
- Variable-height and variable-width items are unsupported.
- Navigation does not automatically guarantee scrolling to a focused item.
- Ordinary ScrollView content lacks the same comprehensive bounds management.

[ModuleUI.cpp](../Source/ModuleUI.cpp#L1003)

---

## 7. Stylesheet and animation assessment

### `.lssui`

I would keep the language and extend its existing implementation.

The current system already supports the most important syntax we agreed on.

```css
Button.primary {
    background-color: #24405a;
    border-radius: 8px;
    transition: 0.12s;
}

Button.primary:hover {
    background-color: #306691;
}
```

Prioritize the following improvements.

- Accurate line and column diagnostics.
- Validation of selectors and interaction states.
- Recursive variable resolution and cycle detection.
- Relative stylesheet imports with unambiguous resolution.
- Automatic invalidation after external changes.
- Inherited interaction states.
- Complete computed-property inspection.
- Consistent runtime override priority.

This selector demonstrates an ancestor state issue.

```css
Button:hover > Text {
    color: #ffffff;
}
```

The selector loses the parent's hover state because the matcher clears interaction state when advancing to ancestor nodes.

[UIStyle.cpp](../Source/UIStyle.cpp#L211)

### Animations

The existing `.uianim` system supports numeric and color tracks, delays, easing, looping and scaled or unscaled time.

The current implementation has several playback limitations.

- No visual animation timeline.
- No explicit animation playback controller.
- No convenient Play, Pause, Resume, Stop or Reverse API.
- Limited transition blending.
- Incomplete transitions when a stylesheet property disappears between states.
- No animation completion callbacks.

A visual timeline and playback controller would be valuable extensions to the original agreement.

---

## 8. C# API assessment

The namespace and component architecture follow the intended design.

```csharp
using Lightsteam;
using Lightsteam.UI;

public class Menu : Behaviour
{
    public Button playButton;
    public Text title;

    public override void Start()
    {
        title.Content = "Lightsteam";
        playButton.OnClick += StartGame;
    }

    private void StartGame()
    {
        title.Content = "Loading...";
    }
}
```

However, much of the API currently relies on strings.

```csharp
canvas.Mode = "World";
canvas.Backend = "GPU";
```

The following proposed API illustrates how enums could replace strings. These types are not available yet.

```csharp
canvas.Mode = CanvasMode.WorldSpace;
canvas.Backend = UIBackend.GPU;
```

The same applies to asset references.

| Current approach | Recommended API |
|---|---|
| String rendering modes | Enums |
| String texture UUIDs | Texture references |
| String font UUIDs | Font references |
| String node UUIDs | GameObject or component references |
| String navigation modes | Navigation enums |
| Generic JSON event values | Typed event arguments |
| Individual property bridge calls | Batched property updates |

This would provide better compiler validation, autocomplete, refactoring support and more reliable script generation through Ember.

[Managed UI.cs](../Managed/Lightsteam/UI.cs)

---

## 9. Automated validation

These results come from the build and validation logs reviewed for this assessment. Each pass applies to the tested scenario only.

| Test | Result |
|---|---|
| Debug build | Passed |
| Release build | Passed |
| Game UI validation | Passed |
| CPU and GPU rendering | Passed |
| Camera viewport | Passed |
| World Space rendering and script rays | Passed |
| Mixed backend rendering | Passed |
| Render Texture composition | Passed |
| Simulated gamepad navigation | Passed |
| Drag and drop | Passed |
| Stylesheet persistence | Passed |
| Keep on Stop | Passed |
| ListView recycling | Passed |
| Standalone UI exports | Passed |
| Ember authoring | Passed |
| C# API | Passed |
| Inspector, History, Library and Gizmos | Passed |
| Vulkan validation | Passed |
| Legacy C# autocomplete popup | Failed in the changed and pre-change editors |

The legacy completion popup failed to offer `Translate` in both editors. The available evidence points to a pre-existing issue.

### Important missing tests

- Actual Scene Rect Tool mouse manipulation.
- Undo and redo of Rect Tool operations.
- Nested UI prefab editing, Apply, Revert and Unpack.
- Physical controller interaction.
- World Space occlusion.
- Curved mesh UISurface interaction.
- Full C# event propagation and cancellation.
- Complicated stylesheet inheritance.
- Animation interruption and state changes.
- Memory stability over repeated scene transitions.
- Large, fully rendered interfaces.
- UI asset reload and conflict recovery.
- Ember gameplay tests using real UI assets and themes.

The existing [UIValidation.cpp](../Source/UIValidation.cpp) should be expanded into several focused validation suites.

---

## 10. Recommended completion roadmap

These six proposed follow-up phases cover the gaps identified above. They include optional improvements beyond the original agreement.

| Phase | Priority | Work |
|---|---|---|
| **12 — Correctness** | Critical | Input blocking, event cancellation, pointer capture, spatial occlusion, prefab parenting, Canvas ordering |
| **13 — Architecture and performance** | Critical | Typed runtime data, dirty flags, geometry caching, GPU masking, persistent CPU buffers, glyph atlases |
| **14 — Visual editing** | High | Rect Tool improvements, accurate selection, anchor and pivot handling, alignment, multi-selection, undo validation |
| **15 — Components and assets** | High | Advanced text, InputField, sprites, nine-slicing, control references, scrolling, virtualization |
| **16 — Styling, scripting and Ember** | High | Stylesheet cascade, animation controls, typed C# API, Ember simulation fidelity and inspection |
| **17 — Production validation** | High | Comprehensive benchmarks, memory testing, exported games, regression coverage and documentation |

## Related documentation

- [Game UI editor guide](../Resources/Docs/Editor/Game-UI.md)
- [Lightsteam UI API reference](../Resources/Docs/API/Interface.md)
