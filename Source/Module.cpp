#include "Module.h"

Module::Module()
{
}

Module::Module(Application* parent, bool startEnabled)
{
	app = parent;
	enabled = startEnabled;
}

Module::~Module()
{
}

bool Module::Init()
{
	return true;
}

bool Module::Start()
{
	return true;
}

std::optional<LibraryRoot> Module::GetLibraryRoot() const
{
	return std::nullopt;
}

UpdateStatus Module::PreUpdate()
{
	return UPDATE_CONTINUE;
}

UpdateStatus Module::Update()
{
	return UPDATE_CONTINUE;
}

UpdateStatus Module::PostUpdate()
{
	return UPDATE_CONTINUE;
}

bool Module::CleanUp()
{
	return true;
}

void Module::SaveSettingsData(pugi::xml_node& save)
{
}

void Module::LoadSettingsData(pugi::xml_node& load)
{
}
