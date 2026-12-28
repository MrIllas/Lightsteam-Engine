"""Optional stress inputs for the analytical renderer tests."""
import math
from PIL import Image, ImageDraw

from Player import repo
from Scenes import Identifier


def Prepare(assets):
	# A deliberately asymmetric stripe catches projection mirroring and angle errors.
	mark = Image.new("RGBA", (256, 256), (255, 255, 255, 0))
	draw = ImageDraw.Draw(mark)
	draw.ellipse((6, 6, 249, 249), outline=(255, 255, 255, 255), width=7)
	draw.polygon([(49, 142), (135, 142), (135, 185), (206, 126), (135, 70), (135, 114), (49, 114)],
		fill=(255, 255, 255, 255))
	mark.save(assets / "Mark.png")

	detail = Image.new("RGBA", (128, 128))
	normals = Image.new("RGB", (128, 128))
	bake = Image.new("RGB", (128, 128))
	for y in range(128):
		for x in range(128):
			v = 127 + round(13 * math.sin(math.tau * (x+y)/16))
			detail.putpixel((x, y), (v, v, v, 255 if (x+y)//32 % 2 else 64))
			normals.putpixel((x, y), (128 + round(24 * math.sin(math.tau*x/16)), 128, 253))
			# Test E/pi irradiance and atlas offsets. The two halves encode opposing wall colors.
			t = min(1, max(0, ((x % 64) - 6) / 52))
			if x >= 64:
				t = 1 - t
			bake.putpixel((x, y), (round(45 - 30*t), 24, round(12 + 37*t)))
	detail.save(assets / "Detail.png")
	normals.save(assets / "DetailNormal.png")
	bake.save(assets / "Bake.png")

	templates = (repo / "Source/ShaderSurfaces.h").read_text(encoding="utf-8-sig")
	water = templates.split('waterTemplate = R"(', 1)[1].split(')";', 1)[0]
	(assets / "Water.shader").write_text(water.replace("Custom/NewShader", "Reference/Water"), encoding="utf-8")
	(assets / "Soft.shader").write_text('''Shader "Reference/Soft"
{
	Properties
	{
		color ("Tint", Color) = (1, 1, 1, 1)
		albedo ("Particle", 2D) = "white"
	}
	Blend SrcAlpha OneMinusSrcAlpha
	ZWrite Off
	Cull Off
	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"
	float4 color;
	Texture2D albedo;
	SamplerState sampler_albedo;
	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float4 sampleColor = albedo.Sample(sampler_albedo, input.uv) * color;
		sampleColor.a *= SoftIntersection(input.position, 0.62);
		return sampleColor;
	}
	ENDHLSL
}
''')


def Material(item, shader, props, asset):
	if item["kind"] == "Smoke":
		props.pop("metallic")
		props.pop("roughness")
		return asset("Soft.shader")
	if item["kind"] == "Water":
		props.pop("metallic")
		# Keep displacement fixed between runs. Sample the engine's own water template.
		props.update(waveHeight=.09, waveSpeed=0., wavelength=1.6, distortion=.025, shoreFade=.24)
		return asset("Water.shader")
	if item["kind"] == "PBR" and item["name"].endswith("-000-PBR"):
		props.update(useDetailColor=1., useDetailNormal=1., useDetailMask=1.,
			detailColor=asset("Detail.png"), detailNormal=asset("DetailNormal.png"),
			detailColorTransform=[32, 32, 0, 0], detailNormalTransform=[32, 32, 0, 0])
	return shader


def Mark(asset):
	return dict(Format=2, Name="Mark", UUID=Identifier("Mark"), Shader="Lightsteam/Decal",
		Properties=dict(color=[.97, .68, .2, .95], albedo=asset("Mark.png")), State={})


def ApplyScene(objects, name, asset, meta, node):
	camera = objects[1]["Components"][1]["Camera"]
	camera.update(overrideQuality=True, ambientOcclusion=1., occlusionRadius=.35, occlusionSamples=8)
	if name == "Stylized":
		camera["ambientOcclusion"] = 0.
	if name in ("Daylight", "Motion"):
		camera.update(overridePost=True, fogDensity=.026, fogHeight=.45, fogFalloff=.65,
			fogColor=[.39, .48, .61], temperature=.08, tint=-.02, toneMap=True, bloom=.12)
	if name in ("Interior", "Character"):
		# These are analytical fixtures to verify data delivery, not a production scene bake.
		objects[0]["LightProbes"] = dict(origin=[-4, -.1, -4], spacing=[8, 3.6, 6], size=[2, 2, 2],
			samples=[[.2, .084, .054], [.055, .103, .188]] * 4)
		# cube.fbx has six contiguous groups of four vertices. Keep the two original UV sets intact.
		coordinates = []
		for side in range(6):
			for u, v in ((0, 0), (0, 1), (1, 1), (1, 0)):
				coordinates.extend([(side % 3 + .1 + .8*u)/3, (side//3 + .1 + .8*v)/2])
		for index, obj in enumerate(objects[3:5]):
			obj["Components"][1]["Lightmap"] = dict(atlas=asset("Bake.png"), uv=2, coordinates=coordinates,
				transform=[.48, .98, .01 + .5*index, .01], gain=1)
	if name in ("Interior", "Motion", "Stylized"):
		model = meta("cube.fbx")
		mark = {"Type": 2, "Model Uuid": model["UUID"], "Mesh Uuid": model["Model Meshes"][0]["Uuid"],
			"Material Uuid": asset("Mark.material"), "Normals": 0, "Normals_Magnitude": .25}
		objects.append(node(objects[0]["UUID"], "Projection", [0, .04, 2.26], [1.65, .35, 1.65], mark))
