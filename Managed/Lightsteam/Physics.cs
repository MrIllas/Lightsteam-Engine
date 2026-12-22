using System.Globalization;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.Json.Nodes;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

public readonly record struct Ray
{
    public Vector3 Origin { get; }
    public Vector3 Direction { get; }

    public Ray(Vector3 origin,Vector3 direction)
    {
        Origin=origin;
        Direction=direction.Normalized();
    }

    public Vector3 GetPoint(float distance) => Origin+Direction*distance;
}

public readonly record struct Bounds(Vector3 Center,Vector3 Size)
{
    public Vector3 Extents => Size*.5f;
    public Vector3 Min => Center-Extents;
    public Vector3 Max => Center+Extents;

    public bool Contains(Vector3 point)
    {
        var min=Min;
        var max=Max;
        return point.X>=min.X && point.Y>=min.Y && point.Z>=min.Z &&
               point.X<=max.X && point.Y<=max.Y && point.Z<=max.Z;
    }

    public bool Intersects(Bounds other)
    {
        var a=Min;
        var b=Max;
        var c=other.Min;
        var d=other.Max;
        return a.X<=d.X && a.Y<=d.Y && a.Z<=d.Z && b.X>=c.X && b.Y>=c.Y && b.Z>=c.Z;
    }

    public bool IntersectRay(Ray ray) => IntersectRay(ray,out _);
    public bool IntersectRay(Ray ray,out float distance)
    {
        float near=0,far=float.PositiveInfinity;
        bool Slab(float origin,float direction,float min,float max)
        {
            if (direction==0) return origin>=min && origin<=max;
            float a=(min-origin)/direction,b=(max-origin)/direction;
            near=MathF.Max(near,MathF.Min(a,b));
            far=MathF.Min(far,MathF.Max(a,b));
            return near<=far;
        }

        var o=ray.Origin;
        var d=ray.Direction;
        var min=Min;
        var max=Max;
        bool hit=d!=Vector3.Zero && Slab(o.X,d.X,min.X,max.X) && Slab(o.Y,d.Y,min.Y,max.Y) && Slab(o.Z,d.Z,min.Z,max.Z);
        distance=hit ? near : 0;
        return hit;
    }
}

public readonly record struct LayerMask(int Value)
{
    public static implicit operator int(LayerMask mask) => mask.Value;
    public static implicit operator LayerMask(int value) => new(value);
    public static int NameToLayer(string name) =>
        string.IsNullOrEmpty(name) ? -1 : Array.IndexOf(Call("layers").Deserialize<string[]>(),name);
    public static string LayerToName(int layer) => (uint)layer<32 ? (string)Call("layers")[layer] : "";
    public static int GetMask(params string[] names)
    {
        var layers=Call("layers").Deserialize<string[]>();
        int mask=0;
        foreach (var name in names) {
            var layer=Array.IndexOf(layers,name);
            if (layer>=0 && !string.IsNullOrEmpty(name)) mask|=1<<layer;
        }
        return mask;
    }
}

public sealed partial class GameObject
{
    public int Layer { get => Read<int>("layer"); set => Write("layer",value); }
}

public sealed partial class MeshRenderer
{
    public Bounds Bounds => gameObject.Read<Bounds>("meshBounds");
}

public abstract class Collider : Component
{
    public string InstanceId => token;
    internal bool IsAlive => token!=null && Call("collider",owner.Id,token)!=null;
    internal void Remove() => Call("collider",owner.Id,token,"remove");

    static Collider Bind(JsonNode node)
    {
        if (node==null) return null;
        Collider c=(string)node["shape"] switch {
            nameof(BoxCollider)=>new BoxCollider(),
            nameof(SphereCollider)=>new SphereCollider(),
            nameof(CapsuleCollider)=>new CapsuleCollider(),
            nameof(MeshCollider)=>new MeshCollider(),
            _=>throw new InvalidOperationException("Unknown collider type.")
        };
        c.owner=new GameObject((string)node["owner"]);
        c.token=(string)node["instanceId"];
        return c;
    }

    internal static Collider Add(GameObject owner,Type type) => Bind(Call("colliders",owner.Id,"",type.Name));
    internal static Collider[] All(GameObject owner,Type type) =>
        Call("colliders",owner.Id).AsArray().Select(Bind).Where(type.IsInstanceOfType).ToArray();
    internal static Collider Find(string id) => string.IsNullOrEmpty(id) ? null : Bind(Call("findCollider","",id));

    private protected T Get<T>(string field)
    {
        owner?.Check();
        var data=token==null ? null : Call("collider",owner.Id,token);
        if (data==null) throw new ObjectDisposedException(Kind);
        return data[field].Deserialize<T>();
    }
    private protected void Set<T>(string field,T value)
    {
        owner?.Check();
        if (token==null) throw new ObjectDisposedException(Kind);
        Call("collider",owner.Id,token,new JsonObject { [field]=JsonSerializer.SerializeToNode(value) });
    }

    public override bool enabled { get => Get<bool>("enabled"); set => Set("enabled",value); }
    public bool IsTrigger { get => Get<bool>("trigger"); set => Set("trigger",value); }
    public Bounds Bounds => Get<Bounds>("bounds");
}

public sealed class BoxCollider : Collider
{
    public Vector3 Center { get => Get<Vector3>("center"); set => Set("center",value); }
    public Vector3 Size { get => Get<Vector3>("size"); set => Set("size",value); }
}

public sealed class SphereCollider : Collider
{
    public Vector3 Center { get => Get<Vector3>("center"); set => Set("center",value); }
    public float Radius { get => Get<float>("radius"); set => Set("radius",value); }
}

public sealed class CapsuleCollider : Collider
{
    public Vector3 Center { get => Get<Vector3>("center"); set => Set("center",value); }
    public float Radius { get => Get<float>("radius"); set => Set("radius",value); }
    public float Height { get => Get<float>("height"); set => Set("height",value); }
    public int Direction { get => Get<int>("direction"); set => Set("direction",value); }
}

public sealed class MeshCollider : Collider;

public enum QueryTriggerInteraction { UseGlobal, Ignore, Collide }
public enum RaycastTarget { Colliders, MeshBounds, MeshTriangles }

// Delay wrapper construction until inspection so writing a reusable hit array creates no managed garbage.
public readonly struct RaycastHit
{
    readonly struct Id
    {
        readonly Guid guid;
        readonly string custom;
        public Id(ref Utf8JsonReader reader)
        {
            reader.Read();
            if (!reader.TryGetGuid(out guid) || reader.ValueSpan.IndexOfAnyInRange((byte)'A',(byte)'F')>=0)
                custom=reader.GetString();
        }
        public string Value => custom ?? guid.ToString();
    }

    readonly Id owner, collider;
    readonly long generation;
    public GameObject GameObject => generation==Session.Generation ? Lightsteam.GameObject.From(owner.Value) : null;
    public Transform Transform => GameObject?.transform;
    public Collider Collider => generation==Session.Generation ? Lightsteam.Collider.Find(collider.Value) : null;
    public Vector3 Point { get; }
    public Vector3 Normal { get; }
    public float Distance { get; }
    public int TriangleIndex { get; }
    public Vector2 TextureCoord { get; }

    internal RaycastHit(ref Utf8JsonReader reader)
    {
        static float Number(ref Utf8JsonReader r) { r.Read(); return r.GetSingle(); }
        generation=Session.Generation;
        owner=new(ref reader);
        collider=new(ref reader);
        reader.Read();
        TriangleIndex=reader.GetInt32();
        Distance=Number(ref reader);
        Point=new(Number(ref reader),Number(ref reader),Number(ref reader));
        Normal=new(Number(ref reader),Number(ref reader),Number(ref reader));
        TextureCoord=new(Number(ref reader),Number(ref reader));
        reader.Read();
    }
}

internal static unsafe partial class NativeBridge
{
    internal static ReadOnlySpan<byte> Cast(Ray ray,float distance,int layerMask,bool triggers,RaycastTarget target,int capacity)
    {
        static void Number<T>(Span<byte> data,ref int length,T value) where T:IUtf8SpanFormattable
        {
            if (!value.TryFormat(data[length..],out int written,default,CultureInfo.InvariantCulture))
                throw new InvalidOperationException("Cannot encode raycast.");
            length+=written;
            data[length++]=(byte)',';
        }
        if (native==null) throw new InvalidOperationException("Engine access requires an active engine thread callback.");
        var o=ray.Origin;
        var d=ray.Direction;
        if (distance<0 || d==Vector3.Zero || capacity==0 || layerMask==0) return "[]"u8;
        if (!float.IsFinite(o.X+o.Y+o.Z) || !float.IsFinite(d.X+d.Y+d.Z) || float.IsNaN(distance))
            throw new ArgumentException("Expected a finite ray and valid maximum distance.");
        if ((uint)target>2) throw new ArgumentOutOfRangeException(nameof(target));
        distance=MathF.Min(distance,float.MaxValue);
        Span<byte> request=stackalloc byte[512];
        var prefix="""{"op":"cast","id":"","key":"","value":["""u8;
        prefix.CopyTo(request);
        int length=prefix.Length;
        Number(request,ref length,o.X);
        Number(request,ref length,o.Y);
        Number(request,ref length,o.Z);
        Number(request,ref length,d.X);
        Number(request,ref length,d.Y);
        Number(request,ref length,d.Z);
        Number(request,ref length,distance);
        Number(request,ref length,layerMask);
        Number(request,ref length,triggers ? 1 : 0);
        Number(request,ref length,(int)target);
        Number(request,ref length,capacity);
        request[length-1]=(byte)']';
        request[length++]=(byte)'}';
        request[length]=0;
        fixed (byte* data=request) {
            var reply=MemoryMarshal.CreateReadOnlySpanFromNullTerminated((byte*)native(data));
            if (reply.IsEmpty || reply[0]!='[') throw new InvalidOperationException(System.Text.Encoding.UTF8.GetString(reply));
            return reply;
        }
    }
}

public static class Physics
{
    public const int IgnoreRaycastLayer=1<<2;
    public const int DefaultRaycastLayers=~IgnoreRaycastLayer;
    public const int AllLayers=~0;
    public static bool QueriesHitTriggers { get; set; }=true;

    static bool IncludeTriggers(QueryTriggerInteraction mode) => mode switch {
        QueryTriggerInteraction.UseGlobal => QueriesHitTriggers,
        QueryTriggerInteraction.Ignore => false,
        QueryTriggerInteraction.Collide => true,
        _ => throw new ArgumentOutOfRangeException(nameof(mode))
    };

    public static bool Raycast(Vector3 origin,Vector3 direction,float maxDistance=float.PositiveInfinity,
        int layerMask=DefaultRaycastLayers,QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,
        RaycastTarget target=RaycastTarget.Colliders) =>
        Raycast(new Ray(origin,direction),out _,maxDistance,layerMask,queryTriggerInteraction,target);

    public static bool Raycast(Ray ray,float maxDistance=float.PositiveInfinity,
        int layerMask=DefaultRaycastLayers,QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,
        RaycastTarget target=RaycastTarget.Colliders) =>
        Raycast(ray,out _,maxDistance,layerMask,queryTriggerInteraction,target);

    public static bool Raycast(Vector3 origin,Vector3 direction,out RaycastHit hitInfo,float maxDistance=float.PositiveInfinity,
        int layerMask=DefaultRaycastLayers,QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,
        RaycastTarget target=RaycastTarget.Colliders) =>
        Raycast(new Ray(origin,direction),out hitInfo,maxDistance,layerMask,queryTriggerInteraction,target);

    public static bool Raycast(Ray ray,out RaycastHit hitInfo,float maxDistance=float.PositiveInfinity,
        int layerMask=DefaultRaycastLayers,QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,
        RaycastTarget target=RaycastTarget.Colliders)
    {
        var reader=new Utf8JsonReader(Cast(ray,maxDistance,layerMask,IncludeTriggers(queryTriggerInteraction),target,1));
        reader.Read();
        reader.Read();
        bool hit=reader.TokenType==JsonTokenType.StartArray;
        hitInfo=hit ? new RaycastHit(ref reader) : default;
        return hit;
    }

    public static RaycastHit[] RaycastAll(Vector3 origin,Vector3 direction,float maxDistance=float.PositiveInfinity,
        int layerMask=DefaultRaycastLayers,QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,
        RaycastTarget target=RaycastTarget.Colliders) =>
        RaycastAll(new Ray(origin,direction),maxDistance,layerMask,queryTriggerInteraction,target);

    public static RaycastHit[] RaycastAll(Ray ray,float maxDistance=float.PositiveInfinity,
        int layerMask=DefaultRaycastLayers,QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,
        RaycastTarget target=RaycastTarget.Colliders)
    {
        var reader=new Utf8JsonReader(Cast(ray,maxDistance,layerMask,IncludeTriggers(queryTriggerInteraction),target,int.MaxValue));
        var hits=new List<RaycastHit>();
        reader.Read();
        while (reader.Read() && reader.TokenType==JsonTokenType.StartArray) hits.Add(new(ref reader));
        return hits.ToArray();
    }

    public static int RaycastNonAlloc(Vector3 origin,Vector3 direction,RaycastHit[] results,float maxDistance=float.PositiveInfinity,
        int layerMask=DefaultRaycastLayers,QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,
        RaycastTarget target=RaycastTarget.Colliders) =>
        RaycastNonAlloc(new Ray(origin,direction),results,maxDistance,layerMask,queryTriggerInteraction,target);

    public static int RaycastNonAlloc(Ray ray,RaycastHit[] results,float maxDistance=float.PositiveInfinity,
        int layerMask=DefaultRaycastLayers,QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,
        RaycastTarget target=RaycastTarget.Colliders)
    {
        ArgumentNullException.ThrowIfNull(results);
        var reader=new Utf8JsonReader(Cast(ray,maxDistance,layerMask,IncludeTriggers(queryTriggerInteraction),target,results.Length));
        int count=0;
        reader.Read();
        while (reader.Read() && reader.TokenType==JsonTokenType.StartArray) results[count++]=new(ref reader);
        return count;
    }

    public static bool Linecast(Vector3 start,Vector3 end,int layerMask=DefaultRaycastLayers,
        QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,RaycastTarget target=RaycastTarget.Colliders) =>
        Linecast(start,end,out _,layerMask,queryTriggerInteraction,target);

    public static bool Linecast(Vector3 start,Vector3 end,out RaycastHit hitInfo,int layerMask=DefaultRaycastLayers,
        QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,RaycastTarget target=RaycastTarget.Colliders) =>
        Raycast(start,end-start,out hitInfo,(end-start).Length(),layerMask,queryTriggerInteraction,target);
}
