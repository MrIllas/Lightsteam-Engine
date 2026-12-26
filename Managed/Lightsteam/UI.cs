using System.Text.Json;
using System.Text.Json.Nodes;
using System.Reflection;
using static Lightsteam.NativeBridge;

namespace Lightsteam.UI;

public static class Interface
{
	public static GameObject Create(string preset, GameObject parent = null)
	{
		Session.CheckMutation(parent);
		return GameObject.FindById((string)Call("uiCreate", parent?.Id ?? "", preset));
	}
}

public sealed class UIEvent
{
	public string Name { get; internal set; }
	public GameObject Source { get; internal set; }
	public JsonNode Value { get; internal set; }
	public bool Handled { get; set; }
}

internal static class Events
{
	static readonly Dictionary<(string, string), Delegate> handlers = [];

	internal static void Clear() => handlers.Clear();

	internal static void Change(string token, string name, Delegate callback, bool add)
	{
		var key = (token, name);
		handlers.TryGetValue(key, out var previous);
		var next = add ? Delegate.Combine(previous, callback) : Delegate.Remove(previous, callback);
		if (next == null)
			handlers.Remove(key);
		else
			handlers[key] = next;
	}

	static void Invoke(Delegate callback, UIEvent e)
	{
		foreach (var target in callback.GetInvocationList())
		{
			if (target.Target is Behaviour b && (b.removed || !b.active || b.failed))
				continue;
			try
			{
				if (target is Action action)
					action();
				else if (target is Action<UIEvent> listener)
					listener(e);
				else
					target.DynamicInvoke(e.Value.Deserialize(target.Method.GetParameters()[0].ParameterType));
			}
			catch (Exception error)
			{
				Debug.Log(error.ToString());
			}
		}
	}

	internal static void Dispatch()
	{
		if (Call("uiEvents") is not JsonArray events)
			return;
		foreach (var item in events)
		{
			var e = new UIEvent { Name = (string)item["event"], Source = GameObject.FindById((string)item["source"]), Value = item["value"] };
			foreach (var entry in item["route"].AsArray())
			{
				var id = (string)entry["token"];
				if (handlers.TryGetValue((id, e.Name), out var handler))
					Invoke(handler, e);
				if (handlers.TryGetValue((id, "*"), out var all))
					Invoke(all, e);
				foreach (var binding in entry["bindings"].AsArray())
				{
					if ((string)binding["event"] != e.Name)
						continue;
					var target = (string)binding["target"];
					if (string.IsNullOrEmpty(target))
						target = (string)entry["id"];
					foreach (var b in Session.Live.Where(b => b.owner.Id == target && b.active && !b.failed).ToArray())
					{
						var method = b.GetType().GetMethod((string)binding["method"], BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly, null, Type.EmptyTypes, null);
						if (method != null && method.ReturnType == typeof(void) && !method.ContainsGenericParameters)
							Invoke(method.CreateDelegate<Action>(b), e);
					}
				}
				if (e.Handled)
					break;
			}
		}
	}
}

public abstract class UIComponent : Component
{
	public T Get<T>(string property) => Call("ui", gameObject.Id, Kind)[property].Deserialize<T>();
	public void Set<T>(string property, T value) => Call("ui", gameObject.Id, Kind, new JsonObject { [property] = JsonSerializer.SerializeToNode(value) });
	public void CapturePointer() => Set("$capture", true);
	public void ReleasePointer() => Set("$capture", false);
	public void Focus() => Set("$focus", true);
	public float[] Bounds => Call("ui", gameObject.Id, Kind, new JsonObject { ["$rect"] = true })?.Deserialize<float[]>();
	public event Action<UIEvent> OnEvent
	{
		add => Events.Change(token, "*", value, true);
		remove => Events.Change(token, "*", value, false);
	}
}

public sealed class Canvas : UIComponent
{
	public void SetPointerRay(Ray ray, float distance = 1000)
	{
		if (!float.IsFinite(distance) || distance <= 0)
			throw new ArgumentOutOfRangeException(nameof(distance));
		var end = ray.GetPoint(distance);
		Set("$ray", new[] { ray.Origin.X, ray.Origin.Y, ray.Origin.Z, end.X, end.Y, end.Z });
	}
	public void ResetPointerRay() => Set<float[]>("$ray", null);
	public bool PassThrough { get => Get<bool>("passThrough"); set => Set("passThrough", value); }
	public string Mode { get => Get<string>("mode"); set => Set("mode", value); }
	public string Backend { get => Get<string>("backend"); set => Set("backend", value); }
	public string Camera { get => Get<string>("camera"); set => Set("camera", value); }
	public string Target { get => Get<string>("target"); set => Set("target", value); }
	public string Style { get => Get<string>("style"); set => Set("style", value); }
	public int Layer { get => Get<int>("layer"); set => Set("layer", value); }
	public int Order { get => Get<int>("order"); set => Set("order", value); }
	public bool ReceiveInput { get => Get<bool>("receiveInput"); set => Set("receiveInput", value); }
	public bool Modal { get => Get<bool>("modal"); set => Set("modal", value); }
	public bool PixelPerfect { get => Get<bool>("pixelPerfect"); set => Set("pixelPerfect", value); }
	public bool DepthTest { get => Get<bool>("depthTest"); set => Set("depthTest", value); }
	public bool DoubleSided { get => Get<bool>("doubleSided"); set => Set("doubleSided", value); }
	public float PixelsPerUnit { get => Get<float>("pixelsPerUnit"); set => Set("pixelsPerUnit", value); }
	public float Width { get => Get<float>("width"); set => Set("width", value); }
	public float Height { get => Get<float>("height"); set => Set("height", value); }
}

public sealed class CanvasScaler : UIComponent
{
	public string Scaling { get => Get<string>("scaling"); set => Set("scaling", value); }
	public float ReferenceWidth { get => Get<float>("referenceWidth"); set => Set("referenceWidth", value); }
	public float ReferenceHeight { get => Get<float>("referenceHeight"); set => Set("referenceHeight", value); }
	public float Match { get => Get<float>("match"); set => Set("match", value); }
	public float Factor { get => Get<float>("factor"); set => Set("factor", value); }
	public float Dpi { get => Get<float>("dpi"); set => Set("dpi", value); }
}

public sealed class RectTransform : UIComponent
{
	public float X { get => Get<float>("x"); set => Set("x", value); }
	public float Y { get => Get<float>("y"); set => Set("y", value); }
	public float Width { get => Get<float>("width"); set => Set("width", value); }
	public float Height { get => Get<float>("height"); set => Set("height", value); }
	public float MinX { get => Get<float>("minX"); set => Set("minX", value); }
	public float MinY { get => Get<float>("minY"); set => Set("minY", value); }
	public float MaxX { get => Get<float>("maxX"); set => Set("maxX", value); }
	public float MaxY { get => Get<float>("maxY"); set => Set("maxY", value); }
	public float PivotX { get => Get<float>("pivotX"); set => Set("pivotX", value); }
	public float PivotY { get => Get<float>("pivotY"); set => Set("pivotY", value); }
	public float ScaleX { get => Get<float>("scaleX"); set => Set("scaleX", value); }
	public float ScaleY { get => Get<float>("scaleY"); set => Set("scaleY", value); }
	public float Rotation { get => Get<float>("rotation"); set => Set("rotation", value); }
	public string Id { get => Get<string>("id"); set => Set("id", value); }
	public string Classes { get => Get<string>("classes"); set => Set("classes", value); }
	public string Style { get => Get<string>("style"); set => Set("style", value); }
	public string Animation { get => Get<string>("animation"); set => Set("animation", value); }
	public bool Visible { get => Get<bool>("visible"); set => Set("visible", value); }
}

public sealed class CanvasGroup : UIComponent
{
	public bool Modal { get => Get<bool>("modal"); set => Set("modal", value); }
	public float Opacity { get => Get<float>("opacity"); set => Set("opacity", value); }
	public bool Interactable { get => Get<bool>("interactable"); set => Set("interactable", value); }
	public bool BlocksInput { get => Get<bool>("blocksInput"); set => Set("blocksInput", value); }
}

public sealed class RectMask : UIComponent
{
	public float Padding { get => Get<float>("padding"); set => Set("padding", value); }
}

public sealed class Mask : UIComponent
{
	public string Texture { get => Get<string>("texture"); set => Set("texture", value); }
	public bool Invert { get => Get<bool>("invert"); set => Set("invert", value); }
}

public sealed class Image : UIComponent
{
	public string Texture { get => Get<string>("texture"); set => Set("texture", value); }
	public string Atlas { get => Get<string>("atlas"); set => Set("atlas", value); }
	public string Sprite { get => Get<string>("sprite"); set => Set("sprite", value); }
	public string Material { get => Get<string>("material"); set => Set("material", value); }
	public string Color { get => Get<string>("color"); set => Set("color", value); }
	public string ImageType { get => Get<string>("imageType"); set => Set("imageType", value); }
	public bool Aspect { get => Get<bool>("aspect"); set => Set("aspect", value); }
	public float U { get => Get<float>("u"); set => Set("u", value); }
	public float V { get => Get<float>("v"); set => Set("v", value); }
	public float Uw { get => Get<float>("uw"); set => Set("uw", value); }
	public float Vh { get => Get<float>("vh"); set => Set("vh", value); }
	public float Slice { get => Get<float>("slice"); set => Set("slice", value); }
	public float FillAmount { get => Get<float>("fill"); set => Set("fill", value); }
	public string Direction { get => Get<string>("direction"); set => Set("direction", value); }
}

public sealed class Text : UIComponent
{
	public string Content { get => Get<string>("content"); set => Set("content", value); }
	public string Font { get => Get<string>("font"); set => Set("font", value); }
	public string Fallback { get => Get<string>("fallback"); set => Set("fallback", value); }
	public float FontSize { get => Get<float>("fontSize"); set => Set("fontSize", value); }
	public string Color { get => Get<string>("color"); set => Set("color", value); }
	public string Align { get => Get<string>("align"); set => Set("align", value); }
	public string Vertical { get => Get<string>("vertical"); set => Set("vertical", value); }
	public bool Wrap { get => Get<bool>("wrap"); set => Set("wrap", value); }
	public bool AutoSize { get => Get<bool>("autoSize"); set => Set("autoSize", value); }
	public float MinSize { get => Get<float>("minSize"); set => Set("minSize", value); }
	public bool RichText { get => Get<bool>("richText"); set => Set("richText", value); }
	public string Overflow { get => Get<string>("overflow"); set => Set("overflow", value); }
	public int MaxCharacters { get => Get<int>("maxCharacters"); set => Set("maxCharacters", value); }
	public float Spacing { get => Get<float>("spacing"); set => Set("spacing", value); }
	public float WordSpacing { get => Get<float>("wordSpacing"); set => Set("wordSpacing", value); }
	public float LineSpacing { get => Get<float>("lineSpacing"); set => Set("lineSpacing", value); }
	public bool Sdf { get => Get<bool>("sdf"); set => Set("sdf", value); }
}

public sealed class Shape : UIComponent
{
	public string ShapeType { get => Get<string>("shape"); set => Set("shape", value); }
	public string Color { get => Get<string>("color"); set => Set("color", value); }
	public float Radius { get => Get<float>("radius"); set => Set("radius", value); }
	public float Border { get => Get<float>("border"); set => Set("border", value); }
	public string BorderColor { get => Get<string>("borderColor"); set => Set("borderColor", value); }
}

public sealed class Outline : UIComponent
{
	public string Color { get => Get<string>("color"); set => Set("color", value); }
	public float Size { get => Get<float>("size"); set => Set("size", value); }
}

public sealed class Shadow : UIComponent
{
	public string Color { get => Get<string>("color"); set => Set("color", value); }
	public float OffsetX { get => Get<float>("offsetX"); set => Set("offsetX", value); }
	public float OffsetY { get => Get<float>("offsetY"); set => Set("offsetY", value); }
	public float Blur { get => Get<float>("blur"); set => Set("blur", value); }
}

public sealed class Gradient : UIComponent
{
	public string EndColor { get => Get<string>("endColor"); set => Set("endColor", value); }
	public string Direction { get => Get<string>("direction"); set => Set("direction", value); }
}

public sealed class Button : UIComponent
{
	public bool Interactable { get => Get<bool>("interactable"); set => Set("interactable", value); }
	public bool PassThrough { get => Get<bool>("passThrough"); set => Set("passThrough", value); }
	public string Normal { get => Get<string>("normal"); set => Set("normal", value); }
	public string Hover { get => Get<string>("hover"); set => Set("hover", value); }
	public string Pressed { get => Get<string>("pressed"); set => Set("pressed", value); }
	public string Disabled { get => Get<string>("disabled"); set => Set("disabled", value); }
	public string Focused { get => Get<string>("focused"); set => Set("focused", value); }
	public string Selected { get => Get<string>("selected"); set => Set("selected", value); }
	public float Fade { get => Get<float>("fade"); set => Set("fade", value); }
	public string Navigation { get => Get<string>("navigation"); set => Set("navigation", value); }
	public string Up { get => Get<string>("up"); set => Set("up", value); }
	public string Down { get => Get<string>("down"); set => Set("down", value); }
	public string Left { get => Get<string>("left"); set => Set("left", value); }
	public string Right { get => Get<string>("right"); set => Set("right", value); }
	public event Action OnClick
	{
		add => Events.Change(token, "OnClick", value, true);
		remove => Events.Change(token, "OnClick", value, false);
	}
}

public sealed class Toggle : UIComponent
{
	public bool Checked { get => Get<bool>("checked"); set => Set("checked", value); }
	public string Group { get => Get<string>("group"); set => Set("group", value); }
	public bool Interactable { get => Get<bool>("interactable"); set => Set("interactable", value); }
	public bool PassThrough { get => Get<bool>("passThrough"); set => Set("passThrough", value); }
	public string Normal { get => Get<string>("normal"); set => Set("normal", value); }
	public string Hover { get => Get<string>("hover"); set => Set("hover", value); }
	public string Pressed { get => Get<string>("pressed"); set => Set("pressed", value); }
	public string Disabled { get => Get<string>("disabled"); set => Set("disabled", value); }
	public string Focused { get => Get<string>("focused"); set => Set("focused", value); }
	public string Selected { get => Get<string>("selected"); set => Set("selected", value); }
	public float Fade { get => Get<float>("fade"); set => Set("fade", value); }
	public string Navigation { get => Get<string>("navigation"); set => Set("navigation", value); }
	public string Up { get => Get<string>("up"); set => Set("up", value); }
	public string Down { get => Get<string>("down"); set => Set("down", value); }
	public string Left { get => Get<string>("left"); set => Set("left", value); }
	public string Right { get => Get<string>("right"); set => Set("right", value); }
	public event Action<bool> OnValueChanged
	{
		add => Events.Change(token, "OnValueChanged", value, true);
		remove => Events.Change(token, "OnValueChanged", value, false);
	}
}

public sealed class ToggleGroup : UIComponent
{
	public bool AllowNone { get => Get<bool>("allowNone"); set => Set("allowNone", value); }
}

public sealed class Slider : UIComponent
{
	public float Minimum { get => Get<float>("minimum"); set => Set("minimum", value); }
	public float Maximum { get => Get<float>("maximum"); set => Set("maximum", value); }
	public float Value { get => Get<float>("value"); set => Set("value", value); }
	public float Step { get => Get<float>("step"); set => Set("step", value); }
	public string Direction { get => Get<string>("direction"); set => Set("direction", value); }
	public bool Interactable { get => Get<bool>("interactable"); set => Set("interactable", value); }
	public bool PassThrough { get => Get<bool>("passThrough"); set => Set("passThrough", value); }
	public string Normal { get => Get<string>("normal"); set => Set("normal", value); }
	public string Hover { get => Get<string>("hover"); set => Set("hover", value); }
	public string Pressed { get => Get<string>("pressed"); set => Set("pressed", value); }
	public string Disabled { get => Get<string>("disabled"); set => Set("disabled", value); }
	public string Focused { get => Get<string>("focused"); set => Set("focused", value); }
	public string Selected { get => Get<string>("selected"); set => Set("selected", value); }
	public float Fade { get => Get<float>("fade"); set => Set("fade", value); }
	public string Navigation { get => Get<string>("navigation"); set => Set("navigation", value); }
	public string Up { get => Get<string>("up"); set => Set("up", value); }
	public string Down { get => Get<string>("down"); set => Set("down", value); }
	public string Left { get => Get<string>("left"); set => Set("left", value); }
	public string Right { get => Get<string>("right"); set => Set("right", value); }
	public event Action<float> OnValueChanged
	{
		add => Events.Change(token, "OnValueChanged", value, true);
		remove => Events.Change(token, "OnValueChanged", value, false);
	}
}

public sealed class ProgressBar : UIComponent
{
	public float Minimum { get => Get<float>("minimum"); set => Set("minimum", value); }
	public float Maximum { get => Get<float>("maximum"); set => Set("maximum", value); }
	public float Value { get => Get<float>("value"); set => Set("value", value); }
	public float Step { get => Get<float>("step"); set => Set("step", value); }
	public string Direction { get => Get<string>("direction"); set => Set("direction", value); }
}

public sealed class Scrollbar : UIComponent
{
	public float Minimum { get => Get<float>("minimum"); set => Set("minimum", value); }
	public float Maximum { get => Get<float>("maximum"); set => Set("maximum", value); }
	public float Value { get => Get<float>("value"); set => Set("value", value); }
	public float Step { get => Get<float>("step"); set => Set("step", value); }
	public string Direction { get => Get<string>("direction"); set => Set("direction", value); }
	public bool Interactable { get => Get<bool>("interactable"); set => Set("interactable", value); }
	public bool PassThrough { get => Get<bool>("passThrough"); set => Set("passThrough", value); }
	public string Normal { get => Get<string>("normal"); set => Set("normal", value); }
	public string Hover { get => Get<string>("hover"); set => Set("hover", value); }
	public string Pressed { get => Get<string>("pressed"); set => Set("pressed", value); }
	public string Disabled { get => Get<string>("disabled"); set => Set("disabled", value); }
	public string Focused { get => Get<string>("focused"); set => Set("focused", value); }
	public string Selected { get => Get<string>("selected"); set => Set("selected", value); }
	public float Fade { get => Get<float>("fade"); set => Set("fade", value); }
	public string Navigation { get => Get<string>("navigation"); set => Set("navigation", value); }
	public string Up { get => Get<string>("up"); set => Set("up", value); }
	public string Down { get => Get<string>("down"); set => Set("down", value); }
	public string Left { get => Get<string>("left"); set => Set("left", value); }
	public string Right { get => Get<string>("right"); set => Set("right", value); }
	public event Action<float> OnValueChanged
	{
		add => Events.Change(token, "OnValueChanged", value, true);
		remove => Events.Change(token, "OnValueChanged", value, false);
	}
}

public sealed class ScrollView : UIComponent
{
	public float Offset { get => Get<float>("offset"); set => Set("offset", value); }
	public float Speed { get => Get<float>("speed"); set => Set("speed", value); }
	public string Direction { get => Get<string>("direction"); set => Set("direction", value); }
	public bool Interactable { get => Get<bool>("interactable"); set => Set("interactable", value); }
	public bool PassThrough { get => Get<bool>("passThrough"); set => Set("passThrough", value); }
	public string Normal { get => Get<string>("normal"); set => Set("normal", value); }
	public string Hover { get => Get<string>("hover"); set => Set("hover", value); }
	public string Pressed { get => Get<string>("pressed"); set => Set("pressed", value); }
	public string Disabled { get => Get<string>("disabled"); set => Set("disabled", value); }
	public string Focused { get => Get<string>("focused"); set => Set("focused", value); }
	public string Selected { get => Get<string>("selected"); set => Set("selected", value); }
	public float Fade { get => Get<float>("fade"); set => Set("fade", value); }
	public string Navigation { get => Get<string>("navigation"); set => Set("navigation", value); }
	public string Up { get => Get<string>("up"); set => Set("up", value); }
	public string Down { get => Get<string>("down"); set => Set("down", value); }
	public string Left { get => Get<string>("left"); set => Set("left", value); }
	public string Right { get => Get<string>("right"); set => Set("right", value); }
}

public sealed class InputField : UIComponent
{
	public string Content { get => Get<string>("content"); set => Set("content", value); }
	public string Placeholder { get => Get<string>("placeholder"); set => Set("placeholder", value); }
	public int Limit { get => Get<int>("limit"); set => Set("limit", value); }
	public bool Password { get => Get<bool>("password"); set => Set("password", value); }
	public string Validation { get => Get<string>("validation"); set => Set("validation", value); }
	public bool Interactable { get => Get<bool>("interactable"); set => Set("interactable", value); }
	public bool PassThrough { get => Get<bool>("passThrough"); set => Set("passThrough", value); }
	public string Normal { get => Get<string>("normal"); set => Set("normal", value); }
	public string Hover { get => Get<string>("hover"); set => Set("hover", value); }
	public string Pressed { get => Get<string>("pressed"); set => Set("pressed", value); }
	public string Disabled { get => Get<string>("disabled"); set => Set("disabled", value); }
	public string Focused { get => Get<string>("focused"); set => Set("focused", value); }
	public string Selected { get => Get<string>("selected"); set => Set("selected", value); }
	public float Fade { get => Get<float>("fade"); set => Set("fade", value); }
	public string Navigation { get => Get<string>("navigation"); set => Set("navigation", value); }
	public string Up { get => Get<string>("up"); set => Set("up", value); }
	public string Down { get => Get<string>("down"); set => Set("down", value); }
	public string Left { get => Get<string>("left"); set => Set("left", value); }
	public string Right { get => Get<string>("right"); set => Set("right", value); }
	public event Action<string> OnValueChanged
	{
		add => Events.Change(token, "OnValueChanged", value, true);
		remove => Events.Change(token, "OnValueChanged", value, false);
	}
}

public sealed class Dropdown : UIComponent
{
	public string Options { get => Get<string>("options"); set => Set("options", value); }
	public int Index { get => Get<int>("index"); set => Set("index", value); }
	public bool Interactable { get => Get<bool>("interactable"); set => Set("interactable", value); }
	public bool PassThrough { get => Get<bool>("passThrough"); set => Set("passThrough", value); }
	public string Normal { get => Get<string>("normal"); set => Set("normal", value); }
	public string Hover { get => Get<string>("hover"); set => Set("hover", value); }
	public string Pressed { get => Get<string>("pressed"); set => Set("pressed", value); }
	public string Disabled { get => Get<string>("disabled"); set => Set("disabled", value); }
	public string Focused { get => Get<string>("focused"); set => Set("focused", value); }
	public string Selected { get => Get<string>("selected"); set => Set("selected", value); }
	public float Fade { get => Get<float>("fade"); set => Set("fade", value); }
	public string Navigation { get => Get<string>("navigation"); set => Set("navigation", value); }
	public string Up { get => Get<string>("up"); set => Set("up", value); }
	public string Down { get => Get<string>("down"); set => Set("down", value); }
	public string Left { get => Get<string>("left"); set => Set("left", value); }
	public string Right { get => Get<string>("right"); set => Set("right", value); }
	public event Action<int> OnValueChanged
	{
		add => Events.Change(token, "OnValueChanged", value, true);
		remove => Events.Change(token, "OnValueChanged", value, false);
	}
}

public sealed class Tooltip : UIComponent
{
	public string Content { get => Get<string>("content"); set => Set("content", value); }
	public float Delay { get => Get<float>("delay"); set => Set("delay", value); }
}

public sealed class Draggable : UIComponent
{
	public bool Interactable { get => Get<bool>("interactable"); set => Set("interactable", value); }
	public bool PassThrough { get => Get<bool>("passThrough"); set => Set("passThrough", value); }
	public string Normal { get => Get<string>("normal"); set => Set("normal", value); }
	public string Hover { get => Get<string>("hover"); set => Set("hover", value); }
	public string Pressed { get => Get<string>("pressed"); set => Set("pressed", value); }
	public string Disabled { get => Get<string>("disabled"); set => Set("disabled", value); }
	public string Focused { get => Get<string>("focused"); set => Set("focused", value); }
	public string Selected { get => Get<string>("selected"); set => Set("selected", value); }
	public float Fade { get => Get<float>("fade"); set => Set("fade", value); }
	public string Navigation { get => Get<string>("navigation"); set => Set("navigation", value); }
	public string Up { get => Get<string>("up"); set => Set("up", value); }
	public string Down { get => Get<string>("down"); set => Set("down", value); }
	public string Left { get => Get<string>("left"); set => Set("left", value); }
	public string Right { get => Get<string>("right"); set => Set("right", value); }
}

public sealed class DropTarget : UIComponent
{
	public bool Interactable { get => Get<bool>("interactable"); set => Set("interactable", value); }
	public bool PassThrough { get => Get<bool>("passThrough"); set => Set("passThrough", value); }
	public string Normal { get => Get<string>("normal"); set => Set("normal", value); }
	public string Hover { get => Get<string>("hover"); set => Set("hover", value); }
	public string Pressed { get => Get<string>("pressed"); set => Set("pressed", value); }
	public string Disabled { get => Get<string>("disabled"); set => Set("disabled", value); }
	public string Focused { get => Get<string>("focused"); set => Set("focused", value); }
	public string Selected { get => Get<string>("selected"); set => Set("selected", value); }
	public float Fade { get => Get<float>("fade"); set => Set("fade", value); }
	public string Navigation { get => Get<string>("navigation"); set => Set("navigation", value); }
	public string Up { get => Get<string>("up"); set => Set("up", value); }
	public string Down { get => Get<string>("down"); set => Set("down", value); }
	public string Left { get => Get<string>("left"); set => Set("left", value); }
	public string Right { get => Get<string>("right"); set => Set("right", value); }
}

public sealed class LayoutGroup : UIComponent
{
	public string Direction { get => Get<string>("direction"); set => Set("direction", value); }
	public float Padding { get => Get<float>("padding"); set => Set("padding", value); }
	public float Spacing { get => Get<float>("spacing"); set => Set("spacing", value); }
	public string Align { get => Get<string>("align"); set => Set("align", value); }
	public bool Expand { get => Get<bool>("expand"); set => Set("expand", value); }
}

public sealed class GridLayoutGroup : UIComponent
{
	public int Columns { get => Get<int>("columns"); set => Set("columns", value); }
	public float CellWidth { get => Get<float>("cellWidth"); set => Set("cellWidth", value); }
	public float CellHeight { get => Get<float>("cellHeight"); set => Set("cellHeight", value); }
	public float Spacing { get => Get<float>("spacing"); set => Set("spacing", value); }
	public float Padding { get => Get<float>("padding"); set => Set("padding", value); }
}

public sealed class LayoutElement : UIComponent
{
	public bool Ignore { get => Get<bool>("ignore"); set => Set("ignore", value); }
	public bool GrowWidth { get => Get<bool>("growWidth"); set => Set("growWidth", value); }
	public bool GrowHeight { get => Get<bool>("growHeight"); set => Set("growHeight", value); }
	public float MinWidth { get => Get<float>("minWidth"); set => Set("minWidth", value); }
	public float MinHeight { get => Get<float>("minHeight"); set => Set("minHeight", value); }
	public float MaxWidth { get => Get<float>("maxWidth"); set => Set("maxWidth", value); }
	public float MaxHeight { get => Get<float>("maxHeight"); set => Set("maxHeight", value); }
}

public sealed class ContentSizeFitter : UIComponent
{
	public bool Horizontal { get => Get<bool>("horizontal"); set => Set("horizontal", value); }
	public bool Vertical { get => Get<bool>("vertical"); set => Set("vertical", value); }
}

public sealed class AspectRatioFitter : UIComponent
{
	public float Ratio { get => Get<float>("ratio"); set => Set("ratio", value); }
	public bool FitWidth { get => Get<bool>("fitWidth"); set => Set("fitWidth", value); }
}

public sealed class SafeArea : UIComponent
{
	public float Left { get => Get<float>("left"); set => Set("left", value); }
	public float Top { get => Get<float>("top"); set => Set("top", value); }
	public float Right { get => Get<float>("right"); set => Set("right", value); }
	public float Bottom { get => Get<float>("bottom"); set => Set("bottom", value); }
}

public sealed class Billboard : UIComponent
{
	public bool VerticalOnly { get => Get<bool>("verticalOnly"); set => Set("verticalOnly", value); }
}

public sealed class WorldAnchor : UIComponent
{
	public string Target { get => Get<string>("target"); set => Set("target", value); }
	public float Offset { get => Get<float>("offset"); set => Set("offset", value); }
}

public sealed class UISurface : UIComponent
{
	public string Canvas { get => Get<string>("canvas"); set => Set("canvas", value); }
}

public sealed class DistanceScaler : UIComponent
{
	public float Distance { get => Get<float>("distance"); set => Set("distance", value); }
}

public sealed class ListView : UIComponent
{
	public event Action<UIEvent> OnBind
	{
		add => Events.Change(token, "OnBind", value, true);
		remove => Events.Change(token, "OnBind", value, false);
	}
	public string Prefab { get => Get<string>("prefab"); set => Set("prefab", value); }
	public int Count { get => Get<int>("count"); set => Set("count", value); }
	public float CellWidth { get => Get<float>("cellWidth"); set => Set("cellWidth", value); }
	public float CellHeight { get => Get<float>("cellHeight"); set => Set("cellHeight", value); }
	public int Columns { get => Get<int>("columns"); set => Set("columns", value); }
	public string Direction { get => Get<string>("direction"); set => Set("direction", value); }
}
