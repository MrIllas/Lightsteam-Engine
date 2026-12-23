#ifdef NDEBUG
#undef NDEBUG
#endif
#include "ModuleAI.h"
#include "EmberUsagePanel.h"
#include "GameConfig.h"
#include <ImGui/imgui_internal.h>
#include <cassert>
#include <cmath>
#include <format>

using namespace Ember;

static void TestMeasuring()
{
	Result result;
	result.usage.input = 100;
	result.usage.output = 20;
	result.usage.cached = 60;
	result.usage.reasoning = 5;
	result.cost = .5;
	const Usage priced = MeasureRequest(result, true);
	assert(priced.total == 120 && priced.cached == 60 && priced.reasoning == 5); // Subsets are not added again.
	assert(priced.cost == .5 && !priced.unpriced && !priced.unreported && priced.requests == 1);

	result.cost.reset();
	assert(MeasureRequest(result, true).unpriced == 1);
	const Usage local = MeasureRequest(result, false);
	assert(!local.cost && !local.unpriced);

	result.usage = {};
	assert(MeasureRequest(result, true).unreported == 1);
	result.usage.reportedTotal = 70;
	assert(MeasureRequest(result, true).total == 70 && !MeasureRequest(result, true).unreported);
}

static void TestLog(const std::filesystem::path& file)
{
	Usage usage;
	usage.input = 10;
	usage.total = 12;
	usage.requests = 1;
	usage.cost = .25;
	const Day day = std::chrono::year(2026) / 2 / 28;
	const UsageKey key = {"DeepSeek", "vendor/model"};

	UsageLog first;
	assert(!first.IsOpen());
	first.Open(file);
	UsageLog second;
	second.Open(file);
	first.Record(day, key, usage);
	second.Record(day, key, usage); // Two editors must not erase each other's usage.
	second.Record(day + std::chrono::days(1), {"OpenCode", "vendor/model"}, usage);

	UsageLog restored;
	restored.Open(file);
	assert(restored.Days().size() == 2);
	const Usage& sum = restored.Days().at(day).at(key);
	assert(sum.total == 24 && sum.requests == 2 && sum.cost && std::abs(*sum.cost - .5) < 1e-12);
	assert(restored.Days().rbegin()->first == Day(std::chrono::year(2026) / 3 / 1));
}

static void TestMalformed(const std::filesystem::path& directory)
{
	for (const char* invalid : {"not json", R"({"format":2,"days":{}})", R"({"format":1,"days":{"yesterday":{}}})"})
	{
		const auto file = directory / "invalid.json";
		GameFiles::Write(file, invalid);
		UsageLog log;
		bool rejected = false;
		try
		{
			log.Open(file);
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		assert(rejected);
		rejected = false;
		try
		{
			log.Record(Today(), {"DeepSeek", "model"}, {});
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		assert(rejected && GameFiles::Read(file) == invalid);
	}
}

static void TestPage(const std::filesystem::path& directory)
{
	const auto file = directory / "page.json";
	ModuleAI ai(nullptr, directory);
	ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {900, 900};
	io.Fonts->Build();
	EmberUsagePanel page;
	float width = 700;
	auto frame = [&](const char* activate = nullptr)
	{
		if (activate) ImGui::ActivateItemByID(ImGui::FindWindowByName("Usage")->GetID(activate));
		ImGui::NewFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize({width, 880});
		ImGui::Begin("Usage", nullptr, ImGuiWindowFlags_NoDecoration);
		page.Draw(ai);
		ImGui::End();
		ImGui::Render();
		return ImGui::GetDrawData()->TotalVtxCount;
	};
	const int empty = frame();

	UsageLog log;
	log.Open(file);
	for (int i = 0; i < 12; ++i) // More models than colors, over several years.
	{
		Usage usage;
		usage.total = usage.input = 1000 * (i + 1);
		usage.requests = 1;
		usage.unreported = i == 3;
		usage.unpriced = i == 4;
		log.Record(Today() - std::chrono::days(i * 100), {"DeepSeek", std::format("model-{}", i)}, usage);
	}
	ai.OpenUsage(file);
	assert(ai.UsageError().empty() && ai.GetUsage().Days().size() == 12);
	frame();
	assert(frame() > empty);
	frame("7 days");
	frame("Total");
	io.AddMousePosEvent(350, 250);
	frame();
	width = 210;
	frame();
	frame();

	// The only usage is older than the selected period.
	const auto old = directory / "old.json";
	UsageLog past;
	past.Open(old);
	past.Record(Today() - std::chrono::days(90), {"Ollama", "local"}, {});
	ai.OpenUsage(old);
	frame("7 days");
	frame();
	frame("Total");
	frame();
	ImGui::DestroyContext();
}

void TestUsage(const std::filesystem::path& directory)
{
	const auto fixture = directory / "usage";
	std::filesystem::create_directories(fixture);
	TestMeasuring();
	TestLog(fixture / "usage.json");
	TestMalformed(fixture);
	TestPage(fixture);
}
