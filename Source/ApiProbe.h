#pragma once

inline constexpr auto eventProbe = R"cs(using Lightsteam;
using Lightsteam.UI;

public class EventProbe : Behaviour
{
    int clicks;
    public override void Start()
    {
        var toggle = Interface.Create("Toggle", Interface.Create("Canvas")).GetComponent<Toggle>();
        toggle.OnEvent += e =>
        {
            if (e.Name != "OnClick") return;
            Debug.Log("Click " + toggle.Checked);
            e.Handled = ++clicks == 1;
        };
        toggle.OnValueChanged += value => Debug.Log("Changed " + value);
        toggle.Focus();
    }
})cs";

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
    public Material surface;
    public RenderTexture feed;
    public Skybox sky;
    public AudioClip signal;
    public AudioPlaylist score;
    int plays;
    void CheckAudio()
    {
        Check(signal != null, "typed audio field");
        var listener = gameObject.AddComponent<AudioListener>();
        listener.OverrideCamera = true;
        Check(listener.OverrideCamera, "listener override");
        var first = gameObject.AddComponent<AudioSource>();
        var second = gameObject.AddComponent<AudioSource>();
        Check(first != second && gameObject.GetComponents<AudioSource>().Length == 2, "audio entries");
        first.Clip = signal;
        first.TimeMode = AudioTimeMode.World;
        first.Volume = 0;
        first.OnPlay += () => plays++;
        first.Play();
        first.Time = .25;
        first.Pause();
        Check(first.IsPaused && first.Time == .25 && first.Clip.Id == signal.Id, "audio pause and seek");
        first.Resume();
        Check(first.IsPlaying, "audio resume");
        second.PlayOneShot(signal, 0);
        Audio.PlayAtPoint(signal, new Vector3(1,2,3), 0);
        AudioMixer.Group("Music").Mute = true;
        Music.Play(signal);
        Music.Time = .125;
        Music.Play(signal);
        Check(Music.Time == .125 && Music.Current.Id == signal.Id && Music.IsPlaying, "persistent music");
        Music.Stop();
        Check(!Music.IsPlaying && AudioMixer.Group("Music").Mute, "mixer and stop");
        var player = gameObject.AddComponent<MusicPlayer>();
        player.PlayOnAwake = false;
        player.Playlist = score;
        Check(score != null && player.Playlist.Id == score.Id, "typed playlist");
        player.Play();
        Check(Music.IsPlaying && Music.Track == 0 && Music.Current != null && Music.Current.Id != signal.Id, "playlist dependency");
        Music.Next(0);
        Check(Music.Track == 1, "next track");
        Music.Previous(0);
        Check(Music.Track == 0, "previous track");
        Destroy(second);
    }
    GameObject cube, copy, spawned;
    Counter counter;
    MeshRenderer removed;
    int frame;
    void Check(bool ok,string reason) { if (!ok) throw new System.Exception(reason); }
    void CheckMaterials()
    {
        var renderer=cube.GetComponent<MeshRenderer>();
        var original=renderer.SharedMaterial;
        renderer.SharedMaterial=surface;
        Check(renderer.SharedMaterial==surface && Resource.FindAll<Material>().Length>0,"shared material");
        Check(Shader.Find("Custom/NewShader")==surface.Shader,"custom shader lookup by declared name");
        var own=renderer.Material;
        Check(own!=surface && own==renderer.Material && renderer.SharedMaterial==own,"private material");
        own.SetFloat("strength",.5f);
        Check(own.GetFloat("strength")==.5f && surface.GetFloat("strength")==0,"private value");
        Check(Fails(()=>own.SetFloat("nothing",1)) && Fails(()=>own.SetFloat("tint",1)),"property checks");
        own.SetColor("tint",Color.Red);
        own.SetTexture("albedo",feed);
        Check(own.GetTexture("albedo")==feed,"Render texture material binding");
        own.SetTexture("albedo",null);
        Check(own.GetColor("tint")==Color.Red && own.HasProperty("albedo") && !own.HasProperty("nothing"),"property access");
        own.ResetProperty("tint");
        Check(own.GetColor("tint")==Color.White,"property reset");
        own.Blend=BlendMode.Alpha;
        own.DepthWrite=false;
        Check(own.Blend==BlendMode.Alpha && !own.DepthWrite && surface.Blend==BlendMode.Opaque,"render state");
        own.ResetRenderState();
        Check(own.Blend==BlendMode.Opaque && own.DepthWrite,"render state reset");
        var unlit=Shader.Find("Lightsteam/Unlit");
        Check(unlit!=null && unlit.Properties.Length==2 && Shader.Find("Missing")==null,"shader lookup");
        var made=new Material(unlit) { Color=Color.Blue };
        renderer.SharedMaterial=made;
        Check(renderer.SharedMaterial==made && new Material(made).Color==Color.Blue,"created material");
        int id=Shader.PropertyToID("globalTint");
        Shader.SetGlobalColor(id,new Color(.5f,.25f,1));
        var tint=Shader.GetGlobalColor("globalTint");
        Check(id==Shader.PropertyToID("globalTint") && System.MathF.Abs(tint.R-.5f)<.001f && System.MathF.Abs(tint.G-.25f)<.001f,"global color");
        Shader.SetGlobalFloat("globalNumber",3);
        Check(Shader.GetGlobalFloat("globalNumber")==3 && Shader.GetGlobalFloat("unset")==0,"global number");
        Shader.SetGlobalInt("globalCount",7);
        Check(Shader.GetGlobalInt("globalCount")==7 && Shader.GetGlobalInt("unset")==0,"global integer");
        var wind=new Vector4(2,-3,4,0);
        Shader.SetGlobalVector("globalWind",wind);
        Check(Shader.GetGlobalVector("globalWind")==wind,"global vector");
        var translation=Matrix4x4.TRS(Vector3.Right,Quaternion.Identity,Vector3.One);
        Shader.SetGlobalMatrix("globalMatrix",translation);
        Check(Shader.GetGlobalMatrix("globalMatrix").TransformPoint(Vector3.Zero)==Vector3.Right,"global matrix");
        renderer.SharedMaterial=original;
        Destroy(made);
        Check(Fails(()=>made.GetFloat("color")),"material release");
    }
    void CheckLights()
    {
        var node=GameObject.Create("Lamp");
        var light=node.AddComponent<Light>();
        var particles=node.AddComponent<ParticleEmitter>();
        Check(particles.RenderMode==ParticleRenderMode.Solid,"solid burst default");
        particles.RenderMode=ParticleRenderMode.AlphaBillboard;
        particles.SortingLayer=-4;
        particles.SortingOrder=19;
        Check(particles.RenderMode==ParticleRenderMode.AlphaBillboard && particles.SortingLayer==-4 &&
            particles.SortingOrder==19,"billboard settings");
        Check(Fails(()=>particles.SortingOrder=32768) && particles.SortingOrder==19,"billboard sorting range");
        light.Type=LightType.Spot;
        light.Color=Color.Red;
        light.Intensity=2;
        light.Range=5;
        light.SpotAngle=60;
        light.InnerSpotAngle=20;
        Check(light.Type==LightType.Spot && light.Color==Color.Red && light.Intensity==2 && light.Range==5 &&
            light.SpotAngle==60 && light.InnerSpotAngle==20,"light settings");
        Check(Fails(()=>light.Intensity=-1) && light.Intensity==2,"light validation");
        RenderSettings.AmbientLight=new Color(.25f,.5f,0);
        Check(RenderSettings.AmbientLight==new Color(.25f,.5f,0),"ambient light");
        Destroy(node);
    }
    static bool Fails(System.Action action)
    {
        try { action(); } catch (System.Exception) { return true; }
        return false;
    }
    public override void Start()
    {
        CheckAudio();
        var hud = Lightsteam.UI.Interface.Create("Canvas");
        var canvas = hud.GetComponent<Lightsteam.UI.Canvas>();
        Check(canvas != null && canvas.Backend == "Project", "Canvas creation");
        canvas.SetPointerRay(new Ray(new Vector3(0,0,4), new Vector3(0,0,-1)), 8);
        canvas.ResetPointerRay();
        canvas.Backend = "CPU";
        var button = Lightsteam.UI.Interface.Create("Button", hud);
        var control = button.GetComponent<Lightsteam.UI.Button>();
        control.ClickSound = signal;
        Check(control.ClickSound.Id == signal.Id, "UI sound override");
        var rect = button.GetComponent<Lightsteam.UI.RectTransform>();
        rect.Width = 271;
        Check(rect.Width == 271 && button.GetComponent<Lightsteam.UI.Button>() != null, "UI component round trip");
        canvas.Backend = "GPU";
        Check(canvas.Backend == "GPU", "UI backend switching");
        Destroy(hud);
        var lens=gameObject.GetComponent<Camera>();
        Check(feed!=null && sky!=null && lens!=Camera.Main,"Camera resources");
        lens.RenderMode=CameraRenderMode.RenderTexture;
        lens.TargetTexture=feed;
        lens.Skybox=sky;
        sky.PrimaryProbeIntensity=.6f;
        sky.SecondaryProbeIntensity=.25f;
        Check(sky.PrimaryProbeIntensity==.6f && sky.SecondaryProbeIntensity==.25f,"Local reflection intensities");
        lens.ClearFlags=CameraClearFlags.Skybox;
        Check(lens.TargetTexture==feed && lens.Skybox==sky && lens.PixelRect.Width==128,"Render texture resolution");
        lens.Render();
        Check(Scene.BuildIndex==0 && Scene.SceneCount==1 && Scene.Root!=null,"scene metadata");
        foreach (PrimitiveType shape in System.Enum.GetValues<PrimitiveType>()) {
            var obj=GameObject.CreatePrimitive(shape);
            Check(obj.GetComponent<MeshRenderer>().Mesh!=null && obj.GetComponent<Collider>()!=null,"primitive "+shape);
            if (shape==PrimitiveType.Cube) cube=obj;
            else Destroy(obj);
        }
        cube.transform.Position=Vector3.Back*5;
        CheckMaterials();
        CheckLights();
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
            Check(Music.IsPlaying && Music.Length > .9, "playlist stream");
            Music.Stop();
            Check(plays == 1 && gameObject.GetComponents<AudioSource>().Length == 1, "audio events and removal");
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
