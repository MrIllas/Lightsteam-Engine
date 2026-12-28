"""Sunlit apothecary using the owner's Eternal Temple desktop meshes and materials."""

from pathlib import PurePosixPath


pack = PurePosixPath("Eternal Temple")
source = pack / "Eternal Temple PC Linear 1.5/Eternal Temple/Source_FBX"
textures = pack / "Eternal Temple/Textures"
Panorama = "Corals/Corals/__CubemapsShaders/sunset 1.hdr"
Sky = dict(rotation=-7, exposure=1.45, irradianceIntensity=.62, specularIntensity=.9)


def Surface(name, roughness, normal=True, **properties):
	properties["roughness"] = roughness
	diffuse = textures / (name + "_diffuse.psd")
	normals = textures / (name + "_normal.png")
	return str(diffuse), str(normals) if normal else None, properties


Materials = {
	"CarvedStone": Surface("Atlas_Buildings_01", .68, normalScale=.78),
	"Paving": Surface("Temple_Floor_Indoor_01", .57, normalScale=.85),
	"Oak": Surface("Wood_01", .54),
	"Clay": Surface("Props_01", .43),
	"Tableware": Surface("Props_02", .39, emission=[4., 3., 1.7, 1],
		emissionMap=str(textures / "Props_02_emission.png")),
	"Medicine": Surface("Potions_01", .22, normal=False),
	"Lantern": Surface("Temple_Lanterns_01", .34, metallic=.28, emission=[2.6, 1.78, .85, 1],
		emissionMap=str(textures / "Temple_Lanterns_01_emission.psd")),
	"Ivy": Surface("Ivy_01", .78, cutoff=.39, normalScale=.68),
	"Leaves": Surface("Tree_Leaves_01", .75, cutoff=.38, normalScale=.58),
	"Bark": Surface("Tree_Trunk_01", .84),
	"Balustrade": Surface("Temple_Railing_01", .69),
}

# Each entry selects the original high-detail mesh slots in the FBX. Some models
# put their cheaper geometry before the two parts of the full-resolution mesh.
Bindings = {
	"Building_Floor_01": ["Paving"],
	"Building_Entrance_02": ["CarvedStone", "CarvedStone"],
	"Window_Segment_04": ["CarvedStone", "CarvedStone"],
	"Building_Column_01": [None, None, "CarvedStone", "CarvedStone"],
	"Wall_Decorated_02": ["CarvedStone"],
	"Ceiling_4x4_01": ["CarvedStone"],
	"Lantern_03": ["Lantern"],
	"Lantern_02": ["Lantern"],
	"Ivy_02": ["Ivy"],
	"Ivy_08": ["Ivy"],
	"Bush_01": [None, None, "Leaves"],
	"Tree_01": ["Bark", "Bark", "Leaves"],
	"Railing_01": [None, None, "Balustrade"],
}
Models = {name: str(source / (name + ".fbx")) for name in Bindings}
props = {
	"Table_03": ["Oak", "Tableware", "Medicine"],
	"Table_04": ["Oak", "Tableware", "Clay"],
	"Chair_04": ["Oak"],
	"Bench_01": ["Oak"],
	"Cupboard_04": ["Oak", "Tableware", "Medicine", "Clay"],
	"Cupboard_12": ["Oak", "Clay", "Medicine", "Tableware"],
	"Pot_01": ["Tableware"],
	"Jugs_03": ["Clay"],
	"Barrel_01": ["Clay"],
	"Baskets_01": ["Clay"],
}
Bindings.update(props)
Models.update({name: str(source / "Props" / (name + ".fbx")) for name in props})


def Build(scene, Place, Point):
	view = scene[1]["Components"]
	view[0].update(Position=[0, 1.65, 4.5], Rotation=[-6.7, 2.8, 0])
	view[1]["Camera"].update(fov=47, near=.075, far=75, samples=4,
		overrideQuality=True, ambientOcclusion=1.28, occlusionRadius=.33, occlusionSamples=12,
		overridePost=True, toneMap=True, exposure=.32, bloom=.18, bloomThreshold=1.15,
		fogDensity=.005, fogHeight=.12, fogFalloff=.33, fogColor=[.52, .66, .76])
	sun = scene[2]["Components"]
	sun[0]["Rotation"] = [25, 68, 0]
	sun[1]["Light"].update(intensity=5.1, color=[1, .903, .773], shadowDistance=22,
		shadowResolution=1024, shadowNormalBias=.008, shadowBias=.0005)

	# Assimp returns this pack's 6 m modules at 0.06 units. Scale all props and
	# walls together so the camera, light ranges and occlusion radius use metres.
	def Set(name, x, y, z, yaw=0, size=1):
		Place(name, x, y, z, yaw=yaw, scale=100 * size)

	for z in (0, 6):
		Set("Building_Floor_01", 0, 0, z)
		Set("Window_Segment_04" if z else "Building_Entrance_02", -3, 0, z)
		Set("Wall_Decorated_02", 3, -.65, z, 180)
		Set("Ceiling_4x4_01", 0, 3.82, z)
	Set("Building_Entrance_02", 0, 0, -3, 90)
	for x in (-3, 3):
		for z in (-3, 3):
			Set("Building_Column_01", x, 0, z)

	# A stocked bench by the window, an open aisle, then the counter and shelves.
	Set("Table_03", -.6, -.006, .3, -13, .96)
	Set("Chair_04", -.43, -.005, 1.27, -22, .82)
	Set("Chair_04", -1.87, -.005, -.32, 54, .77)
	Set("Cupboard_12", 2.03, 0, -.87, 180, .91)
	Set("Cupboard_04", 2.04, 0, 1.14, 180, .87)
	Set("Table_04", -1.76, 0, -1.76, 82, .72)
	# The lowest jug in this grouped mesh extends 4.3 cm below its neighbours at full scale.
	Set("Jugs_03", 1.14, -.022, -.65, 20, .5)
	Set("Pot_01", 1.46, 0, 1.32, 7, .45)
	Set("Bench_01", -2.05, 0, 1.74, 90, .77)
	Set("Barrel_01", -1.5, 0, 2.41, 5, .76)
	Set("Baskets_01", 1.38, 0, 2.23, -8, .43)
	Set("Ivy_02", -2.29, 1.64, .07, 0, .85)
	Set("Ivy_08", 1.65, 2.04, -.05, 180, .34)
	Set("Ivy_02", 1.48, 2.05, -2.2, 90, .72)
	Set("Ivy_08", -1.64, 1.67, -2.28, 90, .56)
	Set("Lantern_02", 1.33, 0, .49, -30, .66)
	Point(1.25, 1.12, .5, [1, .64, .31], 2.6, 3.6)
	candle = Point(-.79, 1.17, .51, [1, .696, .36], .81, 2.5)
	window = Point(-2.38, 2.3, .46, [.58, .77, 1], 6.8, 5.2)
	for light in (candle, window):
		light["Components"][1]["Light"].update(shadows=True, shadowResolution=512,
			shadowDistance=12, shadowNormalBias=.008, shadowBias=.00035)

	# The courtyard is real geometry beyond the doorway, visible during the pan.
	for x in (-6, 0, 6):
		Set("Building_Floor_01", x, -.015, -6)
		Set("Railing_01", x, -.9, -8.67, 90)
	Set("Building_Floor_01", -6, -.015, 0)
	Set("Railing_01", -5, -.9, 0)
	Set("Lantern_03", -.78, 0, -6.03, 20, .71)
	Set("Bush_01", -4.54, -.13, -1.38, 22, .72)
	Set("Bush_01", -6.73, -.25, -5.46, 72, 1.48)
	Set("Building_Floor_01", 0, -.54, -12)
	Set("Building_Entrance_02", -.75, -.57, -13.46, 90, 1.08)
	Set("Ivy_08", .31, .75, -12.64, 90, .69)
	Set("Tree_01", -3.72, -2.21, -11.04, -51, 1.17)
	Set("Tree_01", 4.12, -1.69, -8.64, 64, 1.19)
	Set("Tree_01", -6.41, -1.76, -3.35, 122, 1.15)
	Set("Tree_01", -2.7, -2.2, -17.32, 83, .91)
	Set("Bush_01", .2, -.42, -15.36, 8, 1.3)
	Set("Bush_01", -1.91, -.32, -5.15, -20, .79)
	Set("Bush_01", 2.2, -.23, -4.86, 45, .6)
	Set("Bush_01", -.16, -.26, -8.16, -12, .48)
