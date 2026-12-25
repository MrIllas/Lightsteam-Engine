using System.Runtime.InteropServices;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

internal static unsafe partial class NativeBridge
{
	internal enum BodyAction
	{
		GetVelocity,
		SetVelocity,
		GetAngularVelocity,
		SetAngularVelocity,
		AddForce,
		AddTorque,
		AddForceAtPosition,
		MovePosition,
		MoveRotation,
		IsSleeping,
		Sleep,
		WakeUp,
		GetCenterOfMass,
		GetPointVelocity,
		MoveCharacter,
		GetCharacterState
	}

	// Mirrors the values of one body request in ScriptAPI.h.
	[StructLayout(LayoutKind.Sequential)]
	internal struct BodyValues
	{
		public Vector4 First, Second;
	}

	internal static BodyValues Control(Component component, BodyAction action, BodyValues values = default)
	{
		CheckFinite(values.First);
		CheckFinite(values.Second);
		if (component.owner == null || Native->Body(component.owner.Handle, (int)action, (float*)&values) == 0)
			throw new ObjectDisposedException(component.Kind);
		return values;
	}

	static void CheckFinite(Vector4 value)
	{
		if (!float.IsFinite(value.X + value.Y + value.Z + value.W))
			throw new ArgumentException("Expected a finite value.");
	}
}

[Usage("Force and Impulse depend on the mass. Acceleration and VelocityChange ignore it. Force and Acceleration act during one physics step.")]
public enum ForceMode { Force, Acceleration, Impulse, VelocityChange }

[Flags]
[Usage("World axes that the body cannot move along or turn around.")]
public enum RigidbodyConstraints
{
	None = 0,
	FreezePositionX = 1,
	FreezePositionY = 2,
	FreezePositionZ = 4,
	FreezePosition = 7,
	FreezeRotationX = 8,
	FreezeRotationY = 16,
	FreezeRotationZ = 32,
	FreezeRotation = 56,
	FreezeAll = 63
}

[Usage("Moves its object with physics. Metres, kilograms and seconds. Angular velocity in degrees per second. Apply forces in FixedUpdate.")]
public sealed class Rigidbody : Component
{
	const string op = "rigidbody";

	[Usage("Kilograms. Greater than zero.")]
	public float Mass { get => gameObject.Read<float>(op, "mass"); set => gameObject.Write(op, value, "mass"); }
	public float LinearDamping { get => gameObject.Read<float>(op, "linearDamping"); set => gameObject.Write(op, value, "linearDamping"); }
	public float AngularDamping { get => gameObject.Read<float>(op, "angularDamping"); set => gameObject.Write(op, value, "angularDamping"); }
	public bool UseGravity { get => gameObject.Read<bool>(op, "useGravity"); set => gameObject.Write(op, value, "useGravity"); }
	[Usage("Kinematic bodies ignore forces and gravity. Move them with MovePosition and MoveRotation.")]
	public bool IsKinematic { get => gameObject.Read<bool>(op, "isKinematic"); set => gameObject.Write(op, value, "isKinematic"); }
	[Usage("Smooths the motion between physics steps. FixedUpdate still sees the exact pose.")]
	public bool Interpolate { get => gameObject.Read<bool>(op, "interpolate"); set => gameObject.Write(op, value, "interpolate"); }
	[Usage("Stops fast bodies from passing through thin colliders.")]
	public bool ContinuousCollision { get => gameObject.Read<bool>(op, "continuous"); set => gameObject.Write(op, value, "continuous"); }
	public RigidbodyConstraints Constraints
	{
		get => (RigidbodyConstraints)gameObject.Read<int>(op, "constraints");
		set => gameObject.Write(op, (int)value, "constraints");
	}

	[Usage("Metres per second.")]
	public Vector3 Velocity { get => Read(BodyAction.GetVelocity); set => Send(BodyAction.SetVelocity, value); }
	[Usage("Degrees per second around the world axes.")]
	public Vector3 AngularVelocity { get => Read(BodyAction.GetAngularVelocity); set => Send(BodyAction.SetAngularVelocity, value); }
	public Vector3 WorldCenterOfMass => Session.Preview ? transform.Position : Read(BodyAction.GetCenterOfMass);
	public bool IsSleeping => Read(BodyAction.IsSleeping).X != 0;

	public void AddForce(Vector3 force, ForceMode mode = ForceMode.Force) => Send(BodyAction.AddForce, force, (int)Check(mode));
	[Usage("Newton metres. Acceleration and VelocityChange use degrees per second.")]
	public void AddTorque(Vector3 torque, ForceMode mode = ForceMode.Force) => Send(BodyAction.AddTorque, torque, (int)Check(mode));
	public void AddForceAtPosition(Vector3 force, Vector3 position, ForceMode mode = ForceMode.Force)
	{
		CheckPlaying();
		var values = new BodyValues
		{
			First = new(force.X, force.Y, force.Z, position.X),
			Second = new(position.Y, position.Z, (int)Check(mode), 0)
		};
		Control(this, BodyAction.AddForceAtPosition, values);
	}

	[Usage("Moves a kinematic body during the next physics step, so it pushes other bodies on the way.")]
	public void MovePosition(Vector3 position) => Send(BodyAction.MovePosition, position);
	public void MoveRotation(Quaternion rotation)
	{
		if (rotation == default)
			throw new ArgumentException("Zero rotation.");
		Send(BodyAction.MoveRotation, new(rotation.X, rotation.Y, rotation.Z), rotation.W);
	}

	public void Sleep() => Send(BodyAction.Sleep, default);
	public void WakeUp() => Send(BodyAction.WakeUp, default);
	[Usage("The velocity of a world position that moves and turns with the body.")]
	public Vector3 GetPointVelocity(Vector3 worldPoint) => Read(BodyAction.GetPointVelocity, worldPoint);

	static ForceMode Check(ForceMode mode) => Enum.IsDefined(mode) ? mode : throw new ArgumentOutOfRangeException(nameof(mode));

	static void CheckPlaying()
	{
		if (Session.Preview)
			throw new InvalidOperationException("Bodies only move in Play mode.");
	}

	// Nothing moves while a scene is being edited.
	Vector3 Read(BodyAction action, Vector3 input = default)
	{
		if (Session.Preview)
			return default;
		var result = Control(this, action, new() { First = new(input.X, input.Y, input.Z, 0) }).First;
		return new(result.X, result.Y, result.Z);
	}

	void Send(BodyAction action, Vector3 value, float extra = 0)
	{
		CheckPlaying();
		Control(this, action, new() { First = new(value.X, value.Y, value.Z, extra) });
	}
}

[Usage("A capsule that scripts move with Move. It slides along walls and climbs steps and slopes, but has no gravity of its own.")]
public sealed class CharacterController : Collider
{
	public Vector3 Center { get => Get<Vector3>("center"); set => Set("center", value); }
	public float Radius { get => Get<float>("radius"); set => Set("radius", value); }
	public float Height { get => Get<float>("height"); set => Set("height", value); }
	[Usage("The steepest slope the character can walk on, in degrees.")]
	public float SlopeLimit { get => Get<float>("slopeLimit"); set => Set("slopeLimit", value); }
	[Usage("The highest step the character can climb, in metres.")]
	public float StepOffset { get => Get<float>("stepOffset"); set => Set("stepOffset", value); }
	[Usage("The largest force that pushes dynamic bodies, in newtons.")]
	public float PushForce { get => Get<float>("pushForce"); set => Set("pushForce", value); }
	[Usage("True when the last Move ended on ground that the character can walk on.")]
	public bool IsGrounded => State.W != 0;
	[Usage("The speed that the last Move reached, in metres per second.")]
	public Vector3 Velocity => new(State.X, State.Y, State.Z);

	Vector4 State => Session.Preview ? default : Control(this, BodyAction.GetCharacterState).First;

	[Usage("Moves by a distance in metres. Multiply speeds by WorldTime.DeltaTime.")]
	public void Move(Vector3 displacement)
	{
		if (Session.Preview)
			throw new InvalidOperationException("Characters only move in Play mode.");
		Control(this, BodyAction.MoveCharacter, new() { First = new(displacement.X, displacement.Y, displacement.Z, WorldTime.DeltaTime) });
	}
}
