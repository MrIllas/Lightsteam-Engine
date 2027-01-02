# Ember Chat

**Panels > Ember Chat** is where you talk to [Ember](Ember.md). Each project has one conversation. It is saved in the project, with your draft.

## Opening and closing

Ember Chat slides in from the right. The Scene, Game and [Library](Library.md) shrink to make
room for it. Drag its left edge to change the width. The editor remembers the width and
whether the chat was open.

To open it, hold **Space** over the Scene, move right to **Ember** and release. You can also
use the **Panels** menu, or click Ember in the toolbar or a notice. The cursor starts in the
message box.

To close it, choose **Ember** in the Space wheel again or press **Escape** until it closes.
Each press goes back one step:

1. Close the suggestions or an open menu.
2. Close the search.
3. Leave the message box.
4. Return from Ember's Vault or a worker to the conversation.
5. Close the chat.

**F1** opens the same wheel anywhere in the editor, such as in the [Animation](Animation.md)
window. During Play it works in the Scene view, while the Game view leaves the key to the game.

When the chat and the Library are both open, **Escape** closes the one in focus. From the
Scene, it closes the one you used last. While you play, the key goes to the game until you
click a tool.

Your unsent message stays as it was, and Ember keeps working while the chat is closed.

**Ctrl+Space** hides or restores all the editor tools, including the chat and the Library. It
also works while you write a message. In the [Code Editor](Code-Editor.md) it suggests
completions instead.

While you write, **Space** types a space. Move the mouse over the Scene and **Space** opens the
wheel instead.

The chat closes when you press Play and returns when you press Stop. You can open it during
Play.

## Writing messages

**Enter** sends and **Shift+Enter** starts a new line.

Click outside the chat with the left or right mouse button to leave the message box. The keys
then go back to the editor, so you can move the Scene camera without typing into the chat.

| Type | To add |
| --- | --- |
| `$` | A [skill](Ember-Tasks.md#skills-and-references) |
| `@` | A worker at the start of a message, or a skill, file, scene object or manual page |
| **+** | A file, a skill or an image request |

Choose a suggestion with the arrow keys and **Tab** or **Enter**. Right-click a mention to remove it. Files and objects are followed by ID, so a mention survives a rename.

You can send another message while Ember works. It reads the message before its next action.

Select text in the chat to copy or quote it. Code blocks have a copy button and a **Save** button.

## Searching the current conversation

Focus Ember Chat and press **Ctrl+F** or choose **Find in conversation** from the panel
options. Type a phrase to find it in messages, progress updates and code. The counter
shows your position in the results. **Enter** moves to the next match and **Shift+Enter**
goes back. The arrows do the same, even while a reply is arriving.

Press **Escape** to close the search and return to your draft. Searching is local and
sends nothing to the provider.

## Following the work

- The row above the composer shows the current activity and its time. **Thinking** means that the provider reports reasoning, **Writing response** that text arrives and **Preparing tool call** that the model proposes an action.
- **No update for 15s** is only a notice. It does not cancel anything.
- **Stop** ends a reply or pauses a task. **Retry** sends a failed message again.
- **Docs (N)** below a reply lists the manual pages that Ember used.
- Point at the numbers below a reply to see the time, model, effort and tokens.
- The mascot at the right end of the toolbar shows what Ember does, also while you play. It appears when Ember works. Click it to open the chat.
- While the chat is closed, a notice below the toolbar tells you when Ember needs your approval or reply. Click it to open the chat.
- Click a mini Ember or a worker in **Team** to see its assignment and activity. To send
  instructions, choose **Message** or begin with the worker's name, such as `@Spark`.
  See [Follow and direct the team](Ember-Team.md#follow-and-direct-the-team).
- Choose **Panels > Ember Gameplay** to [watch gameplay tests](Ember-Tasks.md#watch-gameplay-tests) from Ember and its workers.

**Conversation view** in the window menu sets how much you see. **Conversation** shows messages, milestones and problems. **Compact** groups the actions between messages. **Detailed** lists every action.

## Changing the model

Click the model beside Send. The list shows the models of your profiles, with prices for cloud models. The lightning button sets the [reasoning effort](Ember-Providers.md#reasoning-effort). Both apply from the next request on.

The conversation stays the same when you switch. Your next message then sends the earlier text to the new provider.

## Attachments

Use **+**, drop files from Explorer or the [Library](Library.md), or paste an image with **Ctrl+V**. The chips show what will be sent.

| File | What the model receives |
| --- | --- |
| Text and code | The text |
| DOCX, PPTX, XLSX | The extracted text |
| ZIP, 7z | The list of files |
| FBX, DAE, OBJ | A picture of the model, or its triangle count if the AI model cannot see images |
| Images, PDF | The file, if the AI model supports it |
| Anything else | Only name and size |

A file can have up to 23 MiB and a whole request up to 32 MiB. If the model can read a type that Ember does not recognize, change it under **Configuration > Ember > General > Advanced**.

## Ember's Vault

The [shared Vault](Vault.md) holds reusable local assets. For conversation files, open **Ember's Vault** at the top of the chat to search, preview, rename, export, delete or attach files again with **Reuse**.

- On disk it is the `Ember's Vault` folder of the project. `Attachments` holds files you added and `Generated` holds files Ember made. New projects keep the folder out of Git.
- A new file with the same name becomes a new version. **Restore as new** brings back an old one.
- **Import to Library** moves a file into `Assets` so that the engine can use it. The engine never uses files directly from the Vault.

Ask for a file, such as “Write me a rotation script”, to get it in the Vault. Ask for a change, such as “Make this cube rotate”, to have Ember edit the project.

## Archives

**Archive conversation** at the top of the chat saves everything and starts a new conversation. Finish or cancel the current task first. Files, usage totals and undo steps stay.

**Ember's Vault > Archives** lets you search and read old conversations or choose **Export Markdown**. You cannot continue them. Ember can look things up in them if you give it access to the Ember Chat window.

Archives and exports include worker assignments, team updates, reports and action results.
Check the contents before sharing an export.

**Duplicate project** copies the Vault too. Clear **Include Ember's Vault** before you share the copy.

## Screenshots

Ask for one, for example:

- “Take a screenshot of the Scene Editor window.”
- “Take screenshots of Inspector and Hierarchy.”
- “Take a clean screenshot of the Game viewport.” This leaves out the panel around the image.
- “Show me the screenshot” or “Show me the last Scene screenshot” reuses a saved one.

These requests work without contacting the provider. The images are saved in the Vault. “The game scene” means Scene Editor while you edit and Game during Play.

During a task, Ember can take screenshots for a model that can see images. It can capture hidden panels without opening them or moving your focus. See [what a screenshot can show](Ember-Permissions.md#screenshots).

[Ember](Ember.md) · [Ember tasks](Ember-Tasks.md)
