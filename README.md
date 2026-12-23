# Lightsteam Engine

This engine is being developed in C++ for the 3rd year class on *Engine development* at *UPC CITM* bachelor's degree in *Video game Design and development*.

Project's Github: https://github.com/MrIllas/Lightsteam-Engine

### Developed by

Robert Recordà i Illas [(MrIllas)](https://github.com/MrIllas)

## Building and running

Lightsteam Engine targets Windows x64. Install a graphics driver with Vulkan 1.3, dynamic rendering and presentation support. The build includes the required SDK headers and libraries. See [Vulkan rendering and validation](docs/Vulkan.md) for shader compatibility and GPU tests.

1. Install a .NET 10 or later SDK with .NET 10 targeting support and open `LightsteamEngine.sln` with Visual Studio 2026, the v145 C++ tools, ATL and the Windows SDK. The first build restores the Windows x64 runtime packs and Roslyn from NuGet.
2. Select the `Debug` or `Release` configuration and the `x64` platform.
3. Build the solution. LightsteamCore, the editor and LightsteamPlayer go to `%USERPROFILE%\Documents\_Lightsteam Engine\Debug\x64` or `%USERPROFILE%\Documents\_Lightsteam Engine\Release\x64`. Intermediate C++ files go under `_Lightsteam Engine\obj`.
4. Start `Lightsteam Engine.exe` from that output directory or launch the editor from Visual Studio to open the Project Manager.

To build from a Developer Command Prompt:

```
msbuild LightsteamEngine.sln /m /p:Configuration=Release /p:Platform=x64
```

The x64 build copies its runtime DLLs beside the executable. Dependency versions and build notes are listed in [the x64 dependency notes](Source/External/X64-DEPENDENCIES.md).

## Projects

Choose **Create**, enter a project name and check the full destination path. **Browse** selects the final folder. The folder must be new or empty. The editor opens a blank `Project/Scenes/Main.sc` with an active game camera.

Choose **Import** and select an existing `project.lightsteam` file to add a project to the list. Select a row and choose **Edit** to open it. The manager closes when the editor opens. Launch Lightsteam again to work on another project at the same time. Legacy folders without a project file stay untouched.

**Delete** removes the selected entry from the list. Moving the entire project folder to the Windows Recycle Bin requires checking the box in the confirmation dialog. **Remove Missing** clears entries whose project files are missing.

## Docs

Open **Help > Docs** for the offline [Lightsteam manual](Resources/Docs/index.md). F1 opens help for the focused window or the C# identifier at the caret. A running game with input focus keeps F1. Search for a topic or a member such as `Input.GetKeyDown`. Select text to copy it, add it to a draft or ask Ember in a new chat.

The editor and Ember share a read-only index of the Markdown under `Resources/Docs`. Matching excerpts can be sent with a chat request to your chosen provider. Ember can also request a focused lookup with `search_docs`. Click the source links below a reply to open the corresponding sections. To add an article, see [Adding articles](Resources/Docs/Editor/Docs.md#adding-articles).

## Ember

**Configuration → Ember → Skills** manages bundled and imported skills. Grilling and Karpathy Guidelines start in Manual mode. Type `$` for skills or `@` for skills, files, scene objects and Docs. Edit saved project guidance under **Project Settings → Ember → AGENTS.md**. See [Skills and references](Resources/Docs/Editor/Ember.md#skills-and-references) for activation, trust and read-only subagents.

Ember uses private selection and camera state. You can edit and use Play while Ember works. Pause or stop active conversations before changing scenes. **Automatically compile Ember script changes** under **Configuration → Ember → General** checks saved C# in an isolated worker and defaults to off. Live publication requires a separate action. See [Working alongside Ember](Resources/Docs/Editor/Ember.md#working-alongside-ember).

Open **View → Settings → Configuration → Ember → General** to set up an editor AI provider. Ember starts disabled. Opening the editor, enabling Ember and saving a profile do not contact a server.

1. Name the profile. Choose OpenAI, Anthropic, DeepSeek or OpenCode and enter an API key. For OpenCode, use a [Console API key](https://opencode.ai/docs/console/models/) and a paid chat model. Free chat models require the OpenCode client. For Ollama, LM Studio, llama.cpp or Unsloth Studio, start the server separately and check the suggested address. Enter only the scheme, host and port. Use HTTPS for private data on a network.
   - For **Unsloth Studio**, load a chat model and use `http://127.0.0.1:8888` or your Studio address without `/v1`. Enter a key from **Studio → Settings → API** unless you enabled keyless inference.
2. Enable Ember and press **Test connection** to request the model list and see latency. This checks access to the list without generating text. A listed model may still have separate generation requirements.
3. Search the returned models or enter a model ID manually. **Advanced** controls output limits, streaming, timeout and supported model options. Click **Save profile**. The first saved profile becomes active. Choose **Active profile** to switch.

Profiles and per-model token totals live in `ember.json` and `ember-usage.json` in the user's Lightsteam Engine preferences directory. Keys are saved separately in Windows Credential Manager. Changing provider or server clears the previous key on save. Disabling Ember cancels pending requests. The editor does not fall back to another provider.

Open **View → Development → Ember** to chat. **Enter** sends and **Shift+Enter** inserts a line break. Click the model beside Send to open the menu above the composer. When Ember is enabled, opening this menu refreshes the model lists for saved local servers and cloud accounts with keys. You can search by display name or API ID while it loads. Hover a model for its ID and any limits reported by the provider.

Selecting a model immediately updates the active profile in Configuration and shows the supported reasoning efforts. Ember keeps the profile's previous effort if supported and otherwise uses the provider default. Selecting an effort saves it immediately and closes the menu.

Every chat uses the selected model, and switching keeps the open conversation. A request already in progress finishes with the previous model. The next one uses your new selection. Your next message sends the chat's earlier text to the newly selected provider. Hover the statistics below a reply to see the model that made its last request. Work stops if you disable Ember or remove the active profile.

- Use **New chat**, search, pin, rename or delete from the conversation sidebar. Open it with the top-left button when the panel is narrow. Chats and drafts persist in the project. All chats are listed whichever profile or model is active.
- Select text to copy it, quote it in your draft or start a side chat with the selection. Quoting never sends automatically. Code blocks have a separate copy button.
- **Stop** interrupts a reply or stops the remaining steps of a task. **Retry** resubmits a failed message that has no editor steps. Scrolling up pauses automatic scrolling. Use the down arrow to return to the latest reply.
- A live timer runs during generation. Hover the statistics beside Copy for the timestamp, model, effort, response time, time to first visible text and provider-reported token counts. Speed is output tokens divided by total response time.
- Hover the usage indicator beside the composer for conversation totals. These include retries. The context percentage uses the last successful request's input and output tokens divided by the model's reported context window. Missing measurements are omitted.

### Multi-step tasks

Ask Ember to do something with several objectives, such as building a player controller, adding jumping, and checking the result in Play. A model with function calling can start a checklist automatically for editor work, research or design. Each chat has one active checklist. Ember manages the objectives and can split or reopen them. Click the header above the composer to collapse it. Hover an objective to read its evidence or blocker. Open the Ember window menu and choose **Conversation view**. **Compact** groups related actions and folds older activity. Expand a group and then an action to inspect its inputs, result and approval. **Detailed** lists each action separately. **Conversation** keeps messages, milestones and unresolved problems visible. The view also applies to saved chats. Current work and approval requests appear above the composer.

Ember can make several model requests on its own. Each request can incur provider charges. **Configuration → Ember → Requests per run** defaults to 100, including planning, follow-ups and verification. Set it to 0 for unlimited requests. The header shows completed objectives and requests used. At the limit, **Resume** starts a fresh allowance. Context is compacted locally as the conversation grows. The full transcript remains in the project.

- Send instructions while work is in progress. Ember reads them at the next safe point before applying more operations. Use a separate conversation for another large task.
- Switch chats or hide the window to work in the background. The conversation mascot runs during work, bounces while waiting for input or approval, and stands still when paused. Chats can generate replies concurrently. The toolbar mascot counts working and waiting conversations. Click to open a chat that needs attention. Approvals and pending user edits release the editor for independent work.
- **Stop** pauses the checklist. **Resume** continues with the saved progress. **Cancel task** archives the unfinished list and keeps completed changes. Reopening the project requires an explicit resume or new instruction. One-time permissions and pending operations are never replayed on load.
- Finished tasks leave a report and a collapsed checklist in chat, including requests, active time and reported token totals. A plus sign indicates incomplete usage data.

### Attachments and Ember's Vault

Use **+** above the composer, drop files from Explorer or the Library onto Ember, or paste an image with **Ctrl+V**. Attach several files, remove individual ones with **x**, or send a file without typing a prompt. The chips describe what Ember will send and estimate text tokens. Check the destination and file contents before sending.

- UTF-8 text and code are included directly. Ember extracts text from DOCX, PPTX and XLSX, lists ZIP and 7z contents, and renders FBX, DAE and OBJ geometry for vision models. Other models receive the triangle count. Unrecognized formats send metadata only.
- Images and PDFs require corresponding model support. Compatible local servers can accept audio and video. Override the selected model's inputs in **Configuration → Ember → General → Advanced** if discovery is incomplete. Embedded media previews depend on installed Windows codecs.
- The Vault has no storage quota. Ember limits individual raw uploads to 23 MiB and HTTP requests and responses to 32 MiB each. Encoded files, conversation history and provider limits affect how much fits. Later turns refer to earlier files by ID. The model can ask to read a file in that conversation again. Use **Reuse** to share a file with another chat.

Open **Vault** beside the conversation history button to search, filter, sort, preview, rename, export, reuse, delete, import or open the directory in Explorer. Select multiple files for bulk actions. The project root contains `Ember's Vault/Attachments` for copies of external files, `Generated` for delivered files and saved snippets, and `vault.json` for the index, drafts and chat history. Deliveries with matching names in a conversation form versions. **Restore as new** keeps the previous version.

Ask for a file such as “Write me a rotation script” with a tool-capable model, or use **Save** on an example code block. An explicit project edit such as “Make this cube rotate” uses editor commands and window permissions.

Use **Import to Library** for supported assets. Choose an unused filename under `Assets`. Ember checks the import and saves the Library ID before removing the Vault copy. The chat retains its preview and displays **In Library** and **Show in Library**. Library files attached directly use the same ID tracking through moves and renames. Unsupported assets stay in the Vault. The engine's asset pipeline cannot use Vault paths directly. Trusted scripts retain normal operating system file access.

Deleting a conversation keeps its files unless you choose **Delete conversation and its files**. That option preserves shared files and Library assets. Interrupted tasks require a manual retry. Check completed changes first. **Duplicate project** includes the Vault by default. Clear **Include Ember's Vault** before sharing a copy without private chats. New and duplicated projects ignore `/Ember's Vault/` in Git. Add that entry to existing projects before committing.

### Image generation

In **Configuration → Ember → Image Generation**, choose a saved OpenAI or compatible local server profile and an image model ID. Compatible servers must return base64 image data. For local ComfyUI, use the server's base address in a local profile, enable **ComfyUI checkpoint workflow** and enter a checkpoint filename. This workflow uses the standard checkpoint loader and sampler with up to one reference image.

Set size, quality, count and supported transparency options, then choose **Save image settings**. Use **+ → Generate images** for per-chat settings or ask for an image in a prompt. Attach images as editing references. Review the provider, prompt and references before approving each request. Charges may apply.

### Window screenshots

With Ember enabled, type **Take a screenshot of the Scene window** or **Take screenshots of Inspector and Hierarchy**. These direct requests run locally and save PNGs in Ember's Vault. **Take a clean screenshot of the Game viewport** captures the camera alone. Clean viewport capture is available for Scene and Game. Visible panels include their own controls. Shared dock bars are replaced with the panel's own title.

**Take a screenshot of the game scene** shows the Scene viewport while editing and the Game viewport during Play. Name a window explicitly to choose it in either mode. Requested screenshots appear inline. Click an image to zoom or copy it, or use the card to save or import it.

**Show me the screenshot** reuses the latest frame in this conversation. **Show me the last Scene screenshot** selects a specific window. Both run locally and check permissions again. Saved images keep their Vault links across sessions. During visual tasks, Ember keeps the latest internal frame per window in memory for that chat. Compact and Detailed show a clickable preview of the latest internal capture while it is available. Repeated frames share one preview. Click to enlarge, zoom or copy. Asking Ember to show an internal screenshot saves it in the Vault.

During a task, Ember can request full windows or cropped regions for a vision-capable model. Hidden panels use read-only offscreen summaries or camera output, leaving window focus and docking unchanged. Capture works during Play without pausing. Each task allows up to 12 captures. An unchanged frame is a successful capture and remaining steps continue. The task history records the panel, mode, native dimensions and time. Ember may reduce the size of the copy sent to the provider.

**Window permission also authorizes sending that panel's visible contents to the selected model.** Ember checks the whole batch and rechecks access before capture and upload. Reusing saved screenshots requires the original permissions. Desktop windows, other applications and unrelated overlays are excluded. Credential fields are masked, and Ember blocks known sensitive text in code, logs and chat. Avoid displaying secrets in permitted panels, especially inside rendered images where text filters cannot detect them.

### Window permissions

Open **View → Settings → Configuration → Ember → Permission** to change individual windows, toggle a whole category or reset the defaults. Permissions apply across projects and profiles for this Windows user. They govern what Ember can use, open or close, including while a window is hidden. You can still use every window yourself.

| Menu | Allowed by default | Off by default |
| --- | --- | --- |
| View → Scene & Game | Scene, Game, Hierarchy, Inspector | |
| View → Development | Library, Code Editor, Console | Ember |
| View → Settings | | Configuration, Project Settings |
| Help | | About |

The Ember permission controls conversation management and window visibility. You can still chat when it is off. Configuration access covers a limited set of editor settings. Ember cannot grant itself access or read stored provider keys.

Use a model that supports function calls for editor tasks. Ember checks recognizable requests locally before contacting the provider. For example, asking it to import a model and rotate it with a script while Code Editor is disabled costs no tokens. Other requests may need a model call to plan. Ember checks the declared windows and every operation in the returned batch before starting it. A blocked request lists missing access in chat and the Console. Choose **Allow once & retry**, **Always allow & retry** or **Dismiss**. Revoking access stops the remaining work and keeps completed changes.

### Action approvals

Choose **Ask**, **Automatic** or **Custom** beside the composer or in **Configuration → Ember → Approvals**. This preference applies across projects and profiles. Existing settings start in Ask. New installations start in Automatic.

- **Ask** keeps the individual prompts for operations such as saves, compilation and Play.
- **Automatic** allows routine saves of Ember’s own edits, isolated checks, background Play, shader work and cleanup of unmodified content created by that task. If ownership is uncertain, Ember asks before saving or removing content.
- **Custom** lets you restrict categories to **Ask once per task**, **Always ask** or **Never allow**. Some actions always need individual review, including external imports, deleting existing content, replacing a scene, overwriting your work and sending image requests.

**Allow once** applies to the displayed action. **Allow for task** covers that category through corrections, pauses and Resume. Build approvals cover the selected destination. The grant survives a model change. It expires when work ends, you change project, or you close the editor. **Reject** tells Ember to avoid the operation and replan any remaining work. Window permissions still apply.

Review code before approving **Compile and load scripts into the editor**. This compiles all current C# buffers and can run project code with your account permissions. Background checks use a separate process.

Requests include your prompt and eligible conversation history. For editor tasks Ember can also send requested project data, including source, diagnostics and Console results, to the selected provider. Use a provider you trust with this data. See [authoring services](docs/ScriptingArchitecture.md) for the integration and tests.

## Project history

Open **View > Development > History** for project activity, manual undo and pending deletions. **Ctrl+Z** and **Ctrl+Y** control manual operations. Each Ember chat has separate task buttons. See [History](Resources/Docs/Editor/History.md) for configuration, reference warnings, recovery and local storage.

Run `& ".\Lightsteam Engine.exe" --history-test` from the build directory to exercise both histories, keyboard input, conflicts, deletion and recovery in a disposable project.

## Library

Click a folder in the tree or double-click its tile to open it. Use the arrow to go up one level. Search filters the current folder. Double-click a model to show or hide its meshes.

Click a tile to select it. **Shift-click** adds the range from the last individually clicked tile. **Ctrl-click** toggles one tile. Click empty space to clear the selection. Drag the selection onto a folder in the tree or grid to move it. Drag a single asset to assign it to a compatible component.

Right-click a file or folder and choose **Rename** to change its name in place. Extensions stay unchanged. Stop Play and save affected scripts first. The Library keeps asset IDs and rejects conflicting names and moves into descendants. The Assets root stays fixed.

Right-click a folder or empty space in the Library and choose **New** to create a folder, behaviour, material or shader. A folder menu creates the item inside that folder. Empty space uses the folder currently on screen.

**Show in Explorer** selects a file or folder in its parent directory. On empty space it opens the current directory. **Copy Path** copies the corresponding absolute Windows path.

For a regression check, run `& ".\Lightsteam Engine.exe" --library-test` in PowerShell from the build directory. This uses a temporary project and simulated ImGui input. Append `--gpu` to check thumbnail rendering and cache cleanup with a hidden Vulkan window.

## Panels

Double-click a panel's tab or press **Shift+Space** over it to maximize the panel. Repeat to restore the layout. See [Projects and scenes](Resources/Docs/Getting-started/Overview.md#maximizing-a-panel).

Run `& ".\Lightsteam Engine.exe" --panel-test` from the build directory to check docking, floating panels, Play and layout persistence with simulated ImGui input.

## C# gameplay

Open **View > Development > Code Editor**. In the editor, choose **File > New behaviour...**, then **Scripts > Compile Scripts**. Select a camera or mesh and attach the new behaviour with **Add Component**. Press Play and click the Game view for keyboard input. Stop restores the authored scene. The editor includes its compiler and runtime. Game builds include their own runtime when scripts are present.

See [C# authoring, API and deployment](docs/Scripting.md) and [authoring services and tests](docs/ScriptingArchitecture.md). Gameplay code is trusted and executes in process.

## Exporting a game

Save a scene with an active game camera. Open **View > Settings > Project Settings** and set the product name under **Player**. Open the **Build Settings** category (Ctrl+Shift+B), add the scene and select **Build and Run** (Ctrl+B). The first checked scene starts the game. Exports default to the project's `Builds` folder.

See [Building a Windows game](docs/BuildingGames.md) for the package layout, command line, settings and tests.

## Features

Version 0.3 - CURRENT VERSION: 
 - New resource Material and Shader.
 - New "Component Material".
 - Dockable Code Editor with shared GLSL and C# tabs.
 - Combined Vertex and Fragment code in one code file compilation.
 - Inspector real-time uniform editing.
 - Use of shader binaries and project import.
 - Play/Pause/Tick functionality.
 - Vulkan rendering for the Scene and Game cameras, editor and debug geometry.
 - Tons of bug fix.
 - Performance and memory management improved.
	
Version 0.2:
 - Complete serialization.
 - Save/Load scenes.
 - Load images and meshes by dragging the file into the inspector.
 - Automatic generation of custom files from imported files.
 - Tons of bug fixing.
 - Frustum Culling for meshes.
 - Scene mouse picking.
 - Viewing of active resources from configuration window.
 - Double camera.
 - Change active camera from configuration window.
 - Move meshes with gizmo.

Version 0.1:
 - Load of FBX by drag & drop.
 - Load of image/textures by drag & drop.
 - Custom shader with simple light.
 - Translation, rotation and scaling of objects (without parent-to-child).
 - Scene free camera movement.
 - Transformation, Mesh Renderer and Texture components.
 - Enable/Disable of components

## Additional functionalities
 - Shader Program Binary
 - GLSL enhanced compilation. Vertex and fragment can be coded in the same file through the use of macros.
 - Multiple game cameras support(can be switched in configuration->Game).

## Special feature - Shader Pipeline

When importing a model to the project, the default shader will be automatically applied to its material(if there is one in the model's FBX).
Every ".shader" file created inside the editor starts with a basic template containing the most basic configuration. The template is the same default shader used by the engine every time a new FBX is imported to the project (in case it contains a material).

You can see the default shader inside the GLSL editor [HERE](https://raw.githubusercontent.com/MrIllas/Lightsteam-Engine/main/docs/default_shader_editor.png)

### Shader file creation
 1. Right-click a folder or empty space in the Library.
 2. Choose **New > Shader**.
 3. Type the desired name and click create.
 
 ![Menu assets](docs/menu_assets.png)
 ![Shader creation](docs/shader_creation.png)
 
 ### Shader editing
  1. Double-click a shader in the Library or right-click it and choose **Open**.
  2. Edit the shader.
  3. Ctrl+S or File->Save to save and compile the shader.
   * Check the console in case of compilation error.
 
 ![Menu assets](docs/menu_assets.png)
 ![Menu assets](docs/material_creation.png)
 
 ### Shader usage
  1. Select a Game Object.
    * Follow "Material file creation and usage" in case of not having a Material.
  2. Inside the "Material" component, unfold the combo and select the name of the desired shader.
  3. Edit the uniform values as desired.
    * For 'Sampler_2D', drag a texture from the assets window into the uniforms box.
    * For 'Vec3' and 'Vec4' colour, click the box to open a colour picker pop-up.
 
 ### Material file creation and usage
 1. Right-click a folder or empty space in the Library.
 2. Choose **New > Material**.
 3. Type the desired name and click create.
 4. Select a scene Game Object.
   * Scroll down the inspector window and select Add Component->Material.
 5. Drag the created material into the 'EMPTY' box.
 6. In the combo menu select the desired Shader.
 7. Click 'SAVE' to save the configuration of that material.

### Code Editor controls
 - Saving and compiling: File->Save or CTRL+S to save.
 - Themes:
 	- View->Dark palette.
	- View->Light palette.
	- View->Retro blue palette.
 - Undo: Edit->Undo or Ctrl+Z.
 - Redo: Edit->Redo or Ctrl+Y.
 - Copy: Edit->Copy or Ctrl+C.
 - Cut: Edit->Cut or Ctrl+X.
 - Delete: Edit->Delete or Del.
 - Paste: Edit->Paste or Ctrl+V.
 - Select all: Edit->Select all.

### Uniform list

GLSL(401) has a total of 105 different uniforms due to the current engine capabilities not all uniforms are currently supported, only the most essential ones can be used and updated from the inspector.
This is the list of supported uniforms:
 - bool
 - int/uint
 - float
 - float vec2 (vec2)
 - float vec3 (vec3)
 - float vec4 (vec4)
 - double
 - sampler2D
 - float mat4 (mat4)

### Special Uniforms
These are uniforms that are used natively by the engine and that every shader must have if certain functionalities need to be achieved.

**Projection**
```GLSL
uniform mat4 Projection;
```
Every shader must have it inside the Vertex macro. Allows the use of the projection matrix.

**Model**
uniform mat4 Model;
Every shader must have it inside the Vertex macro. Allows the use of the camera view matrix.

**View**
```GLSL
uniform mat4 View;
```
Every shader must have it inside the Vertex macro. Allows the use of the model matrix.

**Time**
```GLSL
uniform float LssTime;
```
Every shader must have it inside the Vertex macro. Allows the use of the engine internal time. Necessary for shader that update over time like a water wave.

**Colour special Keyword**
```GLSL
uniform vec3 thisIsAColor;
uniform vec4 thisIsAcolour;
```
When using a vec3/vec4 for colour picking, the keywords (Color,Colour,color or colour) inside a name updates the inspector view of the uniform variable to be a colour picker instead of a simple vector input.

### Binaries

Every time a shader is saved in compiled, the compiled binary is saved directly into the project. Every time that an already compiled shader is loaded by the resource system, it checks if the current binary version is the last (if it is not, it recompiles) and loads the binary directly from the project.

### Macro

Encapsulate the vertex and fragment code inside the following macros to compile the shader with only one file.
NOTE: The shader template used every time a new shader is created inside the editor already uses these macros. Currently, there is no way to compile shaders with separated files for vertex and fragment without accessing the engine's code, but the functions and methods to do so exists.

```
#ifdef VERTEX_PROGRAM
#endif
#ifdef FRAGMENT_PROGRAM
#endif
```
## Other Controls and features

### Game

 - New -> Use the play button to start the game simulation, pause it or just tick the simulation for per frame debugging.
 - Visualize active camera component.

### Scene

 - Click FBX with the mouse on the scene viewport.

### Scene Camera Controls

The camera controls only work when the mouse is positioned inside the scene window.

 - F -> Only if a node from the hierarchy is selected, teleports the camera on front of the selected game object.

While having the 'Right click" button of the mouse pressed:
 - W -> Displaces the camera frontwards.
 - A -> Displaces the camera to the left.
 - S -> Displaces the camera backwards.
 - D -> Displaces the camera to the right.
 - Q -> Displaces the camera up.
 - E -> Displaces the camera down.
 
 - Holding shift key multiples by two the speed of the camera displacement.
 
 - Alt left/Right -> Only if a node from the hierarchy is selected, orbits the camera around the selected object.


### Hierarchy

 - Mouse Right click -> Opens a pop-up menu that allows to create new nodes (Empty, Spatial and primitives).
 - Left click + drag -> Any node of the hierarchy can be moved to another node.


### Console

 - Clear button -> Clear the list of logs.
 - Log types -> Opens a menu that allows to filter the different log types.
 - Options -> Opens a menu with extra options for the console.
	- Collapse: Collapses all the logs that are exactly the same, adding a count number next to the log.
	- Time: Shows the time when the log has been registered. When collapsed, it shows the time of the last log.
	
	
### Inspector

Shows all the components of the selected node (Game object).
All components and inspector have an 'Active' checkbox that turn off and on the component.

**Note:** The scene node doesn't have any node, not even the transform node, since it doesn't need to be moved.

- Transform: Shows the position, rotation and scale and scale. It can be modified by pressing a field and dragging the mouse to the left or to the right.

- Mesh Renderer: The checkbox "Display normals" draws a line representing every vertex normal of the mesh. It also adds two new options to the component.
	- Checkbox "Face normals" draws the face normals instead of the vertex normals.
	- The Drag bar "Line Magnitude" modifies the length of the lines.
	- The mesh render component also shows the number of vertices, indices and face of the mesh.
	- FBX files can be dragged to the button in the inspector to switch the texture.

-  Textures:

    - The checkbox "Checkers textures" display a debug texture.
    - The texture component also displays the path from where the texture has been loaded, the size in pixels and the id of the texture.
	- Textures files can be dragged to the button image on the inspector to switch the texture.


### Drag and Drop functionality

 - When dragging an external file into the engine, the engine adds a copy of the file to the currently open content browser folder and performs a file check to import everything to the project.
 
 
### Content browser

 - The square with names are folder that can be opened with a left click.
 - The black square with no names insides are files. You can hold the file to read its complete name in case it's cut by the content browser columns.
 - FBX files can be clicked to open and see the meshes inside.
