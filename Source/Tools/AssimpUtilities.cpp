#include "AssimpUtilities.h"
#include "../AnimationImport.h"
#include "../Globals.h"
#include "../ProjectCatalog.h"
#include <assimp/commonMetaData.h>
#include <assimp/material.h>
#include <assimp/config.h>
#include <assimp/cfileio.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <cstdio>
#include <mutex>
#include <stdexcept>

namespace
{
	// Older Assimp builds collapse newer FBX time modes to default. Check just the
	// header of the same source when no mode survived conversion.
	int32_t ReadTimeMode(const std::string& path)
	{
		std::ifstream file(Projects::FromUtf8(path), std::ios::binary);
		if (!file)
			return 0;
		std::string header(64 * 1024, '\0');
		file.read(header.data(), header.size());
		header.resize(size_t(file.gcount()));
		const size_t settings = header.find("GlobalSettings");
		if (settings == std::string::npos)
			return 0;
		const size_t key = header.find("TimeMode", settings);
		if (key == std::string::npos || key > header.find("Objects", settings))
			return 0;
		int32_t mode = 0;
		if (header.starts_with("Kaydara FBX Binary  "))
		{
			// A Properties70 entry holds strings for type, subtype and flags, then a typed value.
			std::string_view fields = std::string_view(header).substr(key + 8);
			for (int i = 0; i < 3; ++i)
			{
				if (fields.size() < 5 || fields.front() != 'S')
					return 0;
				uint32_t size;
				std::memcpy(&size, fields.data() + 1, sizeof size);
				if (size > fields.size() - 5)
					return 0;
				fields.remove_prefix(5 + size);
			}
			if (fields.size() < 5 || fields.front() != 'I')
				return 0;
			std::memcpy(&mode, fields.data() + 1, sizeof mode);
		}
		else
		{
			const size_t end = header.find_first_of("\r\n", key);
			const size_t comma = header.rfind(',', end);
			if (end == std::string::npos || comma == std::string::npos || comma < key)
				return 0;
			const size_t value = header.find_first_not_of(" \t", comma + 1);
			if (value >= end || std::from_chars(header.data() + value, header.data() + end, mode).ec != std::errc{})
				return 0;
		}
		return mode;
	}

	FILE* Stream(aiFile* file)
	{
		return reinterpret_cast<FILE*>(file->UserData);
	}

	// Route secondary files (notably OBJ material libraries) through the caller's
	// path checks as well. Assimp callbacks cannot propagate C++ exceptions.
	aiFile* Open(aiFileIO* io, const char* name, const char* mode)
	{
		if (!mode || mode[0] != 'r')
			return nullptr;
		try
		{
			const std::function<std::filesystem::path(const std::string&)>& resolve =
				*reinterpret_cast<const AssimpUtilities::ResolvePath*>(io->UserData);
			const std::filesystem::path path = resolve(name);
			std::unique_ptr<aiFile> file = std::make_unique<aiFile>();
			FILE* stream = nullptr;
			if (path.empty() || _wfopen_s(&stream, path.c_str(), L"rb"))
				return nullptr;
			file->UserData = reinterpret_cast<aiUserData>(stream);
			file->ReadProc = [](aiFile* f, char* data, size_t size, size_t count)
			{
				return std::fread(data, size, count, Stream(f));
			};
			file->TellProc = [](aiFile* f)
			{
				return size_t(_ftelli64(Stream(f)));
			};
			file->FileSizeProc = [](aiFile* f)
			{
				int64_t position = _ftelli64(Stream(f));
				_fseeki64(Stream(f), 0, SEEK_END);
				int64_t size = _ftelli64(Stream(f));
				_fseeki64(Stream(f), position, SEEK_SET);
				return size_t(size);
			};
			file->SeekProc = [](aiFile* f, size_t offset, aiOrigin origin)
			{
				int from = origin == aiOrigin_SET ? SEEK_SET : origin == aiOrigin_CUR ? SEEK_CUR : SEEK_END;
				return _fseeki64(Stream(f), int64_t(offset), from) == 0 ? aiReturn_SUCCESS : aiReturn_FAILURE;
			};
			return file.release();
		}
		catch (const std::exception&)
		{
			return nullptr;
		}
	}

	void Close(aiFileIO*, aiFile* file)
	{
		std::fclose(Stream(file));
		delete file;
	}
}

AssimpUtilities::Scene AssimpUtilities::Import(const std::string& path, const ResolvePath& resolve)
{
	static std::mutex importMutex;
	std::lock_guard lock(importMutex);
	std::function<std::filesystem::path(const std::string&)> resolver = resolve;
	aiFileIO io{Open, Close, reinterpret_cast<aiUserData>(&resolver)};
	std::unique_ptr<aiPropertyStore, decltype(&aiReleasePropertyStore)> properties(aiCreatePropertyStore(), aiReleasePropertyStore);
	if (!properties)
		throw std::runtime_error("Cannot initialize model importer.");
	// A motion-only file must stay meshless when Assimp loads it.
	aiSetImportPropertyInteger(properties.get(), AI_CONFIG_IMPORT_NO_SKELETON_MESHES, 1);
	int flags = aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_OptimizeMeshes | aiProcess_ValidateDataStructure |
		aiProcess_FindInstances | aiProcess_GlobalScale;
	Scene scene(aiImportFileExWithProperties(path.c_str(), flags, resolve ? &io : nullptr, properties.get()), aiReleaseImport);
	if (!scene)
		throw std::runtime_error(path + ": " + aiGetErrorString());
	return scene;
}

double AssimpUtilities::FrameRate(const aiScene& scene, const std::string& sourcePath)
{
	// FBX stores FbxTime::EMode here. Animation ticks can instead be seconds or milliseconds.
	const aiMetadata* metadata = scene.mMetaData;
	int32_t mode = 0;
	if (!scene.HasAnimations() || !metadata || !metadata->Get("FrameRate", mode))
		return 0;
	aiString format;
	if (metadata->Get(AI_METADATA_SOURCE_FORMAT, format) && !std::string_view(format.C_Str()).contains("FBX"))
		return 0;
	if (!mode && !sourcePath.empty())
		mode = ReadTimeMode(sourcePath);
	switch (mode)
	{
		case 1:
			return 120;
		case 2:
			return 100;
		case 3:
			return 60;
		case 4:
			return 50;
		case 5:
			return 48;
		case 6:
		case 7:
			return 30;
		case 8:
		case 9:
			return 30000. / 1001;
		case 10:
			return 25;
		case 11:
			return 24;
		case 13:
			return 24000. / 1001;
		case 14:
		{
			float rate = 0;
			if (metadata->Get("CustomFrameRate", rate) && std::isfinite(rate) && rate > 0)
				return rate;
			return 0;
		}
		case 15:
			return 96;
		case 16:
			return 72;
		case 17:
			return 60000. / 1001;
		case 18:
			return 120000. / 1001;
		default:
			return 0;
	}
}

namespace
{
	bool ReadCoordinates(const aiMaterial& source, aiTextureType type, Animation::Surface& surface, const char* slot)
	{
		aiString path;
		unsigned uv = 0;
		aiTextureMapMode modes[3]{};
		if (source.GetTexture(type, 0, &path, nullptr, &uv, nullptr, nullptr, modes) != AI_SUCCESS)
			return false;
		if (uv > 1)
			throw std::runtime_error(std::string(slot) + " requires an unsupported UV set");
		auto wrap = [](aiTextureMapMode mode)
		{
			if (mode == aiTextureMapMode_Clamp)
				return TextureWrap::Clamp;
			if (mode == aiTextureMapMode_Mirror)
				return TextureWrap::Mirror;
			return TextureWrap::Repeat;
		};
		Animation::SurfaceMap& map = surface.maps[slot];
		map.uv = int(uv);
		map.sampling.wrapU = wrap(modes[0]);
		map.sampling.wrapV = wrap(modes[1]);
		return true;
	}
}

bool AssimpUtilities::ReadSurface(const aiMaterial& material, Animation::Surface& target)
{
	aiString name;
	if (material.Get(AI_MATKEY_NAME, name) == AI_SUCCESS)
		target.name = name.C_Str();
	aiColor4D color;
	bool hasColor = material.Get(AI_MATKEY_BASE_COLOR, color) == AI_SUCCESS || material.Get(AI_MATKEY_COLOR_DIFFUSE, color) == AI_SUCCESS;
	if (hasColor)
		target.color = float4(color.r, color.g, color.b, color.a);
	int twoSided = 0;
	if (material.Get(AI_MATKEY_TWOSIDED, twoSided) == AI_SUCCESS)
		target.doubleSided = twoSided != 0;
	float opacity;
	if (material.Get(AI_MATKEY_OPACITY, opacity) == AI_SUCCESS)
		target.color.w = opacity;
	target.blend = target.color.w < 1.f;
	target.metallic = 0;
	bool hasMetal = material.Get(AI_MATKEY_METALLIC_FACTOR, target.metallic) == AI_SUCCESS;
	bool hasRoughness = material.Get(AI_MATKEY_ROUGHNESS_FACTOR, target.roughness) == AI_SUCCESS;
	if (!ReadCoordinates(material, aiTextureType_BASE_COLOR, target, "albedo"))
		ReadCoordinates(material, aiTextureType_DIFFUSE, target, "albedo");
	const bool normals = ReadCoordinates(material, aiTextureType_NORMALS, target, "normalMap");
	const bool occlusion = ReadCoordinates(material, aiTextureType_AMBIENT_OCCLUSION, target, "occlusionMap");
	const bool emissive = ReadCoordinates(material, aiTextureType_EMISSIVE, target, "emissionMap");
	const bool metal = ReadCoordinates(material, aiTextureType_METALNESS, target, "metallicRoughness");
	const bool rough = ReadCoordinates(material, aiTextureType_DIFFUSE_ROUGHNESS, target, "metallicRoughness");
	if (metal && !hasMetal)
		target.metallic = 1;
	if (emissive)
		target.emission = float4(1, 1, 1, 1);
	target.pbr = hasMetal || hasRoughness || metal || rough || normals || occlusion || emissive;
	if (target.maps.contains("albedo") && target.maps.at("albedo").uv == 1)
		target.pbr = true;
	aiColor3D emission;
	if (material.Get(AI_MATKEY_COLOR_EMISSIVE, emission) == AI_SUCCESS && (emission.r > 0 || emission.g > 0 || emission.b > 0))
	{
		target.emission = float4(emission.r, emission.g, emission.b, 1);
		target.pbr = true;
	}
	return hasColor || target.pbr || target.doubleSided || target.blend;
}
