#pragma once

// Scripts that the physics tests run in the editor and in an exported game.
inline constexpr auto physicsProbe = R"cs(using Lightsteam;
using System.Collections.Generic;

// Records the callbacks of one object.
public class ContactRecorder : Behaviour
{
    public readonly List<string> events = new();
    public Collision last;
    public Collider lastTrigger;
    void Add(string name, GameObject other) => events.Add(name + " " + other?.Id);
    public int Count(string name) => events.FindAll(e => e.StartsWith(name)).Count;
    public override void OnCollisionEnter(Collision c) { last = c; Add("Enter", c.GameObject); }
    public override void OnCollisionStay(Collision c) { Add("Stay", c.GameObject); }
    public override void OnCollisionExit(Collision c) { last = c; Add("Exit", c.GameObject); }
    public override void OnTriggerEnter(Collider c) { lastTrigger = c; events.Add("TriggerEnter " + c.InstanceId); }
    public override void OnTriggerStay(Collider c) { events.Add("TriggerStay"); }
    public override void OnTriggerExit(Collider c) { events.Add("TriggerExit"); }
}

public class DestroyOnTouch : Behaviour
{
    public int touches;
    public override void OnCollisionEnter(Collision collision)
    {
        touches++;
        Destroy(collision.GameObject);
        Destroy(gameObject);
    }
}

public class FaultyContact : Behaviour
{
    public override void OnCollisionEnter(Collision collision) => throw new System.Exception("Expected contact fault");
}

// Simulates a small pile for a few steps. The editor and the exported game must agree on every bit.
public class PhysicsState : Behaviour
{
    readonly List<GameObject> bodies = new();
    int step;
    public override void Start()
    {
        var ground = GameObject.Create("State ground");
        ground.transform.Position = new Vector3(200, -.5f, 0);
        ground.AddComponent<BoxCollider>().Size = new Vector3(50, 1, 50);
        for (int i = 0; i < 6; i++)
        {
            var body = GameObject.Create("State " + i);
            body.transform.Position = new Vector3(200 + i * .3f, .55f + i * 1.01f, i * .1f);
            body.transform.EulerAngles = new Vector3(i * 10, i * 20, 0);
            if (i % 2 == 0) body.AddComponent<BoxCollider>();
            else body.AddComponent<CapsuleCollider>().Height = 1.5f;
            body.AddComponent<Rigidbody>().Velocity = new Vector3(0, -3, 0);
            bodies.Add(body);
        }
    }
    public override void FixedUpdate()
    {
        if (++step != 8) return;
        var text = "";
        foreach (var body in bodies)
        {
            var p = body.transform.Position;
            text += System.BitConverter.SingleToInt32Bits(p.X).ToString("x8") + System.BitConverter.SingleToInt32Bits(p.Y).ToString("x8") +
                System.BitConverter.SingleToInt32Bits(p.Z).ToString("x8") + " ";
        }
        if (Application.IsEditor) Debug.Log("State " + text);
        else System.IO.File.WriteAllText("physics-state.txt", text);
    }
}

public class PhysicsApiProbe : Behaviour
{
    public Rigidbody savedBody;
    public HingeJoint savedJoint;
    public CharacterController savedCharacter;
    GameObject ground, crate, zone, arm, bomb, target, hung, weak, walker, sleeper;
    ContactRecorder crateEvents, zoneEvents, armEvents, groundEvents;
    DestroyOnTouch bombEvents;
    Rigidbody pushed, spun, offCentre, carried, dragged;
    CharacterController controller;
    int step, frames;
    float fall;
    string targetId;

    static void Check(bool passed, string reason) { if (!passed) throw new System.Exception(reason); }
    static bool Near(float a, float b, float tolerance = .02f) => System.MathF.Abs(a - b) <= tolerance;
    static bool Near(Vector3 a, Vector3 b, float tolerance = .02f) => (a - b).Length() <= tolerance;
    static bool Fails(System.Action action)
    {
        try { action(); } catch (System.Exception) { return true; }
        return false;
    }

    static GameObject Box(string name, Vector3 position, Vector3 size, bool body)
    {
        var item = GameObject.Create(name);
        item.transform.Position = position;
        item.AddComponent<BoxCollider>().Size = size;
        if (body) item.AddComponent<Rigidbody>();
        return item;
    }

    static Rigidbody Floating(string name, Vector3 position, float mass = 1)
    {
        var body = Box(name, position, Vector3.One, true).GetComponent<Rigidbody>();
        body.UseGravity = false;
        body.AngularDamping = 0;
        body.Mass = mass;
        return body;
    }

    void CheckSettings()
    {
        Check(savedBody != null && savedBody.gameObject.Id == gameObject.Id && savedBody.IsKinematic, "saved rigidbody reference");
        Check(savedJoint != null && savedJoint.InstanceId == GetComponent<Joint>().InstanceId && savedJoint.MaxAngle == 45, "saved joint reference");
        Check(savedCharacter != null && savedCharacter.StepOffset == .3f, "saved character reference");
        var item = GameObject.Create("Settings");
        var body = item.AddComponent<Rigidbody>();
        body.Mass = 3;
        body.LinearDamping = .5f;
        body.AngularDamping = .25f;
        body.UseGravity = false;
        body.IsKinematic = true;
        body.Interpolate = false;
        body.ContinuousCollision = true;
        body.Constraints = RigidbodyConstraints.FreezeRotation | RigidbodyConstraints.FreezePositionY;
        Check(body.Mass == 3 && body.LinearDamping == .5f && body.AngularDamping == .25f && !body.UseGravity && body.IsKinematic && !body.Interpolate &&
            body.ContinuousCollision && body.Constraints == (RigidbodyConstraints)58, "rigidbody settings");
        Check(Fails(() => body.Mass = 0) && Fails(() => body.Mass = float.NaN) && body.Mass == 3, "rigidbody validation");
        Check(Fails(() => body.AddForce(new Vector3(float.NaN, 0, 0))), "force validation");
        Check(Fails(() => item.AddComponent<Rigidbody>()) && item.GetComponents<Component>().Length == 2, "one rigidbody");
        var collider = item.AddComponent<BoxCollider>();
        collider.Friction = .1f;
        collider.Bounciness = 1;
        Check(collider.Friction == .1f && collider.Bounciness == 1 && Fails(() => collider.Bounciness = 2), "collider surface");
        Check(collider.AttachedRigidbody.gameObject.Id == item.Id, "attached rigidbody");

        var hinge = item.AddComponent<HingeJoint>();
        hinge.ConnectedObject = gameObject;
        hinge.Axis = Vector3.Up;
        hinge.UseLimits = true;
        hinge.MinAngle = -10;
        hinge.MaxAngle = 20;
        hinge.UseMotor = true;
        hinge.MotorSpeed = 5;
        hinge.MotorTorque = 7;
        hinge.BreakForce = 1000;
        Check(hinge.ConnectedObject.Id == gameObject.Id && hinge.Axis == Vector3.Up && hinge.UseLimits && hinge.MinAngle == -10 && hinge.MaxAngle == 20 &&
            hinge.UseMotor && hinge.MotorSpeed == 5 && hinge.MotorTorque == 7 && hinge.BreakForce == 1000, "hinge settings");
        Check(Fails(() => hinge.MaxAngle = 200) && Fails(() => hinge.Axis = Vector3.Zero), "hinge validation");
        Check(Fails(() => Destroy(body)), "a joint keeps its rigidbody");
        var slider = item.AddComponent<SliderJoint>();
        slider.MaxDistance = 2;
        var rope = item.AddComponent<DistanceJoint>();
        rope.MaxDistance = 4;
        rope.MinDistance = 1;
        rope.SpringFrequency = 2;
        rope.ConnectedAnchor = Vector3.One;
        var ball = item.AddComponent<BallJoint>();
        ball.ConeAngle = 30;
        Check(slider.MaxDistance == 2 && rope.MinDistance == 1 && rope.SpringFrequency == 2 && rope.ConnectedAnchor == Vector3.One && ball.ConeAngle == 30, "joint settings");
        Check(item.GetComponents<Joint>().Length == 4 && item.GetComponent<BallJoint>().InstanceId == ball.InstanceId, "several joints");
        Destroy(item);

        Check(GameObject.FindObjectsOfType<Rigidbody>().Length >= 1, "rigidbody discovery");
        Physics.Gravity = new Vector3(0, -5, 0);
        Check(Physics.Gravity.Y == -5, "gravity");
        Physics.Gravity = new Vector3(0, -9.81f, 0);
        Physics.IgnoreLayerCollision(8, 9);
        Check(Physics.GetIgnoreLayerCollision(9, 8) && !Physics.GetIgnoreLayerCollision(8, 8) && Fails(() => Physics.IgnoreLayerCollision(8, 40)), "layer collisions");
    }

    void CheckQueries()
    {
        Check(Physics.OverlapSphere(crate.transform.Position, .1f).Length == 2, "overlaps include triggers");
        Physics.QueriesHitTriggers = false;
        Check(Physics.OverlapSphere(crate.transform.Position, .1f).Length == 1 && Physics.OverlapSphere(new Vector3(0, 90, 0), 1).Length == 0, "sphere overlap");
        var found = Physics.OverlapBox(crate.transform.Position, new Vector3(.4f, .4f, .4f), Quaternion.Euler(0, 45, 0));
        Check(found.Length == 1 && found[0] is BoxCollider && found[0].gameObject.Id == crate.Id, "box overlap");
        Check(Physics.OverlapCapsule(crate.transform.Position, crate.transform.Position + Vector3.Up, .1f).Length == 1, "capsule overlap");
        Check(Physics.CheckSphere(crate.transform.Position, .1f) && !Physics.CheckBox(new Vector3(0, 90, 0), Vector3.One) &&
            Physics.CheckCapsule(ground.transform.Position, ground.transform.Position + Vector3.Up * .2f, .1f), "checks");
        var above = crate.transform.Position + Vector3.Up * 10;
        Check(Physics.SphereCast(above, .5f, Vector3.Down, out var hit) && hit.GameObject.Id == crate.Id && Near(hit.Distance, 9) && Near(hit.Normal, Vector3.Up), "sphere cast");
        var all = Physics.SphereCastAll(above, .5f, Vector3.Down, 20);
        Check(all.Length == 2 && all[1].GameObject.Id == ground.Id, "sphere cast all");
        Check(Physics.BoxCast(above, Vector3.One * .5f, Vector3.Down, out hit, null, 20) && Near(hit.Distance, 9), "box cast");
        Check(!Physics.BoxCast(above, Vector3.One * .5f, Vector3.Down, out _, null, 5), "box cast distance");
        Check(Physics.CapsuleCast(above, above + Vector3.Up, .5f, Vector3.Down, out hit) && Near(hit.Distance, 9), "capsule cast");
        Physics.QueriesHitTriggers = true;
        Check(Fails(() => Physics.OverlapSphere(above, -1)) && Fails(() => Physics.OverlapBox(above, new Vector3(float.NaN, 1, 1))), "query validation");
    }

    public override void Start()
    {
        CheckSettings();
        ground = Box("Ground", new Vector3(0, -.5f, 0), new Vector3(100, 1, 100), false);
        groundEvents = ground.AddComponent<ContactRecorder>();
        crate = Box("Crate", new Vector3(0, .8f, 0), Vector3.One, true);
        crateEvents = crate.AddComponent<ContactRecorder>();
        arm = Box("Arm", new Vector3(1, .8f, 0), Vector3.One * .5f, false);
        arm.Parent = crate;
        arm.transform.LocalPosition = Vector3.Right;
        armEvents = arm.AddComponent<ContactRecorder>();
        zone = Box("Zone", new Vector3(0, .5f, 0), new Vector3(3, 1, 1), false);
        zone.GetComponent<Collider>().IsTrigger = true;
        zoneEvents = zone.AddComponent<ContactRecorder>();
        target = Box("Target", new Vector3(10, .5f, 0), Vector3.One, false);
        target.AddComponent<ContactRecorder>();
        targetId = target.Id;
        bomb = Box("Bomb", new Vector3(10, 1.6f, 0), Vector3.One, true);
        bombEvents = bomb.AddComponent<DestroyOnTouch>();
        Box("Faulty", new Vector3(20, .6f, 0), Vector3.One, true).AddComponent<FaultyContact>();

        pushed = Floating("Pushed", new Vector3(0, 30, 0), 2);
        spun = Floating("Spun", new Vector3(5, 30, 0), 2);
        offCentre = Floating("Off centre", new Vector3(10, 30, 0), 2);
        carried = Floating("Carried", new Vector3(15, 30, 0));
        carried.IsKinematic = true;
        dragged = Floating("Dragged", new Vector3(16.2f, 30, 0));

        weak = Box("Weak", new Vector3(20, 30, 0), Vector3.One, true);
        weak.AddComponent<FixedJoint>().BreakForce = 1;
        hung = Box("Hung", new Vector3(25, 30, 0), Vector3.One, true);
        hung.AddComponent<BallJoint>();

        walker = GameObject.Create("Walker");
        walker.transform.Position = new Vector3(-10, 1.1f, 0);
        controller = walker.AddComponent<CharacterController>();
        Check(walker.GetComponent<Collider>().InstanceId == controller.InstanceId && Fails(() => walker.AddComponent<CharacterController>()), "one character");
        walker.AddComponent<ContactRecorder>();
        Box("Walker wall", new Vector3(-8, 1, 0), new Vector3(1, 2, 4), false);
        sleeper = Box("Sleeper", new Vector3(30, 30, 0), Vector3.One, true);
        sleeper.GetComponent<Rigidbody>().Sleep();
    }

    public override void FixedUpdate()
    {
        step++;
        if (step == 2)
        {
            pushed.AddForce(new Vector3(120, 0, 0));
            pushed.AddForce(new Vector3(0, 60, 0), ForceMode.Acceleration);
            pushed.AddForce(new Vector3(0, 0, 2), ForceMode.Impulse);
            spun.AddTorque(new Vector3(0, 90, 0), ForceMode.VelocityChange);
            offCentre.AddForceAtPosition(new Vector3(0, 2, 0), offCentre.WorldCenterOfMass + Vector3.Right * .5f, ForceMode.Impulse);
        }
        if (step == 3)
        {
            Check(Near(pushed.Velocity, new Vector3(1, 1, 1)), "forces " + pushed.Velocity);
            Check(Near(spun.AngularVelocity, new Vector3(0, 90, 0), .1f), "torque " + spun.AngularVelocity);
            // Inertia of a 2 kg cube is 1/3, so an impulse of 2 at 0.5 m turns it at 3 radians per second.
            Check(Near(offCentre.Velocity.Y, 1) && Near(offCentre.AngularVelocity.Z, 3 * 180 / System.MathF.PI, .5f), "off centre " + offCentre.AngularVelocity);
            Check(Near(spun.GetPointVelocity(spun.WorldCenterOfMass + Vector3.Right).Z, -System.MathF.PI / 2), "point velocity");
            Check(sleeper.GetComponent<Rigidbody>().IsSleeping && Near(sleeper.transform.Position.Y, 30, .001f), "sleep");
            sleeper.GetComponent<Rigidbody>().WakeUp();
        }
        if (step > 5 && step <= 25) carried.MovePosition(carried.transform.Position + Vector3.Right * .05f);
        fall = controller.IsGrounded ? -.5f : fall - 9.81f * WorldTime.DeltaTime;
        controller.Move(new Vector3(3, fall, 0) * WorldTime.DeltaTime);
        if (step == 60) CheckLate();
        if (step == 62)
        {
            Destroy(zone);
            crate.transform.Position = new Vector3(0, 20, 0);
        }
        if (step == 66)
        {
            Check(crateEvents.Count("TriggerExit") == 2 && crateEvents.Count("Exit") == 1, "exits " + string.Join(", ", crateEvents.events.FindAll(e => !e.Contains("Stay"))));
            Check(crateEvents.last.Contacts.Length == 0 && crateEvents.last.GameObject.Id == ground.Id, "exit details");
            Debug.Success("Physics API verified");
        }
    }

    void CheckLate()
    {
        Check(crateEvents.Count("Enter") == 1 && crateEvents.Count("Stay") > 10 && crateEvents.Count("Exit") == 0, "crate collisions");
        var hit = crateEvents.last;
        Check(hit.GameObject.Id == ground.Id && hit.Collider is BoxCollider && hit.Rigidbody == null && hit.Transform != null && hit.Contacts.Length > 0, "collision details");
        Check(Near(hit.Normal, Vector3.Up) && hit.RelativeVelocity.Y > 1 && hit.Impulse.Y > 1, "collision direction " + hit.Normal + hit.RelativeVelocity + hit.Impulse);
        Check(groundEvents.Count("Enter " + crate.Id) == 1, "both objects hear about a collision");
        // The arm belongs to the body of the crate, which therefore receives both trigger contacts.
        Check(armEvents.Count("Enter") == 0 && armEvents.Count("TriggerEnter") == 1, "child collider events " + string.Join(", ", armEvents.events));
        Check(crateEvents.Count("TriggerEnter") == 2 && zoneEvents.Count("TriggerEnter") == 2 && zoneEvents.lastTrigger.IsValid, "trigger events");
        Check(bombEvents.touches == 1 && !bomb.IsValid && !target.IsValid && targetId != null, "destroy during a callback");
        Check(carried.transform.Position.X > 15.95f && dragged.transform.Position.X > 16.9f, "a kinematic body pushes " + dragged.transform.Position);
        Check(weak.transform.Position.Y < 29 && !weak.GetComponent<FixedJoint>().enabled, "a joint breaks");
        Check(Near(hung.transform.Position, new Vector3(25, 30, 0)), "a joint holds");
        Check(controller.IsGrounded && Near(walker.transform.Position.X, -9, .03f) && Near(walker.transform.Position.Y, 1, .03f), "character " + walker.transform.Position);
        Check(System.MathF.Abs(controller.Velocity.X) < .1f && walker.GetComponent<ContactRecorder>().Count("Enter") >= 2, "character contacts");
        Check(sleeper.transform.Position.Y < 28, "wake up");
        var copy = Instantiate(pushed.gameObject);
        Check(copy.GetComponent<Rigidbody>().Velocity == pushed.Velocity, "a clone keeps the velocity");
        Destroy(copy);
        CheckQueries();
    }

    public override void Update() => frames++;
})cs";
