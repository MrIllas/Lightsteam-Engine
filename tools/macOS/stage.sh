#!/bin/bash
# Called by CMake from the repository root.
set -euo pipefail
out="$1"
config="$2"
root="$PWD/.mac-build"
export DOTNET_ROOT="$root/dotnet" DOTNET_CLI_TELEMETRY_OPTOUT=1
mkdir -p "$out"/{Managed,DotNet,Licences/DotNet,Resources/Ember}
"$DOTNET_ROOT/dotnet" build Managed/Tools -c "$config" -p:StageDir="$out" -p:UseSharedCompilation=false
copy_tree() {
  mkdir -p "$2"
  rsync -a "$1/" "$2/"
}
copy_tree "Managed/Lightsteam/bin/$config/net10.0" "$out/Managed"
copy_tree "$DOTNET_ROOT/host/fxr/10.0.16" "$out/DotNet/host/fxr/10.0.16"
copy_tree "$DOTNET_ROOT/shared/Microsoft.NETCore.App/10.0.16" "$out/DotNet/shared/Microsoft.NETCore.App/10.0.16"
cp -p "$DOTNET_ROOT"/{LICENSE.txt,ThirdPartyNotices.txt} "$out/Licences/DotNet/"
copy_tree Licences "$out/Licences"
cp -p LICENSE.md "$out/Licences/Lightsteam.md"
copy_tree "$root/prefix/Frameworks" "$out/Frameworks"
cp -p "$root"/prefix/lib/{libMoltenVK,libdxcompiler}.dylib "$out/"
cp -p Source/External/ImGui/misc/fonts/Roboto-Medium.ttf "$out/"
copy_tree Resources/EditorDefaults "$out/Resources/Defaults"
for dir in icons Docs Meshes; do
  copy_tree "Resources/$dir" "$out/Resources/$dir"
done
cp -p Resources/Ember/{Ember.glb,Ember.fbx,EmberController.cs,Ember.animator,Textures/Ember_Diffuse.png} "$out/Resources/Ember/"
