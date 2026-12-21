#include "TextureImporter.h"
#include "GameConfig.h"

#include "LibraryManager.h"

#include "Graphics.h"
#include "DevIL/include/il.h"
#include "DevIL/include/ilu.h"

#include "Nlohmann/json.hpp"

#include "MeshRenderer.h"

#include "ResourceTexture.h"

Texture TextureImporter::checkers;

TextureImporter::TextureImporter()
{
	ilInit();
	iluInit();
}

TextureImporter::~TextureImporter()
{
	
}

void TextureImporter::CheckerImage()
{
	const uint checkersHeight = 255;
	const uint checkersWidth = 255;

	unsigned char checkerImage[checkersHeight][checkersWidth][4];
	for (int i = 0; i < checkersHeight; i++) {
		for (int j = 0; j < checkersWidth; j++) {
			int c = ((((i & 0x8) == 0) ^ (((j & 0x8)) == 0))) * 255;
			checkerImage[i][j][0] = (unsigned char)c;
			checkerImage[i][j][1] = (unsigned char)c;
			checkerImage[i][j][2] = (unsigned char)c;
			checkerImage[i][j][3] = (unsigned char)255;
		}
	}

	checkers.id = Graphics::createTexture(checkersWidth,checkersHeight,checkerImage,true);

	checkers.path = "DEBUG TEXTURE(CHECKERS)";
	checkers.w = checkersWidth;
	checkers.h = checkersHeight;
}

TextureData* TextureImporter::ImportTexture(std::string filePath)
{

	auto bytes = GameFiles::load(filePath);
	ILuint imgID = 0;

	ilGenImages(1, &imgID);
	ilBindImage(imgID);

	ilEnable(IL_ORIGIN_SET);
	ilOriginFunc(IL_ORIGIN_LOWER_LEFT);

	ILboolean success = ilLoadL(IL_TYPE_UNKNOWN, bytes.data(), static_cast<ILuint>(bytes.size())) && ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE);

	if (success == IL_TRUE)
	{
		uint w = ilGetInteger(IL_IMAGE_WIDTH);
		uint h = ilGetInteger(IL_IMAGE_HEIGHT);
		LOG(LOG_TYPE::SUCCESS, "SUCCESS: Loading image '%s' of size (%i x %i) pixels .", filePath.c_str(), w, h);

		
		TextureData* txtData = new TextureData();

		txtData->texture.id = Graphics::createTexture(w,h,ilGetData());

		ilDeleteImages(1, &imgID);

		txtData->texture.w = w;
		txtData->texture.h = h;
		txtData->texture.path = filePath;

		if (checkers.id == 0) CheckerImage();

		return txtData;
	}
	else
	{
		LOG(LOG_TYPE::ERRO, "ERROR: Could not load Texture '%s'", iluErrorString(ilGetError()));
		ilDeleteImages(1, &imgID);
	}
	
	//return checkers;
	return nullptr;
}

int TextureImporter::ImportResourceIcon(std::string filePath)
{
	ILuint imgID = 0;
	uint id = 0;

	ilGenImages(1, &imgID);
	ilBindImage(imgID);

	ILboolean success = ilLoadImage(filePath.c_str()) && ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE);

	if (success == IL_TRUE)
	{
		uint w = ilGetInteger(IL_IMAGE_WIDTH);
		uint h = ilGetInteger(IL_IMAGE_HEIGHT);


		id = Graphics::createTexture(w,h,ilGetData());

		ilDeleteImages(1, &imgID);

		return id;
	}
	else
	{
		LOG(LOG_TYPE::ERRO, "ERROR: Could not load engine's resource icon '%s'", iluErrorString(ilGetError()));
		ilDeleteImages(1, &imgID);
	}
	return 0;
}

Texture TextureImporter::ImportFromLibrary(ResourceTexture* resource)
{
	if (resource == nullptr) return Texture();

	//Increase Reference Count
	resource->IncreaseRC();

	TextureData* toReturn = nullptr;
	//Check if it has been already loaded
	if (resource->GetRC() > 1)
	{
		LOG(LOG_TYPE::SUCCESS, "RC '%i': Texture '%s' is already loaded.", resource->GetRC(), resource->GetLibraryFile().c_str());
		toReturn = resource->texture;
	}
	else
	{
		//LOG(LOG_TYPE::ATTENTION, "Loading new texture to memory.");
		resource->texture = ImportTexture(resource->GetLibraryFile());
		if (!resource->texture) { resource->DecreaseRC(); return {}; }
		resource->texture->texture.resUuid = resource->GetUUID(); //Assign the res uuid to the texture.
		toReturn = resource->texture;
	}
	
	if (toReturn == nullptr) return Texture();
	else return toReturn->texture;
}

//Loads assets image to memory, converts it to dds and saves it to Library
void TextureImporter::ImportToLibrary(ResourceTexture* resource)
{
	std::string path = LIB_TEXTURE;

	//Transform to Library path
	////Gives new path
	path += resource->GetUUID();
	path += ".dds";

	resource->SetLibraryFile(path);

	ILuint imgID = 0;

	ilGenImages(1, &imgID);
	ilBindImage(imgID);

	ilEnable(IL_ORIGIN_SET);
	ilOriginFunc(IL_ORIGIN_LOWER_LEFT);

	ILboolean success = ilLoadImage(resource->GetAssetsFile().c_str()) && ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE);

	if (success == IL_TRUE)
	{
		BYTE* data = nullptr;

		//Load to dds
		ILuint size = 0;
		ilSetInteger(IL_DXTC_FORMAT, IL_DXT5);
		size = ilSaveL(IL_DDS, nullptr, 0);

		if (size > 0) {
			data = new ILubyte[size]; 
			if (ilSaveL(IL_DDS, data, size) > 0)
			{
				LibraryManager::Save(resource->GetLibraryFile(), (char*)data, size);
			}
		}
		else
		{
			LOG(LOG_TYPE::ERRO, "ERROR: Could not save image to library '%s'", iluErrorString(ilGetError()));
		}

		RELEASE_ARRAY(data);
		ilDeleteImages(1, &imgID);

	}
	else
	{
		LOG(LOG_TYPE::ERRO, "ERROR: Could not save image to library '%s'", iluErrorString(ilGetError()));
		ilDeleteImages(1, &imgID);
	}
}