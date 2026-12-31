# Console

**View > Development > Console** collects messages from your scripts, the engine and Ember.

## Finding messages

**Log Types** filters by severity: **SUCCESS**, **ERROR**, **ATTENTION** and **ENGINE**. All four start on.

Two buttons beside it filter by source:

| Button | Messages |
|---|---|
| **Ember** | Everything Ember reports |
| **Engine** | Asset imports, shader compilation, script builds and everything else from the engine |

**Both start off**, so a new project shows only the messages of its scripts. A button is dimmed while its messages are hidden. Hidden messages are still recorded and appear when you turn the button on. Each project remembers its choice.

Focus Console and press **Ctrl+F**, or click **Search Console**. Type part of a message,
such as `PlayerMove`. The search ignores case and works with the source and severity
filters. Press **Escape** in the field to clear the search.

Scroll up or select text to pause automatic scrolling while new messages arrive. Drag
over text and press **Ctrl+C** to copy. **Jump to Latest** resumes following the newest
message that matches your current filters.

## Messages over the Scene and Game

New script messages, engine warnings and errors also show over the Scene, or over the Game during
Play. They fade after 5 seconds, or 10 for errors. The **Log Types** you turn off stay hidden here too.

## When Play cannot start

If you press **Play** and the game cannot start, Console opens with the reason above
the log. This message stays visible even when **Engine** or **ERROR** is hidden. Your
filters stay as you set them.

For an unsaved script, choose **Open Script**, save the changes and try again. For a
compiler error, **Open Script** takes you to the reported line when available. Choose
**Dismiss** to hide the message. **Clear** and a successful Play also remove it.

## Diagnosing repeated messages

**Time** shows when each message arrived. **Collapse** groups messages with the same text,
source and severity. Each group shows the count and, with Time enabled, the latest timestamp.
Warnings and errors stay separate even when their text matches. **Clear** empties the list.

## Script messages

| C# call | Console filter |
|---|---|
| `Debug.Log("Loading scene")` | ENGINE |
| `Debug.Success("Scene loaded")` | SUCCESS |
| `Debug.Warning("No target selected")` | ATTENTION |
| `Debug.Error("Scene missing")` | ERROR |
| `Debug.Print(gameObject.Name)` | Always shown |

If a script message is missing, check **Log Types**. The Engine and Ember buttons do not affect script messages. Avoid logging in every frame. See [Debug](../API/Debug.md).

[Troubleshooting](../Troubleshooting/Diagnostics.md) · [Code Editor](Code-Editor.md)
