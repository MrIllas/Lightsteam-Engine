#!/bin/bash
# Keep test projects outside the user's project catalog.
set -euo pipefail
bin="$(cd "$1" && pwd)"
root="$(mktemp -d "$bin/../smoke.XXXXXXXX")"
echo "Testing in $root"
cd "$root"
"$bin/LightsteamEngine" --smoke-test "$root/Project" 2>&1 | tee editor.log
if grep -E 'Could not (read|load) icon|Application (Init|Update) exits with ERROR' editor.log; then
  exit 1
fi
cd Project
cat > Assets/Spin.cs <<'CS'
using Lightsteam;
public sealed class Spin : Behaviour
{
    public override void WorldUpdate()
    {
        transform.Rotate(Vector3.Up * WorldTime.DeltaTime);
        Debug.Log("Lightsteam smoke: Spin.WorldUpdate");
    }
}
CS
# Attach the behaviour to the main camera so this checks the managed bridge
# in the exported player, including a write to the native transform.
cp "$bin/Resources/icons/Logo/logo.png" "Test Icon.png"
python3 - <<'SCENE'
import json
from pathlib import Path
from uuid import uuid4

settings = Path("BuildSettings.json")
config = json.loads(settings.read_text())
config["icon"] = "Test Icon.png"
settings.write_text(json.dumps(config, indent=2))

asset = str(uuid4())
Path("Assets/Spin.cs.meta").write_text(json.dumps({
    "Type": 7, "UUID": asset, "Name": "Spin", "Asset Filepath": "Assets/Spin.cs",
    "Project Filepath": "", "Version": "1"
}))
path = Path("Assets/Scenes/Main.sc")
scene = json.loads(path.read_text())
camera = next(obj for obj in scene["GameObjects"] if obj["Name"] == "Main Camera")
camera["Components"].append({
    "Type": 6, "UUID": str(uuid4()), "Active": True,
    "Entries": [{"instanceId": str(uuid4()), "assetId": asset, "className": "Spin",
                 "enabled": True, "fields": {}}]
})
path.write_text(json.dumps(scene, indent=4))
SCENE
"$bin/LightsteamEngine" --build-game
app=Builds/Smoke/Smoke.app/Contents
plutil -lint "$app/Info.plist"
test -s "$app/Resources/Game.icns"
test -s "$app/Resources/Managed/GameScripts.dll"
test -s "$app/Resources/Game_Data/GameConfig.json"
"$app/MacOS/LightsteamPlayer" --smoke-test 2>&1 | tee "$root/player.log"
grep -qF 'Lightsteam smoke: Spin.WorldUpdate' "$root/player.log"
