# Projects and scenes

A project is a folder with your assets, scenes and settings. The Project Manager opens first and lists your projects. For a guided start, see [Your first project](First-Project.md).

## System requirements

Lightsteam needs 64-bit Windows, a graphics driver with Vulkan 1.3 and a processor with SSE4.2.

## Projects

| Button | What it does |
| --- | --- |
| **Create** | Makes a new project. The folder must be new or empty. The default location is `Documents\Lightsteam\Projects`. |
| **Import** | Adds an existing `project.lightsteam` file to the list. |
| **Edit** | Opens the selected project. The manager closes. |
| **Rename** | Changes the project name. |
| **Duplicate** | Copies the project. Clear **Include Ember's Vault** to leave out your private [Ember](../Editor/Ember.md) files. |
| **Delete** | Removes the project from the list. The files stay unless you tick the box that moves the folder to the Recycle Bin. |
| **Remove Missing** | Clears entries whose project file no longer exists. |

Click **Name**, **Version** or **Modified** above the list to sort it. **Modified** is the last time you edited or opened the project. A second click reverses the order. The manager remembers your choice.

Create and Duplicate use the new default for future projects. Existing projects stay where you saved them. [Vault](../Editor/Vault.md) stores your shared local assets separately.

To work on two projects at once, start Lightsteam again.

## Scenes

A scene is a tree of [game objects](../Editor/Hierarchy.md). Components give an object a position, a mesh, a camera, physics or a script. Scenes are `.sc` files and can live in any folder inside `Assets`.

A new project opens `Assets/Scenes/Main.sc`, already saved with a Main Camera and a Directional Light. Select a camera and check **Main Camera** in the Inspector to switch views. See [Game](../Editor/Game.md#cameras) for split screen and texture outputs.

## Saving scenes

- **File > New Scene** starts an unsaved scene with a Main Camera and a Directional Light, like a new project.
- **File > Save Scene** updates the open file. **Save Scene As** starts in `Assets/Scenes`.
- To open a scene, double-click it in [Library](../Editor/Library.md) or choose **File > Open Scene**. If the current scene has changes, you can save them, discard them or cancel.

The editor reopens the last saved scene you worked on. If that file is missing, it opens the first enabled scene in Build Settings, then the first `.sc` file in alphabetical order. If there is none, it creates `Assets/Scenes/Main.sc`.

## Closing the editor

Close the editor with **Alt+F4**, the window close button or **File > Exit**. If open scenes, prefabs, assets or code have unsaved changes, one dialog lists them with checkboxes. Check the items to save. **Save** saves the checked items and closes, **Don't Save** discards all changes, and **Cancel** returns to the editor. Saving an untitled scene asks for a file name first.

## The menu and the toolbar

The menu at the top of the editor stays visible, also while you play. In fullscreen (**F11**), its right end has buttons to minimize, restore and exit.

Open a window from **Editors**, such as [Animation](../Editor/Animation.md) or the [Code Editor](../Editor/Code-Editor.md), or from **Panels**, such as the [Inspector](../Editor/Inspector.md) or the [Console](../Editor/Console.md). **View** has the Command Palette and the [layouts](#saving-panel-layouts).

The toolbar below it shows:

- **Play**, **Pause** and **Step Frame** in the middle. See [Playback controls](../Editor/Game.md#playback-controls). While you edit a [prefab](../Editor/Prefabs.md#edit-the-source), the controls of the prefab take their place.
- [Ember](../Editor/Ember-Chat.md) at the right end while it works. Click it to open the chat.

Below the toolbar, the first tab shows the **Scene**, or the **Game** while you play. Editors such as [Animation](../Editor/Animation.md) open in a tab beside it.

## The bottom bar

A thin bar runs along the bottom of the editor.

- **Library** on the left opens and closes the [Library](../Editor/Library.md), like the wheel that **Space** opens in the Scene and **F1** opens anywhere in the editor.
- **Console** beside it opens and closes the [Console](../Editor/Console.md).
- The right end shows background tasks, such as script compilation, game builds and Vault thumbnails, with their progress. A small clock means that nothing is running.

Click the tasks or the clock to open the full list, which also keeps finished and failed tasks. **Clear inactive** removes those. Click anywhere outside the list to close it.

## Docking panels

Panels such as the Inspector, the Hierarchy and Lighting float over the **Scene**. To dock one, drag it by its tab onto one of the highlighted squares:

- The squares at the edges of the window give the panel a full side.
- The squares around the center of the Scene place it next to the Scene, between the panels that are already docked.
- The squares over another docked panel split its place. The middle one adds a tab.

The Scene always stays in the middle and cannot be moved or covered by a docked panel. It resizes to fill the space that is left, and so do the [Game](../Editor/Game.md) and editors such as [Animation](../Editor/Animation.md). Drag the line between two panels to resize them. Drag a tab away to make its panel float again.

To add a panel without dragging, press **+** after the last tab of a tab bar. Search the list or pick a closed panel to open it there as a tab. To move an open panel, drag its tab. Inside an editor such as [Animation](../Editor/Animation.md), the list only has the panels of that editor.

A closed panel keeps its place for the next time you open it. A docked [Inspector](../Editor/Inspector.md) stays open when nothing is selected.

## Maximizing a panel

Double-click the tab of a panel to fill the workspace. Double-click it again to go back. A floating panel fills its monitor. **Ctrl+Space** hides or restores all the editor tools. The menu, the toolbar and the bottom bar stay visible.

Opening another panel, closing the maximized one or dragging its tab also restores the layout. If a panel is maximized when you press Play, [Game](../Editor/Game.md) takes its place until you press Stop. The editor always starts with the normal layout.

## Hiding a tab bar

To give a panel more room, open its **⋮** window menu and choose **Hide**. A small triangle in the top left corner takes the place of the tab bar:

- Double-click it to show the tab bar again.
- Drag it to move the panel.
- Right-click it for the window menu, which then starts with **Unhide** and ends with **Close**.

The editor remembers this for each panel. Panels that share tabs always show their tab bar, so **Hide** is not available there. If you dock another panel into one without a tab bar, the bar returns and stays. **Restore Default Layout** shows every tab bar again, except on the Inspector, which starts without one. The Library and Ember Chat always keep their title bar.

To maximize a panel without a tab bar, show the bar first.

## Saving panel layouts

Arrange the panels for a task and choose **View > Layouts > Save Layout...**. Enter a name,
such as `Level Design`, and choose **Save**. Use **Replace** to update an existing layout.
The editor remembers the normal arrangement and open panels for this project on this computer.

Choose a saved layout from **View > Layouts** or search its name with **F3**. Use
**Restore Default Layout** to show only the Hierarchy and the Inspector, docked on the left of
the Scene Editor. Unsaved documents stay open in Code Editor, and you keep any edits to the
current scene or prefab.
**Delete Layout** removes a saved layout without changing the current arrangement.

## Project files

| Path | Contents |
| --- | --- |
| `project.lightsteam` | Marks the folder as a project. |
| `Assets` | Everything you make. Each file has a `.meta` file beside it with its ID and import settings. |
| `Project` | Imported versions of your assets and compiled scripts. |
| `Packages` | Built-in primitives. Read-only. |
| `BuildSettings.json` | [Project Settings](../Editor/Project-Settings.md). |
| `AGENTS.md` | Your instructions for [Ember](../Editor/Ember.md). |
| `Resources` | Editor settings and window layout of this project. |
| `Ember's Vault` | Ember's conversation and files. Private. |
| `.lightsteam` | History, undo data and deleted files. Private. |

## Backup and version control

Back up `project.lightsteam`, `BuildSettings.json`, `Project/Materials` and the whole `Assets` folder. Keep every `.meta` file with its asset: references use the ID inside it, so a new file with the same name is a different asset. To move or rename assets, use the [Library](../Editor/Library.md).

If you use Git, the `.gitignore` of a new project leaves out the private folders.

## Related

[Scene tools](../Editor/Scene.md) · [Game view](../Editor/Game.md) · [Building games](../Building/Export.md)
