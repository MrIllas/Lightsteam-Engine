"""Verify that a Vault scene survives full and partial loss of generated mesh caches."""
import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile
import uuid

from Lightsteam import Read, Run, Save
from Player import repo


def Snapshot(project):
	meshes = {}
	authored = {}
	for path in (project / "Assets").rglob("*"):
		if path.suffix == ".meta":
			meta = Read(path)
			for index, mesh in enumerate(meta.get("Model Meshes", [])):
				key = mesh["Uuid"]
				cache = mesh["Project Path"]
				if key in meshes or cache != f"Project/Meshes/{key}.mh":
					raise ValueError("Unexpected mesh record " + key)
				meshes[key] = (path.relative_to(project), cache, index)
		elif path.suffix in (".material", ".sc", ".lighting", ".skybox"):
			authored[path.relative_to(project)] = Read(path)
	return meshes, authored


def Verify(project, expected):
	meshes, authored = Snapshot(project)
	if meshes != expected[0]:
		raise RuntimeError(f"Reimport changed mesh IDs or added duplicate slots. Expected {len(expected[0])}, found {len(meshes)}.")
	if authored != expected[1]:
		changed = [path for path in authored.keys() | expected[1].keys() if authored.get(path) != expected[1].get(path)]
		raise RuntimeError(f"Authored materials or scenes changed while rebuilding caches: {changed}")
	for key, (_, cache, _) in meshes.items():
		path = project / cache
		if path.parent != project / "Project/Meshes" or path.stat().st_size <= 20:
			raise RuntimeError("Missing or short cache for " + key)


def Check(source, runner):
	if b"LIGHTSTEAM_BENCHMARK_IMPORT" not in runner.read_bytes():
		raise RuntimeError("Build the hidden editor tests first")
	snapshot = Snapshot(source)
	if not snapshot[0]:
		raise ValueError("Expected a scene project with imported meshes")
	with tempfile.TemporaryDirectory(prefix="ls-reimport-") as work:
		# Use an independent test host. Its scratch directory and editor preferences
		# must not depend on other suites that have run in the same build folder.
		binaries = Path(work) / "Host"
		shutil.copytree(runner.parent, binaries,
			ignore=shutil.ignore_patterns("Scratch", "Preferences", "*.pdb", "*.lib"))
		runner = binaries / runner.name
		project = Path(work) / "Clone"
		project.mkdir()
		for folder in ("Assets", "Resources"):
			shutil.copytree(source / folder, project / folder)
		for filename in ("BuildSettings.json", "project.lightsteam", "imgui.ini"):
			shutil.copy2(source / filename, project)
		Run([runner, "--vulkan-smoke"], project, "import.log")
		Verify(project, snapshot)
		print("Full cache rebuild preserved", len(snapshot[0]), "mesh IDs and", len(snapshot[1]), "authored files")
		# Remove one generated child while keeping its parent .mdl in this temporary copy.
		parent, cache, _ = next(iter(snapshot[0].values()))
		mesh = project / cache
		if mesh.resolve().parent != project.resolve() / "Project/Meshes":
			raise ValueError("Unexpected cache location")
		# A per-model material edit in the disposable copy must also survive recovery.
		material = parent.with_name(parent.with_suffix("").stem + "_Material_0.material")
		if material in snapshot[1]:
			props = snapshot[1][material]["Properties"]
			if "roughness" in props:
				props["roughness"] = .283
				Save(project / material, snapshot[1][material])
		digest = hashlib.sha256(mesh.read_bytes()).digest()
		mesh.unlink()
		Run([runner, "--vulkan-smoke"], project, "child.log")
		Verify(project, snapshot)
		if digest != hashlib.sha256(mesh.read_bytes()).digest():
			raise RuntimeError("Rebuilt mesh differs")
		# Older rebuilds appended a new mesh list after the original scene references.
		metadata = Read(project / parent)
		for _ in range(len(metadata["Model Meshes"])):
			key = str(uuid.uuid4())
			metadata["Model Meshes"].append({"Uuid": key, "Project Path": f"Project/Meshes/{key}.mh"})
		Save(project / parent, metadata)
		Run([runner, "--vulkan-smoke"], project, "stale.log")
		Verify(project, snapshot)
		Run([runner, "--build-game"], project, "export.log")
		print("Partial rebuild restored the same mesh bytes and recovered stale import slots. Player export passed.")


if __name__ == "__main__":
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("project", type=Path)
	parser.add_argument("--build", type=Path, default=repo / "Tests/Build")
	args = parser.parse_args()
	Check(args.project.resolve(), args.build.resolve() / "Release/x64/LightsteamTests.exe")
