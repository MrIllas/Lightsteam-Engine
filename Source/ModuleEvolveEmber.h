#pragma once
#include "Module.h"
#include <memory>

class WindowEvolveEmber;
namespace Ember
{
	class EvolveEmber;
}

// Editor-only module for Evolve Ember. Owns the practice window and the Library root it writes to.
class ModuleEvolveEmber final : public Module
{
public:
	explicit ModuleEvolveEmber(Application* app, bool startEnabled = true);
	~ModuleEvolveEmber() override;

	bool Init() override;
	bool Start() override;
	UpdateStatus Update() override;
	bool CleanUp() override;
	std::optional<LibraryRoot> GetLibraryRoot() const override;
	static LibraryRoot DeclaredRoot();

private:
	std::unique_ptr<WindowEvolveEmber> window;
	std::unique_ptr<Ember::EvolveEmber> evolve;
};
