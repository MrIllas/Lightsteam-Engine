#pragma once

#include "Material.h"

#include <type_traits>
#include <unordered_map>

// Exact input identity for reusable depth and coverage. A render texture or
// a missing texture can change independently of the material, so it opts out.
struct CoverageKey
{
	CoverageKey();
	bool Append(const Material& material, const MaterialProperties& overrides, ShaderPass pass);

	template<class T>
	void Write(const T& value)
	{
		static_assert(std::is_trivially_copyable_v<T>);
		bytes.append(reinterpret_cast<const char*>(&value), sizeof(T));
	}
	void Write(const std::string& value);
	std::string bytes;

private:
	bool Properties(const std::map<std::string, ShaderValue>& values);
};

// Scoped to one uninterrupted pass. Draws with overrides still bind their own data.
class PassMaterials
{
public:
	explicit PassMaterials(ShaderPass pass);
	MaterialDraw Prepare(Material& material, const MaterialProperties& properties, MotionInputs* history = nullptr);

private:
	struct Entry
	{
		MaterialDraw draw;
		MotionInputs inputs;
	};

	ShaderPass pass;
	std::unordered_map<Material*, Entry> entries;
};
