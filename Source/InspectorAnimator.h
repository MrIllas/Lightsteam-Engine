#pragma once
#include <string>

class ComponentAnimator;

namespace Inspector
{
	// The clips and exposed bones of a character, below the settings of its Animator component.
	class AnimatorSection
	{
	public:
		void Draw(ComponentAnimator& animator);

	private:
		void Clips(ComponentAnimator& animator);
		void Bones(ComponentAnimator& animator);

		std::string character, bone, error;
	};
}
