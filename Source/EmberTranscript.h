#pragma once
#include <string>
#include <functional>
#include <string_view>
#include <vector>

struct ImFont;
namespace Ember
{
	struct Turn;
}

class EmberTranscript
{
public:
	ImFont* codeFont = nullptr;
	bool copyOnHover = false;
	bool allowExternalContent = true;
	std::function<void(std::string_view)> openPage;
	std::vector<std::string> highlight;
	size_t scrollTo = std::string::npos;
	std::function<void(std::string_view, std::string_view)> save;
	enum class Action
	{
		None,
		Add
	};
	struct Selection
	{
		Action action = Action::None;
		std::string text;
	};

	void Begin();
	void Message(int index, bool user, const std::string& text, const Ember::Turn* reply = nullptr,
		const std::string& document = {});
	static void ClearImages();
	Selection End(bool chatActions = true);
	void Reset();

private:
	int selected = -1;
	size_t anchor = 0, caret = 0;
	bool showActions = false;
	std::string selection;
};
