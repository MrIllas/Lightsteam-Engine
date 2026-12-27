#include "AudioSession.h"
#include "GameConfig.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <filesystem>

using namespace Audio;

Json& Session::Group(const std::string& id)
{
	for (auto& group : mixer.at("groups"))
		if (group.at("id") == id) return group;
	for (auto& group : mixer.at("groups"))
		if (group.at("name") == id) return group;
	throw std::runtime_error("Unknown audio group " + id);
}

void Session::Configure(const Json& config)
{
	auto next = DefaultMixer();
	next.update(config);
	ValidateMixer(next);
	std::map<std::string, std::unique_ptr<Rack>> replacements;
	for (auto& group : next.at("groups"))
	{
		auto id = group.at("id").get<std::string>();
		auto existing = buses.find(id);
		if (existing != buses.end() && existing->second->Update(group.at("effects"), backend.rate)) continue;
		auto rack = std::make_unique<Rack>();
		if (!rack->Open(backend.engine, group.at("effects"), false)) throw std::runtime_error("Cannot create mixer group");
		// The next Mix sets the level. Keep the current one until then.
		if (existing != buses.end()) rack->gain.store(existing->second->gain.load());
		replacements.emplace(id, std::move(rack));
	}
	bool reroute = !replacements.empty() || buses.size() != next.at("groups").size();
	if (!reroute)
	{
		for (auto& group : next.at("groups"))
			if (Group(group.at("id")).at("parent") != group.at("parent")) reroute = true;
	}
	if (reroute)
	{
		for (auto& [id, rack] : buses) ma_node_detach_output_bus(&rack->base, 0);
		for (auto& [id, rack] : replacements) buses[id] = std::move(rack);
		std::set<std::string> used;
		for (auto& group : next.at("groups"))
		{
			auto id = group.at("id").get<std::string>();
			auto parent = group.at("parent").get<std::string>();
			used.insert(id);
			auto output = parent.empty() ? ma_engine_get_endpoint(&backend.engine) : &buses.at(parent)->base;
			buses.at(id)->Connect(output);
		}
		std::erase_if(buses, [&](const auto& pair) { return !used.contains(pair.first); });
		for (auto& voice : voices)
		{
			if (!buses.contains(voice.group)) voice.group = "SFX";
			if (voice.player) voice.player->rack.Connect(&buses.at(voice.group)->base);
		}
	}
	mixer = std::move(next);
}

void Session::Snapshot(const std::string& name, float seconds, const std::string& curve)
{
	for (const auto& item : mixer.at("snapshots"))
	{
		if (item.at("name") != name) continue;
		from = mixer.at("groups");
		target = item.at("groups");
		elapsed = 0;
		transition = std::max(.0001f, seconds);
		easing = curve;
		if (seconds <= 0) Mix(transition);
		return;
	}
	throw std::runtime_error("Unknown mixer snapshot " + name);
}

void Session::Mix(float dt)
{
	if (transition > 0)
	{
		elapsed += dt;
		float t = std::min(1.f, elapsed / transition);
		if (easing == "Smooth") t = t * t * (3.f - 2.f * t);
		else if (easing == "EaseIn") t *= t;
		else if (easing == "EaseOut") t = t * (2 - t);
		auto next = mixer;
		for (auto& group : next["groups"])
		{
			auto same = [&](const Json& other) { return group.at("id") == other.at("id"); };
			auto dest = std::find_if(target.begin(), target.end(), same);
			auto start = std::find_if(from.begin(), from.end(), same);
			if (dest == target.end() || start == from.end()) continue;
			group["volume"] = std::lerp(start->value("volume", 1.f), dest->value("volume", 1.f), t);
			if (t >= 1)
			{
				for (auto key : {"effects", "mute", "solo"}) group[key] = dest->at(key);
				continue;
			}
			auto& effects = group.at("effects");
			for (size_t i = 0; i < effects.size() && i < dest->at("effects").size() && i < start->at("effects").size(); ++i)
			{
				auto& a = start->at("effects").at(i);
				auto& b = dest->at("effects").at(i);
				if (a.at("type") != b.at("type")) continue;
				for (auto& [key, value] : a.items())
					if (value.is_number() && b.contains(key)) effects[i][key] = std::lerp(value.get<float>(), b.at(key).get<float>(), t);
			}
		}
		Configure(next);
		if (elapsed >= transition) transition = 0;
	}
	std::set<std::string> audible;
	for (auto& group : mixer.at("groups"))
	{
		if (!group.value("solo", false)) continue;
		auto id = group.at("id").get<std::string>();
		while (!id.empty())
		{
			audible.insert(id);
			id = Group(id).at("parent");
		}
	}
	for (auto& group : mixer.at("groups"))
	{
		auto id = group.at("id").get<std::string>();
		bool on = audible.empty() || audible.contains(id);
		for (auto p = id; !on && !p.empty(); p = Group(p).at("parent")) on = Group(p).value("solo", false);
		float level = std::clamp(group.value("volume", 1.f), 0.f, 4.f);
		if (preferences.contains(id)) level *= preferences.at(id);
		buses.at(id)->gain.store(on && !group.value("mute", false) ? level : 0.f);
	}
}

void Session::Preference(const std::string& action)
{
	if (offline || preview) return;
	if (gameId.empty() || gameId.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos)
		throw std::runtime_error("Invalid game preference ID");
	char* folder = SDL_GetPrefPath("Lightsteam", gameId.c_str());
	if (!folder) throw std::runtime_error("Cannot open preference directory");
	auto path = std::filesystem::path(reinterpret_cast<const char8_t*>(folder)) / "Audio.json";
	SDL_free(folder);
	if (action == "save") GameFiles::Replace(path, Json(preferences).dump(2));
	else
	{
		preferences.clear();
		if (action == "reset") GameFiles::Replace(path, "{}");
		else if (std::filesystem::exists(path))
		{
			auto saved = Json::parse(GameFiles::Read(path));
			for (auto& [key, level] : saved.items())
				if (buses.contains(key) && level.is_number()) preferences[key] = std::clamp(level.get<float>(), 0.f, 1.f);
		}
	}
}
