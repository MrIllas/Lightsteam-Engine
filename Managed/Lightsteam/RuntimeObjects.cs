using System.Reflection;
using System.Text.Json.Nodes;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

internal static partial class Session
{
    static readonly List<(object Target,double Due)> deletions=[];
    static double clock;
    static bool leaving;
    static HashSet<string> removing;

    internal static void CheckMutation(GameObject owner=null)
    {
        if (previewPath!=null || quitting || leaving || game==null)
            throw new InvalidOperationException("Requires an active gameplay session.");
        if (owner!=null && removing?.Contains(owner.Id)==true)
            throw new InvalidOperationException("Cannot attach to an object being destroyed.");
    }

    internal static Type UniqueBase(Type type)
    {
        Type limit=null;
        for (var t=type;t!=null;t=t.BaseType)
            if (t.IsDefined(typeof(DisallowMultipleComponentAttribute),false)) limit=t;
        return limit;
    }

    static void WakeNew()
    {
        for (int i=0,count=Live.Count;i<count;i++) {
            var b=Live[i];
            if (!b.pendingAwake) continue;
            b.pendingAwake=false;
            Invoke(b,b.Awake);
        }
    }

    internal static Behaviour Attach(GameObject owner,Type type)
    {
        if (type.Assembly!=game || !assetIds.TryGetValue(type.FullName,out var asset))
            throw new InvalidOperationException("Behaviour must be a compiled project script.");
        var b=(Behaviour)Activator.CreateInstance(type,true);
        var instance=(string)Call("attach",owner.Id,type.FullName,asset);
        Register(b,owner,instance,true,true);
        return b;
    }

    static void Register(Behaviour b,GameObject owner,string instance,bool enabled,bool pending)
    {
        b.owner=owner;
        b.InstanceId=instance;
        b.on=enabled;
        b.pendingAwake=pending;
        var type=b.GetType();
        b.hasGameGizmos=previewPath==null && Overrides(type,nameof(Behaviour.OnDrawGameGizmos));
        b.hasGizmos=(editor || previewPath!=null) &&
            (Overrides(type,nameof(Behaviour.OnDrawGizmos)) || Overrides(type,nameof(Behaviour.OnDrawGizmosSelected)));
        if (Overrides(type,nameof(Behaviour.Update))) b.update=b.Update;
        if (Overrides(type,nameof(Behaviour.FixedUpdate))) b.fixedUpdate=b.FixedUpdate;
        if (Overrides(type,nameof(Behaviour.LateUpdate))) b.lateUpdate=b.LateUpdate;
        Live.Add(b);
        DirtyEligibility();
    }

    internal static void Destroy(object target,float delay)
    {
        CheckMutation();
        if (target==null) return;
        if (target is Transform) throw new InvalidOperationException("Cannot remove a Transform at runtime.");
        if (!float.IsFinite(delay)) throw new ArgumentOutOfRangeException(nameof(delay));
        if (target is Component component) {
            var owner=component.gameObject;
            if (Required(component,owner)) throw new InvalidOperationException("Component required by another behaviour.");
        }
        if (target is GameObject go) {
            go.Check();
            if (go.Id==Scene.Root.Id) throw new InvalidOperationException("Cannot destroy the scene root.");
        }
        deletions.Add((target,clock+Math.Max(0,delay)));
    }

    static bool Required(Component component,GameObject owner) =>
        owner.GetComponents<Behaviour>().Any(b=>b!=component &&
            b.GetType().GetCustomAttributes<RequireComponentAttribute>().Any(r=>r.Type.IsInstanceOfType(component) &&
                (component is Behaviour ? owner.GetComponents<Behaviour>().Count(r.Type.IsInstanceOfType)<=1 :
                component is not Collider || Collider.All(owner,r.Type).Length<=1)));

    static void FlushDestruction()
    {
        if (deletions.Count==0) return;
        var ready=deletions.Where(d=>d.Due<=clock).ToArray();
        deletions.RemoveAll(d=>d.Due<=clock);
        foreach (var (target,_) in ready) {
            if (target is GameObject go) {
                if (go.IsValid) go.Destroy();
                continue;
            }
            var c=(Component)target;
            if (!c.IsValid || Required(c,c.owner)) continue;
            if (c is Collider collider) collider.Remove();
            else if (c is Behaviour b) {
                Remove(item=>item==b);
                Call("detach",c.owner.Id,b.InstanceId,true);
            } else Call("removeComponent",c.owner.Id,c.Kind,c.token);
        }
    }

    static JsonObject Capture(GameObject original)
    {
        var ids=Call("subtree",original.Id).AsArray().Select(id=>(string)id).ToHashSet();
        var values=new JsonObject();
        foreach (var b in Live.Where(b=>ids.Contains(b.owner.Id))) {
            var fields=new JsonObject();
            foreach (var field in Fields.Of(b.GetType())) {
                var t=field.FieldType;
                var leaf=t;
                while (Fields.Element(leaf) is Type item) leaf=item;
                var kind=Fields.Kind(leaf);
                if (kind=="unsupported") continue;
                fields[field.Name]=new JsonObject { ["type"]=Fields.Name(t),
                    ["reference"]=kind is "object" or "component" or "script", ["value"]=Fields.Encode(field.GetValue(b),t,true) };
            }
            values[b.InstanceId]=new JsonObject { ["enabled"]=b.on, ["fields"]=fields };
        }
        return values;
    }

    internal static GameObject Spawn(GameObject source,Prefab prefab,GameObject parent,Vector3? position,Quaternion? rotation)
    {
        CheckMutation(parent);
        if (source==null && prefab==null) throw new ArgumentNullException("original");
        source?.Check();
        parent?.Check();
        if (rotation.HasValue && rotation.Value==default) throw new ArgumentException("Zero rotation.");
        if (source!=null && parent==null && !position.HasValue && Call("cloneSpatial",source.Id,value:true) is JsonNode id)
            return new GameObject((string)id);
        if (source!=null && parent==null && !position.HasValue && source.transform is Transform original) {
            position=original.Position;
            rotation=original.Rotation;
        }
        if (position.HasValue && parent?.transform is Transform basis) {
            position=basis.InverseTransformPoint(position.Value);
            rotation=Quaternion.Inverse(basis.Rotation)*rotation.Value;
        }
        var result=Call("instantiate",source?.Id ?? "",prefab?.Id ?? "",source==null ? new JsonObject() : Capture(source));
        var clone=new GameObject((string)result["id"]);
        int start=Live.Count;
        try {
            if (parent!=null) clone.Parent=parent;
            if (position.HasValue) {
                var t=clone.transform ?? throw new InvalidOperationException("A pose requires a spatial root.");
                t.LocalPosition=position.Value;
                t.LocalRotation=rotation.Value;
            }
            Bind(result["entries"].AsArray(),true);
            return clone;
        } catch {
            Live.RemoveRange(start,Live.Count-start);
            Call("cancelSpawn",clone.Id,"",true);
            throw;
        }
    }
}
