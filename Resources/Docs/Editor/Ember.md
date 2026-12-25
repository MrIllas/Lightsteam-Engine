# Ember

Use the conversation header's **Undo** and **Redo** buttons to reverse or restore a task. See [History](History.md#ember-tasks) for task limits, conflicts and recovery.

Ember helps explain Lightsteam, draft code and perform editor operations. Searchable documentation is shared with [Docs](Docs.md). Open the chat with **View → Ember → Ember Chat**. Expand **Docs (N)** below a reply to inspect its references and open a page or section. Each reply starts with its references collapsed. A model can request more details through `search_docs`. Opening the manual costs no model requests.

Ember looks up relevant manual excerpts locally. With Code Editor access, it also supplies matching C# signatures from the loaded Lightsteam API. These references use your request, the goal chosen during tool discovery, or the current checklist objective. For example, choosing an orbit can bring in `Transform.RotateAround` and `Time.DeltaTime` before Ember writes a script. Ember can still request missing details through `code_api`.

The editor reuses the API index and recent manual matches across tasks in memory. Opening a project resets the cache. Script edits, a manual reload or a change to the loaded API invalidate the saved matches. Automatic references use part of the model's context window and require no separate model request. Routine scene edits skip this lookup.

## Tool discovery

For editor work, your selected model sees a short catalogue first. It can choose several groups together, such as **scene**, **code** and **play**. The next request gives the same model those commands. It can add more groups later. Plain questions can finish in one request. Direct screenshot requests still work offline.

Each discovery round uses one request from the normal limit and may incur provider charges. The next request includes the same input, including any attached files and screenshots. **Compact** and **Detailed** show the selected groups. They stay selected through retries and checklist resumes and reset for a new task.

Discovery grants no permissions. If a plan uses a command outside the selected groups, Ember rejects the entire batch before making changes and can ask the model to correct it. This includes commands inside procedures and delegated reads.

## Skills and references

Type `$grilling` to have Ember interview you about a design, or `$karpathy-guidelines` for focused coding guidance. Type **$** or use **+ → Add skill** to search skills. Type **@** to search skills, files, scene nodes and manual pages together. Use the arrow keys and **Tab** or **Enter** to choose a result. **Escape** closes the suggestions. Right-click a highlighted mention to remove it. File and node references follow their IDs across renames. Check the reference if an item was deleted.

Skills start in **Manual** mode. In [Configuration](Configuration.md) → **Ember → Skills**, switch individual skills to **Automatic** to let a tool-capable model choose from their descriptions. A selected skill supplies its instructions to each request in the task. Expand its entry in chat to see how it was selected. Pausing a checklist lets you remove a skill before resuming. Changes to a package apply to new work. Existing tasks keep their approved version. Disabling or removing an active skill pauses work.

For instructions that apply throughout the project, open [Project Settings](Project-Settings.md) → **Ember → AGENTS.md**. Project rules can mention manual skills and specify conditions for using them. Explicit requests and editor permissions take precedence.

### Project conventions and scene folders

Ember follows your explicit instructions, then trusted project AGENTS.md rules, then surrounding project patterns, then Lightsteam defaults. This behavior is built in. It applies to node names, folder paths, assets, materials and code. Use project instructions to specify rules that cannot be inferred from examples.

After selecting the **scene** group, Ember can request an overview of node names, folders and locks or inspect a specific branch with Hierarchy access. It uses editor folders to organize related additions and real parents for functional relationships. Existing nodes stay in place unless you ask for reorganization. Unlock protected content yourself before asking Ember to change it.

Ember uses `create_node` and addresses existing nodes with `node`. An "empty node" or "empty object" means an **Empty Node** (`kind: "empty"`) without a Transform. Ember prefers this for non-spatial groups and logic-only scripts. Children can belong to an Empty Node, but transform inheritance stops there.

For a position, pivot or inherited movement, Ember chooses a **Spatial Node** (`kind: "spatial"`), the equivalent of Unity's empty GameObject. If you ask for an empty node at a position, Ember explains the spatial choice. If you explicitly prohibit a Transform as well, it asks for clarification. These rules also apply to practice scoring and optimization suggestions.

For example, ask Ember to add a row of ten trees to **Environment / Trees**. The editor reuses the folder under the chosen parent or creates it when needed. A repeated creation in a procedure must specify a folder path or parent. An empty path deliberately keeps nodes ungrouped. New folders use the [Hierarchy](Hierarchy.md) color palette.

### Read-only subagents

Ember can delegate independent research assignments to your selected model. Each subagent receives the assignment, approved project and skill guidance, and the specific read-only references requested by the parent. Subagents have no conversation history or editing tools. Expand each entry to see its assignment, duration, token count and findings. The parent handles edits and permission requests. Stopping work cancels its pending subagents.

Each assignment uses one request from the parent's allowance and may incur provider charges. The default allows three parallel research assignments. Change this under **Configuration → Ember → Skills**. For a provider without tool calling, select **Text only** there. Manual mentions and project guidance still work. Automatic selection, delegation and editor actions require tool calling.

## Profiles and providers

Open **View → Settings → Configuration → Ember → General** to set up an editor AI provider. Ember starts disabled. Opening the editor, enabling Ember and saving a profile do not contact a server.

1. Name the profile. Choose OpenAI, Anthropic, DeepSeek or OpenCode and enter an API key. For OpenCode, use a [Console API key](https://opencode.ai/docs/console/models/) and a paid chat model. Free chat models require the OpenCode client. For Ollama, LM Studio, llama.cpp or Unsloth Studio, start the server separately and check the suggested address. Enter only the scheme, host and port. Use HTTPS for private data on a network.
   - For **Unsloth Studio**, load a chat model and use `http://127.0.0.1:8888` or your Studio address without `/v1`. Enter a key from **Studio → Settings → API** unless you enabled keyless inference.
   - For **OpenCode**, use the model ID from the list. **Test connection** checks the key's [Go allowance](https://opencode.ai/docs/console/go) and the selected model. Ember repeats the check before each chat request. If the key or model is outside Go, Ember uses workspace credits. If the check fails, Ember stops before sending the prompt.
   - When a covered model reaches a Go limit, the **Use balance** setting in OpenCode Console controls whether requests stop or use credits. Ember never retries a failed Go generation against the credit endpoint.
2. Enable Ember and press **Test connection** to request the model list and see latency. This checks access to the list without generating text. A listed model may still have separate generation requirements.
3. Search the returned models or enter a model ID manually. **Advanced** controls output limits, streaming, timeout and supported model options. Click **Save profile**. The first saved profile becomes active. Choose **Active profile** to switch.

**Timeout (seconds)** defaults to **0** for new profiles. With 0, Ember waits until the request finishes, you press **Stop**, or the connection fails. Enter 1 to 3600 to limit the total time for each request, including streaming. Existing profiles keep their saved value.

Profiles and downloaded [model prices](#cost) live in `ember.json` and `ember-prices.json` in the user's Lightsteam Engine preferences directory. Keys are saved separately in Windows Credential Manager. Changing provider or server clears the previous key on save. Disabling Ember cancels pending requests. The editor does not fall back to another provider.

## Chat and model selection

Open **View → Development → Ember** to chat. **Enter** sends and **Shift+Enter** inserts a line break. Click the model beside Send to open the menu above the composer. When Ember is enabled, opening this menu refreshes the model lists for saved local servers and cloud accounts with keys. You can search by display name or API ID while it loads. Hover a model for its ID and any limits reported by the provider. Cloud models show their input and output [price](#cost) in USD per million tokens.

Use the lightning button next to the model to change reasoning effort. On narrow panels, hover the icon to see the current selection. Changes in the composer apply immediately to the next request, including requests in a running task. Ember remembers each model's choice separately in its provider profile across restarts. You can also edit the choice under **Configuration → Ember → Advanced** and save the profile.

- **Automatic** is the initial setting. Ember estimates complexity from the prompt and task state, then requests the closest available level. It targets Low for quick questions, routine edits and simple research, Medium for scripting and debugging, High for architecture and multi-step tasks, and Max for especially difficult problems. A tie favors the lower level. The reply statistics show the last effort requested by the main assistant.
- **Provider default** leaves the effort setting out of the request.
- **Manual** levels depend on the model and API. Choosing a level also applies it to research subagents. **Off** disables reasoning where the API supports it.

**Unsupported** means no compatible effort controls are available. **Unknown** means Ember could not verify support. Open the model menu to refresh the list. If the API explicitly rejects a level, Ember shows a warning and retries once with the provider default when permissions and the request budget allow. The rejected level stays unavailable until a refresh confirms support.

Each project has one conversation. Switching models keeps the transcript and draft. A request already in progress finishes with the previous model. The next one uses your new selection. Your next message sends the chat's earlier text to the newly selected provider. Hover the statistics below a reply to see the model that made its last request. Work stops if you disable Ember or remove the active profile.

- Select text to copy it or quote it in your draft. Code blocks have a separate copy button. Review the draft before sending it.
- Use the archive icon in the header to archive the whole conversation. Hover over the icon to see **Archive conversation**. Finish or cancel the current task first. [Read about archives](#archives).
- **Stop** interrupts a reply or stops the remaining steps of a task. **Retry** resubmits a failed message that has no editor steps. Scrolling up pauses automatic scrolling. Use the down arrow to return to the latest reply.
- The activity row above the composer shows the current operation and its elapsed time. Hover it to see the full label and total time for the turn or checklist. The toolbar mascot also shows the current activity on hover.
- **Thinking** appears only when the provider signals reasoning. **Writing response** means visible text is arriving. **Preparing tool call** means the model is proposing an action. Ember checks the proposal and any required approvals before running it. With streaming disabled, expect **Waiting for response** until the response arrives.
- **No update for 15s** means Ember has seen no new progress for 15 seconds. The counter keeps running until progress resumes. This notice does not cancel the request or change its timeout.
- Hover the statistics beside Copy for the timestamp, model, effort, response time, time to first visible text and provider-reported token counts. Speed is output tokens divided by total response time.
- Hover the usage indicator beside the composer for conversation totals. These include retries. Click it to see [what fills the context](#context-usage) and [what the chat cost](#cost). Missing measurements are omitted.

### Context usage

The context panel shows how much of the model's window the last successful request and its reply used. It refreshes after every request, including those within a task. Subagents and image generation do not count. After you switch models, percentages use the new model's window.

- Categories cover messages, editor results and task state, tools, the system prompt, skills, project instructions, references and attachments. Empty categories are hidden. Expand a list to see its skills, tools, references or attachments.
- Category sizes are local estimates scaled to the provider's reported total. If the provider reports no usage, the total is an estimate marked with **~**.
- **Compaction reserve** is the part of the window kept free by the auto-compact threshold.
- **Auto-compact at** sets when Ember starts shortening older messages in requests. **Auto** uses 80% of the window, or less if the profile reserves more for output. A lower size sends fewer tokens but keeps less detail from earlier messages. The setting is saved per model in the profile. Ember estimates sizes cautiously, so it can compact somewhat earlier. Skills, tools and attachments are never shortened and can push a request past the threshold.

Some providers do not report a window size. The panel then shows token counts without percentages, and compaction assumes 8,192 tokens. Enter the size under **Configuration → Ember → General → Advanced → Context window (tokens)**. Use 0 to return to the reported size. Opening the model menu refreshes reported sizes.

### Cost

Ember estimates what each request to a cloud provider cost, in USD. The chat's total appears first in the usage indicator beside the composer. Click the indicator for the total, cache hit rate and cost per turn. Totals include retries, follow-ups and subagents.

- A plus sign means that part of the chat could not be priced, so the real cost is higher. This happens when a request is stopped or fails, the provider reports no token counts, the model has no known price, or Ember generated an image. Expand **Cost per turn** to find those turns.
- Each cost is fixed when its request finishes. Later price changes do not alter it.
- Estimates use list prices, including cheaper cached input and higher rates for long requests. They exclude taxes, discounts and credits, so your provider's bill may differ.
- Local servers show no price.

Prices come from the public [pi.dev](https://pi.dev) model catalog. Ember refreshes them at most once a day per provider, when you open the model menu, test a connection or send a request to a cloud provider. This asks pi.dev for a provider's price list and never sends keys, messages or your choice of model. The last download is kept for offline use. If a download fails, Ember keeps the previous prices and tries again after an hour.

### Account usage

Open **Configuration → Ember → Usage** to check the active profile. Ember reads supported account data on opening this page and refreshes it once a minute while the page is visible. This sends no prompt. **Manage** opens the provider's website in your browser.

- **OpenCode Go** shows the percentage used and time until reset for the five-hour, weekly and monthly limits. The date at the top is the monthly reset in local time. Billing renewals can follow a different schedule. **Test connection** in General also shows the Go values at the time of the test.
- **DeepSeek** shows the available balance in each currency and how much of it comes from grants.
- **OpenAI, Anthropic and Ollama** link to the provider's dashboard. Ember's connections to these providers do not supply subscription meters.

### Project usage

Open **Configuration → Ember → Usage** to see the tokens and estimated cost of every request in the open project. Retries, subagents and image generation count too.

- The chart shows tokens per day for the last **7 days**, the last **30 days** or the whole project (**Total**). Over long periods, a bar covers several days. Hover a bar for its dates and models. Days follow your computer's local time.
- The table lists every model the project has used, even if you removed its profile. The project total and the table always cover the whole project. Input includes cached tokens and output includes reasoning. The chart groups less used models as **Other**.
- A plus sign means the real number may be higher, because a provider did not report complete usage or part of the [cost](#cost) is unknown. This is common for stopped requests.

Totals are stored in `usage.json` in Ember's Vault. Archiving the conversation keeps these totals. Duplicating a project with its Vault copies them.

## Self-optimization

Ember can practise requests from your project and look for changes to its own instructions and settings that give better results with your model. The AI model itself never changes. Ember never practises on its own and never applies a change on its own.

Open **View → Ember → Ember Optimization**. The window starts closed. Closing it does not stop a running practice:

1. Choose the **Model to improve** and the **Model that suggests changes and scores results**. Any saved profile works for either one. Set the reasoning **Effort** of each model beside it. It starts with the effort of the profile and applies only to the practice, so the chat keeps its own. Models without known effort levels show it greyed out.
2. Choose one or more requests. Tick messages from your chats in this project, type your own, or tick the bundled Lightsteam tasks with automatic checks. The bundled tasks are off at first.
3. Set the **Tries per request**, the **Changes to try**, the token limit and, for paid providers, the cost limit. The window shows an estimate before you start.
4. Press **Start practice**. You can keep working. **Stop** ends the practice and keeps the results so far.
5. Review the results and choose **Apply** if you like the change. **Remove improvements** restores the original instructions and settings.

Changes apply to one provider and model, in every project. Ember can change its guides, extra rules, advice for known errors, final review, preselected tool groups, project overview and the size of tool results. Your permissions, approvals and Ember's safety rules stay locked.

### How practice works

- A hidden editor runs each request in a disposable copy of the project's saved files. Your open project is only read. The copy leaves out Ember's Vault and the results of earlier practice, and is deleted afterwards. Large projects need time and disk space for the copies.
- Actions inside the copy run without asking, with the window permissions you gave Ember. Actions you set to **Deny** stay denied. Importing outside files, exporting games and generating images are always refused.
- A chat message starts from the scene at the time of the message, when Ember saved it. Other files are today's versions. Requests that no longer fit the project are skipped. Messages with images or attached files cannot be repeated.
- Ember runs each request as often as you set in **Tries per request** with each harness. The default is 2. More tries even out lucky and unlucky runs.
- It holds back a third of the requests, at least one, and never shows them to the model that suggests changes. With a single request there is nothing to hold back, so no test can confirm that a change helps elsewhere. You can still apply it.
- A change wins when its average score is at least 5 points higher, or equal with 20% fewer tokens. **Apply** also requires that it is not worse on the held-back requests.

### Inspect and play the results

When the whole practice ends, Ember adds everything it made to `Assets/Ember Practice`. Only the [logs](#logs) appear earlier. No run can see the work of another one, and later practice leaves this folder out. Each practice gets a folder with its start time, then one folder per request and run:

```
Assets/Ember Practice/2026-12-24 21.30.05/Rising platform/Current run 1
Assets/Ember Practice/2026-12-24 21.30.05/Rising platform/Suggestion 2 run 1
```

A run folder holds the final scene and every asset that Ember created or changed, such as scripts, materials, shaders and prefabs. Open its scene from the Library to inspect and play it.

- The files are separate copies with their own IDs. Your own assets never change.
- Scripts of a run are in their own namespace, such as `Practice20261224213005.Request5.Current.Run1`, because several runs often create the same class. Scripts that do not compile are saved as `.cs.txt`, so they cannot stop your project from compiling.
- If Ember changed one of your scripts, the folder also holds copies of your other scripts. Scripts that refer to each other keep working together.
- Runs that changed nothing, failed or were stopped before they finished have no folder. After **Stop**, or when you close the editor, the finished runs are still saved.
- Delete `Ember Practice` or any folder in it when you no longer need it. Games you export include its scripts.

### Logs

Every run has a log in the same place, such as `Assets/Ember Practice/2026-12-24 21.30.05/Rising platform/Current run 1 log.md`. Open a request in the results and choose **Log** under a run to read it in the Code Editor's **Preview**.

- Ember saves the log as soon as the run ends, also when the run failed or changed nothing. It adds the AI evaluator's score a moment later. If a failed run is repeated, the new log replaces the old one.
- It holds the request, time, tokens, scores with their reasons, problems, changes, every action with its result, and the answer. Long texts are shortened. Texts that may contain a password or key are withheld.
- Other runs never see the logs.

### Scores

Scores go from 0 to 100. Each run can have two, and both show their reason:

- **Automatic checks**: the engine measures the result. The score is the share of checks that passed. Only the bundled tasks have automatic checks.
- **AI evaluator**: the model you chose for scoring judges every run and must explain its score. It does not know which harness produced the result and does not see the automatic score. A run with a recorded problem, such as failed compilation, a failed Play check or an unfinished task, gets 40 at most.

The ranking uses the average of both, or the AI's score when there are no automatic checks. When the AI gives no valid score and reason after three attempts, the run does not count until you enter a score. **Problems during the run** lists what the engine recorded as failed or unfinished at the end.

Open a request in the results to see its runs. Change the score if you disagree. The log keeps the original scores. Your score always replaces both and the ranking updates immediately. If another change becomes the best one, use **Test on held-back requests** before applying it.

Fewer than 12 requests, or fewer than 3 of your own, show **Low confidence**. The bundled tasks alone say little about your project.

### Cost and privacy

- Practice can use millions of tokens. It counts in [project usage](#project-usage). Ember keeps enough of the limit for the final test and stops when the rest is used. Two runs at once can go slightly over the limit.
- The cost limit needs known prices. Without them only the token limit applies.
- Chat messages, results and project files go to the chosen providers. Ember warns you when a chosen chat used a different one.
- Closing the editor ends the practice. It cannot be resumed.
- If the project has `AGENTS.md`, review it under Project Settings before you start.

Applied changes are stored in `ember-harness.json` in Ember's preferences. Starting scenes are stored in the `Scenes` folder of Ember's Vault.

## Shaders, materials and lights

Ask Ember to inspect a shader before editing its material. For example, "Make a blue glass material for the selected mesh, set its alpha to 0.4, turn off depth writes and add a warm spot light."

- `shaders` lists available shaders. Pass `shader` to read property names, types, defaults, ranges and compiler diagnostics. For custom HLSL, use `search_docs` for [Shaders](../Assets/Shaders.md) and `create_shader` for a new file under Assets.
- `create_material` creates a writable asset. Use `bind_asset` with component `material` to assign it. Use `material` with a node or asset path to inspect or edit shared values. A property map such as `{"color":[0.1,0.3,1,0.4],"albedo":"white"}` works with Lightsteam/Lit. Set `blend` to `Alpha` and `depthWrite` to false for glass. Use `reset` for named properties or `resetState` for render state.
- Create a node of kind `light` or add the light component. Use `light` for type, color, intensity, range and spot angles. Use `scene_lighting` for ambient RGB.

Package materials are read-only. Changes to a shared asset affect every renderer using it. For changes limited to one node during Play, ask for a script using [MeshRenderer.Material](../API/MeshRenderer.md#material).

## Repeated scene edits

Ask for a layout in one message, such as “Place 100 boxes in a 10 by 10 grid centered at the origin, with a one meter gap between boxes.” Ember can send a single `procedure` in an editor plan. The editor runs it locally and returns counts and the range of final local positions. The number of distinct positions helps catch overlapping copies. It does not measure mesh extents.

A procedure can create nodes, place models, duplicate, rename, reparent, transform, activate, add components, bind existing meshes and materials, or configure cameras, lights and ambient lighting. It uses the same window permissions as those actions. Deletions, file writes, shader changes, scripts and Play stay in the regular action and approval flow.

- Use the conversation's **Undo** and **Redo** controls for the task. If a command fails during a procedure, Ember restores the scene to the start of that procedure.
- A procedure supports up to 4,096 commands and 4,096 new nodes, including children. The editor checks a two-second execution budget between commands. Split very large layouts into smaller groups.
- Hover reply statistics for the request count, token usage, local editor time and number of successful procedure actions. Local time measures work inside editor action execution and history capture. It excludes time waiting on the provider or user.
- Follow-ups keep the latest matching inspection and summarize older routine confirmations. The Vault retains the original plan and results.

### MathGeoLib in procedures

Ember uses MathGeoLib as its only math library for `procedure` expressions. The editor evaluates the expressions locally. Write each function as one key with an array of operands. Names are case insensitive. Use `{"Pi":[]}`, `{"Tau":[]}` for a full turn or `{"E":[]}`. Trigonometry and Euler functions use radians. The editor's `transform.rotation` expects degrees.

For example, the following loop moves 100 existing cubes named `Cube_0` through `Cube_99` into a ring of radius 32. Repeat at different heights for a hollow cylinder. Each position is local to the cube's parent.

```json
{
  "steps": [
    {"for":"i","count":100,"steps":[
      {"let":"angle","value":{"*":[{"Tau":[]},{"/":["$i",100]}]}},
      {"let":"point","value":[{"*":[32,{"Cos":["$angle"]}]},0,{"*":[32,{"Sin":["$angle"]}]}]},
      {"action":"transform","args":{"node":{"concat":["Cube_","$i"]},"position":"$point"}}
    ]}
  ]
}
```

- Scalar expressions support `+`, `-`, `*`, `/`, `%`, comparisons, `Sin`, `Cos`, `Tan`, `Asin`, `Acos`, `Atan`, `Atan2(y,x)`, `Sinh`, `Cosh`, `Tanh`, `Sqrt`, `Pow`, `Exp`, `Log(base,x)`, `Ln`, `Log2`, `Log10`, `Abs`, `Sign`, `SignOrZero`, `Floor`, `Ceil`, `Round`, `Frac`, `Min`, `Max`, `Mod` and `ModPos`.
- Interpolation and limits include `Lerp(a,b,t)`, `InvLerp(a,b,x)`, `Step(edge,x)`, `SmoothStep(low,high,x)`, `Clamp(x,low,high)` and `Clamp01(x)`. Use `t` between 0 and 1 for vectors and quaternions.
- `SinCos(angle)` returns `[sin,cos]`. `At(array,index)` reads a component starting at index zero. `DegToRad` and `RadToDeg` accept a scalar or a three-component vector.
- Vectors use `[x,y,z]`. Add, subtract and multiply component by component, multiply or divide by a scalar, or use `Length`, `LengthSq`, `Normalize`, `Dot`, `Cross`, `Distance`, `DistanceSq`, `AngleBetween`, `ProjectTo`, `Reflect` and `Lerp`.
- Quaternions use `[x,y,z,w]`. Create them with `FromEulerXYZ(vector)`, `RotateAxisAngle(axis,angle)` or `RotateFromTo(a,b)`. Use `Rotate(q,v)`, `QuatMul(a,b)`, `QuatInverse(q)`, `Slerp(a,b,t)` and `ToEulerXYZ(q)`.
- `FromTRS(position,quaternion,scale)` returns a 3 by 4 transform as 12 numbers in row-major order. Use `MatMul(a,b)`, `Inverse(m)`, `TransformPos(m,v)` and `TransformDir(m,v)`. Only positions include translation.

Unknown functions, invalid dimensions, division by zero and nonfinite math results reject the procedure before any edits run.

## Multi-step tasks

Ask Ember to do something with several objectives, such as building a player controller, adding jumping, and checking the result in Play. A model with function calling can start a checklist automatically for editor work, research or design. Ember manages one active checklist. Ember manages the objectives and can split or reopen them. Click the header above the composer to collapse it. Hover an objective to read its evidence or blocker.

Open the Ember Chat window menu and choose **Conversation view**. **Compact** groups related actions between Ember’s messages in the order they happened. Expand a group and then an action to inspect its inputs, result and approval. **Detailed** lists each action separately between messages. **Conversation** keeps messages, milestones and unresolved problems visible. Current work and approval requests appear above the composer.

Ember can make several model requests on its own. Each request can incur provider charges. **Configuration → Ember → Requests per run** defaults to 100, including planning, follow-ups and verification. Set it to 0 for unlimited requests. The header shows completed objectives and requests used. At the limit, **Resume** starts a fresh allowance. Context is compacted locally as the conversation grows, including in **Text only** mode. See [Context usage](#context-usage). The full transcript remains in the project.

Ember rejects an invalid plan before running any of its steps. If **Automatic corrections** runs out of attempts, Ember automatically requests one fresh plan from the last confirmed progress. This uses the current request allowance. If the replacement is also invalid, Ember stops and leaves any active checklist paused. Set **Automatic corrections** to 0 to disable both corrections and automatic resumption. Permission and approval requirements still apply.

- Send instructions while work is in progress. Ember reads them at the next safe point before applying more operations.
- Hide Ember Chat to continue working in the background. The toolbar mascot shows progress. Click it to open the chat. Completion appears quietly while the panel is closed or unfocused.
- **Stop** pauses the checklist. **Resume** continues with the saved progress. **Cancel task** archives the unfinished list and keeps completed changes. Reopening the project requires an explicit resume or new instruction. One-time permissions and pending operations are never replayed on load.
- Finished tasks leave a report and a collapsed checklist in chat, including requests, active time and reported token totals. A plus sign indicates incomplete usage data.

## Attachments and Ember's Vault

Use **+** inside the composer, drop files from Explorer or the Library onto Ember, or paste an image with **Ctrl+V**. Attach several files, remove individual ones with **x**, or send a file without typing a prompt. The chips describe what Ember will send and estimate text tokens. Check the destination and file contents before sending.

- UTF-8 text and code are included directly. Ember extracts text from DOCX, PPTX and XLSX, lists ZIP and 7z contents, and renders FBX, DAE and OBJ geometry for vision models. Other models receive the triangle count. Unrecognized formats send metadata only.
- Images and PDFs require corresponding model support. Otherwise Ember sends only the file details and tells the model it cannot read the contents. Compatible local servers can accept audio and video. Override the selected model's inputs in **Configuration → Ember → General → Advanced** if discovery is incomplete. Embedded media previews depend on installed Windows codecs.
- The Vault has no storage quota. Ember limits individual raw uploads to 23 MiB and HTTP requests and responses to 32 MiB each. Encoded files, conversation history and provider limits affect how much fits. Later turns refer to earlier files by ID. The model can ask to read a file in that conversation again. Use **Reuse** to attach a saved file again.

Open **Vault** in the header to search, filter, sort, preview, rename, export, reuse, delete, import or open the directory in Explorer. Select multiple files for bulk actions. The project root contains `Ember's Vault/Attachments` for copies of external files, `Generated` for delivered files and saved snippets, and `session.json` for the file index and live conversation. Deliveries with matching names in a conversation form versions. **Restore as new** keeps the previous version.

Ask for a file such as “Write me a rotation script” with a tool-capable model, or use **Save** on an example code block. An explicit project edit such as “Make this cube rotate” uses editor commands and window permissions.

Use **Import to Library** for supported assets. Choose an unused filename under `Assets`. Ember checks the import and saves the Library ID before removing the Vault copy. The chat retains its preview and displays **In Library** and **Show in Library**. Library files attached directly use the same ID tracking through moves and renames. Unsupported assets stay in the Vault. The engine's asset pipeline cannot use Vault paths directly. Trusted scripts retain normal operating system file access.

## Archives

Confirm **Archive conversation** to save everything up to that point, including messages, actions, results, checklists, the draft and references to files and saved screenshots. Ember writes a timestamped JSON file to **Ember's Vault/Archives** and verifies it before clearing the live conversation. If saving fails, the current conversation stays available. Archiving leaves files, project usage and task Undo history in place.

Go to **Vault → Archives** to search and read earlier work or choose **Export Markdown**. Archives are read-only and cannot be resumed. Ember can search and read eligible entries when it needs them, with the appropriate window permissions. Archives are excluded from normal conversation context. Deleting a referenced file separately can leave a missing link in an archive.

**Duplicate project** includes the Vault by default. Clear **Include Ember's Vault** before sharing a copy without private history. New and duplicated projects ignore the Vault in Git.

## Image generation

In **Configuration → Ember → Image Generation**, choose a saved OpenAI or compatible local server profile and an image model ID. Compatible servers must return base64 image data. For local ComfyUI, use the server's base address in a local profile, enable **ComfyUI checkpoint workflow** and enter a checkpoint filename. This workflow uses the standard checkpoint loader and sampler with up to one reference image.

Set size, quality, count and supported transparency options, then choose **Save image settings**. Use **+ → Generate images** for conversation settings or ask for an image in a prompt. Attach images as editing references. To review requests before sending, set **Send an image generation request** to **Always ask**. Charges may apply.

## Action approvals

Open **Configuration → Ember → Approvals**. **Global** starts at **Automatic** for all 26 actions. Changes apply immediately across projects, including pending requests, and persist when you restart the engine.

- **Automatic** runs the action without prompting. This includes deleting assets, replacing unsaved work, loading project code and sending potentially paid image requests.
- **Ask once per task** offers **Allow once** and **Allow for task**.
- **Always ask** prompts each time.
- **Never allow** blocks the action.

Search by action or category, filter by category or effective policy, or select **Overridden only**. Check an action to choose its own policy. Uncheck it to inherit Global while keeping its saved choice. **Reset approvals** clears all overrides and restores Automatic after confirmation.

When several rules apply, the strictest wins. For example, a script save that includes other unsaved work also follows **Replace or include other unsaved work**. Window access, screenshot permissions and instruction trust remain separate.

**Allow once** applies to the displayed action. **Allow for task** covers that category through corrections, pauses and Resume. Build approvals cover the selected destination. The grant survives a model change. It expires when work ends, you change project, or you close the editor. **Reject** tells Ember to avoid the operation and replan any remaining work. Window permissions still apply.

Review code before approving **Compile and load scripts into the editor**. This compiles all current C# buffers and can run project code with your account permissions. Background checks use a separate process.

## Working alongside Ember

Ember works on the same authored scene you see. It can read tools and inspect panels while they are hidden, including your current view when useful. Its own selection, Scene camera and Console filters stay separate. Editing data can change what you see in the editor. Ember waits for conflicting edits and checks the target again. Saving a scene or script can include your unsaved changes.

“Check the Console” and “Take a screenshot of Inspector” leave your layout alone. “Open Console”, “Close Inspector”, “Focus Scene” and “Open Player.cs” are explicit window commands. Simple commands run locally. Automatic approvals do not authorize an unsolicited window change.

You can switch scenes during work. Follow the normal Save, Discard or Cancel prompt. Discard cancels pending operations on the discarded scene. When you leave a saved scene, **Working in** identifies the scene Ember retained. Reopen it to see the same work in progress. Ember requests any required save approval before releasing the scene. If it cannot save, reopen that scene to review the changes.

Ordinary follow-ups steer the current task. A clear request for your new scene waits until the previous work finishes. Use **Return queued message to draft** to change it. “This node” refers to the selection at send time. Shared edits wait during your Play session or prefab editing.

**Automatically compile Ember script changes** in **Configuration → Ember → General** is off by default. When enabled, saving a C# script through Ember checks the current buffers in an isolated process. To attach a new behaviour, use **Compile Scripts** or let Ember **Compile and load scripts into the editor**. Automatic checks never grant this approval. Implicit checks on save run only when isolated C# compilation is set to **Automatic**. Background builds package saved scenes and published scripts without launching the exported game.

Background Play runs scripts against a private copy of the authored nodes and current C# buffers. It advances a bounded number of frames with synthetic input. Pointer coordinates use the top left of the configured Game resolution. The simulation uses project layer names and physics settings. It moves [rigid bodies](../API/Rigidbody.md), joints and characters and supports [physics queries](../API/Physics.md) against every collider. Results describe script state and messages. Ember checks its own simulation even when Game is visible. Its preview combines simulated transforms, authored meshes and materials, and recorded Game drawings. Interactive handles are omitted. Ember can also inspect the live Game view without taking control. The worker does not load GPU resources or switch scenes. Raycasts against renderer meshes, [prefab](Prefabs.md) asset loading, primitive creation and runtime material changes require the full editor Play session or exported game. If isolation is unavailable, the check stops. Stop cancels the worker and keeps completed edits.

### Gameplay checks

**Configuration → Ember → General → Auto-testing** is off by default. While it is off, Ember skips background Play, simulated input and gameplay retests, even if a prompt asks for them. You can still use Play yourself. Compilation, visual checks and console logs remain available.

This setting applies across projects to new tasks. Active tasks, retries and resumed checklists keep the setting they started with.

With Auto-testing enabled, try “Hold D for 30 frames and check that Player moves at least one metre to the right.” Ember chooses checks from your request. The isolated worker measures them at 60 frames per second. Expand **Game checks** in the conversation to compare expected and actual values at the reported frame.

- **Passed** means every requested measurement matched and the run reported no script errors.
- **Failed** means a value missed its target or a script reported an error. Ember can use the result to fix the game and repeat the check within the existing request limit and permissions.
- **Unverified** means the test could not establish the result. For example, a node may lack a transform, or the scene may have changed during Play. A skipped check supplies no evidence.

Each Play, Tick or Resume command can check up to 12 conditions over 1–600 frames. Ember can test existence, activity including parents, and world position. Movement is the difference between the starting and ending positions for that command, in metres. A round trip can end with zero displacement. To check a jump, ask for a measurement in midair and another after landing.

## Window screenshots

With Ember enabled, type **Take a screenshot of the Scene window** or **Take screenshots of Inspector and Hierarchy**. These direct requests run locally and save PNGs in Ember's Vault. **Take a clean screenshot of the Game viewport** captures the visible game image including its runtime text, gizmos and controls, excluding the editor frame. Scene viewport captures use the clean camera image. Visible panels include their own controls. Shared dock bars are replaced with the panel's own title.

**Take a screenshot of the game scene** shows the Scene viewport while editing and the Game viewport during Play. Name a window explicitly to choose it in either mode. Requested screenshots appear inline. Click an image to zoom or copy it, or use the card to save or import it.

**Show me the screenshot** reuses the latest frame in this conversation. **Show me the last Scene screenshot** selects a specific window. Both run locally and check permissions again. Saved images keep their Vault links across sessions. During visual tasks, Ember keeps the latest internal frame per window in memory for the conversation. Compact and Detailed show a clickable preview of the latest internal capture while it is available. Repeated frames share one preview. Click to enlarge, zoom or copy. Asking Ember to show an internal screenshot saves it in the Vault.

During a task, Ember can request full windows or cropped regions for a vision-capable model. Hidden panels render offscreen with separate input and focus. Their size and scroll position may differ from your layout. A hidden Game camera without a simulation has no live runtime overlays. Ember identifies the source in the capture result. Capture leaves your tabs, focus and window visibility alone. Capture works during Play without pausing. Each task allows up to 12 captures. An unchanged frame is a successful capture and remaining steps continue. The task history records the panel, mode, native dimensions and time. Ember may reduce the size of the copy sent to the provider.

**Window permission also authorizes sending that panel's visible contents to the selected model.** Ember checks the whole batch and rechecks access before capture and upload. Reusing saved screenshots requires the original permissions. Desktop windows, other applications and unrelated overlays are excluded. Credential fields are masked, and Ember blocks known sensitive text in code, logs and chat. Avoid displaying secrets in permitted panels, especially inside rendered images where text filters cannot detect them.

## Window permissions

Open **View → Settings → Configuration → Ember → Permission** to change individual windows, toggle a whole category or reset the defaults. Permissions apply across projects and profiles for this Windows user. They govern what Ember can use, open or close, including while a window is hidden. You can still use every window yourself.

| Menu | Allowed by default | Off by default |
| --- | --- | --- |
| View → Scene & Game | Scene, Game, Hierarchy, Inspector | |
| View → Development | Library, Code Editor, Console | |
| View → Ember | | Ember Chat |
| View → Settings | | Configuration, Project Settings |
| Help | | About |

The Ember Chat permission controls archive access, chat screenshots and explicit chat window commands. Only you can open Ember Optimization. You can still chat when it is off. Configuration access covers a limited set of editor settings. Ember cannot grant itself access or read stored provider keys.

Use a model that supports function calls for editor tasks. Ember checks recognizable requests locally before contacting the provider. For example, asking it to import a model and rotate it with a script while Code Editor is disabled costs no tokens. Other requests may need a model call to plan. Ember checks the declared windows and every operation in the returned batch before starting it. A blocked request lists missing access in chat and the Console. Choose **Allow once & retry**, **Always allow & retry** or **Dismiss**. Revoking access stops the remaining work and keeps completed changes.

## Data sent to providers

Your selected provider receives your prompt, eligible history and relevant documentation excerpts. History includes earlier messages written with other models. If you switch from a local model to a cloud provider, your next message sends that earlier text to the cloud provider. When you grant access, a request can also include project files, diagnostics and visible window contents. Use a provider you trust with this data. Window permissions cannot grant a model permission to change the bundled manual.

[Configuration](Configuration.md) · [Troubleshooting](../Troubleshooting/Diagnostics.md)
