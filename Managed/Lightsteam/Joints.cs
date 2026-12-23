namespace Lightsteam;

[Usage("Connects the object's Rigidbody to another object or to the world. The anchor is a position on this object.")]
public abstract class Joint : Component
{
	public string InstanceId => token;
	private protected T Get<T>(string field) => Entries.Get<T>(this, field);
	private protected void Set<T>(string field, T value) => Entries.Set(this, field, value);

	public override bool enabled { get => Entries.IsEnabled(this); set => Set("enabled", value); }
	[Usage("Null connects to the world.")]
	public GameObject ConnectedObject
	{
		get => Lightsteam.GameObject.From(Get<string>("connected"));
		set { value?.Check(); Set("connected", value?.Id ?? ""); }
	}
	public Vector3 Anchor { get => Get<Vector3>("anchor"); set => Set("anchor", value); }
	[Usage("Newtons. The joint is disabled when it needs a larger force. Zero never breaks.")]
	public float BreakForce { get => Get<float>("breakForce"); set => Set("breakForce", value); }
	[Usage("Lets the two connected objects collide with each other.")]
	public bool CollideConnected { get => Get<bool>("collideConnected"); set => Set("collideConnected", value); }
}

[Usage("Keeps two objects at the same distance and angle.")]
public sealed class FixedJoint : Joint;

[Usage("Turns around one axis, like a door. Angles in degrees.")]
public sealed class HingeJoint : Joint
{
	public Vector3 Axis { get => Get<Vector3>("axis"); set => Set("axis", value); }
	public bool UseLimits { get => Get<bool>("useLimits"); set => Set("useLimits", value); }
	[Usage("-180 to 0 degrees from the starting angle.")]
	public float MinAngle { get => Get<float>("minLimit"); set => Set("minLimit", value); }
	[Usage("0 to 180 degrees from the starting angle.")]
	public float MaxAngle { get => Get<float>("maxLimit"); set => Set("maxLimit", value); }
	public bool UseMotor { get => Get<bool>("useMotor"); set => Set("useMotor", value); }
	[Usage("Degrees per second.")]
	public float MotorSpeed { get => Get<float>("motorSpeed"); set => Set("motorSpeed", value); }
	[Usage("The largest torque of the motor, in newton metres.")]
	public float MotorTorque { get => Get<float>("motorForce"); set => Set("motorForce", value); }
}

[Usage("Moves along one axis, like a drawer. Distances in metres.")]
public sealed class SliderJoint : Joint
{
	public Vector3 Axis { get => Get<Vector3>("axis"); set => Set("axis", value); }
	public bool UseLimits { get => Get<bool>("useLimits"); set => Set("useLimits", value); }
	[Usage("Zero or less, in metres from the starting position.")]
	public float MinDistance { get => Get<float>("minLimit"); set => Set("minLimit", value); }
	[Usage("Zero or more, in metres from the starting position.")]
	public float MaxDistance { get => Get<float>("maxLimit"); set => Set("maxLimit", value); }
	public bool UseMotor { get => Get<bool>("useMotor"); set => Set("useMotor", value); }
	[Usage("Metres per second.")]
	public float MotorSpeed { get => Get<float>("motorSpeed"); set => Set("motorSpeed", value); }
	[Usage("The largest force of the motor, in newtons.")]
	public float MotorForce { get => Get<float>("motorForce"); set => Set("motorForce", value); }
}

[Usage("Keeps two anchors between a minimum and a maximum distance, like a rope or a spring.")]
public sealed class DistanceJoint : Joint
{
	[Usage("A position on the connected object, or in the world when nothing is connected.")]
	public Vector3 ConnectedAnchor { get => Get<Vector3>("connectedAnchor"); set => Set("connectedAnchor", value); }
	[Usage("Metres. Cannot be larger than MaxDistance.")]
	public float MinDistance { get => Get<float>("minLimit"); set => Set("minLimit", value); }
	[Usage("Metres. Cannot be smaller than MinDistance.")]
	public float MaxDistance { get => Get<float>("maxLimit"); set => Set("maxLimit", value); }
	[Usage("Hertz. Zero keeps the limits rigid.")]
	public float SpringFrequency { get => Get<float>("springFrequency"); set => Set("springFrequency", value); }
	[Usage("Zero keeps swinging. One stops without swinging.")]
	public float SpringDamping { get => Get<float>("springDamping"); set => Set("springDamping", value); }
}

[Usage("Turns freely around one point. A limit keeps the axis inside a cone.")]
public sealed class BallJoint : Joint
{
	public Vector3 Axis { get => Get<Vector3>("axis"); set => Set("axis", value); }
	public bool UseLimits { get => Get<bool>("useLimits"); set => Set("useLimits", value); }
	[Usage("The largest angle between the axis and its starting direction. 0 to 180 degrees.")]
	public float ConeAngle { get => Get<float>("maxLimit"); set => Set("maxLimit", value); }
}
