"""Create a separate, scene-linked copy of a Vault benchmark project or project archive."""
import argparse
import shutil
import zipfile
from pathlib import Path

from Lightsteam import Read, Save
from Scenes import Identifier


lightingType = 23  # RESOURCE_TYPE::LIGHTING
environmentFields = ("skybox", "daylight", "fogDensity", "fogHeight", "fogFalloff", "fogColor")


def Asset(assets, identifier, kind):
	for meta in assets.rglob("*." + kind + ".meta"):
		if Read(meta)["UUID"] == identifier:
			return Read(meta.with_suffix(""))
	raise ValueError(f"Missing {kind} asset {identifier}")


def FromCamera(assets, nodes, camera):
	data = dict(version=1, followSun=False, ambient=nodes[0].get("Ambient", [.35, .37, .42]),
		daylight=camera.get("daylight", 0), skybox=camera.get("skybox", ""))
	for node in nodes:
		if any(c.get("Light", {}).get("type") == "Directional" for c in node["Components"]):
			data["sun"] = node["UUID"]
			break
	if data["skybox"]:
		sky = Asset(assets, data["skybox"], "skybox")
		# The original camera applied exposure to the visible panorama only.
		# Scene lighting applies it to indirect light as well.
		exposure = sky.get("exposure", 1) or 1
		for field in ("irradianceIntensity", "specularIntensity"):
			data[field] = sky.get(field, 0) / exposure
	return data


def Attach(project, scenePath, nodes, generated=False):
	"""Move the benchmark's main environment into its own lighting file."""
	assets = project / "Assets"
	root = nodes[0]
	cameras = [c for node in nodes for c in node["Components"] if "Camera" in c]
	main = next(c["Camera"] for c in cameras if c.get("Main_camera"))
	if root.get("Lighting"):
		data = Asset(assets, root["Lighting"], "lighting")
		if not generated:
			return False
	else:
		data = FromCamera(assets, nodes, main)
		# Keep secondary legacy cameras independent of the newly linked scene.
		for component in cameras:
			if component["Camera"] is not main:
				component["Camera"].setdefault("overrideEnvironment", True)
	for key in environmentFields:
		if key in main:
			data[key] = main[key]
			if not main.get("overrideEnvironment"):
				main.pop(key)
	path = scenePath.with_suffix(".lighting")
	relative = path.relative_to(project).as_posix()
	key = Identifier("environment/" + relative)
	meta = path.with_suffix(".lighting.meta")
	if path.exists() or meta.exists():
		if not generated or not meta.exists() or Read(meta)["UUID"] != key:
			raise FileExistsError(path)
	else:
		Save(meta, {"Asset Filepath": relative, "Project Filepath": "", "UUID": key,
			"Name": path.stem, "Version": "1", "Type": lightingType})
	Save(path, data)
	root["Lighting"] = key
	return True


def RefreshPlayer(scenePath, player):
	"""Refresh only the scene and its already-exported environment in a disposable build."""
	data = player / "Game_Data"
	scene = Read(scenePath)
	key = scene["GameObjects"][0]["Lighting"]
	database = Read(data / "ResourceDatabase.json")
	if key not in database or database[key]["path"] != f"Materials/{key}.lighting":
		raise ValueError("This player predates the lighting asset. Run a fresh export first.")
	values = Read(scenePath.with_suffix(".lighting"))
	path = data / database[key]["path"]
	Save(path, {**Read(path), **values})
	shutil.copy2(scenePath, data / "Scenes" / scenePath.name)


def Copy(source, destination):
	if destination.exists() or destination.is_relative_to(source):
		raise ValueError("Choose a fresh output folder outside the original project")
	if source.is_file() and zipfile.is_zipfile(source):
		with zipfile.ZipFile(source) as archive:
			for name in archive.namelist():
				if not (destination / name).resolve().is_relative_to(destination):
					raise ValueError("Archive entry outside project folder")
			archive.extractall(destination)
	elif (source / "project.lightsteam").is_file():
		destination.mkdir(parents=True)
		for name in ("Assets", "Resources"):
			shutil.copytree(source / name, destination / name)
		for name in ("BuildSettings.json", "project.lightsteam", "imgui.ini", "Path.json"):
			if (source / name).is_file():
				shutil.copy2(source / name, destination / name)
	else:
		raise ValueError("Expected a Vault project or its ZIP archive")
	projects = sorted(marker.parent for marker in destination.rglob("project.lightsteam"))
	if not projects:
		raise ValueError("Missing project.lightsteam")
	for project in projects:
		for path in sorted((project / "Assets").rglob("*.sc")):
			document = Read(path)
			if Attach(project, path, document["GameObjects"]):
				Save(path, document)
			print(path.relative_to(destination), document["GameObjects"][0]["Lighting"])


if __name__ == "__main__":
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("source", type=Path)
	parser.add_argument("destination", type=Path)
	args = parser.parse_args()
	Copy(args.source.resolve(), args.destination.resolve())
