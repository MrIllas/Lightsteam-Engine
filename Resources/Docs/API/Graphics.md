# Graphics

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Inspect the active graphics device and control vertical synchronization.

## Example

Inside `Start` with `using Lightsteam;` in the file.

```csharp
Debug.Log($"{Graphics.DeviceName} (Vulkan {Graphics.ApiVersion})");
```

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

[Screen](Screen.md) · [Project Settings](../Editor/Project-Settings.md)
