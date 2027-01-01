#include "ImGuiColorTextEditUtilities.h"

void ImGuiColorTextEditUtilities::ReplacePreservingView(std::string_view text)
{
	if (config.readOnly)
		return;

	const std::shared_ptr<TextEditor::Transaction> transaction = startTransaction();
	deleteText(transaction, document.getTop(), document.getBottom());
	insertText(transaction, document.getTop(), text);

	for (TextEditor::Cursor& cursor : cursors)
	{
		cursor.update(normalizePos(cursor.getInteractiveStart()), normalizePos(cursor.getInteractiveEnd()));
	}

	autocomplete.cancel();
	endTransaction(transaction);
}
