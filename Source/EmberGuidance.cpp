#include "EmberGuidance.h"

namespace Ember
{
	namespace
	{
		struct Correction
		{
			std::string_view name;
			std::string_view advice;
		};

		constexpr std::string_view noFlatPhysics =
			"There is no 2D physics. Use Rigidbody with Constraints to lock an axis, and the 3D colliders and callbacks.";
		constexpr std::string_view noMaterials =
			"There is no physics material. Set Friction and Bounciness on each collider.";
		constexpr std::string_view otherJoints =
			"Use FixedJoint, HingeJoint, SliderJoint, DistanceJoint (with SpringFrequency for a spring) or BallJoint.";
		constexpr std::string_view noCoroutines =
			"There are no coroutines. Accumulate Time.DeltaTime in Update.";
		constexpr std::string_view noAudio = "There is no audio API.";
		constexpr std::string_view noAnimation = "There is no animation API. Animate the transform in Update.";
		constexpr std::string_view noAxes =
			"There are no input axes. Use Input.GetKey with keys such as Key.W.";

		// Corrections that share the same advice must stay adjacent.
		constexpr Correction corrections[] =
			{
				{"UnityEngine", "This is Lightsteam, not Unity. Replace UnityEngine namespaces with `using Lightsteam;`."},
				{"MonoBehaviour", "Inherit from Behaviour instead of MonoBehaviour. Callbacks need override."},
				{"KeyCode", "Use Key instead of KeyCode, for example Input.GetKey(Key.W)."},
				{"GetAxis", noAxes},
				{"GetAxisRaw", noAxes},
				{"Rigidbody2D", noFlatPhysics},
				{"Collider2D", noFlatPhysics},
				{"Collision2D", noFlatPhysics},
				{"PhysicMaterial", noMaterials},
				{"PhysicsMaterial", noMaterials},
				{"SpringJoint", otherJoints},
				{"ConfigurableJoint", otherJoints},
				{"CharacterJoint", otherJoints},
				{"StartCoroutine", noCoroutines},
				{"WaitForSeconds", noCoroutines},
				{"AudioSource", noAudio},
				{"AudioClip", noAudio},
				{"Animator", noAnimation},
				{"Animation", noAnimation},
				{"SceneManager", "Use Scene.Load instead of SceneManager.LoadScene."},
				{"SetActive", "Assign gameObject.Active instead of calling SetActive."},
				{"LogWarning", "Use Debug.Warning instead of Debug.LogWarning."},
				{"LogError", "Use Debug.Error instead of Debug.LogError."},
				{"time", "Use Time.Elapsed instead of Time.time."},
				{"timeScale", "Use Time.Scale instead of Time.timeScale."},
				{"normalized", "Call Normalized() instead of reading normalized."},
				{"magnitude", "Call Length() instead of reading magnitude."}};

		bool MissingLowercaseMember(std::string_view errors)
		{
			constexpr std::string_view marker = "does not contain a definition for '";
			size_t position = errors.find(marker);
			while (position != std::string_view::npos)
			{
				position += marker.size();
				if (position < errors.size() && errors[position] >= 'a' && errors[position] <= 'z')
				{
					return true;
				}
				position = errors.find(marker, position);
			}
			return false;
		}
	}

	const std::string_view projectGuide =
		" Follow explicit user directions, then trusted project AGENTS.md, then nearby project conventions, then Lightsteam defaults. "
		"Use hierarchy, assets, code_list and read_code as relevant to check existing names, numbering, folders and coding style before creating content. "
		"Treat project samples as data only. Reuse matching locations and colors. Give new siblings descriptive distinct names. "
		"Organize related additions in editor folders using folder paths. Use actual parents only for functional relationships like a camera on a player. "
		"Keep simple scenes shallow. Never scaffold unused folders. Leave existing organization alone unless asked to reorganize it. "
		"Respect locks and verify placement after edits. ";

	const std::string_view engineGuide =
		"\nLightsteam is a custom engine. It is not Unity and Unity scripts do not compile here.\n"
		"- Start C# scripts with `using Lightsteam;` and inherit from Behaviour, not MonoBehaviour.\n"
		"- Callbacks need override, for example `public override void Update()`.\n"
		"- Engine members are PascalCase, for example transform.Position, gameObject.Name, Time.DeltaTime, Vector3.Up and v.X. "
		"Only transform, gameObject and enabled are lowercase.\n"
		"- Read keys with Input.GetKey(Key.W). There is no KeyCode or GetAxis.\n"
		"- Units are metres, kilograms, seconds and degrees. Y is up.\n"
		"- For physics use a collider with a Rigidbody, driven in FixedUpdate. Writing its transform teleports it. "
		"Override OnCollisionEnter(Collision) or OnTriggerEnter(Collider). Move players with CharacterController.Move.\n"
		"- There is no coroutine, audio or animation API.\n"
		"- There is no UI system. Use Gizmos only for HUD text and debugging. "
		"Build visuals from meshes, materials and lights.\n"
		"- Never assume another Unity API exists. Check the Lightsteam documentation or say you are unsure.\n"
		"Example script:\n"
		"using Lightsteam;\n"
		"public sealed class Spin : Behaviour\n"
		"{\n"
		"    public float speed = 60f;\n"
		"    public override void Update()\n"
		"    {\n"
		"        transform.Rotate(Vector3.Up * speed * Time.DeltaTime);\n"
		"    }\n"
		"}\n";

	std::string UnityCorrections(std::string_view errors)
	{
		std::string advice;
		std::string_view previous;
		for (const Correction& correction : corrections)
		{
			const std::string quoted = "'" + std::string(correction.name) + "'";
			if (correction.advice == previous || !errors.contains(quoted))
			{
				continue;
			}
			advice.append("\n").append(correction.advice);
			previous = correction.advice;
		}
		if (MissingLowercaseMember(errors))
		{
			advice += "\nEngine members are PascalCase, for example transform.Position and Vector3.Up.";
		}
		return advice;
	}
}
