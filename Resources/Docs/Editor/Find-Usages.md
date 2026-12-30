# Find Usages

Right-click an asset in the [Library](Library.md) and choose **Find Usages**. Reopen the panel
from **View > Development > Find Usages**. Use **Refresh** to check again after making edits.

1. Start with a texture. Choose **Show in Library** on a material result to inspect it.
2. Choose **Find Usages** on that result to see which nodes use the material. **Back** returns
   to the texture.
3. Use **Select Node** to reveal a match in [Find](Scene.md#find-nodes). For another scene, choose
   **Open Scene**. If the current scene has unsaved changes, the editor asks what to do with
   them before switching.

The search uses the editable scene, including unsaved edits, and stored references in readable
project files. It can miss assets a script looks up at runtime. Check **Skipped files** for
files the editor could not read. An empty list alone cannot prove an asset is safe to remove.
