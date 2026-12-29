#pragma once

#include "AssetVault.h"

namespace AssetVault
{
	class ModelIndex
	{
	public:
		ModelIndex(const fs::path& directory, const Index& current, bool full);
		void Inspect(Asset& asset);
		void Save(const Index& index) const;

	private:
		const fs::path& root;
		const Index& previous;
		std::unordered_map<std::string, Json> records;
		bool changed = false;
	};
}
