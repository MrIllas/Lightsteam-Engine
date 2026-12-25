# Configuration

**View > Settings > Configuration** holds the settings of the editor. Search for a setting by name at the top. The settings of your game are in [Project Settings](Project-Settings.md).

## Editor and display

| Page | Settings |
| --- | --- |
| **Editor** | **Undo / Redo history length** (see [History](History.md)) and the theme: Lightsteam Ember, Light, Dark or Classic |
| **Application** | Frame rate limit (FPS) from 1 to 240, with graphs of frame rate and frame time |
| **Native Window** | Brightness, fullscreen, borderless and resizable |
| **Rendering** | VSync. While it is on, it wins over the frame rate limit. |

## Diagnostics

- **Game** selects the **Main camera** of the scene. The clock readouts are under [Project Settings > Time](Project-Settings.md#time).
- **Input** shows the mouse and keyboard state that the editor receives.
- **Hardware** shows your processor, memory and graphics card.
- **Active Resources** lists the loaded assets.

## Ember

| Page | Settings |
| --- | --- |
| **General** | Turn Ember on, set up [providers and models](Ember-Providers.md), limits and automatic checks |
| **Usage** | Tokens and [estimated cost](Ember-Providers.md#project-usage) of the project |
| **Image Generation** | The provider and options for [images](Ember-Providers.md#image-generation) |
| **Skills** | Reusable instructions for Ember |
| **Approvals** | Which [actions need your approval](Ember-Permissions.md#action-approvals) |
| **Permission** | Which [windows Ember can use](Ember-Permissions.md#window-permissions) |

## Skills

A skill is a folder with instructions that Ember can follow. See [Skills and references](Ember-Tasks.md#skills-and-references) for how to use one.

- Search, read, enable or disable skills, and choose **Manual** or **Automatic** for each. Manual skills run only when you mention them with `$` or `@`. Automatic skills are offered to the model to load when useful, even without a mention. The two bundled skills start enabled in Manual mode.
- **Import folder** adds your own. The folder needs a `SKILL.md` with a lowercase name, a description and instructions. Review the content before you trust it, because Ember sends it to your provider.
- Limits: 8 MiB per skill, 4 MiB per file and 64 KiB of instructions. Hidden files, links and credential files are refused. Ember never runs scripts from a skill.
- When the files of a skill change, you must review them again.

[Ember](Ember.md) · [Project Settings](Project-Settings.md)
