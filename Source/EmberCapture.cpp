#define NOMINMAX
#include "ModuleEditor.h"
#include "Application.h"
#include "Loggs.h"
#include "ModuleCamera3D.h"
#include "ModuleRenderer3D.h"
#include "ModuleScene.h"
#include "ModuleUI.h"
#include "SceneFormat.h"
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
#include "ComponentTransform.h"
#include "ComponentAnimator.h"
#include "ComponentCamera.h"
#include "EmberPreview.h"
#include "Gizmos/Gizmos.h"
#include "EmberMedia.h"
#include "EmberVault.h"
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
				const auto& platform = ImGui::GetPlatformIO();
				for (auto& command : list->CmdBuffer)
				{
					auto callback = command.UserCallback;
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
			auto& io = ImGui::GetIO();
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
			auto& data = *ImGui::GetDrawData();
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

namespace
{
	void SimulationCamera(Camera& camera, const Ember::Json& lens)
	{
		camera.Configure(lens.at("settings"));
		camera.requested = lens.value("requested", false);
		auto vector = [&](const char* key)
		{
			auto v = lens.at(key).get<std::array<float, 3>>();
			float3 result(v[0], v[1], v[2]);
			if (!result.IsFinite()) throw std::runtime_error("Invalid simulation camera.");
			return result;
		};
		camera.frustum.pos = vector("pos");
		camera.frustum.front = vector("front");
		camera.frustum.up = vector("up");
	}

	void CollectSimulation(GameObject* root, const Ember::Json& poses, RenderScene& scene)
	{
		scene.ambient = root->ambient;
		scene.lightProbes = root->lightProbes.get();
		auto visit = [&](auto& self, GameObject* node) -> void
		{
			if (poses.contains(node->uuid))
			{
				auto values = poses.at(node->uuid).get<std::array<float, 16>>();
				float4x4 pose;
				std::ranges::copy(values, pose.ptr());
				if (!pose.IsFinite()) throw std::runtime_error("Invalid simulation transform.");
				if (auto* mesh = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER))
				{
					auto* animator = node->parent ? node->parent->GetComponent<ComponentAnimator>(ANIMATOR) : nullptr;
					auto key = animator ? "rig:" + node->parent->uuid : "";
					if (animator && mesh->skinIndex >= 0 && poses.contains(key))
					{
						animator->Resolve();
						const auto& frame = poses.at(key);
						std::vector<float4x4> matrices;
						for (const auto& bone : frame.at("bones"))
						{
							auto values = bone.get<std::array<float, 16>>();
							auto& matrix = matrices.emplace_back();
							std::ranges::copy(values, matrix.ptr());
							if (!matrix.IsFinite()) throw std::runtime_error("Invalid bone transform.");
						}
						if (matrices.size() != animator->matrices.size()) throw std::runtime_error("Animation rig changed during Play.");
						auto morphs = frame.at("morphs").get<std::map<std::string, float>>();
						auto swap = [&]
						{
							animator->matrices.swap(matrices);
							animator->morphs.swap(morphs);
							++animator->generation;
						};
						swap();
						try
						{
							scene.AddMesh(mesh, &pose);
						}
						catch (...)
						{
							swap();
							throw;
						}
						swap();
					}
					else scene.AddMesh(mesh, &pose);
				}
				if (auto* light = node->GetComponent<ComponentLight>(LIGHT)) scene.AddLight(*light, &pose);
			}
			for (auto* child : node->children) self(self, child);
		};
		visit(visit, root);
	}
}

void Ember::SimulationPreview::Seed(CameraAsset& asset)
{
	auto copy = std::make_unique<CameraAsset>(asset.GetUUID(), asset.GetType(), asset.Settings());
	if (asset.image)
	{
		copy->image = Graphics::CloneTarget(asset.image);
		copy->lastUpdate = asset.lastUpdate;
	}
	feeds.emplace(asset.GetUUID(), std::move(copy));
}

void Ember::SimulationPreview::Receive(Json snapshot)
{
	for (auto& update : snapshot.at("updates")) pending.push_back(std::move(update));
	snapshot.erase("updates");
	view = std::move(snapshot);
}

Ember::PreviewScope::PreviewScope(SimulationPreview& preview) : preview(preview)
{
	for (auto& [id, copy] : preview.feeds)
	{
		auto* asset = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE);
		if (!asset || asset->GetProjectFile().empty() || asset->Settings() != copy->Settings())
			throw std::runtime_error("Render Texture changed. Repeat isolated Play before capturing.");
		saved.emplace(asset, copy.get());
	}
	for (auto& [asset, copy] : saved) asset->SwapOutput(*copy);
}

Ember::PreviewScope::~PreviewScope()
{
	for (auto& [asset, copy] : saved) asset->SwapOutput(*copy);
}

bool Ember::PreviewScope::Replay(GameObject* root, ModuleUI* ui)
{
	std::unique_ptr<GameObject> uiTree;
	std::set<std::string> allowed;
	if (ui && !preview.pending.empty() && !saved.empty() && preview.view.contains("ui"))
	{
		uiTree = SceneFormat::Instantiate(preview.view.at("ui"), false);
		for (auto& [id, asset] : preview.feeds) allowed.insert(id);
	}
	// Limit work per editor frame. A second screenshot consumes no new simulation frames.
	constexpr int framesPerPass = 8;
	for (int i = 0; i < framesPerPass && !preview.pending.empty(); ++i)
	{
		auto& state = preview.state;
		state.merge_patch(preview.pending.front());
		std::vector<std::unique_ptr<Camera>> copies;
		std::vector<Camera*> cameras;
		for (const auto& lens : state.at("cameras"))
		{
			auto& camera = *copies.emplace_back(std::make_unique<Camera>());
			SimulationCamera(camera, lens);
			if (preview.feeds.contains(camera.options.target)) cameras.push_back(&camera);
		}
		RenderScene scene;
		CollectSimulation(root, state["poses"], scene);
		GameTime::PreviewTime time(state.at("time").get<float>());
		auto frame = preview.startFrame + state.at("frame").get<uint64_t>();
		if (uiTree) ui->PreviewFeeds(uiTree.get(), cameras, scene, frame, allowed);
		else Renderer::RenderFeeds(cameras, scene, frame);
		preview.pending.pop_front();
	}
	return preview.pending.empty();
}

struct EmberCapture
{
	ModuleEditor& editor;
	int owner = 0, attempts = 0;
	Window* target = nullptr;
	bool viewport = false, userView = false, detached = false, liveOnly = false;
	std::unique_ptr<ImDrawList> overlay;
	ImVec2 overlaySize{};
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
	Ember::Picture result;
	std::string error;

	explicit EmberCapture(ModuleEditor& editor) : editor(editor) {}

	void Restore(int id)
	{
		if (!target || (id && id != owner)) return;
		if (clean)
		{
			auto* renderer = CameraProperties::Instance()->editorCamera.renderer;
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
		overlay.reset();
		gameSource.clear();
		cameraId.clear();
		target = nullptr;
		owner = 0;
		result = {};
		error.clear();
	}

	void DrawPreview(Ember::SimulationPreview* simulation)
	{
		std::optional<Ember::PreviewScope> outputs;
		if (simulation)
		{
			outputs.emplace(*simulation);
			if (!outputs->Replay(editor.app->scene->Authored(), editor.app->ui))
			{
				attempts = 0;
				return;
			}
		}
		Ember::Json empty;
		const auto& data = simulation ? simulation->view : empty;
		auto* cameras = CameraProperties::Instance();
		Camera camera;
		std::vector<std::unique_ptr<Camera>> copies;
		std::vector<Camera*> stack;
		Camera* primary = &camera;
		if (sources != Ember::Access::Game && !simulation)
		{
			const auto& own = editor.perspectives[owner].camera;
			camera.CopyView(own ? *own : cameras->editorCamera);
			stack.push_back(&camera);
		}
		auto add = [&](const std::string& id, bool main, Camera& view)
		{
			if (cameraId.empty())
			{
				if (!main && view.options.mode != CameraOptions::Mode::Always) return;
			}
			else if (id != cameraId) return;
			if (main || stack.empty())
			{
				camera.CopyView(view);
				primary = &view;
			}
			stack.push_back(&view);
		};
		if (simulation)
		{
			for (auto& lens : data.at("cameras"))
			{
				auto& view = *copies.emplace_back(std::make_unique<Camera>());
				SimulationCamera(view, lens);
				add(lens.at("node"), lens.at("main"), view);
			}
		}
		width = 960;
		height = 540;
		if (simulation && cameraId.empty() && data.contains("drawings"))
		{
			auto size = data.at("size").get<std::array<int, 2>>();
			overlaySize = {float(std::clamp(size[0], 320, 16384)), float(std::clamp(size[1], 180, 16384))};
			height = std::clamp(int(width * overlaySize.y / overlaySize.x), 128, 2160);
		}
		camera.SetAspectRatio(float(width) / height);
		auto* authored = editor.app->scene->Authored();
		RenderScene scene;
		if (simulation) CollectSimulation(authored, data.at("poses"), scene);
		else
		{
			scene.ambient = authored->ambient;
			scene.lightProbes = authored->lightProbes.get();
			auto visit = [&](auto& self, GameObject* node) -> void
			{
				if (sources == Ember::Access::Game)
				{
					auto* c = node->GetComponent<ComponentCamera>(CAMERA);
					if (c && (c->ActiveInScene() || node->uuid == cameraId))
					{
						c->SyncTransform();
						auto& view = *copies.emplace_back(std::make_unique<Camera>());
						view.CopyView(c->camera);
						add(node->uuid, c->isMainCamera, view);
					}
				}
				if (!node->active) return;
				auto* transform = node->GetComponent<ComponentTransform>(TRANSFORM);
				if (transform)
				{
					auto pose = transform->GetWorldMatrix();
					if (auto* mesh = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER); mesh && mesh->active) scene.AddMesh(mesh, &pose);
					if (auto* light = node->GetComponent<ComponentLight>(LIGHT); light && light->active) scene.AddLight(*light, &pose);
				}
				for (auto* child : node->children) self(self, child);
			};
			visit(visit, authored);
		}
		std::unique_ptr<GameObject> uiTree;
		if (simulation && data.contains("ui"))
			uiTree = SceneFormat::Instantiate(data.at("ui"), false);
		auto* uiRoot = uiTree ? uiTree.get() : authored;
		auto* ui = editor.app->ui;
		if (stack.empty() && (!cameraId.empty() || !ui->HasOverlay(uiRoot)))
			throw std::runtime_error("No matching Game camera.");
		if (!cameraId.empty() && camera.options.mode == CameraOptions::Mode::Texture)
		{
			auto* asset = CameraAsset::Find(camera.options.target, RESOURCE_TYPE::RENDER_TEXTURE);
			if (asset && !asset->GetProjectFile().empty())
			{
				auto& dimensions = asset->Settings();
				float ratio = float(dimensions.at("height").get<int>()) / dimensions.at("width").get<int>();
				height = int(std::clamp(width * ratio, 1.f, 2160.f));
			}
		}
		camera.Fit(width, height);
		GameTime::PreviewTime previewTime(simulation ? data.at("time").get<float>() : float(WorldTime::Get().elapsed));
		clean = Graphics::CreateTarget(width, height);
		Graphics::BeginTarget(clean);
		try
		{
			Renderer::DrawStack(stack, width, height, scene);
			if (cameraId.empty())
				ui->DrawPreview(uiRoot, width, height, *primary, sources != Ember::Access::Game && !simulation);
			if (simulation && cameraId.empty() && data.contains("drawings"))
			{
				auto bytes = Ember::Unbase64(data.at("drawings").get<std::string>());
				if (bytes.size() > 1024 * 1024) throw std::runtime_error("Game drawings exceed the preview limit.");
				auto drawings = Scripts::Json::from_cbor(bytes);
				overlay = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
				overlay->_ResetForNewFrame();
				overlay->PushTexture(ImGui::GetIO().Fonts->TexRef);
				Camera presented;
				auto area = primary->Presented(presented, width, height);
				float2 origin(overlaySize.x * area.x / width, overlaySize.y * area.y / height);
				float2 extent(overlaySize.x * area.width / width, overlaySize.y * area.height / height);
				Graphics::Viewport(area.x, area.y, area.width, area.height, nullptr, false);
				Graphics::SetView(Renderer::DescribeView(presented, {float(area.width), float(area.height)}, scene));
				overlay->PushClipRect({origin.x, origin.y}, {origin.x + extent.x, origin.y + extent.y});
				Gizmos::Detail::RenderPreview(presented, extent, *overlay, drawings, origin);
				overlay->PopClipRect();
				overlay->PopTexture();
			}
		}
		catch (...)
		{
			Graphics::EndTarget();
			throw;
		}
		Graphics::EndTarget();
		preview = simulation ? Preview::Simulation : Preview::Camera;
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
			cameraId = step.args.value("camera", "");
			if (!cameraId.empty() && (bit != Ember::Access::Game || step.args.value("view", "private") != "private"))
				throw std::runtime_error("Select a private Game screenshot to capture an individual camera.");
			detached = editor.history->Detached();
			liveOnly = step.args.value("view", "") == "user";
			userView = cameraId.empty() && (liveOnly || (!detached && !step.args.contains("view") && step.args.value("save", false)));
			if (!userView && (bit == Ember::Access::Game || bit == Ember::Access::Scene)) preview = Preview::Requested;
			attempts = 0;
			frame = Graphics::FrameCount();
		}
		// Only prepare a private camera view during an active graphics frame.
		if (preview == Preview::Requested && error.empty() && Graphics::Recording())
		{
			try
			{
				Ember::SimulationPreview* view = nullptr;
				if ((sources & Ember::Access::Game) && !liveOnly)
				{
					view = editor.ember->chatSession.editor.simulation(id);
					if (!view && (sources & Ember::Access::Code)) throw std::runtime_error("Isolated Play stopped during capture.");
				}
				if (view)
				{
					sources |= Ember::Access::Code | Ember::Access::Hierarchy | Ember::Access::Inspector | Ember::Access::Console;
					if (sources & ~allowed) throw std::runtime_error("Background Play access was revoked.");
				}
				if (liveOnly) preview = Preview::Camera;
				else DrawPreview(view);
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
		else if (sources == Access::Inspector && userView)
		{
			auto& inspector = *static_cast<WindowInspector*>(target);
			if (inspector.showingAssets)
			{
				if (!inspector.CanCapture()) throw std::runtime_error("The inspected asset is in a folder unavailable to Ember.");
				sources |= Access::Library;
				for (const auto& path : inspector.assets)
				{
					if (SourceCode(path) || DocumentFile(path)) sources |= Access::Code;
				}
			}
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
					for (auto& entry : library.VisibleEntries())
					{
						if (entry.Path() == path) sources |= file.sourceWindows;
					}
				}
			}
		}
		else if (sources == Access::Chat)
		{
			auto& panel = *editor.ember;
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

	Ember::Picture RenderPanel(Ember::Conversation& chat)
	{
		using namespace Ember;
		const auto panel = WindowBit(target->name);
		auto& view = editor.perspectives[owner];
		InspectionFrame frame;
		std::unique_ptr<Window> copy;
		EditorHierarchy hierarchy;
		switch (panel)
		{
			case Access::Hierarchy:
			{
				auto tree = std::make_unique<WindowHierarchy>();
				tree->Start();
				hierarchy = *tree->tree;
				tree->tree = &hierarchy;
				auto* selected = SceneProperties::Instance()->GetSelectedGO();
				if (selected) tree->previous = selected->uuid;
				copy = std::move(tree);
				break;
			}
			case Access::Inspector:
			{
				auto inspector = std::make_unique<WindowInspector>(editor.projectSettings->settings.game);
				inspector->Start();
				if (!userView && !view.selected.empty())
				{
					inspector->previewObject = Scripts::Find(editor.app->scene->Authored(), view.selected);
					if (!inspector->previewObject) throw std::runtime_error("The inspected node no longer exists.");
				}
				copy = std::move(inspector);
				break;
			}
			case Access::Code:
			{
				auto code = std::make_unique<WindowCodeEditor>(*editor.app);
				auto& source = *editor.eProps->codeEditor;
				code->status = source.status;
				const auto& path = source.activePath;
				if (auto it = source.tabs.find(path); it != source.tabs.end())
				{
					auto& tab = code->tabs.try_emplace(path, it->second.kind).first->second;
					tab.editor.SetText(it->second.Text());
					tab.savedText = it->second.savedText;
					tab.shaderId = it->second.shaderId;
					tab.view = it->second.view;
					code->activePath = path;
				}
				copy = std::move(code);
				break;
			}
			case Access::Library:
			{
				auto& source = *static_cast<WindowLibrary*>(target);
				auto library = std::make_unique<WindowLibrary>(editor.thumbnails);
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
				auto console = std::make_unique<WindowConsole>();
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
				auto project = std::make_unique<WindowProjectSettings>(*editor.app->scene);
				project->settings = editor.projectSettings->settings;
				project->loaded = true;
				copy = std::move(project);
				break;
			}
			case Access::Configuration: copy = std::make_unique<WindowConfiguration>(*editor.ai); break;
			case Access::About: copy = std::make_unique<WindowAbout>(); break;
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
					for (const auto& turn : chat.turns)
					{
						transcript.Message(index++, true, turn.messages.user);
						transcript.Message(index++, false, turn.messages.assistant);
					}
					transcript.End(false);
					ImGui::End();
				});
			}
			default: throw std::runtime_error("Unknown private panel.");
		}
		copy->enabled = true;
		return frame.Draw([&] { copy->Update(); });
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
		if (!target || result.width || !error.empty() || frame == Graphics::FrameCount()) return;
		frame = Graphics::FrameCount();
		try
		{
			auto* chat = &editor.ember->chatSession.Current();
			if (!editor.ai->IsEnabled() || chat->id != owner || !chat->Busy())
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
				if (visible && userView && !clean)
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
				if (userView && target->enabled && w && w->Appearing) return;
				if (preview == Preview::None) preview = Preview::Requested;
				if (preview == Preview::Requested) return;
				gameSource = visible ? "Private Game" : "Hidden Game";
				if (preview == Preview::Simulation)
				{
					gameSource += ", isolated Play with authored materials and recorded Game drawings. Interactive handles omitted.";
				}
				else gameSource += ", camera preview without runtime overlays.";
			}
			if (clean && (preview == Preview::Camera || preview == Preview::Simulation))
			{
				if (overlay)
				{
					ImDrawData data;
					data.OwnerViewport = ImGui::GetMainViewport();
					data.DisplaySize = overlaySize;
					data.FramebufferScale = {width / overlaySize.x, height / overlaySize.y};
					data.Valid = true;
					ImDrawList image(ImGui::GetDrawListSharedData());
					image._ResetForNewFrame();
					image.PushClipRect({0, 0}, overlaySize);
					image.AddImage(Graphics::UiTexture(clean), {0, 0}, overlaySize, {0, 1}, {1, 0});
					image.PopClipRect();
					data.AddDrawList(&image);
					if (!overlay->VtxBuffer.empty()) data.AddDrawList(overlay.get());
					result.width = width;
					result.height = height;
					result.rgba = Graphics::CapturePanel(data, width, height);
				}
				else if (viewport) result.rgba = Graphics::CaptureCamera(clean, result.width, result.height);
				else result = Inspection(clean);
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
					perspective = userView ? nullptr : editor.perspectives[owner].camera;
					renderer->cleanCamera = perspective.get();
					renderer->cleanSize = renderer->size;
					clean = renderer->cleanTarget = Graphics::CreateTarget(width, height);
					return;
				}
				texture = clean;
			}
			else throw std::runtime_error("Only Scene and Game support viewport capture.");
			if (viewport) result.rgba = Graphics::CaptureCamera(texture, result.width, result.height);
			else result = Inspection(texture);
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
	app->renderer3D->afterPresent = [this, state]
	{
		if (state->target && state->detached && !state->userView)
		{
			history->WithEmberScene([&] { state->AfterPresent(); });
		}
		else state->AfterPresent();
	};
}
