#include "ImGuiColorTextEditUtilities.h"

void ImGuiColorTextEditUtilities::ReplacePreservingView(std::string_view text)
{
	if (config.readOnly) return;

	const auto transaction = startTransaction();
	deleteText(transaction, document.getTop(), document.getBottom());
	insertText(transaction, document.getTop(), text);

	for (auto& cursor : cursors)
	{
		cursor.update(normalizePos(cursor.getInteractiveStart()), normalizePos(cursor.getInteractiveEnd()));
	}

	autocomplete.cancel();
	endTransaction(transaction);
}
