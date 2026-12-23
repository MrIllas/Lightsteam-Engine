# Code Editor

**View > Development > Code Editor** opens scripts, shaders and project documents. F1 looks up the current C# identifier. For overloads use **Signature** on the call.

## Authoring

Open **View > Development > Code Editor** and choose **File > New behaviour...**. You can also right-click a folder or empty space in the Library and choose **New > Behaviour...**. Both open a project-relative filename dialog. Use a valid C# identifier for the initial class and a path such as `Assets/Actors/Runner.cs`. Intermediate folders are created. Double-click a script to open it. Right-click for Open, Rename or Delete. To move files, drag the selection onto a folder in the Library tree or grid. Save the affected scripts before renaming, moving or deleting them. Deleted files and metadata go to `.lightsteam/Trash`. Moving a file preserves its asset ID and class name. Renaming a C# symbol is a separate operation. Check attached classes and field overrides after renaming them.

The dockable Code Editor opens C# scripts and HLSL shaders in one tab bar. Each tab has independent undo history, line numbers, highlighting, automatic indentation, matching brackets and brace folding. Use Ctrl+S to save the focused tab or Ctrl+Shift+S to save all. Ctrl+Z and Ctrl+Y undo and redo. Use **Edit > Find / Replace** in the active file. The **Scripts** menu contains the C# commands below. **Scripts > Search project** lists matches in **Locations**. Drag the divider above **Problems**, **Locations** and **API** to resize the panel. Drag it to the bottom to hide the panel and back up to restore it. Closing a tab, closing Code Editor or exiting the engine prompts you to save or discard unsaved changes. External changes reload clean C# documents on the next scan. A conflict preserves the local buffer and blocks saving over the external edit. Copy any changes you want to keep before explicitly reloading.

- Place the caret after a dot and use **Suggest** or Ctrl+Space. Select an entry to replace the typed prefix. **Signature** or Ctrl+Shift+Space shows the symbol or method overloads.
- **Definition** or F12 navigates to source. External definitions show a signature. **References** or Shift+F12 lists source locations. Enter a new name in **Scripts > Rename** to update the project symbol in open and closed buffers. Review changed tabs and save all. **Format** uses Roslyn's formatter.
- **Compile Scripts** emits one assembly from a snapshot of all project files, including unsaved edits. Debounced background analysis and compilation report warnings and errors in **Problems** with inline underlines. Check **View > Development > Console**, with **Engine** messages on, for build status, revision and diagnostic count. Use **API** to search reflected members, enum values and constraints. **Scripts > Compile on save** persists per project.
- Click a diagnostic or an available gameplay frame to open its source. Correct the problem, save and compile again. A syntax or type error leaves the previous DLL intact. New Play and export require saved, current source. Play verifies or compiles before cloning the scene. The native exporter and explicit semantic commands can block briefly. Ctrl+B and Ctrl+Shift+B retain their game-build functions.

## Markdown and data files

Markdown documents support source, split and preview modes. Relative images resolve inside Assets. Plain text stays literal. For JSON, check validation feedback in the editor before using the data.

[Script execution](../Scripting/Behaviours.md) · [Shaders](../Assets/Shaders.md) · [Console](Console.md)
