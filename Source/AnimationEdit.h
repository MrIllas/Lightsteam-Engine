#pragma once
#include "Animation.h"

// Changes made to a clip in the Animation window. They stay on top of the source clip, so importing it again
// keeps them. An edit holds the clip name and its keyed bones, and can also change the length, the start
// (offset), the shapes and the events.
namespace Animation
{
	Json NewEdit(const Clip& clip);
	void SetEvents(Clip& clip, const Json& events);
	void ApplyEdit(Rig& rig, const Json& edit);
	// Applies the edits of an imported model, by clip name. Edits of clips that the model lost are not used.
	void ApplyEdits(Rig& rig, const Json& edits);

	// An .lsanim file holds a skeleton with one clip, the clip's events and optionally an edit.
	Json WriteTake(const std::vector<Bone>& bones, const Clip& clip);
	// Without edits, this is the clip as it was imported or created.
	Rig ReadTake(const Json& asset, bool edited = true);
}
