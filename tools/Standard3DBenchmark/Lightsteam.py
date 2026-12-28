"""Create and export a disposable editable Lightsteam project with the benchmark scenes."""
import json
import os
from pathlib import Path
import subprocess

from Player import Hidden
from Scenes import Identifier


def Save(path, value):
	path.parent.mkdir(exist_ok=True, parents=True)
	path.write_text(json.dumps(value, indent=2), encoding="utf-8")


def Read(path):
	return json.loads(path.read_text(encoding="utf-8-sig"))


def Run(command, folder, log):
	if "--vulkan-smoke" in command and b"LIGHTSTEAM_BENCHMARK_IMPORT" not in Path(command[0]).read_bytes():
		raise RuntimeError("The Release test build must support hidden benchmark import.")
	env = os.environ.copy()
	env["LIGHTSTEAM_BENCHMARK_IMPORT"] = "1"
	for key in ("LIGHTSTEAM_VK_VALIDATION", "LIGHTSTEAM_RENDER_TRACE", "VK_INSTANCE_LAYERS"):
		env.pop(key, None)
	with (folder / log).open("w") as stream:
		result = subprocess.run(command, cwd=folder, env=env, stdout=stream, stderr=subprocess.STDOUT,
			timeout=360, **Hidden())
	if result.returncode:
		error = folder / "Benchmark.error"
		details = error if error.exists() else folder / log
		output = details.read_text(encoding="utf-8", errors="replace")
		raise RuntimeError(f"{command[0]} returned {result.returncode}. {details}\n{output[-1200:]}")


def Node(root, name, pos, scale, component, rotation=(0, 0, 0)):
	transform = {"Type": 1, "UUID": Identifier(name + ".transform"), "Active": True,
		"Position": pos, "Rotation": rotation, "Scale": scale}
	return {"Name": name, "UUID": Identifier(name), "Parent_UUID": root,
		"Components": [transform, dict(component, UUID=Identifier(name + ".component"), Active=True)]}


def InitialScene():
	root = Identifier("Root")
	camera = dict(Type=4, Main_camera=True, Camera=dict(profile=0, fov=40, near=.1, far=60, samples=4,
		background=[.43, .62, .78, 1]))
	sun = dict(Type=8, Light=dict(type="Directional", intensity=2.4, shadows=True,
		shadowResolution=1024, shadowDistance=24, color=[1, .94, .85]))
	return [dict(Name="Scene", UUID=root, Components=[], Ambient=[.36, .4, .47]),
		Node(root, "Main Camera", [0, 2.85, 8], [1]*3, camera, (-11, 0, 0)),
		Node(root, "Directional Light", [0, 3, 0], [1]*3, sun, (50, -30, 0))]
