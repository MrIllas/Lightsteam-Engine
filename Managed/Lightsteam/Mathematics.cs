using N = System.Numerics;

namespace Lightsteam;

public readonly partial record struct Vector2
{
    public static Vector2 Zero => default;
    public static Vector2 One => new(1,1);
    public static Vector2 operator -(Vector2 a) => new(-a.X,-a.Y);
    public static Vector2 operator *(float b,Vector2 a) => a*b;
    public static Vector2 operator /(Vector2 a,float b) => a*(1/b);
    public float Length() => MathF.Sqrt(Dot(this,this));
    public Vector2 Normalized() => Length() is > 0 and var length ? this/length : Zero;
    public static float Distance(Vector2 a,Vector2 b) => (a-b).Length();
    public static float Dot(Vector2 a,Vector2 b) => a.X*b.X+a.Y*b.Y;
    public static Vector2 Lerp(Vector2 a,Vector2 b,float t) => a+(b-a)*t;
}

public readonly partial record struct Vector3
{
    public static Vector3 One => new(1,1,1);
    public static Vector3 Down => -Up;
    public static Vector3 Left => -Right;
    public static Vector3 Back => -Forward;
    public static Vector3 operator -(Vector3 a) => new(-a.X,-a.Y,-a.Z);
    public static float Distance(Vector3 a,Vector3 b) => (a-b).Length();
    public static Vector3 Lerp(Vector3 a,Vector3 b,float t) => a+(b-a)*t;
    public static Vector3 MoveTowards(Vector3 current,Vector3 target,float maxDistanceDelta)
    {
        var offset=target-current;
        float length=offset.Length();
        return length==0 || length<=maxDistanceDelta ? target : current+offset*(maxDistanceDelta/length);
    }
    public static Vector3 Reflect(Vector3 direction,Vector3 normal)
    {
        var n=normal.Normalized();
        return direction-2*Dot(direction,n)*n;
    }
    public static float Angle(Vector3 from,Vector3 to)
    {
        float length=from.Length()*to.Length();
        return length==0 ? 0 : MathF.Acos(Math.Clamp(Dot(from,to)/length,-1,1))*180/MathF.PI;
    }
}

public readonly partial record struct Quaternion
{
    N.Quaternion Unit()
    {
        var q=new N.Quaternion(X,Y,Z,W);
        return q.LengthSquared()>0 ? N.Quaternion.Normalize(q) : N.Quaternion.Identity;
    }
    static Quaternion From(N.Quaternion q) => new(q.X,q.Y,q.Z,q.W);
    public static Quaternion Euler(float x,float y,float z) =>
        AngleAxis(x,Vector3.Right)*AngleAxis(y,Vector3.Up)*AngleAxis(z,Vector3.Forward);
    public static Quaternion Euler(Vector3 degrees) => Euler(degrees.X,degrees.Y,degrees.Z);
    public static Quaternion Inverse(Quaternion q) => From(N.Quaternion.Inverse(new(q.X,q.Y,q.Z,q.W)));
    public static Quaternion Lerp(Quaternion a,Quaternion b,float t) => From(N.Quaternion.Lerp(a.Unit(),b.Unit(),t));
    public static Quaternion Slerp(Quaternion a,Quaternion b,float t) => From(N.Quaternion.Slerp(a.Unit(),b.Unit(),t));
    public static Vector3 operator *(Quaternion q,Vector3 v)
    {
        var p=N.Vector3.Transform(new N.Vector3(v.X,v.Y,v.Z),q.Unit());
        return new(p.X,p.Y,p.Z);
    }
    public static Quaternion LookRotation(Vector3 forward) => LookRotation(forward,Vector3.Up);
    public static Quaternion LookRotation(Vector3 forward,Vector3 upwards)
    {
        var z=forward.Normalized();
        if (z==Vector3.Zero) return Identity;
        var x=Vector3.Cross(upwards,z);
        if (x.Length()<1e-6f) x=Vector3.Cross(MathF.Abs(z.Y)<.99f ? Vector3.Up : Vector3.Right,z);
        x=x.Normalized();
        var y=Vector3.Cross(z,x);
        return From(N.Quaternion.CreateFromRotationMatrix(new N.Matrix4x4(
            x.X,x.Y,x.Z,0,y.X,y.Y,y.Z,0,z.X,z.Y,z.Z,0,0,0,0,1)));
    }
}

public readonly partial struct Matrix4x4
{
    public Matrix4x4 Inverse => N.Matrix4x4.Invert(value,out var inverse) ? new(inverse) :
        throw new InvalidOperationException("Cannot invert a singular matrix.");
    public Matrix4x4 Transpose => new(N.Matrix4x4.Transpose(value));
    public Vector3 TransformDirection(Vector3 direction)
    {
        var p=N.Vector3.TransformNormal(new(direction.X,direction.Y,direction.Z),value);
        return new(p.X,p.Y,p.Z);
    }
}

public sealed partial class Transform
{
    public Vector3 Forward => Rotation*Vector3.Forward;
    public Vector3 Right => Rotation*Vector3.Right;
    public Vector3 Up => Rotation*Vector3.Up;
    public Vector3 TransformPoint(Vector3 point) => LocalToWorldMatrix.TransformPoint(point);
    public Vector3 InverseTransformPoint(Vector3 point) => LocalToWorldMatrix.Inverse.TransformPoint(point);
    public Vector3 TransformDirection(Vector3 direction) => Rotation*direction;
    public void LookAt(Vector3 target) => LookAt(target,Vector3.Up);
    public void LookAt(Vector3 target,Vector3 upwards)
    {
        var direction=target-Position;
        if (direction!=Vector3.Zero) Rotation=Quaternion.LookRotation(direction,upwards);
    }
    public void RotateAround(Vector3 point,Vector3 axis,float degrees)
    {
        if (axis==Vector3.Zero) return;
        var q=Quaternion.AngleAxis(degrees,axis);
        Position=point+q*(Position-point);
        Rotation=q*Rotation;
    }
}

public readonly partial record struct Color
{
    public static Color Red => new(1,0,0);
    public static Color Green => new(0,1,0);
    public static Color Blue => new(0,0,1);
    public static Color White => new(1,1,1);
    public static Color Black => new(0,0,0);
    public static Color Clear => default;
    public static Color Lerp(Color a,Color b,float t) => new(Mathf.Lerp(a.R,b.R,t),
        Mathf.Lerp(a.G,b.G,t),Mathf.Lerp(a.B,b.B,t),Mathf.Lerp(a.A,b.A,t));
}

public static partial class Mathf
{
    public const float Infinity=float.PositiveInfinity;
    public static float Clamp01(float value) => Math.Clamp(value,0,1);
    public static float SmoothStep(float from,float to,float t)
    {
        t=Clamp01(t);
        return Lerp(from,to,t*t*(3-2*t));
    }
    public static float MoveTowards(float current,float target,float maxDelta) =>
        MathF.Abs(target-current)<=maxDelta ? target : current+MathF.Sign(target-current)*maxDelta;
    public static float Repeat(float t,float length) => length>0 ? t-MathF.Floor(t/length)*length : 0;
    public static float PingPong(float t,float length) => length-MathF.Abs(Repeat(t,2*length)-length);
    public static bool Approximately(float a,float b) => a==b || MathF.Abs(a-b) <
        MathF.Max(1e-6f*MathF.Max(MathF.Abs(a),MathF.Abs(b)),8*float.Epsilon);
}

public static class Random
{
    public static float Value => System.Random.Shared.NextSingle();
    public static int Range(int min,int max) => System.Random.Shared.Next(min,max);
    public static float Range(float min,float max) => Mathf.Lerp(min,max,Value);
    public static Vector3 OnUnitSphere {
        get {
            float z=Range(-1f,1f), angle=Value*MathF.Tau, radius=MathF.Sqrt(1-z*z);
            return new(radius*MathF.Cos(angle),radius*MathF.Sin(angle),z);
        }
    }
    public static Vector3 InsideUnitSphere => OnUnitSphere*MathF.Cbrt(Value);
}
