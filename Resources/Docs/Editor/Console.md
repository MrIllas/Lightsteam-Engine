# Console

**View > Development > Console** collects editor, compiler, Ember and gameplay messages. Use the severity filters **SUCCESS**, **ERROR**, **ATTENTION** and **ENGINE** to narrow the list.

The Ember button beside **Log Types** shows or hides every Ember message, whatever its severity. It is dimmed while they are hidden. New messages are still recorded and return when you turn it back on.

## Diagnosing repeated messages

**Time** shows timestamps by default. **Clear** removes current entries. **Collapse** is off by default. When enabled, it groups identical text under the first message's type. Turn it off to distinguish messages with the same text but different types.

## Script messages

All four **Log Types** filters start enabled. If a script message is missing, check its filter.

| C# call | Console filter |
|---|---|
| `Debug.Log("Loading scene")` | ENGINE |
| `Debug.Success("Scene loaded")` | SUCCESS |
| `Debug.Warning("No target selected")` | ATTENTION |
| `Debug.Error("Scene missing")` | ERROR |
| `Debug.Print(gameObject.Name)` | Neutral, no type filter |

Use [Debug](../API/Debug.md) inside a behaviour. Avoid logging every frame. For source diagnostics open **Code Editor > Problems**. For a provider failure verify the selected model and endpoint before retrying.

[Troubleshooting](../Troubleshooting/Diagnostics.md) · [Ember](Ember.md)
