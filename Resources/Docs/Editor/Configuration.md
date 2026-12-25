# Configuration

**View > Settings > Configuration** controls the editor. Use the search field to find a setting by name. Exported window settings live in [Project Settings](Project-Settings.md).

## Editor and display

**Editor** changes the theme, including Lightsteam Ember, Light, Dark and Classic. **Native Window** controls brightness, size, fullscreen, desktop fullscreen, borderless and resizable modes.

## Performance and rendering

**Application** shows frame rate and frame time. VSync under **Rendering** takes priority over the frame cap. Use the Scene toolbar’s Draw Mode menu to see triangle edges. To diagnose reversed faces, set Cull to Off on the affected [material](../Assets/Materials.md). Its shader supplies the default culling and depth write settings.

**Game** selects the main camera. A missing camera can leave the Game view empty even when Scene shows geometry.

## Ember

Open **Skills** to search, inspect, enable or disable skills and choose **Manual** or **Automatic** activation. Both bundled skills start enabled and manual. Choose **Import folder** and review the package before trusting it. A folder needs a UTF-8 `SKILL.md` with a lowercase name, description and instructions. The editor copies supporting files into your Lightsteam preferences. Keep packages under 8 MiB, individual files under 4 MiB and instructions under 64 KiB. Hidden files, links and credential files are unsupported.

Only import content you are willing to share with the selected provider. Ember can request text references, templates and images by relative name. Images require a vision model. It cannot run skill scripts. Changed files require review. Confirm replacements explicitly. Removing an override restores the bundled copy. Removed folders and approved snapshots remain in your local preferences for recovery and active tasks.

**General** controls providers, models, limits and conversation view. **Usage** shows the tokens and estimated cost of the open project, with a daily chart and a list of models. **Approvals** controls routine action prompts and per-task approvals. **Automatically compile Ember script changes** checks C# after Ember saves a script. It starts off. Checks run in a disposable process and leave the live assembly unchanged. Your own **Compile on save** preference is separate. **Image Generation** manages image profiles. **Permission** controls access to editor windows. [Self-optimization](Ember.md#self-optimization) has its own window under **View > Ember > Ember Optimization**. See [Ember](Ember.md).
