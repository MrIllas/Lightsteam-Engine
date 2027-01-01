#pragma once

#include <string>
#include <vector>

class GameObject;
class ModuleScene;

// Creates a script from a name and attaches it to its nodes once the project compiles.
class NewScript
{
public:
	// Draws the page of the Add Component menu. Returns whether the script was created.
	bool DrawForm(const std::string& query, bool opening, const std::vector<GameObject*>& objects);
	// Shows a script that still waits to be attached to this node.
	void DrawStatus(const GameObject& object);
	void Update(ModuleScene& scene);
	// The entry that was attached last. It is returned once.
	std::string TakeAttached();

private:
	static std::string Problem(const std::string& name);
	bool Create(const std::vector<GameObject*>& objects);
	struct Request
	{
		std::string path;
		std::vector<std::string> nodes;
	};
	void Attach(ModuleScene& scene, const Request& request, const std::string& type);

	std::string name, failure, scenePath, attached;
	std::vector<Request> pending;
};
