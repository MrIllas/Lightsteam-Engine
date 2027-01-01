#include "ResourceAnimation.h"
#include "AnimationEdit.h"
#include "GameConfig.h"
#include "Globals.h"

ResourceAnimation::ResourceAnimation(std::string uuid) : Resource(uuid, RESOURCE_TYPE::ANIMATION_DATA)
{
}

// Built games only have the packed file.
std::string ResourceAnimation::File() const
{
	return assetsFile.empty() ? projectFile : assetsFile;
}

bool ResourceAnimation::IsClipFile(const std::string& path)
{
	const size_t dot = path.rfind('.');
	return dot != std::string::npos && _stricmp(path.c_str() + dot, ".lsanim") == 0;
}

bool ResourceAnimation::IsClip() const
{
	return IsClipFile(File());
}

std::shared_ptr<const Animation::Rig> ResourceAnimation::Take()
{
	if (takeLoaded || !IsClip())
		return take;
	takeLoaded = true;
	try
	{
		const Animation::Json data = Animation::Json::parse(GameFiles::Load(File()));
		take = std::make_shared<Animation::Rig>(Animation::ReadTake(data));
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ERRO, "Cannot load the clip %s: %s", File().c_str(), e.what());
	}
	return take;
}

void ResourceAnimation::ReleaseTake()
{
	take.reset();
	takeLoaded = false;
}
