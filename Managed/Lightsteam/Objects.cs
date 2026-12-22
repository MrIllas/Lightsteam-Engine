using System.Reflection;
using System.Text.Json.Nodes;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

[AttributeUsage(AttributeTargets.Class,AllowMultiple=true,Inherited=true)]
public sealed class RequireComponentAttribute(Type type) : Attribute
{
    public Type Type => type;
}

[AttributeUsage(AttributeTargets.Class,Inherited=true)]
public sealed class DisallowMultipleComponentAttribute : Attribute;

public enum PrimitiveType { Cube, Cylinder, IcoSphere, Plane, Quad, UVSphere }

public abstract partial class Component
{
    public bool IsValid => owner is { IsValid:true } && (this switch {
        Behaviour b => !b.removed,
        Collider c => c.IsAlive,
        Transform => token!=null,
        _ => token!=null && token==(string)Call("componentId",owner.Id,Kind)
    });
    public T GetComponent<T>() where T:Component => gameObject.GetComponent<T>();
    public T[] GetComponents<T>() where T:Component => gameObject.GetComponents<T>();
    public bool TryGetComponent<T>(out T component) where T:Component => gameObject.TryGetComponent(out component);
    public T GetComponentInParent<T>(bool includeInactive=false) where T:Component => gameObject.GetComponentInParent<T>(includeInactive);
    public T GetComponentInChildren<T>(bool includeInactive=false) where T:Component => gameObject.GetComponentInChildren<T>(includeInactive);
    public T[] GetComponentsInChildren<T>(bool includeInactive=false) where T:Component => gameObject.GetComponentsInChildren<T>(includeInactive);
}

public abstract partial class Behaviour
{
    public static void Destroy(GameObject target,float delay=0) => target?.Destroy(delay);
    public static void Destroy(Component target,float delay=0) => Session.Destroy(target,delay);
    public static GameObject Instantiate(GameObject original,GameObject parent=null) => GameObject.Instantiate(original,parent);
    public static GameObject Instantiate(Prefab original,GameObject parent=null) => GameObject.Instantiate(original,parent);
    public static GameObject Instantiate(GameObject original,Vector3 position,Quaternion rotation,GameObject parent=null)
        => GameObject.Instantiate(original,position,rotation,parent);
    public static GameObject Instantiate(Prefab original,Vector3 position,Quaternion rotation,GameObject parent=null)
        => GameObject.Instantiate(original,position,rotation,parent);
}

public sealed partial class GameObject
{
    ulong handle;
    internal ulong Handle => generation!=Session.Generation ? 0 : handle!=0 ? handle : handle=Lookup(Id);
    public unsafe bool IsValid => generation==Session.Generation && (Session.Preview ? (bool)Call("exists",Id) : Native->Alive(Handle)!=0);
    public bool ActiveInHierarchy => Read<bool>("activeHierarchy");
    public bool TryGetComponent<T>(out T component) where T:Component => (component=GetComponent<T>())!=null;
    public T GetComponentInParent<T>(bool includeInactive=false) where T:Component
    {
        for (var o=this;o!=null;o=o.Parent)
            if ((o==this || includeInactive || o.ActiveInHierarchy) && o.TryGetComponent(out T c)) return c;
        return null;
    }
    IEnumerable<GameObject> Subtree(bool includeInactive)
    {
        yield return this;
        foreach (var child in Children)
            if (includeInactive || child.ActiveInHierarchy)
                foreach (var item in child.Subtree(includeInactive)) yield return item;
    }
    public T GetComponentInChildren<T>(bool includeInactive=false) where T:Component =>
        Subtree(includeInactive).Select(o=>o.GetComponent<T>()).FirstOrDefault(c=>c!=null);
    public T[] GetComponentsInChildren<T>(bool includeInactive=false) where T:Component =>
        Subtree(includeInactive).SelectMany(o=>o.GetComponents<T>()).ToArray();
    public static GameObject[] FindAll(string name,bool includeInactive=false) =>
        Scene.Objects(includeInactive,name ?? throw new ArgumentNullException(nameof(name)));
    public static T[] FindObjectsOfType<T>(bool includeInactive=false) where T:Component
    {
        var type=typeof(T);
        if (type!=typeof(Transform) && type!=typeof(Camera) && type!=typeof(MeshRenderer) && type!=typeof(Material))
            return Scene.GetAllGameObjects(includeInactive).SelectMany(o=>o.GetComponents<T>()).ToArray();
        var rows=Call("componentsOfType",includeInactive?"all":"active",type.Name).AsArray();
        var results=new T[rows.Count];
        for (int i=0;i<results.Length;i++) {
            var c=Activator.CreateInstance<T>();
            c.owner=new GameObject((string)rows[i][0]);
            c.token=(string)rows[i][1];
            if (c is Transform t) c.owner.cachedTransform=t;
            results[i]=c;
        }
        return results;
    }

    public T AddComponent<T>() where T:Component => (T)AddComponent(typeof(T));
    public Component AddComponent(Type type)
    {
        Check();
        Session.CheckMutation(this);
        return Add(type,[]);
    }
    Component Add(Type type,HashSet<Type> adding)
    {
        if (type==null || type.IsAbstract || type.ContainsGenericParameters || !type.IsSubclassOf(typeof(Component)))
            throw new ArgumentException("Expected a concrete component type.",nameof(type));
        if (!adding.Add(type)) throw new InvalidOperationException("Circular component dependency: "+type.Name);
        if (type.IsSubclassOf(typeof(Behaviour))) {
            var limit=Session.UniqueBase(type);
            if (limit!=null && GetComponents<Behaviour>().Any(limit.IsInstanceOfType))
                throw new InvalidOperationException("Duplicate component: "+limit.Name);
            foreach (var requirement in type.GetCustomAttributes<RequireComponentAttribute>()) {
                var t=requirement.Type;
                if (typeof(Behaviour).IsAssignableFrom(t) ? !GetComponents<Behaviour>().Any(t.IsInstanceOfType) : Resolve(t)==null)
                    Add(t,adding);
            }
            adding.Remove(type);
            return Session.Attach(this,type);
        }
        adding.Remove(type);
        if (type.IsSubclassOf(typeof(Collider))) return Collider.Add(this,type);
        if (type!=typeof(Transform) && type!=typeof(Camera) && type!=typeof(Material) && type!=typeof(MeshRenderer))
            throw new ArgumentException("Unsupported native component: "+type);
        Call("addComponent",Id,type.Name,true);
        return Resolve(type);
    }
    public void Destroy(float delay)
    {
        if (delay<=0) Destroy();
        else Session.Destroy(this,delay);
    }
    public static GameObject CreatePrimitive(PrimitiveType type)
    {
        Session.CheckMutation();
        return From((string)Call("primitive","",type.ToString(),true));
    }
    public static GameObject Instantiate(GameObject original,GameObject parent=null) =>
        Session.Spawn(original,null,parent,null,null);
    public static GameObject Instantiate(GameObject original,Vector3 position,Quaternion rotation,GameObject parent=null) =>
        Session.Spawn(original,null,parent,position,rotation);
    public static GameObject Instantiate(Prefab original,GameObject parent=null) =>
        Session.Spawn(null,original,parent,null,null);
    public static GameObject Instantiate(Prefab original,Vector3 position,Quaternion rotation,GameObject parent=null) =>
        Session.Spawn(null,original,parent,position,rotation);
}

public static partial class Scene
{
    public static GameObject Root => GameObject.From((string)Call("root"));
    public static int BuildIndex => (int)Call("buildIndex");
    public static int SceneCount => (int)Call("sceneCount");
    public static bool Raycast(Ray ray,out RaycastHit hit,float maxDistance=float.PositiveInfinity,
        int layerMask=Physics.DefaultRaycastLayers,QueryTriggerInteraction queryTriggerInteraction=QueryTriggerInteraction.UseGlobal,
        RaycastTarget target=RaycastTarget.Colliders) =>
        Physics.Raycast(ray,out hit,maxDistance,layerMask,queryTriggerInteraction,target);
    public static void Reload()
    {
        int index=BuildIndex;
        if (index<0) throw new InvalidOperationException("Current scene is not enabled in Build Settings.");
        Load(index);
    }
    public static GameObject[] GetRootGameObjects(bool includeInactive=false) =>
        ObjectList("rootObjects",includeInactive?"all":"active");
    public static GameObject[] GetAllGameObjects(bool includeInactive=false) => Objects(includeInactive,null);
    internal static GameObject[] Objects(bool includeInactive,string name) =>
        ObjectList(name==null?"objects":"namedObjects",includeInactive?"all":"active",name ?? "");
}

public sealed class Prefab : Resource
{
    internal Prefab(string id) : base(id) {}
    public static new Prefab Find(string id) => Resource.Find(id) as Prefab;
}
public sealed class MaterialAsset : Resource
{
    internal MaterialAsset(string id) : base(id) {}
    public static new MaterialAsset Find(string id) => Resource.Find(id) as MaterialAsset;
}
public partial class Resource
{
    public string Name => (string)Call("resourceName",Id);
    public static T[] FindAll<T>() where T:Resource => Call("resources").AsArray().Select(pair=>FromType((string)pair[0],(int)pair[1])).OfType<T>().ToArray();
}

public sealed partial class MeshRenderer
{
    public Mesh Mesh {
        get => Lightsteam.Mesh.Find(gameObject.Read<string>("mesh"));
        set => gameObject.Write("mesh",value?.Id ?? "");
    }
}

public sealed partial class Material
{
    public MaterialAsset Asset {
        get => MaterialAsset.Find(ResourceId);
        set => gameObject.Write("material",value?.Id ?? "");
    }
    public string[] Properties => gameObject.Read<string[]>("uniforms");
    public bool HasProperty(string name) => Properties.Contains(name);
    public int GetInt(string name) => gameObject.Read<int>("uniform",name);
    public bool GetBool(string name) => gameObject.Read<bool>("uniform",name);
    float[] Channels(string name,int size)
    {
        var channels=gameObject.Read<float[]>("uniform",name);
        if (channels.Length!=size) throw new ArgumentException("Wrong vector size: "+name);
        return channels;
    }
    public Vector2 GetVector2(string name) { var v=Channels(name,2); return new(v[0],v[1]); }
    public Vector3 GetVector3(string name) { var v=Channels(name,3); return new(v[0],v[1],v[2]); }
    public Vector4 GetVector(string name) { var v=Channels(name,4); return new(v[0],v[1],v[2],v[3]); }
    public Color GetColor(string name) { var v=GetVector(name); return new(v.X,v.Y,v.Z,v.W); }
    public Texture GetTexture(string name) => Texture.Find(gameObject.Read<string>("uniform",name));
}
