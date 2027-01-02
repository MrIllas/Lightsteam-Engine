#define NOMINMAX
#include "ModuleEditor.h"
#include "AnimationEditor.h"
#include "Application.h"
#include "Loggs.h"
#include "ModuleCamera3D.h"
#include "ModuleRenderer3D.h"
#include "ModuleScene.h"
#include "ModuleUI.h"
#include "CameraAsset.h"
#include "WindowAIChat.h"
#include "WindowConsole.h"
#include "WindowGame.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"
#include "WindowHierarchy.h"
#include "WindowConfiguration.h"
#include "WindowAbout.h"
#include "WindowProjectSettings.h"
#include "WindowInspector.h"
#include "ScriptRuntime.h"
#include "ProjectHistory.h"
#include "ComponentCamera.h"
#include "EmberPreview.h"
#include "EmberMedia.h"
#include "EmberVault.h"
#include "Renderer.h"
#include "GameTime.h"
#include "GameObject.h"
#include <algorithm>
#include <utility>

namespace
{
	// Use the owning window's submitted draw lists. Dock hosts, neighboring panels,
	// popups, tooltips and viewport-wide foreground lists are separate owners.
	Ember::Picture CapturePanel(ImGuiWindow* root, const ImRect* region = nullptr)
	{
		ImDrawData* source = root->Viewport->DrawData;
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
			const ImVec2 pos = root->Pos;
			ImVec2 end{pos.x + root->Size.x, pos.y + ImGui::GetFrameHeight()};
			heading.PushClipRect(pos, end);
			heading.AddRectFilled(pos, end, ImGui::GetColorU32(ImGuiCol_TabSelected));
			ImVec2 padding = ImGui::GetStyle().FramePadding;
			heading.AddText({pos.x + padding.x, pos.y + padding.y}, ImGui::GetColorU32(ImGuiCol_Text), root->Name);
			heading.PopClipRect();
			heading.PopTexture();
			data.AddDrawList(&heading);
		}
		for (ImDrawList* list : source->CmdLists)
		{
			for (ImGuiWindow* child : ImGui::GetCurrentContext()->Windows)
			{
				if (child->DrawList != list || child->RootWindow != root || !child->Active || child->Hidden)
					continue;
				if (child->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_DockNodeHost))
					continue;
				const ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
				for (ImDrawCmd& command : list->CmdBuffer)
				{
					ImDrawCallback callback = command.UserCallback;
					if (callback && callback != platform.DrawCallback_SetSamplerNearest && callback != platform.DrawCallback_SetSamplerLinear)
						throw std::runtime_error("Cannot isolate a panel with custom drawing callbacks.");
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

namespace
{
	class InspectionFrame
	{
	public:
		InspectionFrame()
		{
			original = ImGui::GetCurrentContext();
			frame = ImGui::CreateContext(original->IO.Fonts);
			ImGui::SetCurrentContext(frame);
			ImGuiIO& io = ImGui::GetIO();
			io.DisplaySize = {960, 680};
			io.ConfigFlags = ImGuiConfigFlags_DockingEnable;
			io.BackendRendererUserData = original->IO.BackendRendererUserData;
			io.IniFilename = nullptr;
			io.LogFilename = nullptr;
			io.BackendFlags = original->IO.BackendFlags & (ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset);
			ImGui::GetStyle() = original->Style;
			ImGui::SetLabelIconProvider(original->LabelIconData, original->LabelIcon);
		}

		~InspectionFrame()
		{
			ImGui::SetCurrentContext(original);
			frame->IO.BackendRendererUserData = nullptr;
			ImGui::DestroyContext(frame);
		}

		Ember::Picture Draw(const std::function<void()>& paint)
		{
			for (int pass = 0; pass < 2; ++pass)
			{
				ImGui::NewFrame();
				ImGui::SetNextWindowPos({0, 0});
				ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
				paint();
				ImGui::Render();
			}
			ImDrawData& data = *ImGui::GetDrawData();
			ImGui::SetCurrentContext(original);
			data.OwnerViewport = ImGui::GetMainViewport();
			Ember::Picture picture;
			picture.width = int(data.DisplaySize.x);
			picture.height = int(data.DisplaySize.y);
			picture.rgba = Graphics::CapturePanel(data, picture.width, picture.height);
			return picture;
		}

	private:
		ImGuiContext* original = nullptr;
		ImGuiContext* frame = nullptr;
	};
}

Ember::Picture Ember::InspectPanel(int width, int height, const std::function<void()>& paint)
{
	InspectionFrame frame;
	ImGui::GetIO().DisplaySize = {float(width), float(height)};
	return frame.Draw(paint);
}

struct EmberCapture
{
	ModuleEditor& editor;
	int owner = 0, attempts = 0;
	Window* target = nullptr;
	bool viewport = false, userView = false, detached = false, liveOnly = false;
	enum class Preview
	{
		None,
		Requested,
		Camera,
		Simulation
	};
	Preview preview = Preview::None;
	std::string gameSource, cameraId;
	std::shared_ptr<Camera> perspective;
	uint64_t frame = 0;
	Graphics::Handle clean = 0;
	int width = 0, height = 0;
	Ember::Permissions sources = 0;
	Ember::Picture result, workerImage;
	std::string error;

	explicit EmberCapture(ModuleEditor& editor) : editor(editor)
	{
	}

	void Restore(int id)
	{
		if (!target || (id && id != owner))
			return;
		if (clean)
		{
			Renderer* renderer = CameraProperties::Instance()->editorCamera.renderer;
			if (renderer && renderer->cleanTarget == clean)
			{
				renderer->cleanTarget = 0;
				renderer->cleanCamera = nullptr;
				renderer->cleanMeshes.clear();
			}
			perspective.reset();
			Graphics::Destroy(clean);
			clean = 0;
		}
		preview = Preview::None;
		workerImage = {};
		gameSource.clear();
		cameraId.clear();
		target = nullptr;
		owner = 0;
		result = {};
		error.clear();
	}

	void DrawPreview()
	{
		GameObject* authored = editor.app->scene->Authored();
		const bool game = sources == Ember::Access::Game;
		RenderScene scene;
		Camera camera;
		Camera* primary = &camera;
		std::vector<std::unique_ptr<Camera>> copies;
		std::vector<Camera*> stack;
		if (game)
		{
			Renderer::Collect(authored, scene);
			GameCameras cameras;
			if (cameraId.empty())
				cameras.Collect(authored);
			else
			{
				GameObject* node = Scripts::Find(authored, cameraId);
				ComponentCamera* component = node ? node->GetComponent<ComponentCamera>(CAMERA) : nullptr;
				if (!component)
					throw std::runtime_error("No matching Game camera.");
				component->SyncTransform();
				cameras.primary = &component->camera;
				cameras.screen.push_back(cameras.primary);
			}
			for (Camera* source : cameras.screen)
			{
				Camera& view = *copies.emplace_back(std::make_unique<Camera>());
				view.CopyView(*source);
				if (source == cameras.primary)
					primary = &view;
				stack.push_back(&view);
			}
		}
		else
		{
			Renderer::Collect(authored, scene, SceneProperties::Instance()->hidden);
			const std::shared_ptr<Camera>& own = editor.perspectives[owner].camera;
			camera.CopyView(own ? *own : CameraProperties::Instance()->editorCamera);
			stack.push_back(&camera);
		}

		ModuleUI* ui = editor.app->ui;
		if (stack.empty() && (!cameraId.empty() || !ui->HasOverlay(authored)))
			throw std::runtime_error("No matching Game camera.");
		const ImVec2 resolution = editor.gameView->Resolution();
		width = game ? int(resolution.x) : 960;
		height = game ? int(resolution.y) : 540;
		if (width < 1 || height < 1)
		{
			width = editor.projectSettings->settings.game.width;
			height = editor.projectSettings->settings.game.height;
		}
		if (!cameraId.empty() && primary->options.mode == CameraOptions::Mode::Texture)
		{
			CameraAsset* asset = CameraAsset::Find(primary->options.target, RESOURCE_TYPE::RENDER_TEXTURE);
			if (asset && !asset->GetProjectFile().empty())
			{
				const nlohmann::ordered_json& dimensions = asset->Settings();
				width = dimensions.at("width");
				height = dimensions.at("height");
			}
		}
		primary->Fit(width, height);
		GameTime::PreviewTime previewTime{float(WorldTime::Get().elapsed)};
		clean = Graphics::CreateTarget(width, height);
		Graphics::BeginTarget(clean);
		try
		{
			Renderer::DrawStack(stack, width, height, scene);
			if (cameraId.empty())
				ui->DrawPreview(authored, width, height, *primary, !game);
		}
		catch (...)
		{
			Graphics::EndTarget();
			throw;
		}
		Graphics::EndTarget();
		preview = Preview::Camera;
	}

	bool Poll(int id, Ember::Step& step, Ember::Permissions allowed, Ember::Picture& output)
	{
		if (target && id != owner)
			return false;
		if (!target)
		{
			std::string title = step.args.at("window").get<std::string>();
			const bool animation = title == "Animation";
			const unsigned int bit = animation ? Ember::Access::Library | Ember::Access::Inspector : Ember::WindowBit(title);
			if (!bit || (bit & ~allowed))
				throw std::runtime_error("Window permission is missing.");
			target = animation ? editor.animation : editor.PanelByTitle(title);
			if (!target)
				throw std::runtime_error("Window is unavailable.");
			owner = id;
			sources = bit;
			viewport = step.args.value("mode", "window") == "viewport";
			cameraId = step.args.value("camera", "");
			if (!cameraId.empty() && (bit != Ember::Access::Game || step.args.value("view", "private") != "private"))
				throw std::runtime_error("Select a private Game screenshot to capture an individual camera.");
			detached = editor.history->Detached();
			liveOnly = step.args.value("view", "") == "user";
			userView = cameraId.empty() && (liveOnly || (!detached && !step.args.contains("view") && step.args.value("save", false)));
			if (!userView && (bit == Ember::Access::Game || bit == Ember::Access::Scene))
				preview = Preview::Requested;
			attempts = 0;
			frame = Graphics::FrameCount();
		}
		if ((preview == Preview::Requested || preview == Preview::Simulation) && error.empty())
		{
			try
			{
				Ember::SimulationPreview* view = nullptr;
				if ((sources & Ember::Access::Game) && !liveOnly)
					view = editor.ember->chatSession.editor.simulation(id);
				if (view)
				{
					sources |= Ember::Access::Code | Ember::Access::Hierarchy | Ember::Access::Inspector | Ember::Access::Console;
					if (sources & ~allowed)
						throw std::runtime_error("Background Play access was revoked.");
					preview = Preview::Simulation;
					if (!result.width && !workerImage.width)
					{
						Ember::Picture image;
						if (!view->capture(cameraId, image))
							return false;
						workerImage = std::move(image);
					}
				}
				else if (preview == Preview::Simulation)
					throw std::runtime_error("Isolated Play stopped during capture.");
				else if (liveOnly)
					preview = Preview::Camera;
				else if (Graphics::Recording())
					DrawPreview();
			}
			catch (...)
			{
				Restore(id);
				throw;
			}
		}
		if (!error.empty())
		{
			std::string message = error;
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
			if (SensitiveText(text))
				throw std::runtime_error("Capture blocked. The panel may contain credentials.");
		};
		ImGuiContext* context = ImGui::GetCurrentContext();
		if (context->ActiveIdWindow && context->ActiveIdWindow->RootWindow == ImGui::FindWindowByName(target->name.c_str()) &&
			context->InputTextState.ID == context->ActiveId && (context->InputTextState.Flags & ImGuiInputTextFlags_Password))
		{
			throw std::runtime_error("Capture blocked while editing a credential.");
		}
		if (sources == Access::Console)
		{
			Loggs* logs = static_cast<WindowConsole*>(target)->loggs;
			for (size_t i = 0; i < logs->Size(); ++i)
			{
				inspect(logs->Get(i).text);
			}
		}
		else if (sources == Access::Code)
		{
			WindowCodeEditor& code = *editor.eProps->codeEditor;
			if (code.tabs.contains(code.activePath))
				inspect(code.tabs.at(code.activePath).editor.GetText());
			for (const WindowCodeEditor::DocumentPane& pane : code.panes)
			{
				if (pane.path != code.activePath && code.tabs.contains(pane.path))
					inspect(code.tabs.at(pane.path).editor.GetText());
			}
		}
		else if (sources == Access::Inspector && userView)
		{
			WindowInspector& inspector = *static_cast<WindowInspector*>(target);
			if (inspector.showingAssets)
			{
				if (!inspector.CanCapture())
					throw std::runtime_error("The inspected asset is in a folder unavailable to Ember.");
				sources |= Access::Library;
				for (const std::string& path : inspector.assets)
				{
					if (SourceCode(path) || DocumentFile(path))
						sources |= Access::Code;
				}
			}
		}
		else if (sources == Access::Library)
		{
			Ember::Vault& vault = editor.ember->Vault();
			WindowLibrary& library = *static_cast<WindowLibrary*>(target);
			for (std::pair<const std::string, Ember::File>& idEntry : vault.files)
			{
				Ember::File& file = idEntry.second;
				if (!file.asset.empty() && file.sourceWindows)
				{
					std::string path = vault.resolve(file.asset);
					for (WindowLibrary::Entry& entry : library.VisibleEntries())
					{
						if (entry.Path() == path)
							sources |= file.sourceWindows;
					}
				}
			}
		}
		else if (sources == Access::Chat)
		{
			WindowAIChat& panel = *editor.ember;
			if (&panel.chatSession.Current() != &chat || panel.browser.visible || !chat.draft.empty() || !chat.attached.empty())
			{
				throw std::runtime_error("Capture blocked. Close the Vault and clear unsent drafts before capturing this chat.");
			}
			inspect(chat.title);
			if (chat.task)
			{
				sources |= chat.task->required;
				inspect(SaveChecklist(*chat.task).dump());
			}
			for (Ember::Turn& turn : chat.turns)
			{
				sources |= turn.plan.required;
				inspect(turn.messages.user);
				inspect(turn.messages.assistant);
				inspect(turn.progress);
				if (turn.archived)
					inspect(SaveChecklist(*turn.archived).dump());
				for (Ember::Step& step : turn.plan.steps)
				{
					inspect(step.result);
					if (step.action != "deliver_file")
						inspect(step.args.dump());
				}
				for (std::vector<std::string>* ids : {&turn.attached, &turn.generated})
				{
					for (std::string& id : *ids)
					{
						if (std::map<std::string, Ember::File>::iterator it = panel.Vault().files.find(id); it != panel.Vault().files.end())
						{
							sources |= it->second.Needs();
						}
					}
				}
			}
		}
	}

	Ember::Picture RenderPanel(Ember::Conversation& chat)
	{
		using namespace Ember;
		const Permissions panel = WindowBit(target->name);
		ModuleEditor::Perspective& view = editor.perspectives[owner];
		InspectionFrame frame;
		std::unique_ptr<Window> copy;
		EditorHierarchy hierarchy;
		switch (panel)
		{
			case Access::Hierarchy:
			{
				std::unique_ptr<WindowHierarchy> tree = std::make_unique<WindowHierarchy>();
				tree->Start();
				hierarchy = *tree->tree;
				tree->tree = &hierarchy;
				GameObject* selected = SceneProperties::Instance()->GetSelectedGO();
				if (selected)
					tree->previous = selected->uuid;
				copy = std::move(tree);
				break;
			}
			case Access::Inspector:
			{
				std::unique_ptr<WindowInspector> inspector = std::make_unique<WindowInspector>(editor.projectSettings->settings.game);
				inspector->Start();
				if (!userView && !view.selected.empty())
				{
					inspector->previewObject = Scripts::Find(editor.app->scene->Authored(), view.selected);
					if (!inspector->previewObject)
						throw std::runtime_error("The inspected node no longer exists.");
				}
				copy = std::move(inspector);
				break;
			}
			case Access::Code:
			{
				std::unique_ptr<WindowCodeEditor> code = std::make_unique<WindowCodeEditor>(*editor.app);
				WindowCodeEditor& source = *editor.eProps->codeEditor;
				code->status = source.status;
				const std::string& path = source.activePath;
				if (std::map<std::string, WindowCodeEditor::Tab>::iterator it = source.tabs.find(path); it != source.tabs.end())
				{
					WindowCodeEditor::Tab& tab = code->tabs.try_emplace(path, it->second.kind).first->second;
					tab.editor.SetText(it->second.Text());
					tab.savedText = it->second.savedText;
					tab.shaderId = it->second.shaderId;
					tab.view = it->second.view;
					code->activePath = path;
				}
				return frame.Draw([&]
				{
					if (ImGui::Begin("Code Editor"))
						code->DrawDocuments();
					ImGui::End();
				});
			}
			case Access::Library:
			{
				WindowLibrary& source = *static_cast<WindowLibrary*>(target);
				std::unique_ptr<WindowLibrary> library = std::make_unique<WindowLibrary>(editor.thumbnails);
				library->inspection = true;
				library->fsInstance = source.fsInstance;
				library->resInstance = source.resInstance;
				library->currentFolder = source.currentFolder;
				library->search = source.search;
				library->view.SetZoom(source.view.zoom);
				copy = std::move(library);
				break;
			}
			case Access::Console:
			{
				std::unique_ptr<WindowConsole> console = std::make_unique<WindowConsole>();
				console->ownsLogs = false;
				console->logError = view.errors;
				console->logAttention = view.warnings;
				console->logSuccess = view.successes;
				console->logEngine = view.engine;
				copy = std::move(console);
				break;
			}
			case Access::Project:
			{
				std::unique_ptr<WindowProjectSettings> project = std::make_unique<WindowProjectSettings>(*editor.app->scene);
				project->settings = editor.projectSettings->settings;
				project->loaded = true;
				copy = std::move(project);
				break;
			}
			case Access::Configuration:
				copy = std::make_unique<WindowConfiguration>(*editor.ai);
				break;
			case Access::About:
				copy = std::make_unique<WindowAbout>();
				break;
			case Access::Chat:
			{
				EmberTranscript transcript;
				transcript.copyOnHover = true;
				return frame.Draw([&]
				{
					ImGui::Begin(WindowAIChat::Title);
					ImGui::TextUnformatted(chat.Label());
					ImGui::Separator();
					transcript.Begin();
					int index = 0;
					for (const Ember::Turn& turn : chat.turns)
					{
						transcript.Message(index++, true, turn.messages.user);
						transcript.Message(index++, false, turn.messages.assistant);
					}
					transcript.End(false);
					ImGui::End();
				});
			}
			default:
				throw std::runtime_error("Unknown private panel.");
		}
		copy->enabled = true;
		return frame.Draw([&]
		{
			copy->Update();
		});
	}

	Ember::Picture Inspection(Graphics::Handle texture)
	{
		using namespace Ember;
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
		list.AddImage(Graphics::UiTexture(texture), {0, 73}, {800, 523}, {0, 1}, {1, 0});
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
		if (!target || result.width || !error.empty() || frame == Graphics::FrameCount())
			return;
		frame = Graphics::FrameCount();
		try
		{
			Ember::Conversation* chat = &editor.ember->chatSession.Current();
			if (target == editor.animation && chat->id != owner)
			{
				if (const Ember::Team* team = editor.ember->chatSession.ActiveTeam())
				{
					for (const std::unique_ptr<Ember::Worker>& worker : team->workers)
					{
						if (worker->chat.id == owner)
							chat = &worker->chat;
					}
				}
			}
			if (!editor.ai->IsEnabled() || chat->id != owner || !chat->Busy())
			{
				throw std::runtime_error("Capture cancelled because the active task changed.");
			}
			Ember::Plan& plan = chat->turns.back().plan;
			Ember::Permissions allowed = editor.ai->GetPermissions() | plan.once;
			if ((plan.required | sources) & ~allowed)
				throw std::runtime_error("Capture permission was revoked.");
			if (target == editor.animation)
			{
				const Graphics::Handle texture = editor.animation->CaptureTexture();
				if (texture)
					result.rgba = Graphics::CaptureCamera(texture, result.width, result.height);
				return;
			}
			ImGuiWindow* w = ImGui::FindWindowByName(target == editor.eProps->codeEditor ? "Documents##Code Editor" : target->name.c_str());
			const bool visible = target->enabled && w && w->Active && !w->Hidden && !w->Collapsed && !w->SkipItems &&
				(!w->DockIsActive || w->DockTabIsVisible) && !w->Appearing && w->Size.x >= 2 && w->Size.y >= 2;
			CheckContent(*chat);
			if (sources & ~allowed)
			{
				throw std::runtime_error("Capture blocked. The window includes content from a restricted panel.");
			}
			if (Ember::WindowBit(target->name) == Ember::Access::Game)
			{
				if (preview == Preview::Simulation)
				{
					// Only release worker pixels after the usual task and permission checks.
					if (workerImage.width)
					{
						gameSource = visible ? "Private Game, isolated Play." : "Hidden Game, isolated Play.";
						result = std::move(workerImage);
					}
					return;
				}
				if (visible && userView && !clean)
				{
					const ImRect area = static_cast<WindowGame*>(target)->VisibleViewport();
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
				if (userView && target->enabled && w && w->Appearing)
					return;
				if (preview == Preview::None)
					preview = Preview::Requested;
				if (preview == Preview::Requested)
					return;
				gameSource = visible ? "Private Game" : "Hidden Game";
				gameSource += ", camera preview without runtime overlays.";
			}
			if (clean && preview == Preview::Camera)
			{
				if (viewport)
					result.rgba = Graphics::CaptureCamera(clean, result.width, result.height);
				else
					result = Inspection(clean);
				return;
			}
			if (!viewport && visible && userView)
			{
				result = CapturePanel(w);
				return;
			}
			if (!viewport && !(Ember::WindowBit(target->name) & (Ember::Access::Game | Ember::Access::Scene)))
			{
				result = RenderPanel(*chat);
				return;
			}
			CameraProperties* cameras = CameraProperties::Instance();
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
					Camera& camera = cameras->gameView;
					Renderer* renderer = camera.renderer;
					if (renderer)
						texture = renderer->GetTexture();
				}
				if (!texture)
					throw std::runtime_error("Game has no active camera.");
			}
			else if (sources == Ember::Access::Scene)
			{
				Renderer* renderer = cameras->editorCamera.renderer;
				if (!renderer)
					throw std::runtime_error("Scene camera is unavailable.");
				if (!clean || width != int(renderer->size.x) || height != int(renderer->size.y))
				{
					width = int(renderer->size.x);
					height = int(renderer->size.y);
					Graphics::Destroy(clean);
					perspective = userView ? nullptr : editor.perspectives[owner].camera;
					renderer->cleanCamera = perspective.get();
					renderer->cleanSize = renderer->size;
					clean = renderer->cleanTarget = Graphics::CreateTarget(width, height);
					return;
				}
				texture = clean;
			}
			else
				throw std::runtime_error("Only Scene Editor and Game support viewport capture.");
			if (viewport)
				result.rgba = Graphics::CaptureCamera(texture, result.width, result.height);
			else
				result = Inspection(texture);
		}
		catch (const std::exception& e)
		{
			error = target->name + " capture failed. " + e.what();
		}
	}
};

void ModuleEditor::ConnectCapture(Ember::Executor& executor)
{
	std::shared_ptr<EmberCapture> state = std::make_shared<EmberCapture>(*this);
	executor.capture = [state](int id, Ember::Step& step, Ember::Permissions allowed, Ember::Picture& out)
	{
		return state->Poll(id, step, allowed, out);
	};
	executor.cancelCapture = [state](int id)
	{
		state->Restore(id);
	};
	executor.playing = [this]
	{
		return app->scene->Playing();
	};
	app->renderer3D->afterPresent = [this, state]
	{
		if (state->target && state->detached && !state->userView)
		{
			history->WithEmberScene([&]
			{
				state->AfterPresent();
			});
		}
		else
			state->AfterPresent();
	};
}
