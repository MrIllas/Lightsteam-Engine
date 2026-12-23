# C# behaviours

Use `using Lightsteam;` and derive a concrete, non-generic class from [Behaviour](../API/Behaviour.md). It needs a parameterless constructor. Multiple classes per file and helper files are supported. Keep constructors and field initializers free of engine calls. The editor can instantiate scripts during inspection.

## Example

```csharp
using Lightsteam;

public sealed class Spin : Behaviour
{
    [Range(0, 360)] public float speed = 60f;

    public override void Update()
    {
        transform.Rotate(Vector3.Up * speed * Time.DeltaTime);
    }
}
```

The speed is in degrees per second. A zero speed leaves the object still. This example requires an owner with a transform.

## Console messages

Call [Debug](../API/Debug.md) from a behaviour callback. For example, put `Debug.Success("Ready")` in `Start()` to confirm that the behaviour started. Open [Console](../Editor/Console.md) and enable **SUCCESS** under **Log Types** to see it. Use `Debug.Print(gameObject.Name)` for a neutral message. Avoid logging every frame in `Update()`.

## Runtime objects

Use [AddComponent](../API/GameObject.md#addcomponent) to attach a behaviour or collider. Set its fields immediately. Newly added behaviours run Awake on the next gameplay step, then OnEnable when eligible and Start before their first simulation callback. [Destroy](../API/Behaviour.md#destroy) accepts the exact component instance or an entire hierarchy.

Use [Instantiate](../API/GameObject.md#instantiate) for live copies and [prefabs](../Editor/Prefabs.md). Query [colliders](../API/Collider.md) with [Physics](../API/Physics.md).

## Physics

Add a [Rigidbody](../API/Rigidbody.md) and a collider to an object to let physics move it. Apply forces in FixedUpdate and read input in Update. Move players with a [CharacterController](../API/CharacterController.md). Connect bodies with [joints](../API/Joint.md).

```csharp
using Lightsteam;

public sealed class Ball : Behaviour
{
    public float jump = 5;
    bool jumping;

    public override void Update()
    {
        if (Input.GetKeyDown(Key.Space))
            jumping = true;
    }

    public override void FixedUpdate()
    {
        if (jumping)
            gameObject.GetComponent<Rigidbody>().AddForce(Vector3.Up * jump, ForceMode.VelocityChange);
        jumping = false;
    }

    public override void OnCollisionEnter(Collision collision)
    {
        Debug.Log("Hit " + collision.GameObject.Name);
    }
}
```

Each step runs FixedUpdate, moves the bodies and then calls the [collision and trigger callbacks](../API/Behaviour.md#oncollisionenter). Writing a Transform teleports the body. Stop restores the authored scene, gravity and layer collisions.

## Timing and recovery

Play retains the authored root, selection, scene path and camera registry and constructs a runtime tree from in-memory component state. Each Play uses a new collectible assembly context. Stop restores the original objects even when scripts switched scenes. Only the two Scene gizmo callbacks run in Edit mode. While paused you may save and recompile. Tick and Resume keep using the old assembly. Restart Play to use the new code.

Callbacks run in depth-first hierarchy order, then attachment order. Each phase finishes across the eligible instances before the next phase. Field and reference binding precedes Awake. Initially active instances receive OnEnable. Start runs once before their first simulation callback. Activation changes are reconciled between phases. Each frame has zero or more FixedUpdate calls at 60 Hz with an eight-step bound, Update, then LateUpdate. The engine clamps incoming frame time to 100 ms before scaling. Pause accumulates no time. Tick advances one 1/60-second fixed step and one Update and LateUpdate, remaining paused. The next unpaused frame processes queued scene switches before simulation and camera preparation.

Removal disables active instances and calls OnDestroy. Scene changes reuse the session assembly. Final shutdown first calls OnApplicationQuit on remaining instances. Stop clears engine references and requests collection. Persistent external subscriptions or user threads can prevent unloading. Unsubscribe and cancel custom work in OnDestroy. Failures are isolated per instance with object, instance, callback and stack diagnostics. A managed exception during startup rolls back the Play copy. Callback exceptions disable the affected instance. Native engine calls from worker threads or stale objects are rejected.

## Constraints

Scripts are trusted in-process code. An infinite loop can hang the editor. Stop restores the authored scene and cannot undo external file writes. The public API has no built-in audio playback or animation service. Check the API pages before assuming another engine's classes exist.

[Inspector fields](../Editor/Inspector.md#inspector-and-saved-data) · [Code Editor](../Editor/Code-Editor.md) · [Scene gizmos](Gizmos.md)
