#include "AudioEditor.h"
#include "InspectorReference.h"
#include "BackgroundJobManager.h"
#include "Tools/MiniaudioUtilities.h"
#include "ModuleAudio.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ProjectHistory.h"
#include "ProjectCatalog.h"
#include "PlayerAPI.h"
#include "GameTime.h"
#include "NumberField.h"
#include <algorithm>
#include <filesystem>

using namespace AudioEditor;

namespace
{
	int previewFrame = -1;
	std::string previewAsset;

	struct Waveform
	{
		std::string id;
		std::filesystem::file_time_type stamp;
		BackgroundJob<Audio::ClipInfo> job;
		Audio::ClipInfo info;
		bool loop = false;
		float volume = .7f, time = 0;
	};

	// Dragging changes a value every frame. Write the file once the edit finishes.
	std::string editedAsset;
	Json editedTracks;

	void StoreEdit()
	{
		const std::string id = std::exchange(editedAsset, {});
		Resource* asset = ResourceProperties::Instance()->Find<Resource>(id.c_str());
		if (!asset)
			return;
		try
		{
			if (asset->GetType() == RESOURCE_TYPE::AUDIO_CLIP)
				asset->Save();
			else
			{
				const std::filesystem::path path = Projects::FromUtf8(asset->GetAssetsFile());
				// A cancelled choice leaves the file as it was.
				if (Json::parse(GameFiles::Read(path)) == editedTracks)
					return;
				GameFiles::Replace(path, editedTracks.dump(2));
			}
			Resource::NotifyChanged();
			if (ProjectHistory::current)
				ProjectHistory::current->Imported();
		}
		catch (const std::exception& e)
		{
			LOG(LOG_TYPE::ERRO, "Could not save audio asset: %s", e.what());
		}
	}

	void MarkEdited(const Resource& asset)
	{
		if (!editedAsset.empty() && editedAsset != asset.GetUUID())
			StoreEdit();
		editedAsset = asset.GetUUID();
	}

	void Tracks(ModuleAudio& audio, Resource& asset, bool writable)
	{
		std::filesystem::path path = Projects::FromUtf8(asset.GetAssetsFile());
		nlohmann::ordered_json data = editedAsset == asset.GetUUID() ? editedTracks : Json::parse(GameFiles::Read(path));
		nlohmann::ordered_json old = data;
		nlohmann::ordered_json& tracks = data.at("tracks");
		if (!tracks.is_array())
			throw std::runtime_error("Expected a playlist tracks array");
		if (GameTime::IsStopped())
		{
			if (ImGui::Button("Play playlist"))
			{
				previewAsset = asset.GetUUID();
				previewFrame = ImGui::GetFrameCount();
				audio.Preview(PlayerAPI::GetSettings(), false);
				audio.Command(nullptr, "playMusic", {{"playlist", asset.GetUUID()}});
			}
			ImGui::SameLine();
			if (ImGui::Button("Stop") && previewAsset == asset.GetUUID() && audio.preview)
				audio.Stop();
		}
		ImGui::BeginDisabled(!writable);
		Choice(data, "repeat", "Repeat", {"None", "Track", "Playlist"});
		Toggle(data, "shuffle", "Shuffle");
		const std::string clip = PickNew("Add track");
		if (!clip.empty())
			tracks.push_back({{"clip", clip}, {"volume", 1.f}, {"fade", -1.f}});
		for (size_t i = 0; i < tracks.size(); ++i)
		{
			nlohmann::ordered_json& track = tracks[i];
			ImGui::PushID(int(i));
			ImGui::SeparatorText(("Track " + std::to_string(i + 1)).c_str());
			Pick("Clip", track.at("clip"));
			Number(track, "volume", "Volume", 0, 1);
			Number(track, "fade", "Transition (s)", -1, 60);
			if (ImGui::SmallButton("Up") && i > 0)
				std::swap(tracks[i - 1], tracks[i]);
			ImGui::SameLine();
			if (ImGui::SmallButton("Down") && i + 1 < tracks.size())
				std::swap(tracks[i], tracks[i + 1]);
			ImGui::SameLine();
			if (ImGui::SmallButton("Remove") || track.value("clip", "").empty())
				tracks.erase(i);
			ImGui::PopID();
		}
		ImGui::EndDisabled();
		if (writable && data != old)
		{
			MarkEdited(asset);
			editedTracks = std::move(data);
		}
	}

	void Transport(ModuleAudio& audio, ResourceAudioClip& clip, Waveform& wave)
	{
		nlohmann::ordered_json state = Json::object();
		if (audio.preview && !audio.scenePreview)
			state = audio.Command(nullptr, "state", Json::object());
		bool current = state.value("clip", "") == clip.GetUUID();
		bool playing = current && state.value("playing", false);
		if (playing)
			wave.time = state.value("time", 0.f);
		float length = float(wave.info.seconds);
		ImVec2 canvas = ImGui::GetCursorScreenPos();
		ImVec2 size{std::max(40.f, ImGui::GetContentRegionAvail().x), 105.f};
		ImGui::InvisibleButton("Waveform", size);
		ImDrawList* list = ImGui::GetWindowDrawList();
		list->AddRectFilled(canvas, {canvas.x + size.x, canvas.y + size.y}, ImGui::GetColorU32(ImGuiCol_FrameBg), 4);
		auto line = [&](float t, ImU32 color)
		{
			float x = canvas.x + size.x * std::clamp(t / length, 0.f, 1.f);
			list->AddLine({x, canvas.y}, {x, canvas.y + size.y}, color, 2);
		};
		std::vector<float>& peaks = wave.info.peaks;
		for (int x = 0; x < int(size.x) && !peaks.empty(); ++x)
		{
			float v = std::clamp(peaks[size_t(x * peaks.size() / size.x)], .005f, 1.f);
			float center = canvas.y + size.y / 2;
			list->AddLine({canvas.x + x, center - 48 * v}, {canvas.x + x, center + 48 * v}, IM_COL32(105, 190, 213, 230));
		}
		line(clip.settings.value("loopStart", 0.f), IM_COL32(108, 225, 159, 255));
		if (clip.settings.value("loopEnd", 0.f) > 0)
			line(clip.settings.value("loopEnd", 0.f), IM_COL32(240, 178, 98, 255));
		line(wave.time, IM_COL32_WHITE);
		if (ImGui::IsItemActive())
		{
			wave.time = length * std::clamp((ImGui::GetMousePos().x - canvas.x) / size.x, 0.f, 1.f);
			if (current)
				audio.Command(nullptr, "seek", {{"seconds", wave.time}});
		}
		ImGui::Text("%.2f / %.2f s", wave.time, length);
		ImGui::BeginDisabled(!GameTime::IsStopped());
		if (ImGui::Button(playing ? "Pause" : "Play"))
		{
			if (current)
				audio.Command(nullptr, playing ? "pause" : "resume", Json::object());
			else
			{
				previewAsset = clip.GetUUID();
				previewFrame = ImGui::GetFrameCount();
				audio.Audition(clip, wave.volume, wave.loop, wave.time);
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Stop"))
		{
			if (current)
				audio.Stop();
			wave.time = 0;
		}
		ImGui::SameLine();
		bool changed = ImGui::Checkbox("Loop", &wave.loop);
		const float volumeLabel = ImGui::CalcTextSize("Preview volume").x + ImGui::GetStyle().ItemInnerSpacing.x;
		const float available = ImGui::GetContentRegionAvail().x;
		if (ImGui::CalcItemWidth() + volumeLabel > available)
			ImGui::SetNextItemWidth(std::max(ImGui::GetFrameHeight(), available - volumeLabel));
		changed |= ImGui::SliderNumber("Preview volume", &wave.volume, 0, 1);
		if (current && changed && audio.preview)
			audio.Command(nullptr, "preview", {{"volume", wave.volume}, {"loop", wave.loop}});
		ImGui::EndDisabled();
	}
}

void AudioEditor::FinishPreview(ModuleAudio& audio)
{
	if (audio.preview && !audio.scenePreview && previewFrame != ImGui::GetFrameCount())
		audio.Stop();
}

void AudioEditor::StoreFinishedEdit()
{
	if (editedAsset.empty())
		return;
	Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
	if (picker.Trying())
		picker.WhenDone("Audio", StoreEdit);
	else if (!ImGui::IsAnyItemActive())
		StoreEdit();
}

void AudioEditor::Asset(ModuleAudio& audio, Resource& asset, bool writable, bool vault)
{
	if (previewAsset == asset.GetUUID())
		previewFrame = ImGui::GetFrameCount();
	if (asset.GetType() == RESOURCE_TYPE::AUDIO_PLAYLIST)
	{
		Tracks(audio, asset, writable);
		return;
	}
	ResourceAudioClip& clip = static_cast<ResourceAudioClip&>(asset);
	std::filesystem::path path = Projects::FromUtf8(asset.GetAssetsFile());
	static Waveform inspectorWave, vaultWave;
	Waveform& wave = vault ? vaultWave : inspectorWave;
	std::filesystem::file_time_type stamp = std::filesystem::last_write_time(path);
	if (wave.job.Valid())
	{
		if (!wave.job.Ready())
		{
			if (wave.id != asset.GetUUID() || wave.stamp != stamp)
				wave.job.Cancel();
			ImGui::TextDisabled("Reading waveform...");
			return;
		}
		try
		{
			wave.info = wave.job.Get();
		}
		catch (const BackgroundJobCancelled&)
		{
			wave.id.clear();
		}
	}
	if (wave.id != asset.GetUUID() || wave.stamp != stamp)
	{
		if (previewAsset == asset.GetUUID() && audio.preview && !audio.scenePreview)
			audio.Stop();
		wave.id = asset.GetUUID();
		wave.stamp = stamp;
		wave.time = 0;
		const char* const label = vault ? "Reading Vault waveform" : "Reading Inspector waveform";
		wave.job = BackgroundJobManager::Instance().Start(label, [file = asset.GetAssetsFile()](std::stop_token)
		{
			Audio::ClipInfo info = Audio::Inspect(file, 2048);
			if (info.seconds <= 0)
				BackgroundJobManager::ReportFailure();
			return info;
		});
		return;
	}
	const Audio::ClipInfo& info = wave.info;
	if (info.seconds <= 0)
	{
		ImGui::TextDisabled("Invalid or empty audio file");
		return;
	}
	if (vault)
	{
		clip.settings["seconds"] = info.seconds;
		clip.settings["rate"] = info.rate;
		clip.settings["channels"] = info.channels;
	}
	Transport(audio, clip, wave);
	if (vault)
		return;
	uint64_t bytes = std::filesystem::file_size(path);
	ImGui::Text("%s   %d Hz   %d channels", path.extension().string().c_str(), info.rate, info.channels);
	ImGui::Text("File %.2f MB   Decoded %.2f MB", bytes / 1048576., info.seconds * info.channels * info.rate * 4 / 1048576.);
	nlohmann::ordered_json& data = clip.settings;
	nlohmann::ordered_json original = data;
	ImGui::BeginDisabled(!writable);
	Choice(data, "load", "Loading", {"Automatic", "Decompress on Load", "Compressed in Memory", "Streaming"});
	Toggle(data, "mono", "Force mono");
	Number(data, "loopStart", "Loop start (s)", 0, float(info.seconds), .001f);
	Number(data, "loopEnd", "Loop end (s)", 0, float(info.seconds), .001f);
	if (ImGui::Button("Start at cursor"))
		data["loopStart"] = wave.time;
	ImGui::SameLine();
	if (ImGui::Button("End at cursor"))
		data["loopEnd"] = wave.time;
	if (data.value("loopEnd", 0.) > 0 && data.value("loopEnd", 0.) <= data.value("loopStart", 0.))
		ImGui::TextWrapped("Place the loop end after the start. Playback uses the full clip until then.");
	if (ImGui::SmallButton("Clear loop region"))
	{
		data["loopStart"] = 0;
		data["loopEnd"] = 0;
	}
	ImGui::EndDisabled();
	if (data != original && writable)
		MarkEdited(asset);
}
