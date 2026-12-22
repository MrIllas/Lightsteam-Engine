using System.Runtime.InteropServices;
using System.Text.Json.Nodes;
using Matrix = System.Numerics.Matrix4x4;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

public readonly partial struct Matrix4x4
{
    readonly Matrix value;
    Matrix4x4(Matrix matrix) => value = matrix;
    internal static Matrix4x4 FromNative(Matrix matrix) => new(Matrix.Transpose(matrix));
    public static Matrix4x4 Identity => new(Matrix.Identity);
    public static Matrix4x4 TRS(Vector3 position, Quaternion rotation, Vector3 scale)
    {
        var q = new System.Numerics.Quaternion(rotation.X,rotation.Y,rotation.Z,rotation.W);
        return new(Matrix.CreateScale(scale.X,scale.Y,scale.Z) *
            Matrix.CreateFromQuaternion(q.LengthSquared() > 0 ? System.Numerics.Quaternion.Normalize(q) : System.Numerics.Quaternion.Identity) *
            Matrix.CreateTranslation(position.X,position.Y,position.Z));
    }
    public static Matrix4x4 operator *(Matrix4x4 a, Matrix4x4 b) => new(b.value * a.value);
    public Vector3 TransformPoint(Vector3 point)
    {
        var p = System.Numerics.Vector3.Transform(new System.Numerics.Vector3(point.X,point.Y,point.Z), value);
        return new(p.X,p.Y,p.Z);
    }

    // System.Numerics uses row vectors. The native API uses column vectors.
    internal JsonArray Encode() => new(value.M11,value.M21,value.M31,value.M41,
        value.M12,value.M22,value.M32,value.M42, value.M13,value.M23,value.M33,value.M43,
        value.M14,value.M24,value.M34,value.M44);
    internal static Matrix4x4 Read(JsonNode m) => new(new Matrix(
        (float)m[0],(float)m[4],(float)m[8],(float)m[12],
        (float)m[1],(float)m[5],(float)m[9],(float)m[13],
        (float)m[2],(float)m[6],(float)m[10],(float)m[14],
        (float)m[3],(float)m[7],(float)m[11],(float)m[15]));
}

[Usage("Use OnDrawGameGizmos for interactive Game view and exported game drawings. OnDrawGizmos and OnDrawGizmosSelected target Scene only. Update and LateUpdate draw in Scene without interaction.")]
public static class Gizmos
{
    [ThreadStatic] static JsonArray commands;
    [ThreadStatic] static List<Vector3> endpoints;
    [ThreadStatic] static string scope;
    static int sequence;
    static bool needsReset;
    static void EnsureReset()
    {
        if (commands == null || !needsReset) return;
        commands.Add(new JsonArray("reset"));
        needsReset = false;
    }

    static JsonArray Pending {
        get {
            EnsureReset();
            FlushLines();
            return commands;
        }
    }
    static Color color = new(1,1,1);
    static Matrix4x4 matrix = Matrix4x4.Identity;
    static bool depth = true;
    static float width = 1;
    internal static bool Changed { get; private set; }

    public static Color Color {
        get => color;
        set { if (commands == null) return; color = value; Pending.Add(new JsonArray(nameof(Color),value.R,value.G,value.B,value.A)); }
    }
    public static Matrix4x4 Matrix {
        get => matrix;
        set { if (commands == null) return; matrix = value; Pending.Add(new JsonArray(nameof(Matrix),value.Encode())); }
    }
    public static bool DepthTest {
        get => depth;
        set { if (commands == null) return; depth = value; Pending.Add(new JsonArray(nameof(DepthTest),value)); }
    }
    public static float LineWidth {
        get => width;
        set { if (commands == null) return; width = value; Pending.Add(new JsonArray(nameof(LineWidth),value)); }
    }

    internal static void Begin(JsonArray buffer, string owner = null)
    {
        commands = buffer;
        scope = owner;
        sequence = 0;
        Changed = false;
        needsReset = true;
    }

    internal static void End()
    {
        // Update and LateUpdate keep their commands for the next Scene draw.
        if (scope == null) FlushLines();
        else endpoints?.Clear();
        commands = null;
        scope = null;
        color = new(1,1,1);
        matrix = Matrix4x4.Identity;
        depth = true;
        width = 1;
    }

    internal static void Flush()
    {
        FlushLines();
        if (commands.Count == 0) return;
        Call("gizmoDraw",value:commands);
        commands = new JsonArray();
    }

    static JsonArray V(Vector3 v) => new(v.X,v.Y,v.Z);
    static JsonArray Q(Quaternion q) => new(q.X,q.Y,q.Z,q.W);
    static Vector3 Vector(JsonNode n) => new((float)n[0],(float)n[1],(float)n[2]);
    static JsonNode Handle(string id, JsonArray command)
    {
        if (Pending.Count > 0) Flush();
        command.Add(scope + (id == null ? "/#" + sequence++ : "/id/" + id));
        return Call("gizmoHandle",value:command);
    }
    static Vector3 Move(Vector3 position, string id, JsonArray command)
    {
        var result = Vector(Handle(id,command));
        Changed |= result != position;
        return result;
    }

    static void FlushLines()
    {
        if (endpoints == null || endpoints.Count == 0) return;
        if (endpoints.Count == 2)
            commands.Add(new JsonArray(nameof(DrawLine),V(endpoints[0]),V(endpoints[1])));
        else {
            // One binary payload holds all consecutive XYZ pairs.
            var bytes = MemoryMarshal.AsBytes(CollectionsMarshal.AsSpan(endpoints));
            commands.Add(new JsonArray("DrawLines",JsonValue.Create(bytes.ToArray())));
        }
        endpoints.Clear();
    }

    public static void DrawLine(Vector3 from,Vector3 to)
    {
        if (commands == null) return;
        EnsureReset();
        endpoints ??= new();
        endpoints.Add(from);
        endpoints.Add(to);
    }
    public static void DrawRay(Vector3 origin,Vector3 direction) =>
        Pending?.Add(new JsonArray(nameof(DrawRay),V(origin),V(direction)));
    public static void DrawSphere(Vector3 center,float radius) =>
        Pending?.Add(new JsonArray(nameof(DrawSphere),V(center),radius));
    public static void DrawCube(Vector3 center,Vector3 size) =>
        Pending?.Add(new JsonArray(nameof(DrawCube),V(center),V(size)));
    public static void DrawWireSphere(Vector3 center,float radius) =>
        Pending?.Add(new JsonArray(nameof(DrawWireSphere),V(center),radius));
    public static void DrawWireCube(Vector3 center,Vector3 size) =>
        Pending?.Add(new JsonArray(nameof(DrawWireCube),V(center),V(size)));
    public static void DrawFrustum(Vector3 position,Quaternion rotation,float verticalFov,float nearPlane,float farPlane,float aspect) =>
        Pending?.Add(new JsonArray(nameof(DrawFrustum),V(position),Q(rotation),verticalFov,nearPlane,farPlane,aspect));
    public static void DrawArc(Vector3 center,Vector3 normal,Vector3 from,float degrees,float radius) =>
        Pending?.Add(new JsonArray(nameof(DrawArc),V(center),V(normal),V(from),degrees,radius));
    public static void DrawBezier(Vector3 start,Vector3 control1,Vector3 control2,Vector3 end) =>
        Pending?.Add(new JsonArray(nameof(DrawBezier),V(start),V(control1),V(control2),V(end)));
    public static void DrawMesh(Mesh mesh,Vector3 position,Quaternion rotation,Vector3 scale)
    {
        if (mesh != null) Pending?.Add(new JsonArray(nameof(DrawMesh),mesh.Id,V(position),Q(rotation),V(scale)));
    }
    public static void DrawIcon(Vector3 position,Texture texture,float pixels = 24)
    {
        if (texture != null) Pending?.Add(new JsonArray(nameof(DrawIcon),V(position),texture.Id,pixels));
    }
    public static void DrawText(Vector2 pixels,string text) =>
        Pending?.Add(new JsonArray(nameof(DrawText),pixels.X,pixels.Y,text ?? ""));
    public static void DrawLabel(Vector3 position,string text) =>
        Pending?.Add(new JsonArray(nameof(DrawLabel),V(position),text ?? ""));

    public static Vector3 PositionHandle(Vector3 position,Quaternion rotation = default,string id = null) =>
        scope == null ? position : Move(position,id,new JsonArray(nameof(PositionHandle),V(position),Q(rotation)));
    public static Quaternion RotationHandle(Quaternion rotation,Vector3 position,string id = null)
    {
        if (scope == null) return rotation;
        var n = Handle(id,new JsonArray(nameof(RotationHandle),Q(rotation),V(position)));
        var result = new Quaternion((float)n[0],(float)n[1],(float)n[2],(float)n[3]);
        Changed |= result != rotation;
        return result;
    }
    public static Vector3 ScaleHandle(Vector3 scale,Vector3 position,Quaternion rotation = default,string id = null) =>
        scope == null ? scale : Move(scale,id,new JsonArray(nameof(ScaleHandle),V(scale),V(position),Q(rotation)));
    public static float RadiusHandle(Vector3 center,float radius,string id = null)
    {
        if (scope == null) return radius;
        float result = (float)Handle(id,new JsonArray(nameof(RadiusHandle),V(center),radius));
        Changed |= result != radius;
        return result;
    }
    public static Vector3 Slider(Vector3 position,Vector3 direction,string id = null) =>
        scope == null ? position : Move(position,id,new JsonArray(nameof(Slider),V(position),V(direction)));
    public static bool Button(Vector3 position,float pixels = 8,string id = null)
    {
        if (scope == null) return false;
        bool clicked = (bool)Handle(id,new JsonArray(nameof(Button),V(position),pixels));
        Changed |= clicked;
        return clicked;
    }
    public static Vector3 FreeMoveHandle(Vector3 position,string id = null) =>
        scope == null ? position : Move(position,id,new JsonArray(nameof(FreeMoveHandle),V(position)));
}
