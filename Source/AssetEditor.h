#pragma once

#include "PanelEditor.h"
#include "Nlohmann/json.hpp"

#include <functional>
#include <string>
#include <vector>

// The base of an editor that changes one kind of asset, with saving and undo.
class AssetEditor : public PanelEditor
{
public:
	using Json = nlohmann::ordered_json;
	using PanelEditor::PanelEditor;

	void Update() final;
	bool Unsaved() const override { return unsaved; }

	// Name of the open asset, for the tab.
	virtual std::string AssetName() const = 0;
	std::string TabName() const final { return AssetName(); }
	// Opens the last asset again. Returns false when there is none.
	bool Reopen() override = 0;

	// Closes the editor. Unsaved changes are asked about first.
	void Close() final;
	// Runs the next step once the user saved or discarded the changes.
	void Settle(std::function<void()> next);
	// Asks about unsaved changes and reports failed saves. Call it once per frame, outside other windows.
	void Dialogs();

	bool Save();
	void Undo();
	void Redo();
	void Shortcuts();
	bool CanUndo(bool redo) const;
	void HistoryMenu();

protected:
	// Draws Save. Call it before the other buttons of the editor.
	void DrawTools() override;
	virtual void Keys() {}

	virtual bool CanSave() const { return true; }
	// Writes the document. Throws when that fails.
	virtual void Write() = 0;
	// Undo, redo or discarding replaced the document.
	virtual void DocumentChanged() = 0;
	// The change goes on, so do not add it to the history yet.
	virtual bool Changing() const { return false; }

	// Call it for a newly opened asset. Clears the history.
	void SetDocument(Json opened);
	// Call it after changing the document. The history gets one step when the user lets go.
	void Edited();

	// Everything that Save writes and Undo restores.
	Json document;

private:
	void Record();
	void Restore(std::vector<Json>& from, std::vector<Json>& to);
	void Discard();

	Json recorded, saved;
	std::vector<Json> undone, done;
	bool edited = false, unsaved = false;

	std::function<void()> afterSettling;
	bool asking = false;
	std::string error;
};
