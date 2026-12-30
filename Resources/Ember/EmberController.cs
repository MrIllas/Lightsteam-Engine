using System;
using Lightsteam;

namespace Lightsteam.Characters;

public sealed class EmberController : Behaviour
{
	[Header("Movement")]
	public bool PlayerInput = true;
	public float WalkSpeed = .41739f;
	public float RunSpeed = 1.01087f;
	public float Acceleration = 6;
	public float Deceleration = 8;
	public float TurnSpeed = 540;
	[Header("Jump")]
	public float JumpHeight = .63f;
	public float Gravity = 9.81f;
	public float HardLandingSpeed = 5;
	[Header("Animation")]
	public float BlendTime = .12f;
	public float IdleVariationDelay = 5;

	CharacterController controller;
	Animator animator;
	Vector3 velocity;
	float vertical, idle, lockTime;
	bool airborne;
	string state;
	readonly System.Random random = new();

	public override void Awake()
	{
		controller = gameObject.GetComponent<CharacterController>();
		animator = gameObject.GetComponent<Animator>();
		idle = IdleVariationDelay;
		Change("Idle");
	}

	void Change(string clip, bool loop = true, float speed = 1)
	{
		if (clip != state)
		{
			animator.CrossFade(clip, MathF.Max(0, BlendTime), loop);
			state = clip;
		}
		animator.Speed = speed;
	}

	static float Axis(Key positive, Key alternate, Key negative, Key other)
	{
		float value = Input.GetKey(positive) || Input.GetKey(alternate) ? 1 : 0;
		return value - (Input.GetKey(negative) || Input.GetKey(other) ? 1 : 0);
	}

	static Vector3 MovementDirection(float x, float z)
	{
		var camera = Camera.Main;
		if (camera == null)
			return new Vector3(x, 0, z).Normalized();

		// In a top-down view the camera's up axis points toward the top of the screen.
		var forward = camera.Forward;
		if (forward.X * forward.X + forward.Z * forward.Z < 1e-8f)
			forward = camera.transform.Up;
		forward = new Vector3(forward.X, 0, forward.Z).Normalized();
		var right = Vector3.Cross(Vector3.Up, forward);
		return (forward * z + right * x).Normalized();
	}

	public override void WorldUpdate()
	{
		float dt = WorldTime.DeltaTime;
		Vector3 direction = Vector3.Zero;
		if (PlayerInput)
		{
			float x = Axis(Key.D, Key.Right, Key.A, Key.Left);
			float z = Axis(Key.W, Key.Up, Key.S, Key.Down);
			if (x != 0 || z != 0)
				direction = MovementDirection(x, z);
		}
		bool moving = direction != Vector3.Zero;
		bool running = PlayerInput && (Input.GetKey(Key.LeftShift) || Input.GetKey(Key.RightShift));
		float speed = MathF.Max(0, running ? RunSpeed : WalkSpeed);
		velocity = Vector3.MoveTowards(velocity, direction * speed, MathF.Max(0, moving ? Acceleration : Deceleration) * dt);
		float turn = 0;
		if (moving)
		{
			turn = Vector3.SignedAngle(transform.Forward, direction, Vector3.Up);
			transform.Rotation = Quaternion.RotateTowards(transform.Rotation, Quaternion.LookRotation(direction), TurnSpeed * dt);
		}
		float gravity = MathF.Max(.01f, Gravity);
		if (controller.IsGrounded && vertical <= 0)
		{
			vertical = -.2f;
			if (PlayerInput && Input.GetKeyDown(Key.Space))
			{
				vertical = MathF.Sqrt(2 * gravity * MathF.Max(.01f, JumpHeight));
				Change("Jump_Start", false, 1.5f);
				lockTime = .18f;
				airborne = true;
			}
		}
		float impact = vertical;
		vertical -= gravity * dt;
		controller.Move((velocity + Vector3.Up * vertical) * dt);
		lockTime -= dt;
		if (!controller.IsGrounded || vertical > 0)
		{
			airborne = true;
			if (lockTime <= 0) Change(vertical < -.7f ? "Fall" : "Jump_Air");
			return;
		}
		if (airborne)
		{
			bool hard = -impact >= HardLandingSpeed;
			Change(hard ? "Hard_Landing" : "Jump_Land", false);
			lockTime = hard ? .48f : .22f;
			airborne = false;
		}
		if (lockTime > 0) return;
		var actual = controller.Velocity;
		float rate = new Vector3(actual.X, 0, actual.Z).Length();
		if (MathF.Abs(turn) > 60)
		{
			Change(turn > 0 ? "Turn_Left" : "Turn_Right", false, 2);
			lockTime = .19f;
		}
		else if (rate > .025f)
		{
			bool run = rate > (WalkSpeed + RunSpeed) * .5f;
			Change(run ? "Run" : "Walk", true, rate / (run ? 1.01087f : .41739f));
			idle = IdleVariationDelay;
		}
		else if (state != "Idle_Look" || !animator.IsPlaying)
		{
			idle -= dt;
			if (idle <= 0 && IdleVariationDelay > 0)
			{
				Change("Idle_Look", false);
				idle = IdleVariationDelay * (1 + (float)random.NextDouble());
			}
			else Change("Idle");
		}
	}
}
