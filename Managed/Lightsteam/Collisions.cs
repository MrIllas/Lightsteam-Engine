using System.Runtime.InteropServices;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

[Usage("The normal points toward the object that receives the callback. Separation is negative while the objects overlap.")]
public readonly record struct ContactPoint(Vector3 Point, Vector3 Normal, float Separation);

[Usage("One collision, seen from the object that receives the callback. The other object can already be destroyed in OnCollisionExit.")]
public sealed class Collision
{
	internal Collision() { }
	[Usage("The other object. Colliders below a Rigidbody report the object with the Rigidbody.")]
	public GameObject GameObject { get; internal init; }
	public Transform Transform => GameObject.IsValid ? GameObject.transform : null;
	[Usage("The other collider.")]
	public Collider Collider { get; internal init; }
	public Rigidbody Rigidbody => GameObject.IsValid ? GameObject.GetComponent<Rigidbody>() : null;
	[Usage("Empty in OnCollisionExit.")]
	public ContactPoint[] Contacts { get; internal init; }
	[Usage("Points toward the object that receives the callback.")]
	public Vector3 Normal => Contacts.Length > 0 ? Contacts[0].Normal : default;
	[Usage("The velocity of the other object seen from this one, in metres per second.")]
	public Vector3 RelativeVelocity { get; internal init; }
	[Usage("The push on this object during the physics step, in newton seconds.")]
	public Vector3 Impulse { get; internal init; }
}

public abstract partial class Behaviour
{
	internal bool hasCollisions, hasTriggers;
	public virtual void OnCollisionEnter(Collision collision) { }
	public virtual void OnCollisionStay(Collision collision) { }
	public virtual void OnCollisionExit(Collision collision) { }
	public virtual void OnTriggerEnter(Collider other) { }
	public virtual void OnTriggerStay(Collider other) { }
	public virtual void OnTriggerExit(Collider other) { }
}

internal static unsafe partial class NativeBridge
{
	// Mirror ScriptAPI.h. The native strings and arrays last until the next engine call.
	[StructLayout(LayoutKind.Sequential)]
	internal struct NativeContact
	{
		public Vector3 Position, Normal;
		public float Separation;
	}
	[StructLayout(LayoutKind.Sequential)]
	internal struct ContactEvent
	{
		public nint FirstObject, SecondObject, FirstCollider, SecondCollider, FirstShape, SecondShape, FirstBody, SecondBody;
		public int Phase, Trigger, FirstPoint, PointCount;
		public Vector3 Impulse, RelativeVelocity;
	}
	[StructLayout(LayoutKind.Sequential)]
	internal struct StepResult
	{
		public ContactEvent* Events;
		public NativeContact* Points;
		public int EventCount;
	}
}

internal static partial class Session
{
	enum ContactPhase { Enter, Stay, Exit }

	// One side of a contact event.
	readonly record struct ContactSide(string ObjectId, string ColliderId, string Shape, string BodyId)
	{
		// The object with the Rigidbody receives the collisions of all its colliders.
		public string ReceiverId => BodyId.Length > 0 ? BodyId : ObjectId;
		public Collider Collider => (Collider)Entries.Create(ObjectId, Shape, ColliderId);
	}

	sealed record Contact(ContactPhase Phase, bool Trigger, ContactSide First, ContactSide Second, ContactPoint[] Points, Vector3 Impulse, Vector3 RelativeVelocity);

	static void RegisterContacts(Behaviour b, Type type)
	{
		bool Has(string name, Type parameter) => Overrides(type, name, parameter);
		b.hasCollisions = Has(nameof(Behaviour.OnCollisionEnter), typeof(Collision)) || Has(nameof(Behaviour.OnCollisionStay), typeof(Collision)) ||
			Has(nameof(Behaviour.OnCollisionExit), typeof(Collision));
		b.hasTriggers = Has(nameof(Behaviour.OnTriggerEnter), typeof(Collider)) || Has(nameof(Behaviour.OnTriggerStay), typeof(Collider)) ||
			Has(nameof(Behaviour.OnTriggerExit), typeof(Collider));
	}

	static unsafe void Simulate()
	{
		StepResult result;
		bool collisions = Live.Exists(static b => b.hasCollisions);
		if (Native->Simulate(collisions ? 1 : 0, &result) == 0)
			return;
		if (result.EventCount == 0 || !collisions && !Live.Exists(static b => b.hasTriggers))
			return;
		// A callback can release the native events, so copy them first.
		var contacts = new List<Contact>(result.EventCount);
		for (int i = 0; i < result.EventCount; i++)
		{
			contacts.Add(Copy(result.Events[i], result.Points));
		}
		Sync();
		foreach (var contact in contacts)
		{
			Dispatch(contact, true);
			Dispatch(contact, false);
		}
	}

	static unsafe Contact Copy(in ContactEvent item, NativeContact* points)
	{
		static string Text(nint text) => Marshal.PtrToStringUTF8(text);
		var copies = new ContactPoint[item.PointCount];
		for (int i = 0; i < copies.Length; i++)
		{
			ref var point = ref points[item.FirstPoint + i];
			copies[i] = new(point.Position, point.Normal, point.Separation);
		}
		return new((ContactPhase)item.Phase, item.Trigger != 0,
			new(Text(item.FirstObject), Text(item.FirstCollider), Text(item.FirstShape), Text(item.FirstBody)),
			new(Text(item.SecondObject), Text(item.SecondCollider), Text(item.SecondShape), Text(item.SecondBody)),
			copies, item.Impulse, item.RelativeVelocity);
	}

	// Tells one of the two sides about the other one.
	static void Dispatch(Contact contact, bool first)
	{
		var self = first ? contact.First : contact.Second;
		var other = first ? contact.Second : contact.First;
		Collision collision = null;
		Collider collider = null;
		for (int i = 0, count = Live.Count; i < count; i++)
		{
			var b = Live[i];
			if (!b.active || b.failed || !(contact.Trigger ? b.hasTriggers : b.hasCollisions))
				continue;
			bool receives = b.owner.Id == self.ReceiverId || contact.Trigger && b.owner.Id == self.ObjectId;
			if (!receives)
				continue;
			if (contact.Trigger)
			{
				collider ??= other.Collider;
				Invoke(b, () => Send(b, contact.Phase, collider), "OnTrigger" + contact.Phase);
			}
			else
			{
				collision ??= CreateCollision(contact, other, first);
				Invoke(b, () => Send(b, contact.Phase, collision), "OnCollision" + contact.Phase);
			}
		}
	}

	// Native normals, impulses and velocities describe the second side.
	static Collision CreateCollision(Contact contact, ContactSide other, bool first) => new()
	{
		GameObject = new GameObject(other.ReceiverId),
		Collider = other.Collider,
		Contacts = first ? Array.ConvertAll(contact.Points, p => p with { Normal = p.Normal * -1 }) : contact.Points,
		RelativeVelocity = first ? contact.RelativeVelocity : contact.RelativeVelocity * -1,
		Impulse = first ? contact.Impulse * -1 : contact.Impulse
	};

	static void Send(Behaviour b, ContactPhase phase, Collision collision)
	{
		switch (phase)
		{
			case ContactPhase.Enter: b.OnCollisionEnter(collision); break;
			case ContactPhase.Stay: b.OnCollisionStay(collision); break;
			default: b.OnCollisionExit(collision); break;
		}
	}

	static void Send(Behaviour b, ContactPhase phase, Collider other)
	{
		switch (phase)
		{
			case ContactPhase.Enter: b.OnTriggerEnter(other); break;
			case ContactPhase.Stay: b.OnTriggerStay(other); break;
			default: b.OnTriggerExit(other); break;
		}
	}
}
