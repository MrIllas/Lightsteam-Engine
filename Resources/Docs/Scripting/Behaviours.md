# C# behaviours

A behaviour is a C# class that you attach to an object. The engine calls its methods at the right moments. If you are new, start with [Your first project](../Getting-started/First-Project.md).

## Example

```csharp
using Lightsteam;

public sealed class Spin : Behaviour
{
    [Range(0, 360)] public float speed = 60f;

    public override void WorldUpdate()
    {
        transform.Rotate(Vector3.Up * speed * WorldTime.DeltaTime);
    }
}
```

The speed is in degrees per second and appears as a slider in the [Inspector](../Editor/Inspector.md#inspector-and-saved-data).

- The class must derive from [Behaviour](../API/Behaviour.md), be neither abstract nor generic, and have a constructor without parameters.
- A file can hold several classes. You can use the .NET base library, but not NuGet packages.
- **Do not call the engine in constructors or field initializers.** The editor runs them to read the default values. Use `Awake` or `Start`.

## Callbacks

| Callback | When it runs |
| --- | --- |
| `Awake` | Once, after the fields have their values |
| `OnEnable`, `OnDisable` | Each time the behaviour becomes active or inactive |
| `Start` | Once, before its first update |
| `FixedUpdate` | Before each physics step, 60 times per world second. Apply forces here. |
| `Update` | Once per frame. Read input here. |
| `WorldUpdate` | Once after Update when world time advances. Run simulation logic here. |
| `WorldLateUpdate` | After all WorldUpdate calls on the same frames. |
| `LateUpdate` | Last, including during world pause. Use it for cameras that follow something. |
| `OnCollisionEnter`, `OnTriggerEnter` and similar | After a physics step in which objects touch |
| `OnDestroy` | When the behaviour is removed or the scene changes |
| `OnApplicationQuit` | When the game ends |

A frame can have no physics step or up to eight, so never read `GetKeyDown` in `FixedUpdate`. Each callback runs on every object before the next one starts, from the top of the Hierarchy to the bottom.

## Input and player movement

Multiply by `WorldTime.DeltaTime` so that the speed does not depend on the frame rate.

```csharp
if (Input.GetKey(Key.D))
    transform.Translate(Vector3.Right * 4 * WorldTime.DeltaTime);
```

Right is +X, up is +Y and forward is +Z. `Position` and `Rotation` of a [Transform](../API/Transform.md) are world values. `LocalPosition`, `LocalScale` and `EulerAngles` are relative to the parent.

## Physics

Add a [Rigidbody](../API/Rigidbody.md) and a collider to an object to let physics move it. For a player, use a [CharacterController](../API/CharacterController.md). Connect bodies with [joints](../API/Joint.md), and ask what is around with [Physics.Raycast](../API/Physics.md#raycast).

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

Writing the Transform of a body teleports it.

## Runtime objects

- [GameObject.Create](../API/GameObject.md#create), [CreatePrimitive](../API/GameObject.md#createprimitive) and [Instantiate](../API/GameObject.md#instantiate) make objects. Instantiate also spawns [prefabs](../Editor/Prefabs.md).
- [AddComponent](../API/GameObject.md#addcomponent) adds a component. Set its fields right after. A new behaviour starts on the next frame.
- [Destroy](../API/Behaviour.md#destroy) removes an object or a single component after the current update, or after a delay.
- `Find` and similar searches see new objects after the current frame.
- An object you keep in a field can disappear. Check `IsValid` before you use it.

[Scene.Load](../API/Scene.md#load) opens another scene from the build list. Its objects replace all current ones.

## Console messages

[Debug.Log](../API/Debug.md) writes to the [Console](../Editor/Console.md). Avoid logging in every `Update`.

## Time and errors

- [GameTime](../API/GameTime.md) advances in real seconds during Play. Read input and handle menus in `Update`.
- [WorldTime](../API/WorldTime.md) advances with physics. Change `WorldTime.Scale` or call `WorldTime.Pause()` and `WorldTime.Resume()` from `Update`. A paused world skips both world callbacks and fixed steps.
- Editor **Pause** stops both clocks. **Step Frame** advances both by 1/60 second, runs one physics step and runs all four frame callbacks once.
- To migrate an existing script, replace `Time` with `WorldTime` for simulation and `GameTime` for unscaled behavior. Both `Elapsed` values are doubles. Use `GameTime.IsPaused` for editor pause.
- If a callback throws an exception, the Console shows it and only that behaviour stops. If an exception occurs while Play starts, Play is cancelled.
- Call the engine only from callbacks, never from another thread.

Stop unloads your code. Unsubscribe from events and end your own threads and tasks in `OnDestroy`, or the old code stays in memory.

## Constraints

Scripts run inside the editor without a sandbox. An endless loop freezes the editor, and files that a script changes stay changed after Stop. Only run code you trust.

## Coming from another engine

Many names are the same as in Unity, but not all of them. The [API overview](API-Overview.md) lists everything that exists.

| You know | In Lightsteam |
| --- | --- |
| MonoBehaviour | [Behaviour](../API/Behaviour.md). Callbacks are overrides, such as `public override void Update()`. |
| `Time.timeScale` | [WorldTime.Scale](../API/WorldTime.md#scale) |
| `SceneManager.LoadScene` | [Scene.Load](../API/Scene.md#load) |
| `transform.eulerAngles` | [EulerAngles](../API/Transform.md#eulerangles) is local. World angles are `transform.Rotation.ToEulerAngles()`. |
| `transform.Translate`, `transform.Rotate` | Without a [Space](../API/Space.md), [Translate](../API/Transform.md#translate) follows the world axes and [Rotate](../API/Transform.md#rotate) adds to the local Euler angles. |
| `transform.lossyScale` | [WorldScale](../API/Transform.md#worldscale) |
| `magnitude`, `sqrMagnitude` | [Length()](../API/Vector3.md#length) and [LengthSquared()](../API/Vector3.md#lengthsquared) |
| `Mathf.Lerp`, `Vector3.Lerp` | They do not limit `t`. Use [Mathf.Clamp01](../API/Mathf.md#clamp01) first. |
| `Color.HSVToRGB`, `ColorUtility` | [Color.FromHsv](../API/Color.md#fromhsv) and [Color.FromHex](../API/Color.md#fromhex) |
| `OnGUI` | A [game UI](../Editor/Game-UI.md) for menus, or [OnDrawGameGizmos](Gizmos.md#game-gizmos) for quick text and simple buttons |
| Coroutine, timer | Not available. Add up `WorldTime.DeltaTime` in `WorldUpdate`, or use `Destroy` with a delay. |
| Saving the game, PlayerPrefs | No built-in class. Write your own file with `System.IO`. |
| Audio and sound | [AudioSource](../API/AudioSource.md), [Music](../API/Music.md) and [AudioMixer](../API/AudioMixer.md) |
| Animation | Use [Animator](../API/Animator.md) for a rig, [Director](../API/Director.md) for a sequence or [AnimationCurve](../API/AnimationCurve.md) for a scripted value. |
| Canvas, `Button.onClick` | [Game UI](../Editor/Game-UI.md) and [Interface.Create](../API/Interface.md). Add `using Lightsteam.UI;`. |
| `Camera.rect`, `Camera.cullingMask` | [ViewportRect](../API/Camera.md#viewportrect) starts at the top left. See also [CullingMask](../API/Camera.md#cullingmask). |
| Skybox | A [Skybox](../API/Skybox.md) asset on the camera |
| Shadows | Not available |
| Multiplayer networking | Not available |

[Inspector fields](../Editor/Inspector.md#inspector-and-saved-data) · [Code Editor](../Editor/Code-Editor.md) · [Gizmos](Gizmos.md)
