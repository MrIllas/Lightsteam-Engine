using System.Collections;
using System.Diagnostics;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

[assembly: InternalsVisibleTo("Lightsteam.Tools")]
namespace Lightsteam;

internal static unsafe partial class NativeBridge
{
	static readonly Lazy<Func<JsonObject, JsonNode>> extension = new(() =>
	{
		var dir = Path.Combine(Path.GetDirectoryName(typeof(Behaviour).Assembly.Location)!, "../ScriptTools");
		var context = AssemblyLoadContext.GetLoadContext(typeof(Behaviour).Assembly);
		context.Resolving += (c, n) =>
		{
			var path = Path.Combine(dir, n.Name + ".dll");
			return File.Exists(path) ? c.LoadFromAssemblyPath(Path.GetFullPath(path)) : null;
		};
		return context.LoadFromAssemblyName(new AssemblyName("Lightsteam.Tools"))
			.GetType("Lightsteam.Tools.Compiler", true).GetMethod("Run").CreateDelegate<Func<JsonObject, JsonNode>>();
	});

	[UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
	public static nint InvokeV2(nint text, nint callbacks, nint current)
	{
		try
		{
			if (current != 0)
			{
				api = (Api*)callbacks;
				frame = (Frame*)current;
				frame->GameGizmos = Session.RunFrame(frame) ? 1 : 0;
				return 0;
			}
			var request = JsonNode.Parse(Marshal.PtrToStringUTF8(text)).AsObject();
			JsonNode result;
			if (request.ContainsKey("tool"))
				result = extension.Value(request);
			else
			{
				api = (Api*)callbacks;
				result = Session.Run(request);
			}
			return Marshal.StringToCoTaskMemUTF8(result?.ToJsonString() ?? "{}");
		}
		catch (Exception e)
		{
			return Marshal.StringToCoTaskMemUTF8(new JsonObject { ["exception"] = e.ToString() }.ToJsonString());
		}
		finally { api = null; frame = null; pointer = motion = null; }
	}
}

internal sealed class GameContext() : AssemblyLoadContext(isCollectible: true)
{
	protected override Assembly Load(AssemblyName name) =>
		name.Name == "Lightsteam" ? typeof(Behaviour).Assembly : null;
	internal Assembly Read(string path)
	{
		using var dll = new MemoryStream(File.ReadAllBytes(path));
		var symbols = Path.ChangeExtension(path, "pdb");
		using var pdb = File.Exists(symbols) ? new MemoryStream(File.ReadAllBytes(symbols)) : null;
		return LoadFromStream(dll, pdb);
	}
}

internal static class Fields
{
	static readonly ConditionalWeakTable<Type, FieldInfo[]> fields = new();
	internal static FieldInfo[] Of(Type t) => fields.GetValue(t, static key => Discover(key).ToArray());
	static IEnumerable<FieldInfo> Discover(Type t)
	{
		for (; t != typeof(Behaviour) && t != null; t = t.BaseType)
		{
			foreach (var f in t.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
			{
				if (!f.IsInitOnly && (f.IsPublic || f.IsDefined(typeof(SerializeFieldAttribute))))
					yield return f;
			}
		}
	}
	internal static Type Element(Type t) => t.IsArray && t.GetArrayRank() == 1 ? t.GetElementType() :
		t.IsGenericType && t.GetGenericTypeDefinition() == typeof(List<>) ? t.GetGenericArguments()[0] : null;
	// Computed properties cannot be written and are not stored.
	internal static IEnumerable<PropertyInfo> Parts(Type t) =>
		t.GetProperties(BindingFlags.Instance | BindingFlags.Public).Where(p => p.CanWrite);
	internal static string Name(Type t) => Element(t) is Type e ?
		(t.IsArray ? Name(e) + "[]" : "List<" + Name(e) + ">") : t.FullName;
	internal static string Kind(Type t)
	{
		if (Element(t) != null)
			return "collection";
		if (t.IsEnum)
			return "enum";
		if (t == typeof(string))
			return "string";
		if (t == typeof(bool))
			return "bool";
		if (t == typeof(GameObject))
			return "object";
		if (t.IsSubclassOf(typeof(Resource)) || t == typeof(Resource))
			return "resource";
		if (typeof(Behaviour).IsAssignableFrom(t))
			return "script";
		if (typeof(Component).IsAssignableFrom(t))
			return "component";
		if (t == typeof(Vector2) || t == typeof(Vector3) || t == typeof(Vector4) || t == typeof(Quaternion) || t == typeof(Color) ||
			t == typeof(Rect) || t == typeof(Vector2Int) || t == typeof(Vector3Int))
			return "vector";
		if (t == typeof(Bounds))
			return "group";
		if (t == typeof(AnimationCurve))
			return "curve";
		return Type.GetTypeCode(t) is >= TypeCode.SByte and <= TypeCode.Decimal ? "number" : "unsupported";
	}

	internal static JsonNode Encode(object value, Type t, bool live = false)
	{
		if (value == null)
			return null;
		if (Element(t) is Type e)
		{
			var array = new JsonArray();
			foreach (var item in (IEnumerable)value)
			{
				array.Add(Encode(item, e, live));
			}
			return array;
		}
		if (live && value is Component { IsValid: false } or GameObject { IsValid: false })
			return null;
		// Never feed user types to process-wide serializer caches.
		return value switch
		{
			Enum v => v.ToString(),
			GameObject go => go.Id,
			Behaviour b => b.InstanceId,
			Collider or Joint or AudioSource => ((Component)value).token,
			Component c => c.owner?.Id,
			Resource r => r.Id,
			_ => Kind(t) == "unsupported" ? null : JsonSerializer.SerializeToNode(value, t)
		};
	}

	internal static object Decode(JsonNode n, Type t)
	{
		if (n == null)
			return null;
		if (Element(t) is Type e)
		{
			var data = n.AsArray();
			IList list = t.IsArray ? Array.CreateInstance(e, data.Count) : (IList)Activator.CreateInstance(t);
			for (int i = 0; i < data.Count; i++)
			{
				var value = Decode(data[i], e);
				if (t.IsArray)
					list[i] = value;
				else
					list.Add(value);
			}
			return list;
		}
		return Kind(t) switch
		{
			"enum" => Enum.Parse(t, (string)n),
			"object" => GameObject.FindById((string)n),
			"component" when Entries.Contains(t) => Entries.Find(t, (string)n),
			"component" => GameObject.FindById((string)n)?.Resolve(t),
			"script" => Session.Live.SingleOrDefault(b => b.InstanceId == (string)n && t.IsInstanceOfType(b)),
			"resource" => t == typeof(Texture) ? Texture.Find((string)n) : t == typeof(Mesh) ? Mesh.Find((string)n) : Resource.Find((string)n),
			"unsupported" => throw new InvalidDataException("Unsupported type " + Name(t)),
			_ => n.Deserialize(t)
		};
	}
	internal static void Bind(Behaviour b, JsonObject fields)
	{
		var byName = Of(b.GetType()).ToDictionary(f => f.Name);
		foreach (var (key, item) in fields)
		{
			try
			{
				if (!byName.TryGetValue(key, out var f) || Name(f.FieldType) != (string)item["type"])
				{
					throw new InvalidDataException("Missing or incompatible field");
				}
				var v = Decode(item["value"], f.FieldType);
				if (v == null && item["value"] != null)
					throw new InvalidDataException("Broken reference");
				f.SetValue(b, v);
			}
			catch (Exception ex) { Debug.Warning($"{b.InstanceId}.{key}: {ex.Message}. Saved data retained."); }
		}
	}
}

internal static partial class Session
{
	static GameContext context;
	static Assembly game;
	static Dictionary<string, string> assetIds;
	static WeakReference released;
	internal static long Generation;
	internal static readonly List<Behaviour> Live = [];
	static bool quitting, editor;
	internal static bool Preview => previewPath != null;
	internal static bool Standalone => !editor && !Preview && game != null;
	static string[] layers;
	internal static string[] Layers => layers ??= NativeBridge.Call("layers").Deserialize<string[]>();
	static string previewPath, editingOwner;
	static readonly List<(string Type, string Owner, JsonArray Commands)> stepDrawings = new();
	static JsonArray stepBuffer = new();
	static JsonObject transformChanges;

	internal static bool StageTransform(string id, string op, JsonNode value)
	{
		if (previewPath == null)
			return false;
		if (id != editingOwner || op is not ("world" or "position" or "rotation" or "orientation" or "euler" or "scale"))
		{
			throw new InvalidOperationException("Edit gizmos may only change their own transform and serialized fields.");
		}
		transformChanges[op] = value;
		return true;
	}

	static void Draw(Behaviour b, Action callback, string phase)
	{
		if (phase == nameof(Behaviour.OnDrawGameGizmos) ? b.gameGizmoFailed : b.gizmoFailed)
			return;
		if (callback.Method.DeclaringType == typeof(Behaviour))
			return;
		Invoke(b, () =>
		{
			bool editing = previewPath != null;
			var before = new Dictionary<FieldInfo, JsonNode>();
			if (editing)
			{
				editingOwner = b.owner.Id;
				transformChanges = new JsonObject();
				foreach (var field in Fields.Of(b.GetType()))
				{
					if (Fields.Kind(field.FieldType) != "unsupported")
					{
						before[field] = Fields.Encode(field.GetValue(b), field.FieldType);
					}
				}
			}
			Gizmos.Begin(new JsonArray(), b.InstanceId + "/" + phase);
			try
			{
				callback();
				Gizmos.Flush();
				if (editing && Gizmos.Changed)
				{
					var updates = new JsonObject();
					foreach (var (field, old) in before)
					{
						var value = Fields.Encode(field.GetValue(b), field.FieldType);
						if (!JsonNode.DeepEquals(value, old))
							updates[field.Name] = value;
					}
					if (updates.Count != 0 || transformChanges.Count != 0)
					{
						NativeBridge.Call("gizmoEdit", b.owner.Id, b.InstanceId,
							new JsonObject { ["fields"] = updates, ["transform"] = transformChanges });
					}
				}
			}
			finally
			{
				Gizmos.End();
				editingOwner = null;
				transformChanges = null;
				foreach (var (field, old) in before)
				{
					if (!JsonNode.DeepEquals(Fields.Encode(field.GetValue(b), field.FieldType), old))
					{
						field.SetValue(b, Fields.Decode(old, field.FieldType));
					}
				}
			}
		}, phase);
	}

	static bool Overrides(Type type, string name, params Type[] parameters) =>
		type.GetMethod(name, parameters)?.DeclaringType is Type owner && owner != typeof(Behaviour);

	static void DrawScene(JsonObject request)
	{
		var filters = request["filters"];
		bool Visible(string type, string owner) =>
			filters?["disabled"]?[type] == null && filters?["hidden"]?[owner] == null;
		if (request["path"] is JsonNode path)
		{
			if (previewPath != (string)path)
			{
				ClosePreview();
				previewPath = (string)path;
				Load(previewPath);
			}
			if (request["entries"] is JsonArray entries)
			{
				Live.Clear();
				UI.Events.Clear();
				Generation++;
				layers = null;
				if (entries.Any(item =>
				{
					var t = game.GetType((string)item["className"]);
					return t != null && (Overrides(t, nameof(Behaviour.OnDrawGizmos)) ||
						Overrides(t, nameof(Behaviour.OnDrawGizmosSelected)));
				}))
				{
					Bind(entries);
				}
			}
		}
		else if (stepDrawings.Count > 0)
		{
			foreach (var batch in stepDrawings)
			{
				if (Visible(batch.Type, batch.Owner))
					NativeBridge.Call("gizmoDraw", value: batch.Commands);
			}
		}
		for (int i = 0, count = Live.Count; i < count; i++)
		{
			var b = Live[i];
			if (b.pendingAwake || !b.on || b.failed || b.gizmoFailed || !b.hasGizmos || !Visible(b.GetType().FullName, b.owner.Id) || !(bool)NativeBridge.Call("eligible", b.owner.Id))
				continue;
			Draw(b, b.OnDrawGizmos, nameof(Behaviour.OnDrawGizmos));
			if (b.owner.Id == (string)request["selected"] || filters?["selected"]?[b.owner.Id] != null)
			{
				Draw(b, b.OnDrawGizmosSelected, nameof(Behaviour.OnDrawGizmosSelected));
			}
		}
	}

	static void ClosePreview()
	{
		if (previewPath == null)
			return;
		Live.Clear();
		UI.Events.Clear();
		Generation++;
		layers = null;
		previewPath = null;
		game = null;
		assetIds = null;
		context?.Unload();
		context = null;
	}

	static void Load(string path)
	{
		context = new GameContext();
		assetIds = JsonSerializer.Deserialize<Dictionary<string, string>>(File.ReadAllText(Path.ChangeExtension(path, "types.json")));
		game = context.Read(path);
	}

	static void Invoke(Behaviour b, Action action, [CallerArgumentExpression("action")] string phase = "")
	{
		try
		{
			action();
		}
		catch (Exception ex)
		{
			if (phase is nameof(Behaviour.OnDrawGizmos) or nameof(Behaviour.OnDrawGizmosSelected))
				b.gizmoFailed = true;
			else if (phase == nameof(Behaviour.OnDrawGameGizmos))
				b.gameGizmoFailed = true;
			else
				b.failed = true;
			var frames = new JsonArray();
			foreach (var frame in new StackTrace(ex, true).GetFrames())
			{
				if (frame.GetFileName() is string path && !Path.IsPathRooted(path))
				{
					frames.Add(new JsonObject
					{
						["path"] = path,
						["line"] = frame.GetFileLineNumber(),
						["column"] = frame.GetFileColumnNumber()
					});
				}
			}
			NativeBridge.Call("fault", b.owner.Id, b.InstanceId, new JsonObject
			{
				["className"] = b.GetType().FullName,
				["phase"] = phase.Split('.').Last(),
				["message"] = ex.ToString(),
				["frames"] = frames
			});
		}
	}
	static ulong[] owners = [];
	static byte[] flags = [];
	static bool dirty;
	internal static void DirtyEligibility() => dirty = true;
	static unsafe void RefreshEligibility(int count)
	{
		if (owners.Length < count)
		{
			owners = new ulong[Math.Max(count, owners.Length * 2)];
			flags = new byte[owners.Length];
		}
		for (int i = 0; i < count; i++)
		{
			owners[i] = Live[i].owner.Handle;
		}
		fixed (ulong* ids = owners)
		{
			fixed (byte* states = flags)
			{
				NativeBridge.Native->Eligibility(ids, states, count);
			}
		}
		dirty = false;
	}

	static void Sync()
	{
		for (int i = 0, count = Live.Count; i < count; i++)
		{
			var b = Live[i];
			if (b.pendingAwake)
				continue;
			// An earlier OnEnable/OnDisable can change the remaining hierarchy.
			if (dirty)
				RefreshEligibility(count);
			bool eligible = b.on && !b.failed && flags[i] != 0;
			if (eligible == b.active)
				continue;
			b.active = eligible;
			if (eligible)
				Invoke(b, b.OnEnable);
			else
				Invoke(b, b.OnDisable);
		}
	}
	static void Phase(string name)
	{
		Sync();
		for (int i = 0, count = Live.Count; i < count; i++)
		{
			var b = Live[i];
			if (!b.active || b.failed)
				continue;
			if (!b.started)
			{
				b.started = true;
				Invoke(b, b.Start);
			}
			if (b.failed)
				continue;
			Action action = name switch
			{
				"Update" => b.update,
				"WorldUpdate" => b.worldUpdate,
				"WorldLateUpdate" => b.worldLateUpdate,
				"LateUpdate" => b.lateUpdate,
				_ => b.fixedUpdate
			};
			if (action == null)
				continue;
			bool drawing = editor && name != "FixedUpdate";
			if (drawing)
				Gizmos.Begin(stepBuffer);
			try
			{
				Invoke(b, action, name);
			}
			finally
			{
				if (drawing)
				{
					Gizmos.End();
					if (stepBuffer.Count > 0)
					{
						stepDrawings.Add((b.GetType().FullName, b.owner.Id, stepBuffer));
						stepBuffer = new();
					}
				}
			}
		}
	}
	static void Bind(JsonArray entries, bool pending = false)
	{
		var bindings = new List<(Behaviour, JsonObject)>();
		foreach (var item in entries)
		{
			var name = (string)item["className"];
			var type = game.GetType(name);
			if (type == null || !type.IsSubclassOf(typeof(Behaviour)) || !assetIds.TryGetValue(name, out var id) || id != (string)item["assetId"])
			{
				Debug.Warning("Missing script " + name + " " + item["instanceId"]);
				continue;
			}
			Behaviour b;
			try
			{
				b = (Behaviour)Activator.CreateInstance(type, true);
			}
			catch (Exception ex) when (previewPath != null)
			{
				Debug.Error($"Cannot preview {name}: {ex.GetBaseException().Message}");
				continue;
			}
			Register(b, new GameObject((string)item["object"]), (string)item["instanceId"], (bool)item["enabled"], pending);
			bindings.Add((b, item["fields"].AsObject()));
		}
		foreach (var (b, fields) in bindings)
		{
			Fields.Bind(b, fields);
		}
		if (previewPath != null || pending)
			return;
		foreach (var (b, _) in bindings)
		{
			Invoke(b, b.Awake);
		}
		Sync();
	}
	static void Remove(Func<Behaviour, bool> match)
	{
		var outgoing = Live.Where(match).ToArray();
		foreach (var b in outgoing)
		{
			if (b.active)
			{
				b.active = false;
				Invoke(b, b.OnDisable);
			}
		}
		foreach (var b in outgoing)
		{
			Invoke(b, b.OnDestroy);
			b.removed = true;
			Live.Remove(b);
		}
	}
	[MethodImpl(MethodImplOptions.NoInlining)]
	static void Release()
	{
		quitting = true;
		deletions.Clear();
		stepDrawings.Clear();
		foreach (var b in Live)
		{
			Invoke(b, b.OnApplicationQuit);
		}
		Remove(_ => true);
		UI.Events.Clear();
		Generation++;
		layers = null;
		game = null;
		assetIds = null;
		if (context == null)
			return;
		released = new WeakReference(context);
		context.Unload();
		context = null;
	}
	internal static unsafe bool RunFrame(NativeBridge.Frame* frame)
	{
		bool gizmos = frame->GameGizmos != 0;
		GameTime.Elapsed = frame->GameElapsed;
		GameTime.DeltaTime = frame->GameDelta;
		WorldTime.Elapsed = frame->WorldElapsed;
		WorldTime.DeltaTime = frame->WorldDelta;
		WorldTime.FrameCount = frame->WorldFrame;
		WorldTime.DroppedTime = frame->DroppedTime;
		WorldTime.FixedStepCount = frame->FixedStepCount - frame->Steps;
		DirtyEligibility();
		WakeNew();
		Sync();
		for (int i = 0, count = Live.Count; i < count; i++)
		{
			var b = Live[i];
			if (b.active && !b.failed && !b.started)
			{
				b.started = true;
				Invoke(b, b.Start);
			}
		}
		if (gizmos)
		{
			foreach (var b in Live.ToArray())
			{
				if (b.active && !b.failed && b.hasGameGizmos)
				{
					Draw(b, b.OnDrawGameGizmos, nameof(Behaviour.OnDrawGameGizmos));
				}
			}
			return true;
		}
		UI.Events.Dispatch();
		Audio.Dispatch();
		DispatchAnimationEvents();
		if (editor)
			stepDrawings.Clear();
		WorldTime.DeltaTime = WorldTime.FixedDeltaTime;
		for (int i = 0; i < frame->Steps; i++)
		{
			WorldTime.FixedStepCount++;
			WorldTime.Elapsed = WorldTime.FixedStepCount / 60.0;
			Phase("FixedUpdate");
			Simulate();
		}
		NativeBridge.Native->Interpolate();
		WorldTime.Elapsed = frame->WorldElapsed;
		WorldTime.DeltaTime = frame->WorldDelta;
		Phase("Update");
		if (frame->WorldDelta > 0)
		{
			Phase("WorldUpdate");
			Phase("WorldLateUpdate");
		}
		Phase("LateUpdate");
		Sync();
		FlushDestruction();
		return Live.Exists(static b => b.hasGameGizmos);
	}

	static void DispatchAnimationEvents()
	{
		var notifications = NativeBridge.Call("animationEvents").AsArray();
		if (notifications.Count == 0) return;
		var scripts = Live.ToArray();
		foreach (var row in notifications)
		{
			var value = row[1].Deserialize<AnimationEvent>();
			foreach (var script in scripts)
			{
				if (script.active && !script.removed && script.owner.Id == (string)row[0])
					Invoke(script, () => script.OnAnimationEvent(value), nameof(Behaviour.OnAnimationEvent));
			}
		}
	}

	static void ResetTime()
	{
		GameTime.Elapsed = 0;
		GameTime.DeltaTime = 0;
		WorldTime.Elapsed = 0;
		WorldTime.DeltaTime = 0;
		WorldTime.DroppedTime = 0;
		WorldTime.FixedStepCount = 0;
		WorldTime.FrameCount = 0;
	}

	internal static JsonNode Run(JsonObject r)
	{
		switch ((string)r["op"])
		{
			case "gizmos":
				DrawScene(r);
				break;
			case "closePreview":
				ClosePreview();
				break;
			case "start":
				ClosePreview();
				editor = (bool?)r["editor"] ?? false;
				leaving = quitting = false;
				Physics.QueriesHitTriggers = true;
				ResetTime();
				Random.Reset();
				Load((string)r["path"]);
				break;
			case "editInspector":
			{
				if (!editor)
					throw new InvalidOperationException("Inspector writes require editor Play.");
				var target = Live.Single(b => b.InstanceId == (string)r["id"]);
				if (r["enabled"] != null)
					target.on = (bool)r["enabled"];
				else
				{
					var field = Fields.Of(target.GetType()).Single(f => f.Name == (string)r["field"]);
					if (field.IsDefined(typeof(HideInInspectorAttribute)) || Fields.Name(field.FieldType) != (string)r["type"])
						throw new InvalidDataException("The running field is hidden or has a different type.");
					var value = Fields.Decode(r["value"], field.FieldType);
					if (value == null && r["value"] != null)
						throw new InvalidDataException("Invalid reference.");
					field.SetValue(target, value);
				}
				return JsonValue.Create(true);
			}
			case "inspect":
				var state = new JsonObject();
				var selected = (r["ids"] as JsonArray)?.Select(id => (string)id).ToHashSet();
				foreach (var b in Live)
				{
					if (selected != null && !selected.Contains(b.InstanceId))
						continue;
					var fields = new JsonObject();
					foreach (var f in Fields.Of(b.GetType()))
					{
						if (f.IsDefined(typeof(HideInInspectorAttribute)))
							continue;
						try
						{
							fields[f.Name] = Fields.Encode(f.GetValue(b), f.FieldType);
						}
						catch (Exception ex) { fields[f.Name] = new JsonObject { ["error"] = ex.Message }; }
					}
					state[b.InstanceId] = new JsonObject { ["enabled"] = b.on, ["active"] = b.active, ["failed"] = b.failed, ["values"] = fields };
				}
				return state;
			case "bind":
				Bind(r["entries"].AsArray());
				return new JsonObject { ["gameGizmos"] = Live.Any(b => b.hasGameGizmos) };
			case "leave":
				leaving = true;
				stepDrawings.Clear();
				deletions.Clear();
				Remove(_ => true);
				UI.Events.Clear();
				Generation++;
				layers = null;
				leaving = false;
				break;
			case "remove":
				removing = r["ids"].AsArray().Select(n => (string)n).ToHashSet();
				try
				{
					Remove(b => removing.Contains(b.owner.Id));
					deletions.RemoveAll(d => removing.Contains(d.Target is GameObject go ? go.Id : ((Component)d.Target).owner.Id));
				}
				finally { removing = null; }
				break;
			case "stop":
				if (!quitting)
					Release();
				ResetTime();
				break;
			case "check":
				for (int i = 0; i < 3 && released?.IsAlive == true; i++)
				{
					GC.Collect();
					GC.WaitForPendingFinalizers();
				}
				return new JsonObject { ["alive"] = released?.IsAlive == true };
		}
		return null;
	}
}
