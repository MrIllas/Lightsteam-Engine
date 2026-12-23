#ifdef NDEBUG
#undef NDEBUG
#endif
#include "ModuleAI.h"
#include "EmberChat.h"
#include "GameConfig.h"
#include <cassert>
#include <cmath>

using namespace Ember;

static const char* catalog = R"([
	{"id":"flat","cost":{"input":0.3,"output":1.2,"cacheRead":0.006,"cacheWrite":0.5}},
	{"id":"tiered","cost":{"input":2,"output":10,"cacheRead":0.2,"cacheWrite":0,
		"tiers":[{"inputTokensAbove":1000,"input":4,"output":20,"cacheRead":0.4,"cacheWrite":0}]}},
	{"id":"unknown"}
])";

static bool Near(const std::optional<double>& cost, double expected)
{
	return cost && std::abs(*cost - expected) < 1e-12;
}

static void TestCatalog()
{
	const PriceList prices = ReadPrices(nlohmann::json::parse(catalog));
	assert(prices.size() == 2 && !prices.contains("unknown"));
	const PriceList saved = ReadPrices(SavePrices(prices));
	assert(saved.at("flat").base.cacheWrite == 0.5 && saved.at("tiered").above.at(1000).output == 20);

	for (const char* invalid : {R"({"error":"offline"})", R"([{"id":"a","cost":{"input":1}}])",
			 R"([{"id":"a","cost":{"input":-1,"output":1,"cacheRead":0,"cacheWrite":0}}])"})
	{
		bool rejected = false;
		try
		{
			ReadPrices(nlohmann::json::parse(invalid));
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		assert(rejected);
	}
}

static void TestCost()
{
	const PriceList prices = ReadPrices(nlohmann::json::parse(catalog));
	ResponseUsage usage;
	usage.input = 1000;
	assert(!RequestCost(prices.at("flat"), usage)); // Missing output is not free output.
	usage.output = 100;
	assert(Near(RequestCost(prices.at("flat"), usage), (1000 * .3 + 100 * 1.2) / 1e6));
	usage.cached = 600;
	usage.cacheWrite = 300;
	assert(Near(RequestCost(prices.at("flat"), usage), (100 * .3 + 600 * .006 + 300 * .5 + 100 * 1.2) / 1e6));
	usage.cacheWrite = 500;
	assert(!RequestCost(prices.at("flat"), usage)); // More cached tokens than input.

	usage = {};
	usage.input = 1000;
	usage.output = 10;
	assert(Near(RequestCost(prices.at("tiered"), usage), (1000 * 2. + 10 * 10.) / 1e6));
	usage.input = 1001;
	assert(Near(RequestCost(prices.at("tiered"), usage), (1001 * 4. + 10 * 20.) / 1e6));

	assert(FormatCost(0) == "$0.0000" && FormatCost(.03124) == "$0.0312" && FormatCost(12.345678) == "$12.35");
	assert(FormatRate(.3) == "$0.30" && FormatRate(15) == "$15.00" && FormatRate(.028) == "$0.028");
}

static void TestSavedPrices(const std::filesystem::path& directory)
{
	const auto file = directory / "prices/ember-prices.json";
	const auto recent = nlohmann::json{{"fetched", std::time(nullptr)}, {"models", nlohmann::json::parse(catalog)}};
	std::filesystem::create_directories(file.parent_path());
	GameFiles::Write(file, nlohmann::json{{"deepseek", recent}}.dump());
	const std::string before = GameFiles::Read(file);
	{
		PriceCatalog prices;
		prices.Open(file);
		assert(prices.Find(Provider::DeepSeek)->at("flat").base.output == 1.2);
		assert(!prices.Find(Provider::OpenAI) && !prices.Find(Provider::Ollama));
		// Recent prices and local servers never start a download.
		prices.Refresh(Provider::DeepSeek);
		prices.Refresh(Provider::Ollama);
	}
	assert(GameFiles::Read(file) == before);

	GameFiles::Write(file, "{");
	PriceCatalog damaged;
	damaged.Open(file);
	assert(!damaged.Find(Provider::DeepSeek));
}

static void TestTotals()
{
	Conversation chat;
	assert(!chat.Cost().total && !chat.Cost().unpriced);
	chat.turns.resize(3);
	chat.turns[0].cost = .25;
	chat.turns[1].cost = .5;
	chat.turns[1].unpriced = true;
	assert(chat.Cost().total == .75 && chat.Cost().unpriced == 1);

	// Local requests cost nothing, so they never make a total look incomplete.
	chat.turns[2].AddCost(Operation{});
	assert(!chat.turns[2].cost && !chat.turns[2].unpriced);
}

void TestPricing(const std::filesystem::path& directory)
{
	TestCatalog();
	TestCost();
	TestSavedPrices(directory);
	TestTotals();
}
