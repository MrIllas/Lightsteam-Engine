# Graphics

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Inspect the active rendering pipeline and device, select a graphics profile and
control vertical synchronization.

## Example

In a behaviour with `using Lightsteam;`, call this method when the player
chooses a profile in your settings menu. Populate the menu from `Graphics.Profiles`.

```csharp
public void SelectGraphicsProfile(int index)
{
    var profiles = Graphics.Profiles;
    if (index < 0 || index >= profiles.Length) return;
    Graphics.ProfileId = profiles[index].Id;
    Debug.Log($"{Graphics.Pipeline} / {profiles[index].Name}");
}
```

## Pipeline

`static GraphicsPipeline Pipeline { get; }`

Returns `GraphicsPipeline.Rasterized`, `GraphicsPipeline.RayTracing` or
`GraphicsPipeline.Polyx`. A project uses one pipeline. Change it in
[Project Settings → Graphics](../Editor/Project-Settings.md#graphics) and
restart the engine. An exported game contains one player executable for its
pipeline. The Ray-tracing player keeps Forward+ lighting on devices without
[ray query support](RenderSettings.md#hardware-ray-tracing).

## Profiles

`static GraphicsProfile[] Profiles { get; }`

Lists the graphics profiles available for the active pipeline. Each `GraphicsProfile`
has a stable string `Id` and a display `Name`. Use the name for menu labels and
the ID for selection. Editor Play can use profiles that are still being tested.
An exported game lists the startup profile and any additional profiles explicitly
included in that build.

## ProfileId

`static string ProfileId { get; set; }`

Assign an ID from `Graphics.Profiles` during Play to change quality for every
game camera without a restart. Cameras keep their projection and transform, and
the scene keeps its post-processing asset. The renderer resets camera history for the
new profile. A null ID throws `ArgumentNullException`. An unknown ID or a
write outside Play throws `InvalidOperationException`.

The exported game saves the selection locally for the next launch. If the
saved profile is unavailable, the game starts with its default. Editor Play
keeps a separate selection for the current editor session. Stop restores the
editor's previous settings.

## DeviceName

`static string DeviceName { get; }`

Name of the Vulkan device selected by the renderer. A headless simulation has no active device.

## ApiVersion

`static string ApiVersion { get; }`

Vulkan API version reported by the selected device, in major.minor.patch form.

## VSync

`static bool VSync { get; set; }`

Gets or requests vertical synchronization. The player starts with the display settings from the build. In editor Play, Stop restores the value from before the script's first change. Headless simulation returns false and ignores writes.

## See also

[Screen](Screen.md) · [Camera](Camera.md) · [Graphics settings](../Editor/Project-Settings.md#graphics)
