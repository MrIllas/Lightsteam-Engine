#pragma once

inline constexpr auto apiProbe = R"cs(using Lightsteam;

[RequireComponent(typeof(MeshRenderer)), DisallowMultipleComponent]
public class Counter : Behaviour
{
    public int value;
    public GameObject target;
    public Counter peer;
    public int starts;
    public override void Awake() {
        if (value!=42 || target!=null && target.Id!=gameObject.Id || peer!=this)
            throw new System.Exception("Spawned fields were not ready in Awake");
    }
    public override void Start() { starts++; }
    public override void OnDestroy() {
        if (gameObject.Name=="Dynamic") {
            try { gameObject.AddComponent<BoxCollider>(); }
            catch (System.InvalidOperationException) { Debug.Log("Counter removed"); return; }
            throw new System.Exception("Attached a component to a dying object");
        }
        Debug.Log("Counter removed");
    }
}

public class ApiProbe : Behaviour
{
    public Prefab template;
    public MaterialAsset surface;
    GameObject cube, copy, spawned;
    Counter counter;
    MeshRenderer removed;
    int frame;
    void Check(bool ok,string reason) { if (!ok) throw new System.Exception(reason); }
    public override void Start()
    {
        Check(Scene.BuildIndex==0 && Scene.SceneCount==1 && Scene.Root!=null,"scene metadata");
        foreach (PrimitiveType shape in System.Enum.GetValues<PrimitiveType>()) {
            var obj=GameObject.CreatePrimitive(shape);
            Check(obj.GetComponent<MeshRenderer>().Mesh!=null && obj.GetComponent<Collider>()!=null,"primitive "+shape);
            if (shape==PrimitiveType.Cube) cube=obj;
            else Destroy(obj);
        }
        cube.transform.Position=Vector3.Back*5;
        var mat=cube.GetComponent<Material>();
        var original=mat.Asset;
        mat.Asset=surface;
        Check(mat.ResourceId==surface.Id && Resource.FindAll<MaterialAsset>().Length>0,"material binding");
        mat.Asset=original;
        var node=GameObject.Create("Dynamic");
        counter=node.AddComponent<Counter>();
        counter.target=node;
        counter.peer=counter;
        counter.value=42;
        Check(node.TryGetComponent(out removed),"required renderer");
        removed.Mesh=cube.GetComponent<MeshRenderer>().Mesh;
        bool duplicate=false;
        try { node.AddComponent<Counter>(); } catch (System.InvalidOperationException) { duplicate=true; }
        Check(duplicate,"duplicate script");
        Check(node.GetComponents<Component>().Length==3,"enumerate all components");
        copy=Instantiate(node);
        copy.Name="Copy";
        spawned=Instantiate(template,new Vector3(3,4,5),Quaternion.Identity,copy);
        Check(spawned.Name=="Spawned","prefab binding");
        Destroy(node,.04f);
    }
    public override void Update()
    {
        frame++;
        if (frame==2) {
            var clone=copy.GetComponent<Counter>();
            Check(clone.starts==1 && clone.target.Id==copy.Id && clone.peer==clone,"remap");
            Check(spawned.GetComponentInParent<Counter>()==clone && copy.GetComponentInChildren<Transform>()!=null,"hierarchy");
            Check(GameObject.FindAll("Copy").Length==1 && GameObject.FindObjectsOfType<Counter>().Length>=1,"discovery");
            Check(spawned.transform.Position==new Vector3(3,4,5),"parented pose");
            copy.Active=false;
            Check(!spawned.ActiveInHierarchy && GameObject.FindAll("Copy").Length==0 && GameObject.FindAll("Copy",true).Length==1,"inactive");
            copy.Active=true;
            Destroy(clone);
        }
        if (frame==3) {
            Check(copy.GetComponent<Counter>()==null,"remove script");
            removed=copy.GetComponent<MeshRenderer>();
            Destroy(removed);
        }
        if (frame==4) {
            var replacement=copy.AddComponent<MeshRenderer>();
            Check(replacement.IsValid && !removed.IsValid,"stale component");
            Debug.Success("API verified");
            if (!Application.IsEditor) System.IO.File.WriteAllText("api-pass.txt","passed");
        }
    }
    public override void OnDrawGameGizmos()
    {
        if (frame<4) return;
        Gizmos.Color=Color.Green;
        Gizmos.DrawMesh(cube.GetComponent<MeshRenderer>().Mesh,Vector3.Back*4,Quaternion.Identity,Vector3.One);
    }
})cs";
