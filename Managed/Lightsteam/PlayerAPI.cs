using System.Text.Json;
using System.Text.Json.Nodes;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

public sealed partial class Camera
{
    JsonNode Query(string key,JsonNode value=null) => Call("projection",gameObject.Id,key,value);

    public float NearClipPlane { get => (float)Query("near"); set => Query("near",value); }
    public float FarClipPlane { get => (float)Query("far"); set => Query("far",value); }
    public float Aspect => (float)Query("aspect");
    public Vector3 Forward => Query("forward").Deserialize<Vector3>();
    public Matrix4x4 ViewMatrix => Matrix4x4.Read(Query("view"));
    public Matrix4x4 ProjectionMatrix => Matrix4x4.Read(Query("projection"));

    public Vector3 WorldToScreenPoint(Vector3 world) =>
        Query("worldToScreen",new JsonArray(world.X,world.Y,world.Z)).Deserialize<Vector3>();
    public Vector3 ScreenToWorldPoint(Vector3 point) =>
        Query("screenToWorld",new JsonArray(point.X,point.Y,point.Z)).Deserialize<Vector3>();
    public Vector3 ScreenToWorldPoint(Vector2 point,float depth) => ScreenToWorldPoint(new Vector3(point.X,point.Y,depth));
    public Ray ScreenPointToRay(Vector2 point)
    {
        var ray=Query("ray",new JsonArray(point.X,point.Y));
        return new Ray(ray[0].Deserialize<Vector3>(),ray[1].Deserialize<Vector3>());
    }
    public bool IsVisible(Bounds bounds)
    {
        var min=bounds.Min;
        var max=bounds.Max;
        return (bool)Query("visible",new JsonArray(min.X,min.Y,min.Z,max.X,max.Y,max.Z));
    }
}

public static partial class Time
{
    public static int FrameCount => (int)Call("player","","frame");
    public static bool IsPaused => (bool)Call("player","","paused");
}

public static class Application
{
    public static bool IsEditor => (bool)Call("player","","editor");
    public static bool IsPlaying => (bool)Call("player","","playing");
    public static string Version => (string)Call("player","","version");
    public static string ProductName => (string)Call("player","","product");
    public static void Quit() => Call("player","","quit",true);
}

public static class Screen
{
    public static int Width => (int)Call("player","","width");
    public static int Height => (int)Call("player","","height");
    public static bool Fullscreen {
        get => (bool)Call("player","","fullscreen");
        set => Call("player","","fullscreen",value);
    }
    public static void SetResolution(int width,int height) => SetResolution(width,height,Fullscreen);
    public static void SetResolution(int width,int height,bool fullscreen) =>
        Call("player","","resolution",new JsonArray(width,height,fullscreen));
}

public static class Graphics
{
    public static string DeviceName => (string)Call("player","","device");
    public static string ApiVersion => (string)Call("player","","api");
    public static bool VSync {
        get => (bool)Call("player","","vsync");
        set => Call("player","","vsync",value);
    }
}

public enum CursorLockMode { None, Locked, Confined }

public static class Cursor
{
    public static bool Visible {
        get => (bool)Call("player","","cursor");
        set => Call("player","","cursor",value);
    }
    public static CursorLockMode LockState {
        get => (CursorLockMode)(int)Call("player","","lock");
        set => Call("player","","lock",(int)value);
    }
}

public static partial class Debug
{
    public static void DrawLine(Vector3 start,Vector3 end,Color? color=null,float duration=0,bool depthTest=true)
    {
        var c=color ?? new Color(1,1,1);
        Call("player","","line",new JsonArray(start.X,start.Y,start.Z,end.X,end.Y,end.Z,
            c.R,c.G,c.B,c.A,duration,depthTest));
    }
    public static void DrawRay(Vector3 origin,Vector3 direction,Color? color=null,float duration=0,bool depthTest=true) =>
        DrawLine(origin,origin+direction,color,duration,depthTest);
}
