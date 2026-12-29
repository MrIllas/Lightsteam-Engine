#pragma once
#include <filesystem>
#include <memory>

namespace Mac
{
	void WriteBundle(const std::filesystem::path& contents, const std::string& product, const std::string& id,
		const std::string& version, const std::filesystem::path& icon);
	bool Open(const std::filesystem::path&, bool reveal = false);
	void GraphicsMemory(unsigned long long& budget, unsigned long long& used);
	bool Local(const std::filesystem::path&);
	void Trash(const std::filesystem::path&);
	std::filesystem::path Home();
	std::shared_ptr<void> TryLock(const std::string& name);
	class Lock
	{
		std::shared_ptr<void> file;
	public:
		explicit Lock(const std::string& name);
	};

	// Recursive, coalesced notifications, shared by Vault, history and skills.
	class Watch
	{
		struct Stream;
		std::unique_ptr<Stream> stream;
	public:
		explicit Watch(const std::filesystem::path&);
		~Watch();
		bool Changed(bool reset = false);
	};
}
