using System;
using System.Collections;
using System.IO;
using System.Linq;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;
using UnityEngine.Profiling;
using Clock = System.Diagnostics.Stopwatch;

[Serializable]
public class Geometry
{
	public string name, shape, kind, motion;
	public float[] pos, scale, color;
	public float metal, rough;
}

[Serializable]
public class ReferenceScene
{
	public string name;
	public Geometry[] items;
}

[Serializable]
public class ReferencePose
{
	public float camera, move, walk, smoke, time;
}

[Serializable]
public class Fixture
{
	public ReferenceScene[] scenes;
	public ReferencePose[] poses;
	public int[] captures;
	public int samples, warmup;
}

[Serializable]
public class ReferenceTiming
{
	public string scene, device, graphics, unity, pipeline, renderingMode;
	public int samples, warmup, msaa, over16ms;
	public double medianMs, p95Ms, p99Ms, maxMs, meanMs, fps;
	public long allocatedBytes;
}

public class Reference : MonoBehaviour
{
	public TextAsset fixture;
	public Camera view;
	public GameObject[] worlds;
	public AnimationClip run;
	public string pipeline;
	public string renderingMode;
	public Transform actor;
	public GameObject character;
	public Transform ball;
	public Transform[] smoke;
	private Vector3[] smokeOrigin;

	IEnumerator Start()
	{
		var runBenchmark = Measure();
		for (;;)
		{
			try
			{
				if (!runBenchmark.MoveNext()) break;
			}
			catch (Exception error)
			{
				Debug.LogException(error);
				Application.Quit(1);
				yield break;
			}
			yield return null;
		}
		Application.Quit(0);
	}

	IEnumerator Measure()
	{
		Application.targetFrameRate = -1;
		if (GraphicsSettings.currentRenderPipeline is not UniversalRenderPipelineAsset urp ||
			QualitySettings.activeColorSpace != ColorSpace.Linear || renderingMode != "ForwardPlus")
			throw new InvalidOperationException("Expected URP Forward+ and linear color");
		var config = JsonUtility.FromJson<Fixture>(fixture.text);
		var output = Environment.GetEnvironmentVariable("LIGHTSTEAM_REFERENCE");
		Directory.CreateDirectory(output);
		var target = new RenderTexture(1920, 1080, 24, RenderTextureFormat.ARGB32, RenderTextureReadWrite.sRGB);
		target.antiAliasing = urp.msaaSampleCount;
		target.Create();
		if (!target.IsCreated() || target.antiAliasing != 4) throw new InvalidOperationException("MSAA4 unavailable");
		var image = new Texture2D(1920, 1080, TextureFormat.RGBA32, false, false);
		var request = new UniversalRenderPipeline.SingleCameraRequest { destination = target };
		smokeOrigin = smoke.Select(node => node.position).ToArray();
		for (int i = 0; i < worlds.Length; ++i)
		{
			foreach (var world in worlds) world.SetActive(false);
			worlds[i].SetActive(true);
			var label = config.scenes[i].name;
			void Draw(int frame)
			{
				int index = frame % config.poses.Length;
				Apply(label, config.poses[index], index);
				RenderPipeline.SubmitRenderRequest(view, request);
			}

			for (int j = 0; j < config.warmup; j++)
			{
				Draw(j);
				yield return null;
			}
			Read(target, image);
			var times = new double[config.samples];
			var stopwatch = Clock.StartNew();
			double previous = 0;
			for (int j = 0; j < times.Length; ++j)
			{
				Draw(j);
				yield return null;
				double now = stopwatch.Elapsed.TotalMilliseconds;
				times[j] = now - previous;
				previous = now;
			}
			// Synchronize the last submission. Report the final readback only in the mean.
			Read(target, image);
			double total = stopwatch.Elapsed.TotalMilliseconds;
			Array.Sort(times);
			double Percentile(double p) => times[(int)Math.Ceiling(p * times.Length) - 1];
			var timing = new ReferenceTiming
			{
				scene = label, device = SystemInfo.graphicsDeviceName, graphics = SystemInfo.graphicsDeviceVersion,
				unity = Application.unityVersion, pipeline = pipeline, renderingMode = renderingMode,
				samples = times.Length, warmup = config.warmup, msaa = target.antiAliasing,
				medianMs = Percentile(.5), p95Ms = Percentile(.95), p99Ms = Percentile(.99), maxMs = times.Last(),
				over16ms = times.Count(milliseconds => milliseconds > 1000.0 / 60),
				meanMs = total / times.Length, fps = 1000 * times.Length / total,
				allocatedBytes = Profiler.GetTotalAllocatedMemoryLong()
			};
			File.WriteAllText(Path.Combine(output, label + ".json"), JsonUtility.ToJson(timing, true));
			for (int j = 0; j <= config.captures.Last(); ++j)
			{
				Draw(j);
				yield return null;
				if (Array.IndexOf(config.captures, j) < 0) continue;
				Read(target, image);
				File.WriteAllBytes(Path.Combine(output, $"{label}-{j}.png"), image.EncodeToPNG());
			}
		}
		target.Release();
		Destroy(target);
		Destroy(image);
	}

	static void Read(RenderTexture target, Texture2D image)
	{
		var previous = RenderTexture.active;
		var resolved = RenderTexture.GetTemporary(target.width, target.height, 0, target.format, RenderTextureReadWrite.sRGB);
		Graphics.Blit(target, resolved);
		RenderTexture.active = resolved;
		image.ReadPixels(new Rect(0, 0, target.width, target.height), 0, 0);
		RenderTexture.active = previous;
		RenderTexture.ReleaseTemporary(resolved);
	}

	void Apply(string label, ReferencePose pose, int frame)
	{
		view.transform.position = new Vector3(pose.camera + (label == "Motion" && frame >= 60 ? 1 : 0), 2.85f, -8);
		if (label == "Motion") ball.position = new Vector3(pose.move, .75f, -.85f);
		if (label == "Water")
		{
			for (int i = 0; i < smoke.Length; ++i) smoke[i].position = smokeOrigin[i] + Vector3.up * pose.smoke;
		}
		if (label == "Character")
		{
			run.SampleAnimation(character, pose.time % run.length);
			actor.position = new Vector3(0, 0, -pose.walk);
		}
	}
}
