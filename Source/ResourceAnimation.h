#pragma once
#include "Animation.h"
#include "Resource.h"

#include <memory>

// An animation file. Clip files (.lsanim) also share their clip between the characters that link them.
class ResourceAnimation : public Resource
{
public:
	ResourceAnimation(std::string uuid);

	static bool IsClipFile(const std::string& path);
	bool IsClip() const;
	// The skeleton and its clip, or null when the file is not a readable clip.
	std::shared_ptr<const Animation::Rig> Take();
	void ReleaseTake();

private:
	std::string File() const;

	std::shared_ptr<const Animation::Rig> take;
	bool takeLoaded = false;
};
