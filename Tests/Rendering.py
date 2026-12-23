"""Reproducible editor and packaged-player checks. Only writes to a new run directory."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import time
import uuid


def asset_id(name):
    return str(uuid.uuid5(uuid.NAMESPACE_URL, "lightsteam/render/" + name))


def save(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=2), encoding="utf-8")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def transform(name, x=0, y=0, z=0):
    return dict(Type=1, Active=True, UUID=name + "-transform", Position=[x, y, z],
                Scale=[1, 1, 1], Rotation=[0, 0, 0])


def scene(folder, count=0, outside=False, depth=0, alternate=False, offset=0):
    objects = [dict(Name="Scene", UUID="root", Components=[])]

    def node(name, parent, *components):
        objects.append(dict(Name=name, UUID=name, Parent_UUID=parent, Active=True,
                            Components=components))

    node("Camera", "root", transform("Camera", offset, 0, 12 if count > 4 else 6),
         dict(Type=4, UUID="main", Active=True, Main_camera=True))
    if not count:
        return dict(GameObjects=objects)
    package = folder / "Packages/Primitives"
    cube = json.loads((package / "cube.fbx.meta").read_text())
    mesh, = cube["Model Meshes"]
    material = json.loads((package / "Default.material.meta").read_text())["UUID"]
    parent = "root"
    for level in range(depth):
        name = f"parent-{level}"
        node(name, parent, transform(name))
        parent = name
    for i in range(count):
        name = f"box-{i}"
        x = 500 if outside and i else ((i % 16) - 7.5) * 0.4 if count > 4 else i * 0.85
        y = (i // 16 % 16 - 7.5) * 0.32 if count > 4 else 0
        pose = transform(name, x, y, 6 if count > 4 else 3)
        if count > 4:
            pose["Scale"] = [0.26] * 3
        surface = asset_id(f"color-{i % 8}") if alternate else material
        node(name, parent, pose,
             {"Type": 2, "Active": True, "UUID": name + "-mesh",
              "Model Uuid": cube["UUID"], "Mesh Uuid": mesh["Uuid"], "Material Uuid": surface, "Normals": 0})
    return dict(GameObjects=objects)


def material(uuid, name, shader, **properties):
    return {"Format": 2, "Name": name, "UUID": uuid, "Shader": shader, "Properties": properties, "State": {}}


def pressure(folder, count):
    """Keep 32 mesh instances fixed and vary the number of resident texture resources."""
    shader = folder / "Assets/Colors.shader"
    source = shader.read_text().replace("tint (", 'image ("Image", 2D) = "white"\n        tint (')
    source = source.replace("float4 tint;", "float4 tint;\n    Texture2D image;\n    SamplerState sampler_image;")
    shader.write_text(source.replace("return tint;", "return tint * image.Sample(sampler_image, float2(0.5, 0.5));"))
    size = 128
    # A single mip, uncompressed RGBA8. The player reads the same bytes from the exported DDS.
    header = b"DDS " + struct.pack("<31I", 124, 0x100F, size, size, 4 * size, 0, 0, *([0] * 11),
                                   32, 0x41, 0, 32, 255, 65280, 16711680, 4278190080, 4096, 0, 0, 0, 0)
    for i in range(count):
        texture = asset_id(f"pressure-texture-{i}")
        pixels = header + bytes([255, 90 + 5 * i, 180, 255]) * size ** 2
        asset = folder / f"Assets/pressure-{i}.dds"
        path = f"Project/Textures/{texture}.dds"
        (folder / path).parent.mkdir(exist_ok=True)
        for file in (asset, folder / path):
            file.write_bytes(pixels)
        save(asset.with_suffix(".dds.meta"), {"Asset Filepath": asset.relative_to(folder).as_posix(),
             "Project Filepath": path, "Name": asset.stem, "UUID": texture, "Type": 0, "Version": "1"})
        surface = asset_id(f"pressure-{i}")
        path = f"Project/Materials/{surface}.material"
        asset = folder / f"Assets/pressure-{i}.material"
        for file in (asset, folder / path):
            save(file, material(surface, asset.stem, asset_id("colors"), tint=[1, 1, 1, 1], image=texture))
        save(asset.with_suffix(".material.meta"), {"Asset Filepath": asset.relative_to(folder).as_posix(),
             "Project Filepath": path, "Name": asset.stem, "UUID": surface, "Type": 5, "Version": "1"})
    paths = ["Assets/Scenes/Main.sc", "Assets/Scenes/Second.sc"]
    for index, path in enumerate(paths):
        data = scene(folder, 32, offset=0.1 * index)
        for i, obj in enumerate(data["GameObjects"][2:]):
            obj["Components"][1]["Material Uuid"] = asset_id(f"pressure-{i % count}")
        save(folder / path, data)
    save(folder / "BuildSettings.json", {"game": {"product": "RenderProbe", "scenes": paths, "compressed": False}})


def seed(folder, binaries, scripting=False):
    (folder / "Assets").mkdir(parents=True)
    (folder / "Resources").mkdir()
    shutil.copytree(binaries / "Resources/Meshes/Primitives", folder / "Packages/Primitives")
    (folder / "Packages/Primitives/Default.material").touch()
    defaults = binaries / "Resources/Defaults"
    shutil.copy(defaults / "imgui.ini", folder)
    config = (defaults / "config.xml").read_text().replace('Width="1600" Height="900"', 'Width="1280" Height="720"')
    (folder / "Resources/config.xml").write_text(config)
    if scripting:
        return
    save(folder / "project.lightsteam", dict(format=1, name="RenderProbe", engineVersion="1"))
    save(folder / "Assets/Scenes/Main.sc", scene(folder))
    save(folder / "BuildSettings.json", {"game": {"product": "RenderProbe", "scenes": ["Assets/Scenes/Main.sc"]}})


def materials(folder):
    def asset(name, uuid, kind, contents):
        file = folder / "Assets" / name
        file.write_text(contents)
        save(file.with_suffix(file.suffix + ".meta"), {"Asset Filepath": "Assets/" + name,
             "Project Filepath": "", "Name": file.stem, "UUID": uuid, "Type": kind, "Version": "1"})

    asset("Colors.shader", asset_id("colors"), 4, """Shader "Test/Colors"
{
    Properties
    {
        tint ("Tint", Color) = (1, 1, 1, 1)
    }
    HLSLPROGRAM
    #pragma vertex vert
    #pragma fragment frag
    #include "Lightsteam.hlsl"

    float4 tint;

    float4 vert(float3 position : POSITION) : SV_POSITION { return ObjectToClipPos(position); }
    float4 frag() : SV_Target { return tint; }
    ENDHLSL
}
""")
    for i in range(8):
        name = f"color-{i}"
        # Eighths survive the engine's 32-bit floats exactly.
        tint = [i / 8, (8 - i) / 8, 0.25, (i % 3) / 2]
        asset(name + ".material", asset_id(name), 5, json.dumps(material(asset_id(name), name, asset_id("colors"), tint=tint)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binaries", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--bench", type=int, default=0, help="fresh paired Release runs")
    parser.add_argument("--trace", action="store_true")
    parser.add_argument("--suite", action="store_true")
    parser.add_argument("--windows", action="store_true", help="show, minimize, restore and detach a probe window")
    parser.add_argument("--scripts", action="store_true", help="exercise the editor script and UI fixtures")
    parser.add_argument("--pressure", action="store_true", help="W5 texture uploads across two player scenes")
    parser.add_argument("--sweep", action="store_true")
    parser.add_argument("--reference", type=Path, help="copy an earlier run's hashed seed")
    parser.add_argument("--timing-only", action="store_true")
    args = parser.parse_args()
    binaries = args.binaries.resolve()
    engine = binaries / "Lightsteam Engine.exe"
    output = args.output.resolve()
    output.mkdir(parents=True)
    env = os.environ.copy()
    env.update(TEMP=str(output), TMP=str(output))
    for key in ("LIGHTSTEAM_VK_VALIDATION", "LIGHTSTEAM_RENDER_TRACE", "VK_VALIDATION_VALIDATE_SYNC"):
        env.pop(key, None)
    if args.trace:
        env["LIGHTSTEAM_RENDER_TRACE"] = "1"
    hashes = {p.name: digest(p) for p in binaries.iterdir() if p.suffix in (".exe", ".dll")}
    save(output / "binaries.json", hashes)
    failures = []

    def run(name, folder, flag, marker, exe=engine, timing=False, reject=False, **settings):
        child = dict(env, **settings)
        if not timing:
            child.update(LIGHTSTEAM_VK_VALIDATION="1", VK_VALIDATION_VALIDATE_SYNC="1")
        command = [str(exe), *flag.split()]
        log = output / name
        started = time.monotonic()
        try:
            result = subprocess.run(command, cwd=folder, env=child, timeout=180, capture_output=True)
            code, stdout, stderr = result.returncode, result.stdout, result.stderr
        except subprocess.TimeoutExpired as e:
            code, stdout, stderr = "timeout", e.stdout or b"", e.stderr or b""
        log.with_suffix(".out").write_bytes(stdout)
        log.with_suffix(".err").write_bytes(stderr)
        ok = code == int(reject) and marker.encode() in (stderr if reject else stdout)
        ok = ok and not any(token in stderr for token in (b"Validation Error", b"SYNC-HAZARD", b"VUID-"))
        if args.trace and flag != "--build-game":
            ok = ok and b"RENDER1 device" in stderr and b"event=released allocations=0 bytes=0" in stderr
            if timing:
                ok = ok and b"layer=off" in stderr
            else:
                ok = ok and b"layer=VK_LAYER_KHRONOS_validation debug_utils=1" in stderr
                ok = ok and b"  - Synchronization" in stderr
        save(log.with_suffix(".json"), dict(command=command, cwd=str(folder), exit=code, ok=ok,
             expected=marker, seconds=time.monotonic()-started, executable=digest(exe),
             settings={k: v for k, v in child.items()
                       if k in ("VK_LAYER_PATH", "VK_VALIDATION_VALIDATE_SYNC", "LIGHTSTEAM_VK_VALIDATION",
                             "LIGHTSTEAM_RENDER_TRACE", "LIGHTSTEAM_VERIFY_BUILD")}))
        print(name, "PASS" if ok else f"FAIL ({code})", flush=True)
        if not ok:
            failures.append(name)
        return ok

    if args.windows:
        run("W7-window", binaries, "--vulkan-window-test", "PASS RND-001 real minimize")
    if args.scripts:
        project = output / "case-scripting"
        seed(project, binaries, scripting=True)
        (project / "ScriptingTest.fixture").write_text("scripts")
        shader_header = Path(__file__).resolve().parents[1] / "Source/BaseShaders.h"
        template = shader_header.read_text().split('newShaderTextFile = R"(', 1)[1].split(')";', 1)[0]
        shader = template.replace('albedo ("Albedo"', 'strength ("Strength", Range(0, 2)) = 0\n\t\talbedo ("Albedo"')
        shader = shader.replace("float4 tint;", "float strength;\n\tfloat4 globalTint;\n\tfloat4 tint;")
        shader = shader.replace("return surface;", "surface.rgb += strength * globalTint.rgb;\n\t\treturn surface;")
        (project / "Assets/Probe.shader").write_text(shader)
        (project / "Assets/Probe.material").touch()
        if run("script-test", project, "--script-test", "PASS scripted editor scene switch"):
            # The first smoke run saves a 960x640 client. The UI script positions
            # Inspector and Code Editor side by side and reopens Test.sc.
            layout = (binaries / "Resources/Defaults/config.xml").read_text()
            for panel in ("Hierarchy", "Library", "Game", "Scene", "Configuration", "Console"):
                layout = layout.replace(f'<{panel} value="true"', f'<{panel} value="false"')
            (project / "Resources/config.xml").write_text(layout)
            (project / "imgui.ini").write_text("")
            run("script-ui-test", project, "--script-ui-test", "PASS empty editor, discard and save")
    if args.suite:
        for flag, marker in [("vulkan-test", "SDL3, Vulkan ImGui"),
                             ("library-test --gpu", "PASS"), ("primitives-test", "Editor frames"),
                             ("history-test", "Editor frames"), ("api-test", "PASS component lifecycle"),
                             ("gizmos-test", "PASS exported game"), ("ember-test", "Editor frames")]:
            run(flag.split()[0], binaries, "--" + flag, marker)

    base = output / "seed"
    if args.reference:
        shutil.copytree(args.reference / "seed", base)
    else:
        seed(base, binaries)
        if not run("W0", base, "--vulkan-smoke", "Editor frames"):
            raise SystemExit("Cannot prepare the comparison fixture")
        materials(base)
        if not run("W3-import", base, "--vulkan-smoke", "Editor frames"):
            raise SystemExit("Cannot import materials")
        defaults = binaries / "Resources/Defaults"
        shutil.copy(defaults / "config.xml", base / "Resources")
        shutil.copy(defaults / "imgui.ini", base)
        save(base / "Assets/Scenes/Main.sc", scene(base, 3, alternate=True))
        save(base / "Assets/Scenes/Second.sc", scene(base, 3, alternate=True, offset=0.6))
    files = {f.relative_to(base).as_posix(): digest(f) for f in base.rglob("*") if f.is_file()}
    if args.reference and files != json.loads((args.reference / "fixture.json").read_text()):
        raise SystemExit("Reference fixture changed")
    save(output / "fixture.json", files)

    def copy(name):
        return shutil.copytree(base, output / ("case-" + name))

    if not args.timing_only:
        run("W1", copy("scene"), "--vulkan-scene", "Scene=1 and Game=1")
    for mode in (() if args.timing_only else ("loose", "archive", "shortcut")):
        project = copy(mode)
        scenes = ["Assets/Scenes/Main.sc", "Assets/Scenes/Second.sc"]
        if mode == "shortcut":
            scenes = ["Assets/Scenes/RoundTrip.sc"]
        game = dict(product="RenderProbe", scenes=scenes, compressed=mode != "loose")
        save(project / "BuildSettings.json", dict(game=game))
        if mode == "shortcut":
            run("W8-shortcut", project, "--build-smoke", "Build and Run verified", LIGHTSTEAM_VERIFY_BUILD="1")
        else:
            if mode == "loose":
                # The shader can be renamed in source before editor metadata is refreshed.
                source = project / "Assets/Colors.shader"
                source.write_text(source.read_text().replace('"Test/Colors"', '"Test/Renamed"'))
            if not run("W8-" + mode, project, "--build-game", "Built "):
                continue
            package = project / "Builds/RenderProbe"
            data = package / "Game_Data"
            if mode == "loose":
                database = json.loads((data / "ResourceDatabase.json").read_text())
                if database[asset_id("colors")]["name"] != "Test/Renamed":
                    raise RuntimeError("Export lost the declared shader name")
            requirements = json.loads((data / "GameConfig.json").read_text())["shaderRequirements"]
            programs = requirements["programs"]
            unlit = dict(uniformBlockBytes=16, sampledImages=1)
            colors = dict(uniformBlockBytes=16, sampledImages=0)
            if (requirements["vulkan"] != "1.3" or programs["Shaders/Unlit.lssbin"] != unlit or
                    programs[f"Shaders/{asset_id('colors')}.lssbin"] != colors or "Shaders/Gizmos.lssbin" not in programs):
                raise RuntimeError(f"Incorrect shader requirements in {mode}: {requirements}")
            for flag in ("smoke", "verify-scene"):
                run("W8-" + mode + "-" + flag, package, "--" + flag, "Player: 2 scenes", package / "RenderProbe.exe")

            if args.sweep and mode == "loose":
                shader = data / "Shaders/Error.lssbin"
                original = shader.read_bytes()
                try:
                    shader.write_bytes(original[:10])
                    run("W8-corrupt-shader", package, "--verify-scene", "Shaders/Error.lssbin",
                        package / "RenderProbe.exe", reject=True)
                finally:
                    shader.write_bytes(original)

    if args.pressure:
        for count in (1, 8, 32):
            name = f"W5-{count}"
            project = copy(name)
            pressure(project, count)
            if run(name + "-build", project, "--build-game", "Built "):
                package = project / "Builds/RenderProbe"
                run(name, package, "--verify-scene", "Player: 2 scenes", package / "RenderProbe.exe")

    if args.sweep:
        for action in ("repair", "clear"):
            project = copy("shader-" + action)
            save(project / "BuildSettings.json", dict(game=dict(product="RenderProbe", compressed=False,
                 scenes=["Assets/Scenes/Main.sc", "Assets/Scenes/Second.sc"])))
            path = project / "Project/Materials" / (asset_id("color-0") + ".material")
            saved = json.loads(path.read_text())
            missing = dict(saved, Shader=asset_id("lost-shader"))
            save(path, missing)
            original = digest(path)
            run("shader-missing-" + action, project, "--build-game", "Missing resource", reject=True)
            package = project / "Builds/RenderProbe"
            if digest(path) != original or package.exists():
                raise RuntimeError("Unresolved shader export changed inputs or published a build")
            resolved = saved if action == "repair" else dict(saved, Shader="Lightsteam/Unlit", Properties={})
            save(path, resolved)
            if run("shader-" + action, project, "--build-game", "Built "):
                exported = package / "Game_Data/Materials" / path.name
                if json.loads(exported.read_text()) != resolved:
                    raise RuntimeError("Unexpected exported shader or property values")
                run("shader-" + action + "-player", package, "--verify-scene", "Player: 2 scenes", package / "RenderProbe.exe")
        for name, message in [("inactive-ancestor", "main camera but is disabled"),
                              ("bad-index", "Mesh index out of range"),
                              ("changed-interface", "Material property type mismatch"),
                              ("invalid-vector", "Invalid material value")]:
            project = copy(name)
            if name == "inactive-ancestor":
                path = project / "Assets/Scenes/Main.sc"
                data = json.loads(path.read_text())
                data["GameObjects"][0]["Active"] = False
                save(path, data)
            elif name == "bad-index":
                cube = json.loads((project / "Packages/Primitives/cube.fbx.meta").read_text())
                path = project / cube["Model Meshes"][0]["Project Path"]
                mesh = bytearray(path.read_bytes())
                mesh[8:12] = bytes([255]) * 4
                path.write_bytes(mesh)
            else:
                path = project / "Project/Materials" / (asset_id("color-0") + ".material")
                data = json.loads(path.read_text())
                data["Properties"]["tint"] = 1 if name == "changed-interface" else [1, 0, 0]
                save(path, data)
            original = digest(path)
            run(name, project, "--build-game", message, reject=True)
            if digest(path) != original or (project / "Builds/RenderProbe").exists():
                raise RuntimeError("Rejected export modified input or published a build")

        for name, value, message in [("wrong-kind", asset_id("colors"), "Incorrect resource type"),
                                     ("missing", asset_id("gone"), "Missing resource")]:
            project = copy(name)
            path = project / "Assets/Scenes/Main.sc"
            data = json.loads(path.read_text())
            data["GameObjects"][2]["Components"][1]["Material Uuid"] = value
            save(path, data)
            original = digest(path)
            run("RND-008-" + name, project, "--build-game", message, reject=True)
            if digest(path) != original or (project / "Builds/RenderProbe").exists():
                raise RuntimeError("Rejected export changed the scene or published a build")
        for count in (255, 256, 257, 1024):
            for outside in (False, True):
                name = f"W2-{count}-{'culled' if outside else 'visible'}"
                project = copy(name)
                save(project / "Assets/Scenes/Main.sc", scene(project, count, outside))
                run(name, project, "--vulkan-scene", "Scene=1 and Game=1")
        for name, changes in [("W3", dict(alternate=True)), ("W4", dict(depth=24))]:
            project = copy(name)
            save(project / "Assets/Scenes/Main.sc", scene(project, 257, **changes))
            run(name, project, "--vulkan-scene", "Scene=1 and Game=1")
        for view in ("Scene", "Game"):
            project = copy("hidden-" + view)
            config = project / "Resources/config.xml"
            config.write_text(config.read_text().replace(f'<{view} value="true"', f'<{view} value="false"'))
            run("W6-hidden-" + view, project, "--vulkan-smoke", "Editor frames")

    for i in range(args.bench):
        for suffix, mode in [("", "present"), ("-render", "render")]:
            name = f"bench-{mode}-{i}"
            run(name, copy(name), "--vulkan-benchmark" + suffix, "BENCH," + mode, timing=True)
    if failures:
        raise SystemExit("Failed checks: " + ", ".join(failures))


if __name__ == "__main__":
    main()
