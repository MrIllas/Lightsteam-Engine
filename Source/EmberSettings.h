#pragma once
#include "Ember.h"
#include <memory>

class ModuleAI;
namespace Ember { class Operation; }

class EmberSettings
{
public:
    ~EmberSettings();
    void Draw(ModuleAI& ai);

private:
    void Load(const Ember::Profile* profile);
    void ResetConnection();
    void ClearInput();
    void DrawProfiles(ModuleAI& ai);
    void DrawConnection(ModuleAI& ai);
    void DrawModel();
    void DrawAdvanced();

    Ember::Profile draft, savedProfile;
    std::string lastActive;
    std::shared_ptr<Ember::Operation> test;
    std::string filter, error, connection;
    char key[2561]{}; // Windows generic credential limit plus terminator
    int keyRevision = 0;
    bool loaded = false, dirty = false, clearKey = false, failed = false;
};
