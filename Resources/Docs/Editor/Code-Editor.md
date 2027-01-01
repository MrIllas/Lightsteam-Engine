# Code Editor

**Editors > Code Editor** edits C# scripts, shaders, Markdown, text and JSON. Every file has its own tab and undo history.

## Authoring

To create a script, choose **File > New behaviour...** or right-click a folder in the [Library](Library.md) and choose **New > Behaviour...**. Enter a path such as `Assets/Actors/Runner.cs`. The file name becomes the class name, so use a valid C# name. Missing folders are created.

To open a file, double-click it in the Library or use **File > Open**. Unsaved changes are never lost silently: closing a tab, the window or the engine asks first. Closing the engine lists unsaved code together with other open items, each with a checkbox.

If another program changes a file, the editor loads the new version. If you also have unsaved changes, it marks the tab **Disk changed** and does not save over the other version. Copy the text you want to keep, then reload.

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| Ctrl+S, Ctrl+Shift+S | Save, save all |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+F | Find and replace |
| Ctrl+Space | Suggest completions |
| Ctrl+Shift+Space | Show the signature of a method |
| F12 | Go to the definition |
| Shift+F12 | List the references |

## C# commands

The **Scripts** menu holds the C# commands.

- **Compile Scripts** compiles every script in the project, including unsaved changes. The engine uses the result for the Inspector and for the next Play.
- **Compile on save** does this each time you save. The choice is stored with the project.
- **Search project** lists matches in all scripts under **Locations**.
- **Rename** changes a class, method or field in every script. Review the changed tabs and save all. Objects that use a renamed class or field need a check in the [Inspector](Inspector.md#inspector-and-saved-data).
- **Format** tidies the layout of the code.

## Results

The panel at the bottom has three tabs. Drag its top edge to resize it, or drag it to the bottom to hide it.

- **Problems** lists errors and warnings. Click one to go to its line.
- **Locations** lists search results and references.
- **API** searches the engine's C# types and members.

When a compile fails, the last working version stays loaded. Play and export need saved scripts without errors. Stop Play to return to the Code Editor. Pausing keeps the game loaded and the editor tab hidden. **Changes apply on next Play**.

## Markdown and data files

Markdown has **Source**, **Split** and **Preview** views. Images with a relative path are loaded from Assets. JSON files show errors as you type and can be formatted or minified.

## View options

The **View** menu has a minimap, word wrap, visible whitespace and three color palettes: Dark, Light and Retro blue.

[C# behaviours](../Scripting/Behaviours.md) · [Shaders](../Assets/Shaders.md) · [Console](Console.md)
