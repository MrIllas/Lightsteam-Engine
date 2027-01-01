#include "RenderingPackage.h"
#include "GameConfig.h"
#include <filesystem>
#include <stdexcept>

namespace fs = std::filesystem;

const RenderingPackage::Sources& RenderingPackage::Files()
{
	static const std::map<std::string, std::string, std::less<void>> sources = []()
	{
		Sources result;
		const std::filesystem::path directory = GameFiles::Binaries() / "Resources" / root;
		for (const std::filesystem::directory_entry& file : fs::recursive_directory_iterator(directory))
		{
			if (!file.is_regular_file() || file.is_symlink())
				continue;
			const std::filesystem::path extension = file.path().extension();
			if (extension != ".shader" && extension != ".hlsl" && extension != ".hlsli")
				continue;
			const std::string path = file.path().lexically_relative(directory).generic_string();
			result.emplace(path, GameFiles::Read(file.path()));
		}
		return result;
	}();
	return sources;
}

const std::string& RenderingPackage::Read(std::string_view path)
{
	if (path.starts_with(root))
		path.remove_prefix(root.size());
	const std::map<std::string, std::string>::const_iterator it = Files().find(path);
	if (it == Files().end())
		throw std::runtime_error("Missing engine shader source " + std::string(path));
	return it->second;
}

const std::string* RenderingPackage::Include(std::string_view path)
{
	if (path.starts_with(root))
		path.remove_prefix(root.size());
	if (path == "Lightsteam.hlsl")
		path = "ShaderLibrary/Lightsteam.hlsl";
	if (!path.ends_with(".hlsl") && !path.ends_with(".hlsli"))
		return nullptr;
	// DXC searches a nested quoted include in each parent's directory first.
	// Package modules use paths from the package root, regardless of nesting.
	while (path.starts_with("ShaderLibrary/") && !Files().contains(path))
	{
		path.remove_prefix(std::string_view("ShaderLibrary/").size());
	}
	const std::map<std::string, std::string>::const_iterator it = Files().find(path);
	return it == Files().end() ? nullptr : &it->second;
}

bool RenderingPackage::CanCopy(std::string_view path)
{
	if (path.starts_with(root))
		path.remove_prefix(root.size());
	return (path.starts_with("Shaders/") || path.starts_with("ShaderLibrary/") || path.starts_with("Examples/") ||
			   path.starts_with("Templates/")) &&
		Files().contains(path);
}

std::string RenderingPackage::CopySource(std::string_view path, const std::string& name)
{
	if (!CanCopy(path))
		throw std::runtime_error("Choose a material shader, helper or template to copy.");
	if (path.ends_with(".hlsl") && name == "Lightsteam")
		throw std::runtime_error("Lightsteam.hlsl is reserved for the engine shader library.");
	std::string text = Read(path);
	if (path.ends_with(".shader"))
	{
		const size_t start = text.find('"');
		const size_t end = text.find('"', start + 1);
		if (!text.starts_with("Shader ") || start == text.npos || end == text.npos)
			throw std::runtime_error("Invalid shader declaration in " + std::string(path));
		text.replace(start + 1, end - start - 1, "Custom/" + name);
	}
	else if (text.starts_with("#ifndef LIGHTSTEAM_"))
	{
		// A fork replaces its module. Keep the module guard so nested package
		// includes see the edited implementation, even through the umbrella.
		const size_t end = text.find_first_of("\r\n");
		const std::string guard = text.substr(8, end - 8);
		text = "#pragma once\n#ifdef " + guard +
			"\n#error Include this editable helper before Lightsteam.hlsl and any module that uses it.\n#endif\n" + text;
	}
	return text;
}
