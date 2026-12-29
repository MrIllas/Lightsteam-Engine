# History

**View > Development > History** undoes changes, shows what happened in the project and restores deleted assets.

## Undo and redo

**Ctrl+Z** undoes and **Ctrl+Y** redoes. The **Edit** menu names the next step, and **Undo / Redo** shows your place in the list. A drag counts as one step. A new edit after undo clears the steps you could redo.

- Text fields and the [Code Editor](Code-Editor.md) have their own undo.
- Stop Play before you undo changes to the project. All values brought back with [Keep on Stop](Inspector.md#keep-on-stop) undo together.
- While editing a prefab, Undo and Redo apply to that prefab session. Return to the scene to use project history.
- If a step belongs to another scene, the editor asks before it switches. Save the current scene first. Save again afterwards to keep the result on disk.

The list holds 100 steps. Change it from 1 to 1,000 under **Configuration > Editor > Undo / Redo history length**.

## Ember tasks

Use **Undo** and **Redo** at the top of [Ember Chat](Ember-Chat.md) to reverse a whole task. Point at a button to see which one. Finish or cancel active work first. Redo repeats the recorded changes without asking the model again. It does not run builds or Play.

Ember remembers 20 tasks. Change it from 1 to 100 under **Configuration > Ember > General > Task history per conversation**. The history survives restarts and archived conversations.

Ember and its [sub-agents](Ember-Team.md) share one task for undo. **Activity** identifies
the worker on delegated changes. Cancelling one worker leaves its completed edits in the
task. **Ctrl+Z** and **Ctrl+Y** remain separate for your own edits.

## Activity and conflicts

**Activity** lists changes and who made them. Search it by actor, operation, task or path.

| Actor | Meaning |
| --- | --- |
| **User** | You, in the editor |
| **Ember** | The assistant. Expand the entry to see the task and model. |
| **External** | Another program changed a file. The editor cannot tell which one. |

The editor looks for changed files by itself. **Edit > Refresh Assets** looks at once. If an undo conflicts with a later change, it names the object or file. Resolve that change first.

## Pending deletions

Files you [delete in the Library](Library.md#deleting) move here and stay until you decide. There is no time limit.

- **Restore** brings back the file with its ID, so references work again. Missing folders are created. If another file took its place, move that one first.
- **Delete permanently** removes the file and the undo steps that need it, including those of Ember tasks. This cannot be undone.

A deleted folder is one entry. Items deleted together have separate entries.

## Recovery and storage

After a crash, the editor offers unsaved scenes and documents. Choose **Recover** to open them and review the changes, or **Discard** to drop them. This does not replace a backup.

History, undo data and deleted files are in `.lightsteam/History`, `.lightsteam/Undo` and `.lightsteam/Trash` in the project. They can contain private information. Duplicated projects and exported games leave them out. Keep them out of source control too.

[Library](Library.md) · [Ember tasks](Ember-Tasks.md)
