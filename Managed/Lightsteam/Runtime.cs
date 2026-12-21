using System.Collections;
using System.Diagnostics;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

[assembly:InternalsVisibleTo("Lightsteam.Tools")]
namespace Lightsteam;

internal static unsafe class NativeBridge
{
    [ThreadStatic] static delegate* unmanaged[Cdecl]<byte*,nint> native;
    static readonly Lazy<Func<JsonObject,JsonNode>> extension = new(() => {
        var dir = Path.Combine(Path.GetDirectoryName(typeof(Behaviour).Assembly.Location)!, "../ScriptTools");
        var context = AssemblyLoadContext.GetLoadContext(typeof(Behaviour).Assembly);
        context.Resolving += (c,n) => {
            var path = Path.Combine(dir,n.Name+".dll");
            return File.Exists(path) ? c.LoadFromAssemblyPath(Path.GetFullPath(path)) : null;
        };
        return context.LoadFromAssemblyName(new AssemblyName("Lightsteam.Tools"))
            .GetType("Lightsteam.Tools.Compiler",true).GetMethod("Run").CreateDelegate<Func<JsonObject,JsonNode>>();
    });

    [UnmanagedCallersOnly(CallConvs=[typeof(CallConvCdecl)])]
    public static nint Invoke(nint text, delegate* unmanaged[Cdecl]<byte*,nint> callback)
    {
        try {
            var request = JsonNode.Parse(Marshal.PtrToStringUTF8(text)).AsObject();
            JsonNode result;
            if (request.ContainsKey("tool")) result = extension.Value(request);
            else {
                native = callback;
                result = Session.Run(request);
            }
            return Marshal.StringToCoTaskMemUTF8(result?.ToJsonString() ?? "{}");
        }
        catch (Exception e) {
            return Marshal.StringToCoTaskMemUTF8(new JsonObject { ["exception"]=e.ToString() }.ToJsonString());
        }
        finally { native = null; }
    }

    internal static JsonNode Call(string op,string id="",string key="",JsonNode value=null)
    {
        if (native == null) throw new InvalidOperationException("Engine access requires an active engine thread callback.");
        var request = new JsonObject { ["op"]=op, ["id"]=id, ["key"]=key, ["value"]=value };
        fixed(byte* data = Encoding.UTF8.GetBytes(request.ToJsonString()+"\0")) {
            var reply = JsonNode.Parse(Marshal.PtrToStringUTF8(native(data)));
            if (reply is JsonObject o && o.ContainsKey("error")) throw new InvalidOperationException((string)o["error"]);
            return reply;
        }
    }
}

internal sealed class GameContext() : AssemblyLoadContext(isCollectible:true)
{
    protected override Assembly Load(AssemblyName name) =>
        name.Name == "Lightsteam" ? typeof(Behaviour).Assembly : null;
    internal Assembly Read(string path)
    {
        using var dll = new MemoryStream(File.ReadAllBytes(path));
        var symbols = Path.ChangeExtension(path,"pdb");
        using var pdb = File.Exists(symbols) ? new MemoryStream(File.ReadAllBytes(symbols)) : null;
        return LoadFromStream(dll,pdb);
    }
}

internal static class Fields
{
    internal static IEnumerable<FieldInfo> Of(Type t)
    {
        for (; t!=typeof(Behaviour) && t!=null; t=t.BaseType)
            foreach (var f in t.GetFields(BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic|BindingFlags.DeclaredOnly))
                if (!f.IsInitOnly && (f.IsPublic || f.IsDefined(typeof(SerializeFieldAttribute)))) yield return f;
    }
    internal static Type Element(Type t) => t.IsArray && t.GetArrayRank()==1 ? t.GetElementType() :
        t.IsGenericType && t.GetGenericTypeDefinition()==typeof(List<>) ? t.GetGenericArguments()[0] : null;
    internal static string Name(Type t) => Element(t) is Type e ?
        (t.IsArray ? Name(e)+"[]" : "List<"+Name(e)+">") : t.FullName;
    internal static string Kind(Type t)
    {
        if (Element(t)!=null) return "collection";
        if (t.IsEnum) return "enum";
        if (t==typeof(string)) return "string";
        if (t==typeof(bool)) return "bool";
        if (t==typeof(GameObject)) return "object";
        if (t.IsSubclassOf(typeof(Resource)) || t==typeof(Resource)) return "resource";
        if (typeof(Behaviour).IsAssignableFrom(t)) return "script";
        if (typeof(Component).IsAssignableFrom(t)) return "component";
        if (t==typeof(Vector2)||t==typeof(Vector3)||t==typeof(Vector4)||t==typeof(Quaternion)||t==typeof(Color)) return "vector";
        return Type.GetTypeCode(t) is >= TypeCode.SByte and <= TypeCode.Decimal ? "number" : "unsupported";
    }

    internal static JsonNode Encode(object value, Type t)
    {
        if (value==null) return null;
        if (Element(t) is Type e) {
            var array = new JsonArray();
            foreach (var item in (IEnumerable)value) array.Add(Encode(item,e));
            return array;
        }
        // Never feed user types to process-wide serializer caches.
        return value switch {
            Enum v => v.ToString(), GameObject go => go.Id, Behaviour b => b.InstanceId,
            Component c => c.owner?.Id, Resource r => r.Id,
            _ => Kind(t)=="unsupported" ? null : JsonSerializer.SerializeToNode(value,t)
        };
    }

    static object Decode(JsonNode n,Type t)
    {
        if (n==null) return null;
        if (Element(t) is Type e) {
            var data = n.AsArray();
            IList list = t.IsArray ? Array.CreateInstance(e,data.Count) : (IList)Activator.CreateInstance(t);
            for (int i=0;i<data.Count;i++) {
                var value=Decode(data[i],e);
                if (t.IsArray) list[i]=value; else list.Add(value);
            }
            return list;
        }
        return Kind(t) switch {
            "enum" => Enum.Parse(t,(string)n),
            "object" => GameObject.FindById((string)n),
            "component" => GameObject.FindById((string)n)?.Resolve(t),
            "script" => Session.Live.SingleOrDefault(b=>b.InstanceId==(string)n && t.IsInstanceOfType(b)),
            "resource" => t==typeof(Texture) ? Texture.Find((string)n) : Resource.Find((string)n),
            "unsupported" => throw new InvalidDataException("Unsupported type "+Name(t)),
            _ => n.Deserialize(t)
        };
    }
    internal static void Bind(Behaviour b,JsonObject fields)
    {
        var byName = Of(b.GetType()).ToDictionary(f=>f.Name);
        foreach (var (key,item) in fields) {
            try {
                if (!byName.TryGetValue(key,out var f) || Name(f.FieldType)!=(string)item["type"])
                    throw new InvalidDataException("Missing or incompatible field");
                var v=Decode(item["value"],f.FieldType);
                if (v==null && item["value"]!=null) throw new InvalidDataException("Broken reference");
                f.SetValue(b,v);
            } catch (Exception ex) { Debug.Warning($"{b.InstanceId}.{key}: {ex.Message}. Saved data retained."); }
        }
    }
}

internal static class Session
{
    static GameContext context;
    static Assembly game;
    static Dictionary<string,string> assetIds;
    static WeakReference released;
    internal static long Generation;
    internal static readonly List<Behaviour> Live = [];
    static double remainder;
    static bool quitting;

    static void Invoke(Behaviour b,Action action,[CallerArgumentExpression("action")]string phase="")
    {
        try { action(); }
        catch (Exception ex) {
            b.failed=true;
            var frames=new JsonArray();
            foreach (var frame in new StackTrace(ex,true).GetFrames())
                if (frame.GetFileName() is string path && !Path.IsPathRooted(path)) frames.Add(new JsonObject {
                    ["path"]=path,["line"]=frame.GetFileLineNumber(),["column"]=frame.GetFileColumnNumber() });
            NativeBridge.Call("fault",b.owner.Id,b.InstanceId,new JsonObject {
                ["className"]=b.GetType().FullName,["phase"]=phase.Split('.').Last(),
                ["message"]=ex.ToString(),["frames"]=frames });
        }
    }
    static void Sync()
    {
        foreach (var b in Live) {
            bool eligible = b.on && !b.failed && (bool)NativeBridge.Call("eligible", b.owner.Id);
            if (eligible==b.active) continue;
            b.active=eligible;
            if (eligible) Invoke(b,b.OnEnable);
            else Invoke(b,b.OnDisable);
        }
    }
    static void Phase(string name, Action<Behaviour> action)
    {
        Sync();
        foreach (var b in Live) {
            if (!b.active || b.failed) continue;
            if (!b.started) { b.started=true; Invoke(b,b.Start); }
            if (!b.failed) Invoke(b,()=>action(b),name);
        }
    }
    static void Bind(JsonArray entries)
    {
        var bindings = new List<(Behaviour,JsonObject)>();
        foreach (var item in entries) {
            var name=(string)item["className"];
            var type=game.GetType(name);
            if (type==null || !type.IsSubclassOf(typeof(Behaviour)) || !assetIds.TryGetValue(name,out var id) || id!=(string)item["assetId"]) {
                Debug.Warning("Missing script "+name+" "+item["instanceId"]);
                continue;
            }
            var b=(Behaviour)Activator.CreateInstance(type,true);
            b.owner = new GameObject((string)item["object"]);
            b.InstanceId=(string)item["instanceId"];
            b.on=(bool)item["enabled"];
            Live.Add(b);
            bindings.Add((b,item["fields"].AsObject()));
        }
        foreach (var (b,fields) in bindings) Fields.Bind(b,fields);
        foreach (var b in Live) Invoke(b,b.Awake);
        Sync();
    }
    static void Remove(Func<Behaviour,bool> match)
    {
        var outgoing = Live.Where(match).ToArray();
        foreach (var b in outgoing) if (b.active) { b.active=false; Invoke(b,b.OnDisable); }
        foreach (var b in outgoing) { Invoke(b,b.OnDestroy); Live.Remove(b); }
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    static void Release()
    {
        quitting=true;
        foreach (var b in Live) Invoke(b,b.OnApplicationQuit);
        Remove(_=>true);
        Generation++;
        game=null;
        assetIds=null;
        if (context==null) return;
        released = new WeakReference(context);
        context.Unload();
        context=null;
    }
    internal static JsonNode Run(JsonObject r)
    {
        switch ((string)r["op"]) {
            case "start":
                quitting=false;
                Time.Elapsed=Time.DeltaTime=0;
                remainder=0;
                context=new GameContext();
                string path=(string)r["path"];
                assetIds=JsonSerializer.Deserialize<Dictionary<string,string>>(File.ReadAllText(Path.ChangeExtension(path,"types.json")));
                game=context.Read(path);
                break;
            case "inspect":
                var state=new JsonObject();
                foreach (var b in Live) {
                    var fields=new JsonObject();
                    foreach (var f in Fields.Of(b.GetType())) {
                        if (f.IsDefined(typeof(HideInInspectorAttribute))) continue;
                        try { fields[f.Name]=Fields.Encode(f.GetValue(b),f.FieldType); }
                        catch (Exception ex) { fields[f.Name]=new JsonObject { ["error"]=ex.Message }; }
                    }
                    state[b.InstanceId]=new JsonObject { ["enabled"]=b.on, ["active"]=b.active, ["failed"]=b.failed, ["values"]=fields };
                }
                return state;
            case "bind": Bind(r["entries"].AsArray()); break;
            case "leave": Remove(_=>true); Generation++; remainder=0; break;
            case "remove":
                var ids=r["ids"].AsArray().Select(n=>(string)n).ToHashSet();
                Remove(b=>ids.Contains(b.owner.Id));
                break;
            case "step":
                float dt=(float)r["delta"];
                bool tick=(bool)r["tick"];
                Time.Elapsed=(float)r["elapsed"];
                Time.DeltaTime=dt;
                Sync();
                foreach (var b in Live)
                    if (b.active && !b.failed && !b.started) { b.started=true; Invoke(b,b.Start); }
                if (!tick) remainder=Math.Min(remainder+dt,8d*Time.FixedDeltaTime);
                Time.DeltaTime=Time.FixedDeltaTime;
                if (tick) Phase("FixedUpdate",b=>b.FixedUpdate());
                else while (remainder+1e-9 >= Time.FixedDeltaTime) {
                    remainder-=Time.FixedDeltaTime;
                    Phase("FixedUpdate",b=>b.FixedUpdate());
                }
                Time.DeltaTime=dt;
                Phase("Update",b=>b.Update());
                Phase("LateUpdate",b=>b.LateUpdate());
                Sync();
                break;
            case "stop":
                if (!quitting) Release();
                break;
            case "check":
                for (int i=0; i<3 && released?.IsAlive==true; i++) { GC.Collect(); GC.WaitForPendingFinalizers(); }
                return new JsonObject { ["alive"]=released?.IsAlive==true };
        }
        return null;
    }
}
