#pragma once

// CheckValues needs no scene. Start covers everything that depends on the engine.
inline constexpr auto mathProbe = R"cs(using Lightsteam;

public class MathProbe : Behaviour
{
    public Vector2Int cell = new(1, 2);
    public Vector3Int voxel;
    public Rect area = new(1, 2, 3, 4);
    public Bounds zone = new(Vector3.One, Vector3.One);
    public AnimationCurve curve = AnimationCurve.EaseInOut(0, 0, 1, 1);
    public AnimationCurve unset;
    public Vector2Int[] cells;
    GameObject parent, child;

    static void Check(bool ok, string reason) { if (!ok) throw new System.Exception(reason); }
    static void Near(float a, float b, string reason, float tolerance = .001f) =>
        Check(Mathf.Abs(a - b) <= tolerance, $"{reason}: expected {b}, got {a}");
    static void Near(Vector3 a, Vector3 b, string reason) => Check(Vector3.Distance(a, b) < .002f, $"{reason}: expected {b}, got {a}");
    static void Near(Quaternion a, Quaternion b, string reason) => Near(Quaternion.Angle(a, b), 0, reason, .1f);
    static void Throws<T>(System.Action action, string reason) where T : System.Exception
    {
        try { action(); }
        catch (T) { return; }
        throw new System.Exception(reason + " did not throw");
    }

    static void CheckScalars()
    {
        Near(Mathf.Sin(90 * Mathf.Deg2Rad), 1, "Sin");
        Near(Mathf.Cos(Mathf.PI), -1, "Cos");
        Near(Mathf.Tan(45 * Mathf.Deg2Rad), 1, "Tan");
        Near(Mathf.Atan2(1, -1) * Mathf.Rad2Deg, 135, "Atan2");
        Near(Mathf.Asin(1) + Mathf.Acos(1) + Mathf.Atan(0), Mathf.PI / 2, "Inverse trigonometry");
        Check(Mathf.Sqrt(9) == 3 && Mathf.Pow(2, 3) == 8 && Mathf.Abs(-2f) == 2 && Mathf.Abs(-2) == 2, "Powers");
        Check(Mathf.Min(1, 2) == 1 && Mathf.Max(1f, 2f) == 2 && Mathf.Min(1f, 2f) == 1 && Mathf.Max(1, 2) == 2, "Min and Max");
        Check(Mathf.Sign(-3) == -1 && Mathf.Sign(0) == 0 && Mathf.Sign(3) == 1, "Sign");
        Check(Mathf.Floor(-1.5f) == -2 && Mathf.Ceil(-1.5f) == -1 && Mathf.Round(2.5f) == 2 && Mathf.Round(3.5f) == 4, "Rounding");
        Check(Mathf.FloorToInt(-.5f) == -1 && Mathf.CeilToInt(.5f) == 1 && Mathf.RoundToInt(1.6f) == 2, "Integer rounding");
        Check(Mathf.InverseLerp(10, 20, 15) == .5f && Mathf.InverseLerp(20, 10, 10) == 1 && Mathf.InverseLerp(5, 5, 9) == 0, "InverseLerp");
        Check(Mathf.DeltaAngle(350, 10) == 20 && Mathf.DeltaAngle(10, 350) == -20 && Mathf.DeltaAngle(0, 180) == 180, "DeltaAngle");
        Check(Mathf.LerpAngle(350, 10, .5f) == 360, "LerpAngle");
        Check(Mathf.MoveTowardsAngle(350, 10, 5) == 355 && Mathf.MoveTowardsAngle(350, 10, 30) == 10, "MoveTowardsAngle");
        Check(Mathf.Approximately(1, 1.0000001f) && !Mathf.Approximately(1, 1.001f) && Mathf.Approximately(0, 0), "Approximately");

        float low = 1, high = 0;
        for (int i = 0; i < 4000; i++)
        {
            float x = i * .137f - 200, y = i * .071f - 100, noise = Mathf.PerlinNoise(x, y);
            low = Mathf.Min(low, noise);
            high = Mathf.Max(high, noise);
            Check(noise == Mathf.PerlinNoise(x, y) && Mathf.Abs(noise - Mathf.PerlinNoise(x + .001f, y)) < .01f, "Noise is not smooth");
        }
        Check(low >= 0 && low < .25f && high <= 1 && high > .75f && Mathf.PerlinNoise(3, -4) == .5f, $"Noise range {low} to {high}");
    }

    static void CheckSmoothDamp()
    {
        float value = 0, speed = 0;
        for (int i = 0; i < 300; i++)
        {
            float before = value;
            value = Mathf.SmoothDamp(value, 10, ref speed, .3f, 20, 1f / 60);
            Check(value >= before && value <= 10 && value - before <= 20f / 60 + .001f, "SmoothDamp overshoot or speed");
        }
        Near(value, 10, "SmoothDamp target");
        Check(Mathf.SmoothDamp(3, 10, ref speed, .3f, 20, 0) == 3, "SmoothDamp without time");
        Vector3 position = default, velocity = default;
        Vector2 flat = default, drift = default;
        for (int i = 0; i < 300; i++)
        {
            position = Vector3.SmoothDamp(position, new(1, 2, 3), ref velocity, .2f, deltaTime: 1f / 60);
            flat = Vector2.SmoothDamp(flat, new(4, 5), ref drift, .2f, deltaTime: 1f / 60);
        }
        Near(position, new(1, 2, 3), "Vector3.SmoothDamp");
        Near(flat, new Vector2(4, 5), "Vector2.SmoothDamp");
    }

    static void CheckVectors()
    {
        Near(Vector2.Lerp(Vector2.Zero, new(2, 4), .5f), new Vector2(1, 2), "Vector2.Lerp");
        Near(Vector2.MoveTowards(Vector2.Zero, new(3, 4), 2.5f), new Vector2(1.5f, 2), "Vector2.MoveTowards");
        Near(Vector2.ClampMagnitude(new(6, 8), 5), new Vector2(3, 4), "Vector2.ClampMagnitude");
        Near(Vector2.Reflect(new(1, -1), Vector2.Up), Vector2.One, "Vector2.Reflect");
        Check(Vector2.Perpendicular(Vector2.Right) == Vector2.Up && Vector2.Left == -Vector2.Right && Vector2.Down == -Vector2.Up, "Vector2 directions");
        Near(Vector2.SignedAngle(Vector2.Right, Vector2.Down), -90, "Vector2.SignedAngle");
        Near(Vector2.Angle(Vector2.Right, Vector2.Down), 90, "Vector2.Angle");
        Check(new Vector2(3, 4).LengthSquared() == 25 && new Vector3(1, 2, 2).LengthSquared() == 9, "LengthSquared");

        Near(Vector3.SignedAngle(Vector3.Forward, Vector3.Right, Vector3.Up), 90, "SignedAngle");
        Near(Vector3.SignedAngle(Vector3.Right, Vector3.Forward, Vector3.Up), -90, "Reversed SignedAngle");
        Near(Vector3.Project(new(3, 4, 5), new(0, 2, 0)), new(0, 4, 0), "Project");
        Near(Vector3.ProjectOnPlane(new(3, 4, 5), new(0, 2, 0)), new(3, 0, 5), "ProjectOnPlane");
        Near(Vector3.ProjectOnPlane(Vector3.One, Vector3.Zero), Vector3.One, "Zero normal");
        Near(Vector3.ClampMagnitude(new(0, 6, 8), 5), new(0, 3, 4), "ClampMagnitude");
        Check(Vector3.ClampMagnitude(Vector3.One, 5) == Vector3.One && Vector3.ClampMagnitude(Vector3.One, -1) == Vector3.Zero, "ClampMagnitude limits");
        Check(Vector3.Min(new(1, 5, 3), new(4, 2, 6)) == new Vector3(1, 2, 3) && Vector3.Max(new(1, 5, 3), new(4, 2, 6)) == new Vector3(4, 5, 6) &&
            Vector3.Scale(new(1, 2, 3), new(4, 5, 6)) == new Vector3(4, 10, 18), "Component operations");
        Near(Vector3.Slerp(Vector3.Right, Vector3.Up * 3, .5f), (Vector3.Right + Vector3.Up).Normalized() * 2, "Slerp");
        foreach (var axis in new[] { Vector3.Right, Vector3.Up, Vector3.Forward })
        {
            var middle = Vector3.Slerp(axis, -axis, .5f);
            Near(middle.Length(), 1, "Opposite Slerp length");
            Near(Vector3.Dot(middle, axis), 0, "Opposite Slerp direction");
            Near(Quaternion.FromToRotation(axis, -axis) * axis, -axis, "Opposite FromToRotation");
        }
        Near(Vector3.RotateTowards(Vector3.Right, Vector3.Up * 3, 30, .5f), new Vector3(.8660254f, .5f, 0) * 1.5f, "RotateTowards");
        Check(Vector3.RotateTowards(Vector3.Right, Vector3.Up * 3, 200, 9) == Vector3.Up * 3, "RotateTowards target");

        var four = new Vector4(1, 2, 3, 4);
        Check(four + Vector4.One == new Vector4(2, 3, 4, 5) && four - four == Vector4.Zero && -four * 2 == new Vector4(-2, -4, -6, -8) &&
            2 * four / 2 == four && Vector4.Dot(four, four) == 30 && new Vector4(2, 2, 2, 2).Length() == 4 &&
            Vector4.Lerp(Vector4.Zero, four, .5f) == new Vector4(.5f, 1, 1.5f, 2), "Vector4");
        Vector3 wide = new Vector2(1, 2);
        Check(wide == new Vector3(1, 2, 0) && (Vector2)new Vector3(1, 2, 3) == new Vector2(1, 2) && (Vector3)four == new Vector3(1, 2, 3) &&
            (Vector4)new Vector3(1, 2, 3) == new Vector4(1, 2, 3, 0) && new Vector4(new Vector3(1, 2, 3), 4) == four &&
            (Vector2)four == new Vector2(1, 2) && (Vector4)new Vector2(1, 2) == new Vector4(1, 2, 0, 0), "Vector conversions");
    }

    static void CheckRotations()
    {
        foreach (var degrees in new[] { new Vector3(17, 29, -5), new Vector3(-120, 60, 170), new Vector3(30, 90, 40), new Vector3(30, -90, 40), Vector3.Zero })
        {
            var q = Quaternion.Euler(degrees);
            Near(Quaternion.Euler(q.ToEulerAngles()), q, $"Euler round trip of {degrees}");
        }
        Near(Quaternion.Euler(17, 29, -5).ToEulerAngles(), new(17, 29, -5), "ToEulerAngles");
        var turn = Quaternion.AngleAxis(90, Vector3.Up);
        Near(Quaternion.Angle(Quaternion.Identity, turn), 90, "Quaternion.Angle");
        Near(Quaternion.Angle(turn, new(-turn.X, -turn.Y, -turn.Z, -turn.W)), 0, "Negated Quaternion.Angle");
        Near(Quaternion.RotateTowards(Quaternion.Identity, turn, 30), Quaternion.AngleAxis(30, Vector3.Up), "Quaternion.RotateTowards");
        Check(Quaternion.RotateTowards(Quaternion.Identity, turn, 120) == turn, "Quaternion.RotateTowards target");
        Near(Quaternion.FromToRotation(Vector3.Right * 2, new(1, 1, 0)) * Vector3.Right, new Vector3(1, 1, 0).Normalized(), "FromToRotation");
        Check(Quaternion.FromToRotation(Vector3.Zero, Vector3.Up) == Quaternion.Identity, "Zero FromToRotation");
        Quaternion.AngleAxis(270, Vector3.Up).ToAngleAxis(out float angle, out var axis);
        Near(angle, 90, "ToAngleAxis angle");
        Near(axis, Vector3.Down, "ToAngleAxis axis");
        Near(Quaternion.Dot(new Quaternion(0, 0, 0, 5).Normalized(), Quaternion.Identity), 1, "Quaternion.Normalized");
        Check(default(Quaternion).Normalized() == Quaternion.Identity, "Zero quaternion");
    }

    static void CheckMatrices()
    {
        var rotation = Quaternion.Euler(17, 29, -5);
        var matrix = Matrix4x4.TRS(new(1, 2, 3), rotation, new(2, 3, 4));
        Near(matrix.Position, new(1, 2, 3), "Matrix position");
        Near(matrix.Rotation, rotation, "Matrix rotation");
        Near(matrix.Scale, new(2, 3, 4), "Matrix scale");
        Near(matrix.Determinant, 24, "Determinant", .01f);
        Check(matrix[0, 3] == 1 && matrix[1, 3] == 2 && matrix[3, 3] == 1 && matrix.GetColumn(3) == new Vector4(1, 2, 3, 1) &&
            matrix.GetRow(3) == new Vector4(0, 0, 0, 1), "Matrix elements");
        Throws<System.ArgumentOutOfRangeException>(() => _ = matrix[4, 0], "Matrix row 4");
        var mirrored = Matrix4x4.TRS(new(1, 2, 3), rotation, new(2, -3, 4));
        var copy = Matrix4x4.TRS(mirrored.Position, mirrored.Rotation, mirrored.Scale);
        Check(mirrored.Scale.X < 0, "Mirrored scale");
        Near(copy.TransformPoint(new(5, 6, 7)), mirrored.TransformPoint(new(5, 6, 7)), "Mirrored decomposition");
        var flat = Matrix4x4.TRS(Vector3.Zero, rotation, new(1, 1, 0));
        Near(flat.Rotation, rotation, "Flat matrix rotation");
        Near((Vector3)(matrix * new Vector4(Vector3.One, 1)), matrix.TransformPoint(Vector3.One), "Matrix times point");

        var perspective = Matrix4x4.Perspective(90, 2, 1, 11);
        var front = perspective * new Vector4(0, 0, -1, 1);
        var back = perspective * new Vector4(22, 11, -11, 1);
        Near(front.Z / front.W, -1, "Near clip depth");
        Near((Vector3)(back / back.W), Vector3.One, "Far clip corner");
        var flatView = Matrix4x4.Orthographic(4, 2, 1, 11);
        Near(flatView.TransformPoint(new(2, 1, -11)), Vector3.One, "Orthographic far corner");
        Near(flatView.TransformPoint(new(-2, -1, -1)), -Vector3.One, "Orthographic near corner");
        Throws<System.ArgumentOutOfRangeException>(() => Matrix4x4.Perspective(180, 1, 1, 2), "Flat field of view");
        Throws<System.ArgumentOutOfRangeException>(() => Matrix4x4.Orthographic(1, 1, 2, 2), "Empty depth range");
    }

    static void CheckColors()
    {
        Check(Color.White * .5f == new Color(.5f, .5f, .5f, .5f) && 2 * Color.Gray == new Color(1, 1, 1, 2) && Color.Yellow * Color.Cyan == Color.Green, "Color product");
        foreach (var color in new[] { Color.Red, Color.Green, Color.Blue, Color.Yellow, Color.Cyan, Color.Magenta, Color.Gray, Color.Black, new Color(.8f, .2f, .4f) })
        {
            color.ToHsv(out float hue, out float saturation, out float value);
            Check(hue >= 0 && hue < 1, "Hue range");
            var copy = Color.FromHsv(hue, saturation, value);
            Near(new Vector3(copy.R, copy.G, copy.B), new(color.R, color.G, color.B), "HSV round trip");
        }
        Check(Color.FromHex("#FF000080").ToHex() == "#FF000080" && Color.FromHex("00ff00") == Color.Green && Color.Magenta.ToHex() == "#FF00FFFF", "Hex colors");
        Throws<System.ArgumentException>(() => Color.FromHex("#12345"), "Short hex color");
        Throws<System.ArgumentException>(() => Color.FromHex("#GG0000"), "Invalid hex color");
        Vector4 channels = new Color(1, 2, 3, 4);
        Color restored = channels;
        Check(channels == new Vector4(1, 2, 3, 4) && restored == new Color(1, 2, 3, 4), "Color conversion");
    }

)cs"
	// MSVC limits one literal to 16380 characters.
	R"cs(    static void CheckRandom()
    {
        Random.InitState(42);
        var state = Random.State;
        float first = Random.Value, second = Random.Value;
        Random.State = state;
        Check(Random.Value == first && Random.Value == second && first != second, "Random state");
        Random.InitState(42);
        Check(Random.Value == first, "Random seed");
        var seen = new int[4];
        float total = 0;
        for (int i = 0; i < 4000; i++)
        {
            int pick = Random.Range(-1, 3);
            Check(pick >= -1 && pick < 3, "Integer range");
            seen[pick + 1]++;
            float value = Random.Value;
            Check(value >= 0 && value < 1, "Unit range");
            total += value;
            Check(Random.InsideUnitCircle.Length() <= 1.00001f, "Unit circle");
        }
        foreach (int count in seen)
        {
            Check(count > 850 && count < 1150, "Uneven integers");
        }
        Near(total / 4000, .5f, "Uneven values", .03f);
        var turn = Random.Rotation;
        Near(Quaternion.Dot(turn, turn), 1, "Unit rotation");
        Check(Random.Range(5, 5) == 5, "Empty integer range");
        int wide = Random.Range(int.MinValue, int.MaxValue);
        Check(wide < int.MaxValue, "Full integer range");
        Throws<System.ArgumentOutOfRangeException>(() => Random.Range(2, 1), "Reversed integer range");
    }

    static void CheckShapes()
    {
        var ground = new Plane(Vector3.Up * 2, new Vector3(5, 1, 5));
        Check(ground.Normal == Vector3.Up && ground.Distance == -1 && ground.GetDistanceToPoint(new(0, 4, 0)) == 3 &&
            ground.GetSide(new(0, 4, 0)) && !ground.GetSide(Vector3.Zero) && !ground.Flipped().GetSide(new(0, 4, 0)), "Plane sides");
        Near(ground.ClosestPoint(new(3, 9, 2)), new(3, 1, 2), "Plane.ClosestPoint");
        Check(ground.IntersectRay(new Ray(new(2, 5, 0), Vector3.Down), out float distance) && distance == 4, "Plane hit");
        Check(!ground.IntersectRay(new Ray(new(2, 5, 0), Vector3.Up), out distance) && distance == 0, "Plane behind ray");
        Check(!ground.IntersectRay(new Ray(new(2, 5, 0), Vector3.Right)) && !ground.IntersectRay(new Ray(Vector3.One, Vector3.Zero)), "Parallel plane");
        Near(new Plane(Vector3.Zero, Vector3.Right, Vector3.Up).Normal, Vector3.Forward, "Plane from points");
        Check(ground.ToString().Contains("Distance"), "Plane text");

        var box = new Bounds(Vector3.Zero, Vector3.One * 2).Encapsulate(new Vector3(3, 0, 0));
        Check(box.Min == -Vector3.One && box.Max == new Vector3(3, 1, 1), "Encapsulate point");
        Check(box.Encapsulate(new Bounds(new(0, 5, 0), Vector3.One * 2)).Max == new Vector3(3, 6, 1), "Encapsulate bounds");
        Check(box.ClosestPoint(new(9, 0, 0)) == new Vector3(3, 0, 0) && box.Distance(new(9, 0, 0)) == 6 && box.Distance(Vector3.Zero) == 0, "Bounds distance");
        Check(box.Expand(2).Size == box.Size + Vector3.One * 2 && box.Expand(2).Center == box.Center, "Expand");
        Check(Bounds.FromMinMax(box.Min, box.Max) == box, "Bounds from corners");

        var rect = new Rect(1, 2, 4, 6);
        Check(rect.Min == new Vector2(1, 2) && rect.Max == new Vector2(5, 8) && rect.Center == new Vector2(3, 5) &&
            rect.Size == new Vector2(4, 6) && Rect.FromMinMax(rect.Min, rect.Max) == rect, "Rect corners");
        Check(rect.Contains(new(1, 2)) && !rect.Contains(new(5, 8)) && rect.Intersects(new(4, 7, 5, 5)) && !rect.Intersects(new(5, 2, 1, 1)), "Rect tests");

        var step = new Vector2Int(3, 4);
        Check(step.Length() == 5 && step.LengthSquared() == 25 && step + Vector2Int.One == new Vector2Int(4, 5) && -step * 2 == new Vector2Int(-6, -8) &&
            Vector2Int.Min(step, new(9, 1)) == new Vector2Int(3, 1) && Vector2Int.Max(step, new(9, 1)) == new Vector2Int(9, 4) &&
            Vector2Int.FloorToInt(new(-.5f, 1.5f)) == new Vector2Int(-1, 1) && Vector2Int.RoundToInt(new(.6f, -.6f)) == new Vector2Int(1, -1) &&
            Vector2Int.Distance(step, Vector2Int.Zero) == 5, "Vector2Int");
        var deep = new Vector3Int(1, 2, 2);
        Vector3 loose = deep;
        Check(loose == new Vector3(1, 2, 2) && deep.Length() == 3 && deep - deep == Vector3Int.Zero && 2 * deep == new Vector3Int(2, 4, 4) &&
            Vector3Int.CeilToInt(new(.1f, -.1f, 2)) == new Vector3Int(1, 0, 2) && (Vector2Int)deep == new Vector2Int(1, 2) &&
            (Vector3Int)step == new Vector3Int(3, 4, 0) && Vector3Int.Up + Vector3Int.Down == Vector3Int.Zero, "Vector3Int");
        Check(new Vector3Int(100000, 0, 0).LengthSquared() == 10000000000, "Large LengthSquared");
    }

    static void CheckCurves()
    {
        var line = AnimationCurve.Linear(1, 10, 3, 20);
        Check(line.Evaluate(0) == 10 && line.Evaluate(1) == 10 && line.Evaluate(3) == 20 && line.Evaluate(9) == 20, "Clamped curve");
        Near(line.Evaluate(1.5f), 12.5f, "Linear curve");
        line.PreWrapMode = WrapMode.PingPong;
        line.PostWrapMode = WrapMode.Loop;
        Near(line.Evaluate(3.5f), 12.5f, "Looped curve");
        Near(line.Evaluate(.5f), 12.5f, "Ping-pong curve");
        var ease = AnimationCurve.EaseInOut(0, 0, 1, 1);
        Near(ease.Evaluate(.25f), Mathf.SmoothStep(0, 1, .25f), "Eased curve");
        Check(AnimationCurve.Constant(0, 1, 7).Evaluate(.3f) == 7 && new AnimationCurve().Evaluate(5) == 0, "Constant and empty curves");
        var steps = new AnimationCurve(new Keyframe(2, 1), new Keyframe(0, 0), new Keyframe(1, 0), new Keyframe(1, 1));
        Check(steps.Keys[0].Time == 0 && steps.Length == 4 && steps.Evaluate(.99f) == 0 && steps.Evaluate(1) == 1, "Stepped curve");
        var single = new AnimationCurve(new Keyframe(1, 4)) { PreWrapMode = WrapMode.Loop, PostWrapMode = WrapMode.PingPong };
        Check(single.Evaluate(-3) == 4 && single.Evaluate(8) == 4, "Single key");
        var edited = AnimationCurve.Linear(0, 0, 2, 2);
        Check(edited.AddKey(1, 3) == 1 && edited.Evaluate(1) == 3 && edited.Keys[1].InTangent == 1, "AddKey");
        Check(edited.MoveKey(1, new Keyframe(5, 5)) == 2 && edited.Keys[2].Value == 5, "MoveKey");
        edited.RemoveKey(0);
        edited.Keys[0] = default;
        Check(edited.Length == 2 && edited.Keys[0].Time == 2, "RemoveKey or key copy");
        Throws<System.ArgumentOutOfRangeException>(() => edited.RemoveKey(2), "Missing key");
        Throws<System.ArgumentException>(() => edited.AddKey(float.NaN, 0), "Invalid key");
        Check(edited.Length == 2, "Rejected key changed the curve");
    }

    public static void CheckValues()
    {
        CheckScalars();
        CheckSmoothDamp();
        CheckVectors();
        CheckRotations();
        CheckMatrices();
        CheckColors();
        CheckRandom();
        CheckShapes();
        CheckCurves();
    }

    void CheckFields()
    {
        Check(cell == new Vector2Int(7, -8) && voxel == new Vector3Int(1, 2, 3) && area == new Rect(5, 6, 7, 8), "Saved vector fields");
        Check(zone == new Bounds(new(1, 2, 3), new(4, 5, 6)) && unset == null, "Saved bounds field");
        Check(cells.Length == 2 && cells[1] == new Vector2Int(3, 4), "Saved list of vectors");
        Check(curve.Length == 3 && curve.PostWrapMode == WrapMode.Loop && curve.Evaluate(1) == 5, "Saved curve field");
        if (gameObject.Name == "Copy")
            return;
        var copy = Instantiate(gameObject);
        copy.Name = "Copy";
        var probe = copy.GetComponent<MathProbe>();
        Check(probe.curve != curve && probe.curve.Evaluate(1) == 5 && probe.zone == zone && probe.area == area && probe.cell == cell, "Cloned fields");
        copy.Destroy();
    }

    void CheckTransform()
    {
        var outer = parent.transform;
        var inner = child.transform;
        outer.Position = new(1, 2, 3);
        outer.EulerAngles = new(0, 90, 0);
        outer.LocalScale = new(2, 2, 2);
        inner.LocalPosition = new(1, 0, 0);
        inner.LocalScale = new(1, -3, 1);
        Near(inner.WorldScale, new(2, -6, 2), "WorldScale");
        Near(outer.InverseTransformDirection(outer.TransformDirection(Vector3.One)), Vector3.One, "InverseTransformDirection");
        Near(outer.TransformVector(Vector3.Forward), Vector3.Right * 2, "TransformVector");
        Near(outer.InverseTransformVector(Vector3.Right * 2), Vector3.Forward, "InverseTransformVector");
        Near(outer.WorldToLocalMatrix.TransformPoint(inner.Position), inner.LocalPosition, "WorldToLocalMatrix");

        inner.LocalRotation = Quaternion.Euler(40, 0, 25);
        var before = inner.LocalRotation;
        Near(before.ToEulerAngles(), inner.EulerAngles, "Euler convention");
        inner.Rotate(new(0, 30, 0), Space.Self);
        Near(inner.LocalRotation, before * Quaternion.AngleAxis(30, Vector3.Up), "Rotate in local space");
        var world = inner.Rotation;
        inner.Rotate(new(0, 30, 0), Space.World);
        Near(inner.Rotation, Quaternion.AngleAxis(30, Vector3.Up) * world, "Rotate in world space");
        inner.LocalRotation = Quaternion.Identity;
        var start = inner.Position;
        inner.Translate(Vector3.Forward, Space.Self);
        Near(inner.Position - start, Vector3.Right, "Translate in local space");
        inner.Translate(Vector3.Forward, Space.World);
        Near(inner.Position - start, Vector3.Right + Vector3.Forward, "Translate in world space");
        parent.Destroy();
    }

    void CheckCamera()
    {
        var camera = Camera.Main;
        var actual = camera.ProjectionMatrix;
        var expected = Matrix4x4.Perspective(camera.FieldOfView, camera.Aspect, camera.NearClipPlane, camera.FarClipPlane);
        for (int i = 0; i < 16; i++)
        {
            Near(actual[i / 4, i % 4], expected[i / 4, i % 4], $"Projection element {i}");
        }
    }

    public override void Start()
    {
        CheckFields();
        if (gameObject.Name == "Copy")
            return;
        CheckValues();
        CheckCamera();
        parent = GameObject.Create("Math parent");
        child = GameObject.Create("Math child");
        child.Parent = parent;
    }

    // A new parent takes effect after the frame that assigned it.
    public override void Update()
    {
        if (child == null || child.Parent?.Id != parent.Id)
            return;
        CheckTransform();
        child = null;
        Debug.Log("Maths verified");
    }
}
)cs";
