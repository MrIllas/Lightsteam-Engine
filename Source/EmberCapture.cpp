#define NOMINMAX
#include "ModuleEditor.h"
#include "Application.h"
#include "Loggs.h"
#include "ModuleCamera3D.h"
#include "ModuleRenderer3D.h"
#include "ModuleScene.h"
#include "WindowAIChat.h"
#include "WindowConsole.h"
#include "WindowGame.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"
#include "EmberMedia.h"
#include "Renderer.h"
#include "GameTime.h"
#include "FrameBuffer.h"
#include "ComponentLight.h"
#include "ComponentMeshRenderer.h"
#include "GameObject.h"
#include <algorithm>
#include <utility>

namespace
{
	// Use the owning window's submitted draw lists. Dock hosts, neighboring panels,
	// popups, tooltips and viewport-wide foreground lists are separate owners.
	Ember::Picture CapturePanel(ImGuiWindow* root, const ImRect* region = nullptr)
	{
		auto* source = root->Viewport->DrawData;
		if (!source || !source->Valid || source->FrameCount != ImGui::GetFrameCount())
		{
			throw std::runtime_error("Window has no current drawing data.");
		}
		ImDrawData data;
		data.OwnerViewport = ImGui::GetMainViewport();
		data.DisplayPos = region ? region->Min : root->Pos;
		data.DisplaySize = region ? region->GetSize() : root->Size;
		data.FramebufferScale = source->FramebufferScale;
		data.Valid = true;
		// A docked tab's title belongs to the shared host. Rebuild only its own
		// label so even an empty panel is identifiable without copying sibling tabs.
		ImDrawList heading(ImGui::GetDrawListSharedData());
		if (!region && root->DockNode)
		{
			heading._ResetForNewFrame();
			heading.PushTexture(ImGui::GetIO().Fonts->TexRef);
			const auto pos = root->Pos;
			ImVec2 end{pos.x + root->Size.x, pos.y + ImGui::GetFrameHeight()};
			heading.PushClipRect(pos, end);
			heading.AddRectFilled(pos, end, ImGui::GetColorU32(ImGuiCol_TabSelected));
			auto padding = ImGui::GetStyle().FramePadding;
			heading.AddText({pos.x + padding.x, pos.y + padding.y}, ImGui::GetColorU32(ImGuiCol_Text), root->Name);
			heading.PopClipRect();
			heading.PopTexture();
			data.AddDrawList(&heading);
		}
		for (auto* list : source->CmdLists)
		{
			for (auto* child : ImGui::GetCurrentContext()->Windows)
			{
				if (child->DrawList != list || child->RootWindow != root || !child->Active || child->Hidden) continue;
				if (child->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_DockNodeHost)) continue;
				for (auto& command : list->CmdBuffer)
				{
					if (command.UserCallback) throw std::runtime_error("Cannot isolate a panel with custom drawing callbacks.");
				}
				data.AddDrawList(list);
				break;
			}
		}
		Ember::Picture image;
		image.width = int(data.DisplaySize.x * data.FramebufferScale.x + .5f);
		image.height = int(data.DisplaySize.y * data.FramebufferScale.y + .5f);
		image.rgba = Graphics::CapturePanel(data, image.width, image.height);
		return image;
	}
}

struct EmberCapture
{
	ModuleEditor& editor;
	int owner = 0, attempts = 0;
	Window* target = nullptr;
	bool viewport = false;
	enum class Preview
	{
		None,
		Requested,
		Camera,
		Simulation
	};
	Preview preview = Preview::None;
	std::string gameSource;
	std::shared_ptr<Camera> perspective;
	uint64_t frame = 0;
	Graphics::Handle clean = 0;
	int width = 0, height = 0;
	Ember::Permissions sources = 0;
	Ember::Picture result;
	std::string error;

	explicit EmberCapture(ModuleEditor& editor) : editor(editor) {}

	void Restore(int id)
	{
		if (!target || (id && id != owner)) return;
		if (clean)
		{
			auto* renderer = CameraProperties::Instance()->editorCamera.renderer;
			renderer->cleanTarget = 0;
			renderer->cleanCamera = nullptr;
			renderer->cleanMeshes.clear();
			perspective.reset();
			Graphics::Destroy(clean);
			clean = 0;
		}
		preview = Preview::None;
		gameSource.clear();
		target = nullptr;
		owner = 0;
		result = {};
		error.clear();
	}

	void DrawSimulation(Ember::Json& data)
	{
		if (!data.contains("camera")) throw std::runtime_error("No active camera in background Play.");
		auto& lens = data.at("camera");
		auto vector = [&](const char* key)
		{
			auto v = lens.at(key).get<std::array<float, 3>>();
			float3 result(v[0], v[1], v[2]);
			if (!result.IsFinite()) throw std::runtime_error("Invalid simulation camera.");
			return result;
		};
		Camera camera;
		camera.frustum.pos = vector("pos");
		camera.frustum.front = vector("front");
		camera.frustum.up = vector("up");
		camera.frustum.verticalFov = lens.at("fov").get<float>();
		camera.SetAspectRatio(16.f / 9);
		auto* authored = editor.app->scene->Authored();
		RenderScene scene;
		scene.ambient = authored->ambient;
		auto visit = [&](auto& self, GameObject* node) -> void
		{
			if (data["poses"].contains(node->uuid))
			{
				auto values = data["poses"].at(node->uuid).get<std::array<float, 16>>();
				float4x4 pose;
				std::ranges::copy(values, pose.ptr());
				if (!pose.IsFinite()) throw std::runtime_error("Invalid simulation transform.");
				if (auto* mesh = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)) scene.AddMesh(mesh, &pose);
				if (auto* light = node->GetComponent<ComponentLight>(LIGHT)) scene.AddLight(*light, &pose);
			}
			for (auto* child : node->children)
			{
				self(self, child);
			}
		};
		visit(visit, authored);
		std::vector<size_t> visible;
		for (size_t i = 0; i < scene.items.size(); ++i)
		{
			if (camera.ContainsBBox(scene.items[i].bounds)) visible.push_back(i);
		}
		GameTime::PreviewTime previewTime(data.at("time").get<float>());
		clean = Graphics::CreateTarget(960, 540);
		Graphics::BeginTarget(clean);
		try
		{
			Renderer::Draw(camera, {960, 540}, scene, visible, false);
		}
		catch (...)
		{
			Graphics::EndTarget();
			throw;
		}
		Graphics::EndTarget();
		preview = Preview::Simulation;
	}

	bool Poll(int id, Ember::Step& step, Ember::Permissions allowed, Ember::Picture& output)
	{
		if (target && id != owner) return false;
		if (!target)
		{
			auto title = step.args.at("window").get<std::string>();
			auto bit = Ember::WindowBit(title);
			if (!bit || !(bit & allowed)) throw std::runtime_error("Window permission is missing.");
			target = editor.PanelByTitle(title);
			if (!target) throw std::runtime_error("Window is unavailable.");
			owner = id;
			sources = bit;
			viewport = step.args.value("mode", "window") == "viewport";
			attempts = 0;
			frame = Graphics::FrameCount();
		}
		// Only prepare a hidden Game view during an active graphics frame.
		if (preview == Preview::Requested && error.empty() && Graphics::Recording())
		{
			try
			{
				auto view = editor.ember->chats.editor.simulation(id);
				if (!view.is_null())
				{
					sources |= Ember::Access::Code | Ember::Access::Hierarchy | Ember::Access::Inspector | Ember::Access::Console;
					if (sources & ~allowed) throw std::runtime_error("Background Play access was revoked.");
					DrawSimulation(view);
				}
				else preview = Preview::Camera;
			}
			catch (...)
			{
				Restore(id);
				throw;
			}
		}
		if (!error.empty())
		{
			auto message = error;
			Restore(id);
			throw std::runtime_error(message);
		}
		if (result.width)
		{
			output = std::move(result);
			step.needs |= sources;
			step.result = gameSource;
			Restore(id);
			return true;
		}
		if (Graphics::Recording() && ++attempts > 12)
		{
			Restore(id);
			throw std::runtime_error("Cannot render the requested window. Restore the editor and try again.");
		}
		return false;
	}

	void CheckContent(Ember::Conversation& chat)
	{
		using namespace Ember;
		auto inspect = [](std::string_view text)
		{
			if (SensitiveText(text)) throw std::runtime_error("Capture blocked. The panel may contain credentials.");
		};
		auto* context = ImGui::GetCurrentContext();
		if (context->ActiveIdWindow && context->ActiveIdWindow->RootWindow == ImGui::FindWindowByName(target->name.c_str()) &&
			context->InputTextState.ID == context->ActiveId && (context->InputTextState.Flags & ImGuiInputTextFlags_Password))
		{
			throw std::runtime_error("Capture blocked while editing a credential.");
		}
		if (sources == Access::Console)
		{
			auto* logs = static_cast<WindowConsole*>(target)->loggs;
			for (unsigned i = 0; i < logs->Size(); ++i)
			{
				inspect(logs->GetString(i));
			}
		}
		else if (sources == Access::Code)
		{
			auto& code = *editor.eProps->codeEditor;
			if (auto it = code.tabs.find(code.activePath); it != code.tabs.end()) inspect(it->second.editor.GetText());
		}
		else if (sources == Access::Library)
		{
			auto& vault = editor.ember->Vault();
			auto& library = *static_cast<WindowLibrary*>(target);
			for (auto& [id, file] : vault.files)
			{
				if (!file.asset.empty() && file.sourceWindows)
				{
					auto path = vault.resolve(file.asset);
					for (auto& entry : library.grid)
					{
						if (entry.Path() == path) sources |= file.sourceWindows;
					}
				}
			}
		}
		else if (sources == Access::Chat)
		{
			auto& panel = *editor.ember;
			if (&panel.chats.Current() != &chat || panel.browser.visible || !chat.draft.empty() || !chat.attached.empty())
			{
				throw std::runtime_error("Capture blocked. Close the Vault and clear unsent drafts before capturing this chat.");
			}
			for (auto& other : panel.chats.All())
			{
				inspect(other.title);
				if (other.task) inspect(other.task->title);
			}
			if (chat.task)
			{
				sources |= chat.task->required;
				inspect(SaveChecklist(*chat.task).dump());
			}
			for (auto& turn : chat.turns)
			{
				sources |= turn.plan.required;
				inspect(turn.messages.user);
				inspect(turn.messages.assistant);
				inspect(turn.progress);
				if (turn.archived) inspect(SaveChecklist(*turn.archived).dump());
				for (auto& step : turn.plan.steps)
				{
					inspect(step.result);
					if (step.action != "deliver_file") inspect(step.args.dump());
				}
				for (auto ids : {&turn.attached, &turn.generated})
				{
					for (auto& id : *ids)
					{
						if (auto it = panel.Vault().files.find(id); it != panel.Vault().files.end())
						{
							sources |= it->second.Needs();
						}
					}
				}
			}
		}
	}

	Ember::Picture Inspection(Ember::Conversation& chat, Graphics::Handle texture = 0)
	{
		using namespace Ember;
		auto& api = editor.ember->chats.editor;
		std::string body;
		auto read = [&](const char* command)
		{
			Ember::Step step{command, Json::object(), WindowBit(target->name)};
			step.actor = owner;
			return api.execute(step);
		};
		switch (WindowBit(target->name))
		{
			case Access::Game:
			case Access::Scene: break;
			case Access::Hierarchy:
				for (auto& row : read("hierarchy"))
				{
					body += row.at("name").get<std::string>() + "\n";
				}
				break;
			case Access::Inspector:
			{
				auto id = editor.perspectives[owner].selected;
				if (id.empty()) body = "No object selected by Ember";
				else body = api.execute({"inspect", {{"object", id}}, Access::Inspector}).dump(2);
				break;
			}
			case Access::Library:
				for (auto& item : static_cast<WindowLibrary*>(target)->grid)
				{
					body += item.Path() + "\n";
				}
				break;
			case Access::Code:
			{
				auto& code = *editor.eProps->codeEditor;
				if (code.tabs.contains(code.activePath)) body = code.activePath + "\n" + code.tabs.at(code.activePath).Text();
				else
				{
					for (auto& row : read("code_list"))
					{
						body += row.value("path", "") + "\n";
					}
				}
				break;
			}
			case Access::Chat:
				body = chat.Label();
				for (auto& turn : chat.turns)
				{
					body += "\n" + turn.messages.user + "\n" + turn.messages.assistant;
				}
				break;
			case Access::Console:
				for (auto& line : read("logs"))
				{
					body += line.at("text").get<std::string>() + "\n";
				}
				break;
			case Access::Configuration: body = read("configuration").dump(2); break;
			case Access::Project: body = read("project_settings").dump(2); break;
			case Access::About: body = read("about").dump(2); break;
			default: throw std::runtime_error("No offscreen view for this panel.");
		}
		if (SensitiveText(body)) throw std::runtime_error("Capture blocked. The panel may contain credentials.");
		ImDrawData data;
		data.OwnerViewport = ImGui::GetMainViewport();
		data.DisplaySize = {800, 560};
		data.FramebufferScale = {1, 1};
		data.Valid = true;
		ImDrawList list(ImGui::GetDrawListSharedData());
		list._ResetForNewFrame();
		list.PushTexture(ImGui::GetIO().Fonts->TexRef);
		list.PushClipRect({0, 0}, data.DisplaySize);
		list.AddRectFilled({0, 0}, data.DisplaySize, ImGui::GetColorU32(ImGuiCol_WindowBg));
		list.AddRectFilled({0, 0}, {800, 36}, ImGui::GetColorU32(ImGuiCol_TabSelected));
		list.AddText({14, 9}, ImGui::GetColorU32(ImGuiCol_Text), (target->name + "    |    Offscreen inspection").c_str());
		body = body.substr(0, 12000);
		if (texture) list.AddImage(Graphics::UiTexture(texture), {0, 73}, {800, 523}, {0, 1}, {1, 0});
		else list.AddText(nullptr, 0, {14, 48}, ImGui::GetColorU32(ImGuiCol_Text), body.c_str(), nullptr, 770);
		list.PopClipRect();
		list.PopTexture();
		data.AddDrawList(&list);
		Picture picture;
		picture.width = 800;
		picture.height = 560;
		picture.rgba = Graphics::CapturePanel(data, 800, 560);
		return picture;
	}

	void AfterPresent()
	{
		if (!target || result.width || !error.empty() || frame == Graphics::FrameCount()) return;
		frame = Graphics::FrameCount();
		try
		{
			auto* chat = editor.ember->chats.Find(owner);
			if (!editor.ai->IsEnabled() || !chat || !chat->Busy())
			{
				throw std::runtime_error("Capture cancelled because the active task changed.");
			}
			auto& plan = chat->turns.back().plan;
			auto allowed = editor.ai->GetPermissions() | plan.once;
			if ((plan.required | sources) & ~allowed) throw std::runtime_error("Capture permission was revoked.");
			auto* w = ImGui::FindWindowByName(target->name.c_str());
			const bool visible = target->enabled && w && w->Active && !w->Hidden && !w->Collapsed && !w->SkipItems &&
				(!w->DockIsActive || w->DockTabIsVisible) && !w->Appearing && w->Size.x >= 2 && w->Size.y >= 2;
			CheckContent(*chat);
			if (sources & ~allowed)
			{
				throw std::runtime_error("Capture blocked. The window includes content from a restricted panel.");
			}
			if (Ember::WindowBit(target->name) == Ember::Access::Game)
			{
				if (visible)
				{
					const auto area = static_cast<WindowGame*>(target)->VisibleViewport();
					if (viewport && (area.GetWidth() <= 0 || area.GetHeight() <= 0))
					{
						throw std::runtime_error("Game has no visible camera image.");
					}
					// Replay the submitted image and overlays together, without invoking scripts twice.
					result = CapturePanel(w, viewport ? &area : nullptr);
					sources = Ember::Access::Game;
					gameSource = editor.app->scene->Playing() ? "Live Game window during editor Play" : "Live Game window outside editor Play";
					return;
				}
				if (target->enabled && w && w->Appearing) return;
				if (preview == Preview::None) preview = Preview::Requested;
				if (preview == Preview::Requested) return;
				gameSource = preview == Preview::Simulation ? "Hidden Game, background Play preview" : "Hidden Game, camera preview";
				gameSource += " without runtime overlays or game gizmos. Cannot verify their visibility.";
			}
			if (preview == Preview::Simulation)
			{
				if (viewport) result.rgba = Graphics::CaptureCamera(clean, result.width, result.height);
				else result = Inspection(*chat, clean);
				return;
			}
			if (!viewport && visible && !(sources == Ember::Access::Scene && editor.perspectives[owner].camera))
			{
				result = CapturePanel(w);
				return;
			}
			if (!viewport && !(Ember::WindowBit(target->name) & (Ember::Access::Game | Ember::Access::Scene)))
			{
				result = Inspection(*chat);
				return;
			}
			auto* cameras = CameraProperties::Instance();
			Graphics::Handle texture = 0;
			if (sources == Ember::Access::Game)
			{
				if (!cameras->gameView.renderer && cameras->Main())
				{
					cameras->gameView.ResizeTarget({960, 540});
					return;
				}
				if (cameras->Bound(editor.app->scene->generation))
				{
					auto& camera = cameras->gameView;
					auto* renderer = camera.renderer;
					if (renderer) texture = renderer->GetFrameBufffer()->GetTexture();
				}
				if (!texture) throw std::runtime_error("Game has no active camera.");
			}
			else if (sources == Ember::Access::Scene)
			{
				auto* renderer = cameras->editorCamera.renderer;
				if (!renderer) throw std::runtime_error("Scene camera is unavailable.");
				if (!clean || width != int(renderer->size.x) || height != int(renderer->size.y))
				{
					width = int(renderer->size.x);
					height = int(renderer->size.y);
					Graphics::Destroy(clean);
					perspective = editor.perspectives[owner].camera;
					renderer->cleanCamera = perspective.get();
					renderer->cleanSize = renderer->size;
					clean = renderer->cleanTarget = Graphics::CreateTarget(width, height);
					return;
				}
				texture = clean;
			}
			else throw std::runtime_error("Only Scene and Game support viewport capture.");
			if (viewport) result.rgba = Graphics::CaptureCamera(texture, result.width, result.height);
			else result = Inspection(*chat, texture);
		}
		catch (const std::exception& e)
		{
			error = target->name + " capture failed. " + e.what();
		}
	}
};

void ModuleEditor::ConnectCapture(Ember::Executor& executor)
{
	auto state = std::make_shared<EmberCapture>(*this);
	executor.capture = [state](int id, Ember::Step& step, Ember::Permissions allowed, Ember::Picture& out)
	{
		return state->Poll(id, step, allowed, out);
	};
	executor.cancelCapture = [state](int id) { state->Restore(id); };
	executor.playing = [this] { return app->scene->Playing(); };
	app->renderer3D->afterPresent = [state] { state->AfterPresent(); };
}
