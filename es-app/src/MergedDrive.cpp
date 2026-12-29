#include "MergedDrive.h"

#include "utils/FileSystemUtil.h"
#include "utils/StringUtil.h"

#include <map>
#include <mutex>

#if !defined(WIN32)
#include <sys/xattr.h>
#endif

namespace MergedDrive
{
#if defined(WIN32)
	bool isOnMergedDrive(const std::string& path) { return false; }
	void prepareFolder(const std::string& dir) { }
	std::optional<std::unordered_set<std::string>> internalFileNames(const std::string& dir) { return std::nullopt; }
#else
	struct Pool
	{
		std::string mountPoint;
		std::string internalBranch;
	};

	static std::string readAttribute(const std::string& path, const char* name)
	{
		char value[4096];
		ssize_t size = getxattr(path.c_str(), name, value, sizeof(value));
		return size > 0 ? std::string(value, size) : std::string();
	}

	static std::mutex mPoolsLock;
	static std::map<std::string, Pool> mPools;

	static std::optional<Pool> knownPool(const std::string& dir)
	{
		std::lock_guard<std::mutex> guard(mPoolsLock);
		auto it = mPools.find(dir);
		if (it == mPools.cend())
			return std::nullopt;

		return it->second;
	}

	static Pool findPool(const std::string& dir)
	{
		for (std::string current = dir; !current.empty() && current != "/"; current = Utils::FileSystem::getParent(current))
		{
			auto known = knownPool(current);
			if (known.has_value() && !known->internalBranch.empty())
				return known.value();

			std::string branches = readAttribute(current + "/.mergerfs", "user.mergerfs.branches");
			if (branches.empty())
				continue;

			auto list = Utils::String::split(branches, ':');
			return Pool{ current, list[0].substr(0, list[0].find('=')) };
		}
		return Pool();
	}

	static Pool poolFor(const std::string& dir)
	{
		auto known = knownPool(dir);
		if (known.has_value())
			return known.value();

		Pool pool = findPool(dir);

		std::lock_guard<std::mutex> guard(mPoolsLock);
		return mPools.emplace(dir, pool).first->second;
	}

	void prepareFolder(const std::string& dir)
	{
		poolFor(dir);
	}

	bool isOnMergedDrive(const std::string& path)
	{
		Pool pool = poolFor(Utils::FileSystem::getParent(path));
		if (pool.internalBranch.empty())
			return false;

		return !Utils::FileSystem::exists(pool.internalBranch + path.substr(pool.mountPoint.size()));
	}

	std::optional<std::unordered_set<std::string>> internalFileNames(const std::string& dir)
	{
		Pool pool = poolFor(dir);
		if (pool.internalBranch.empty())
			return std::nullopt;

		std::unordered_set<std::string> names;
		for (const auto& file : Utils::FileSystem::getDirectoryFiles(pool.internalBranch + dir.substr(pool.mountPoint.size())))
			names.insert(Utils::FileSystem::getFileName(file.path));

		return names;
	}
#endif
}
