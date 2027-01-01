#include "VisualPick.h"

#include "Camera.h"
#include "ComponentMeshRenderer.h"
#include "GameObject.h"
#include "GraphicsPick.h"
#include "Material.h"
#include "Renderer.h"

#include <stdexcept>

VisualPick::~VisualPick()
{
	Cancel();
}

void VisualPick::Cancel()
{
	if (pending)
		Graphics::Destroy(pending);
	pending = 0;
	requested = false;
	mapScreen = false;
	miss = false;
	columns = rows = 1;
	objects.clear();
}

void VisualPick::Request(int x, int y, int columns, int rows)
{
	Cancel();
	this->x = x;
	this->y = y;
	this->columns = columns;
	this->rows = rows;
	requested = true;
}

bool VisualPick::RequestScreen(const CameraMapping& mapping, float2 point, float2 scale)
{
	Cancel();
	if (!(scale.x > 0 && scale.y > 0))
		return false;
	screen = float2(point.x / scale.x, point.y / scale.y);
	mapScreen = mapping.RasterPixel(screen, x, y);
	return mapScreen;
}

void VisualPick::MapScreen(const CameraMapping& mapping)
{
	// Wait for camera stacking, turn detection and final crop to settle.
	if (!mapScreen)
		return;
	mapScreen = false;
	requested = mapping.RasterPixel(screen, x, y);
	miss = !requested;
}

void VisualPick::Render(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible)
{
	if (!requested || !Graphics::Recording())
		return;
	requested = false;
	if (x < 0 || y < 0 || x >= int(size.x) || y >= int(size.y) || columns <= 0 || rows <= 0 || columns > int(size.x) - x ||
		rows > int(size.y) - y || visible.empty())
	{
		miss = true;
		return;
	}
	if (visible.size() > 0xffffff)
		throw std::runtime_error("Visual picking supports up to 16,777,215 objects per view");
	objects.reserve(visible.size());
	Graphics::BeginPick(x, y, int(size.x), int(size.y), columns, rows);
	try
	{
		Graphics::SetView(Renderer::DescribeView(camera, size, scene));
		static Material fallback("Pick", Shader::selection);
		for (uint64_t index : visible)
		{
			const RenderItem& item = scene.items[index];
			GameObject* owner = item.component->owner;
			if (!owner)
				continue;
			std::shared_ptr<Material> material = item.component->GetSharedMaterial();
			Shader* shader = material ? material->GetShader() : nullptr;
			MaterialDraw pass;
			if (shader && shader->HasPass(ShaderPass::Selection))
				pass = material->PreparePass(ShaderPass::Selection, item.component->properties);
			else
				pass = fallback.Prepare();

			// A dense index avoids collisions between hashed object IDs. Zero is empty.
			objects.push_back(owner->uuid);
			Graphics::ObjectData object = Renderer::DescribeObject(item);
			object.settings[3] = -float(objects.size());
			Graphics::DrawOptions options;
			options.state.cull = material ? material->State().cull : pass.state.cull;
			options.mirrored = item.Mirrored(camera);
			options.writeAlpha = true;
			Graphics::Draw(item.Geometry(), pass.program, options, pass.binding, &object);
		}
	}
	catch (...)
	{
		Graphics::Destroy(Graphics::EndPick());
		throw;
	}
	pending = Graphics::EndPick();
}

bool VisualPick::Poll(std::string& uuid)
{
	std::span<const uint32_t> pixels;
	if (!miss && (!pending || !Graphics::PickResult(pending, pixels)))
		return false;
	const uint32_t index = pixels.empty() ? 0 : pixels.front() & 0xffffff;
	if (index && index <= objects.size())
		uuid = objects[index - 1];
	else
		uuid.clear();
	Cancel();
	return true;
}

bool VisualPick::Poll(std::vector<std::string>& hits)
{
	std::span<const uint32_t> pixels;
	if (!miss && (!pending || !Graphics::PickResult(pending, pixels)))
		return false;
	hits.clear();
	std::vector<bool> seen(objects.size());
	for (uint32_t pixel : pixels)
	{
		const uint32_t index = pixel & 0xffffff;
		if (index && index <= objects.size())
			seen[index - 1] = true;
	}
	for (size_t i = 0; i < objects.size(); ++i)
	{
		if (seen[i])
			hits.push_back(objects[i]);
	}
	Cancel();
	return true;
}
