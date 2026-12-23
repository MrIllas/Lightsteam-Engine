# Projects and scenes

A Lightsteam project contains source assets, scenes, build settings and editor state. The Project Manager opens before the editor.

## Projects

Choose **Create**, enter a project name and check the full destination path. **Browse** selects the final folder. The folder must be new or empty. The editor opens a blank `Project/Scenes/Main.sc` with an active game camera.

Choose **Import** and select an existing `project.lightsteam` file to add a project to the list. Select a row and choose **Edit** to open it. The manager closes when the editor opens. Launch Lightsteam again to work on another project at the same time. Legacy folders without a project file stay untouched.

**Delete** removes the selected entry from the list. Moving the entire project folder to the Windows Recycle Bin requires checking the box in the confirmation dialog. **Remove Missing** clears entries whose project files are missing.

## Saving scenes

**File > New Scene** creates a fresh scene. **Open Scene** loads a saved hierarchy. **Save Scene As** creates a scene file under `Project/Scenes`, and **Save Scene** updates the open file. Save your materials and source documents separately. Before switching scenes, save edits you want to keep.

A scene describes a tree of [game objects](../Editor/Hierarchy.md). Components add a transform, renderable geometry, a camera or script behaviour. A scene can have several cameras. Choose the active view under **Configuration > Game**.

## Maximizing a panel

Double-click a panel's tab to fill the workspace. Double-click it again to restore the previous layout. **Shift+Space** does the same for the panel under the cursor, except while you type. A floating panel fills its monitor.

Opening another panel, closing the maximized one or dragging its tab also restores the layout. If a panel is maximized when you press Play, [Game](../Editor/Game.md) takes its place until Stop. The editor always starts with the normal layout.

## Project files

Keep `project.lightsteam`, `BuildSettings.json`, `Project/Scenes`, `Project/Materials` and the Assets tree with its metadata together. A reference records a stable ID. A new file with the same name can have a different ID. Use the [Library](../Editor/Library.md) for renames and moves.

## Related

[Scene tools](../Editor/Scene.md) · [Game view](../Editor/Game.md) · [Building games](../Building/Export.md)
