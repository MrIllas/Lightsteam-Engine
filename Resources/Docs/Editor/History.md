# History

Open **View > Development > History** to inspect changes, undo your edits or review deleted Library assets. History belongs to the current project.

## Manual operations

Use **Ctrl+Z** to undo and **Ctrl+Y** to redo. The **Edit** menu names the next operation. **Undo / Redo** shows your position in the sequence. A continuous drag counts as one operation. Creating a new edit after undo clears the remaining manual redo steps.

Text fields and the [Code Editor](Code-Editor.md) handle their own typing shortcuts. Stop Play to resume project undo. When an operation affects a different scene, the editor asks before switching. Save the current scene first. Save again to keep a restored scene on disk.

**Configuration > Editor > Undo / Redo history length** defaults to 100 operations. Choose a value from 1 to 1,000. Reducing the limit leaves Activity and Pending Deletions intact.

## Ember tasks

Use **Undo** and **Redo** in the [Ember](Ember.md) conversation header. Hover over a button to see the task. Finish or cancel active work first. A task includes the edits that succeeded, even when it ended early. Redo applies recorded changes locally without another model request. It does not rerun builds or Play.

Each conversation keeps its own history across restarts. **Configuration > Ember > General > Task history per conversation** defaults to 20 tasks and accepts 1 to 100. Deleting the conversation removes its task history. Its changes, Activity entries and pending deletions remain.

## Activity and conflicts

Search **Activity** by actor, operation, task or path. **User** identifies edits made through the editor. **Ember** identifies assistant actions. Expand an entry for its recorded chat, task and model information. **External** identifies detected changes on disk. A file change alone cannot identify the person or application that made it.

The editor checks for file changes automatically. **Edit > Refresh Assets** requests a scan. If another edit conflicts with an undo, review the named object or file and resolve that edit first. A project history entry cannot reconstruct edits made before tracking began.

## Pending deletions

Choose **Delete** in the [Library](Library.md#deleting). Review affected objects and materials before confirming. The check covers serialized references. Paths or IDs calculated by running code can escape detection.

Deleted assets leave the active project immediately. Missing references can prevent Play or export. Use **Pending Deletions > Restore** to recover the original file and metadata. If another file occupies the path, move it first. You can also remove or reassign a missing script in the Inspector. Reassigning or clearing a reference changes what will reconnect on restore.

A deleted folder is one entry with everything inside it. Items deleted together have separate entries. Restoring recreates missing parent folders.

Pending files have no expiry. **Delete permanently** removes recoverable contents and related undo operations, including affected Ember tasks. Review the confirmation carefully.

## Recovery and storage

After an interruption, choose **Recover** to reopen unsaved scene or document drafts. Review changes before saving. Choose **Discard** to drop the offered drafts. Keep a separate backup for disk failures.

The project stores local activity, undo data and pending files in `.lightsteam/History`, `.lightsteam/Undo` and `.lightsteam/Trash`. These folders can contain source files and private project information. They are excluded from project duplication and game builds. Keep them out of source control.
