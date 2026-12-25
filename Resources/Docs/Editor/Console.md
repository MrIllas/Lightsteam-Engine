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

Drag over messages to select them and press **Ctrl+C** to copy.

## Diagnosing repeated messages

The window menu has two options. **Time** shows when each message arrived. **Collapse** groups messages with the same text and counts them. Turn it off to tell apart messages with the same text but a different severity. **Clear** empties the list.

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
