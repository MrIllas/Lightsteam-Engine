# Animator

A Lightsteam component that plays skeletal animation on the rig's root. Access it
with `gameObject.GetComponent<Animator>()`. See [Animator](../Editor/Animator.md)
for graph setup.

```csharp
using Lightsteam;

public sealed class Greeting : Behaviour
{
	public override void Awake()
	{
		var animator = gameObject.GetComponent<Animator>();
		animator.CrossFade("Idle_Look", .15f, false);
	}

	public override void OnAnimationEvent(AnimationEvent marker)
	{
		if (marker.Name == "Footstep") Debug.Log(marker.Data);
	}
}
```

## Play

`Play(string clip, bool loop = true, float time = 0)` starts at a time in seconds.
Use an exact name from `Clips`. Read `CurrentClip`, `IsPlaying`, `Length` or `Time`.
Use `CurrentGroup` to read the active state's group path. An entry such as
`@Move` starts the configured nested machine. Assign `Time` to seek. `Speed` is a multiplier and can be negative.
`Pause()`, `Resume()` and `Stop()` control the clock. Stop also seeks to zero.

## CrossFade

`CrossFade(string clip, float seconds, bool loop = true, float time = 0)` blends from
the current pose. An interrupted fade takes the current blended pose as its source.

## SetFloat

Use `SetFloat(name, value)`, `SetBool` or `SetInteger` to drive transitions and layers.
Read values with `GetFloat(name)`, `GetBool` and `GetInteger`. `SetTrigger(name)` sets
a one-shot condition. `ResetTrigger(name)` cancels it.

## GetBonePosition

`GetBonePosition(name)` returns a model-space position. Use `SetIKTarget(bone, position,
weight, length)` for a chain and `SetLookAt(bone, position, weight)` for aiming. Weight
defaults to 1 and length defaults to 2. Supply model-space targets.

## SetMorphWeight

`SetMorphWeight(name, value)` overrides a shape. Read the sampled value with
`GetMorphWeight(name)`.

## WarpTo

`WarpTo(Vector3 target, float seconds)` redirects motion toward a world-space point.
Enable Apply or Hybrid first. A CharacterController can block travel at a wall.

## SetRagdoll

`SetRagdoll(float weight = 1, string bone = "", float drive = 0)` blends the generated
physics bodies into the pose. Leave the bone empty for the full body. A positive
drive pulls bodies toward the animation. `Recover(float seconds = .35f)` fades back.

## ApplyImpact

`ApplyImpact(string bone, Vector3 impulse, float seconds = .35f)` applies a world-space
impulse to a generated bone body and fades it back to animation over the given time.
Build the ragdoll first and use a bone that has a body.

## Evaluation statistics

`SampledBones` reports the number of bones enabled at the current detail level.
`EvaluationMilliseconds` measures CPU animation evaluation for this instance.
Physics and GPU rendering run separately.
