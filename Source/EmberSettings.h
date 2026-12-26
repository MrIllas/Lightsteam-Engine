#pragma once
#include "Ember.h"
#include "EmberChatGPT.h"
#include <memory>

class ModuleAI;
namespace Ember
{
	class Operation;
}

class EmberSettings
{
public:
	~EmberSettings();
	void Draw(ModuleAI& ai);
	void DrawApprovals(ModuleAI& ai);
	void DrawPermissions(ModuleAI& ai);
	static void ImageControls(ModuleAI& ai, Ember::ImageOptions& options);
	void DrawImages(ModuleAI& ai);

private:
	void Load(const Ember::Profile* profile);
	void ResetConnection();
	void ResetModelSelection();
	void DrawAuthentication();
	void FinishLogin(ModuleAI& ai);
	void ClearInput();
	void DrawProfiles(ModuleAI& ai);
	void DrawConnection(ModuleAI& ai);
	void DrawKey();
	bool DrawChatGPT(ModuleAI& ai);
	void RefreshAccounts();
	std::vector<Ember::ChatGPT::Account> accounts;
	std::unique_ptr<Ember::ChatGPT::Login> login;
	std::string accountMessage;
	bool accountsLoaded = false, signingOut = false, claudeLogin = false;
	void DrawModel();
	void DrawAdvanced();

	Ember::Profile draft, savedProfile;
	std::optional<Ember::ImageOptions> images;
	std::string imageError;
	std::string approvalSearch;
	int approvalCategory = 0;
	int approvalPolicy = 0;
	bool overriddenOnly = false;
	std::string lastActive;
	std::shared_ptr<Ember::Operation> test;
	std::string testedModel;
	std::optional<Ember::PlanUsage> planUsage;
	std::string filter, error, connection, permissionError;
	char key[2561]{}; // Windows generic credential limit plus terminator
	int keyRevision = 0;
	bool loaded = false, dirty = false, clearKey = false, failed = false;
};
