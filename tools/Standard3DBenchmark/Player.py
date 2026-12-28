"""Build a benchmark driver against an existing private Release test build."""
from pathlib import Path
import os
import subprocess
from xml.sax.saxutils import escape


here = Path(__file__).resolve().parent
repo = here.parents[1]


def Hidden():
	startup = subprocess.STARTUPINFO()
	startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
	startup.wShowWindow = subprocess.SW_HIDE
	return dict(startupinfo=startup, creationflags=subprocess.CREATE_NO_WINDOW)


def Compile(work, build):
	source = build / "Workspace/Source"
	if not source.is_dir():
		source = build / "Source"
	out = build / "Release/x64"
	for name in ("LightsteamCore.lib", "LightsteamJolt.lib"):
		if not (out / name).is_file():
			raise RuntimeError(f"Run python Tests/Build.py Release first. Missing {out / name}")
	work.mkdir(parents=True, exist_ok=True)
	vswhere = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
	msbuild = subprocess.check_output([vswhere, "-latest", "-products", "*", "-requires",
		"Microsoft.Component.MSBuild", "-find", r"MSBuild\Current\Bin\amd64\MSBuild.exe", "-utf8"],
		encoding="utf-8").splitlines()[0]
	# Reuse the same compiler, ABI, runtime and link flags. Keep build output isolated.
	external = source / "External"
	if not external.exists():
		external = repo / "Source/External"
	props = (source / "Lightsteam.props").read_text(encoding="utf-8")
	props = props.replace("$(MSBuildThisFileDirectory)External", escape(str(external)))
	props = props.replace("<AdditionalIncludeDirectories>", f"<AdditionalIncludeDirectories>{escape(str(source))};{escape(str(external.parent))};")
	props = props.replace("<AdditionalDependencies>$(OutDir)LightsteamCore.lib;$(OutDir)LightsteamJolt.lib;",
		f"<AdditionalDependencies>{escape(str(out / 'LightsteamCore.lib'))};{escape(str(out / 'LightsteamJolt.lib'))};")
	(work / "Lightsteam.props").write_text(props, encoding="utf-8")
	project = (source / "LightsteamPlayer.vcxproj").read_text(encoding="utf-8")
	project = project.replace('Include="PlayerMain.cpp"', f'Include="{escape(str(here / "StandardPlayer.cpp"))}"')
	project = "\n".join(line for line in project.splitlines()
		if "ProjectReference" not in line and "LightsteamRuntime.targets" not in line)
	(work / "StandardPlayer.vcxproj").write_text(project, encoding="utf-8")
	subprocess.run([msbuild, work / "StandardPlayer.vcxproj", "/nr:false", "/nologo", "/v:minimal",
		"/p:Platform=x64", "/p:Configuration=Release", f"/p:LightsteamBuildRoot={work}"], cwd=work, check=True, **Hidden())
	return work / "Release/x64/LightsteamPlayer.exe"
