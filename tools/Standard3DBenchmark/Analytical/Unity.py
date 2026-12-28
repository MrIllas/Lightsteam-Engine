"""Build Unity's reference in a dedicated project using the installed editor's own URP."""
from pathlib import Path
import json
import os
import shutil
import subprocess

from Player import Hidden, repo
from Analytical.Geometry import Textures

here = Path(__file__).resolve().parent


def Prepare(project, fixture, unity):
	version = unity.parents[1].name
	urp = unity.parent / "Data/Resources/PackageManager/BuiltInPackages/com.unity.render-pipelines.universal"
	package = json.loads((urp / "package.json").read_text(encoding="utf-8-sig"))
	dependencies = {"com.unity.modules." + name: "1.0.0" for name in
		("physics", "imageconversion", "jsonserialize", "animation")}
	dependencies["com.unity.render-pipelines.universal"] = package["version"]
	assets = project / "Assets"
	for folder in (assets / "Editor", project / "Packages", project / "ProjectSettings"):
		folder.mkdir(parents=True, exist_ok=True)
	(project / "Packages/manifest.json").write_text(json.dumps(dict(dependencies=dependencies)), encoding="utf-8")
	(project / "ProjectSettings/ProjectVersion.txt").write_text("m_EditorVersion: " + version + "\n")
	(assets / "Fixtures.json").write_text(json.dumps(fixture), encoding="utf-8")
	Textures(assets)
	for name in ("cube.fbx", "uvSphere.fbx", "quad.fbx"):
		shutil.copy2(repo / "Resources/Meshes/Primitives" / name, assets)
	shutil.copy2(repo / "Resources/Ember/Animations/Run.fbx", assets)
	shutil.copy2(repo / "Resources/Ember/Textures/Ember_Diffuse.png", assets)
	shutil.copy2(here / "Reference.cs", assets)
	shutil.copy2(here / "Bands.shader", assets)
	shutil.copy2(here / "ReferenceBuild.cs", assets / "Editor")


def Measure(project, fixture, unity):
	Prepare(project, fixture, unity)
	subprocess.run([unity, "-projectPath", project, "-batchmode", "-nographics", "-quit",
		"-logFile", project / "build.log", "-executeMethod", "ReferenceBuild.Create"],
		check=True, timeout=1800, **Hidden())
	target = project / "Reference"
	env = os.environ.copy()
	env["LIGHTSTEAM_REFERENCE"] = str(target)
	subprocess.run([project / "Build/Reference.exe", "-batchmode", "-force-vulkan",
		"-logFile", project / "play.log"], cwd=project, env=env, check=True, timeout=420, **Hidden())
	return target
