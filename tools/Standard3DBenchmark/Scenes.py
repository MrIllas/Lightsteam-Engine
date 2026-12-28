"""Fixed 60 Hz reference paths shared by the two native renderers."""
import math
import uuid


def Identifier(name):
	return str(uuid.uuid5(uuid.NAMESPACE_URL, "lightsteam/standard3d/" + name))


def Fixtures():
	# Animation uses a common lookup so neither runtime's frame rate changes the path.
	poses = []
	for frame in range(120):
		a = frame * math.tau / 120
		poses.append(dict(camera=.65*math.sin(a), move=2.8*math.sin(a),
			walk=2.1*math.cos(a) - .56, smoke=.16*math.cos(a), time=frame / 60))
	return dict(scenes=[], poses=poses, warmup=120, samples=600, captures=[0, 24, 30, 60, 90])
