#include "GameFolderScan.h"

#include "FileData.h"
#include "LocaleES.h"
#include "MergedDrive.h"
#include "Settings.h"
#include "SystemData.h"
#include "Window.h"
#include "components/AsyncNotificationComponent.h"
#include "guis/GuiMenu.h"
#include "utils/FileSystemUtil.h"
#include "utils/StringUtil.h"
#include "utils/ThreadPool.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <thread>

#define ICONINDEX _U("\uF07C ")

using Utils::FileSystem::FolderListings;

namespace GameFolderScan
{
	static const int SCAN_THREADS = 8;
	static const auto PROGRESS_INTERVAL = std::chrono::milliseconds(50);

	static std::thread mThread;
	static std::atomic<bool> mCancelled(false);
	static bool mRunning = false;
	static bool mRequestedAgain = false;
	static bool mUpdateRequested = false;
	static bool mUpdating = false;

	struct FolderQueue
	{
		FolderQueue(const std::vector<GameFolder>& gameFolders, int scanId, bool playlists) :
			systems(gameFolders), pending(gameFolders.size()), unfinished(0), queued(0),
			scan(scanId), readPlaylists(playlists), pool("scanGameFolders", -SCAN_THREADS) { }

		void queue(size_t system, const std::function<void()>& work)
		{
			queued++;
			unfinished++;
			pending[system]++;
			pool.queueWorkItem([this, system, work]
			{
				struct Finished
				{
					std::atomic<int>& pending;
					std::atomic<int>& unfinished;
					~Finished() { pending--; unfinished--; }
				} finished{ pending[system], unfinished };

				if (!mCancelled)
					work();
			});
		}

		void readFolder(size_t index, const std::string& path, int depth)
		{
			auto files = FolderListings::read(scan, path);
			if (!files.has_value())
				return;

			MergedDrive::prepareFolder(path);

			const GameFolder& system = systems[index];
			bool readSubfolders = system.maxDepth == 0 || depth < system.maxDepth;

			for (const auto& file : files.value())
			{
				if (file.directory)
				{
					std::string extension = Utils::String::toLower(Utils::FileSystem::getExtension(file.path));
					if (readSubfolders && system.extensions.count(extension) == 0 && SystemData::mayContainGames(system.name, file.path))
						queue(index, [this, index, path = file.path, depth] { readFolder(index, path, depth + 1); });
				}
				else if (readPlaylists && !file.hidden && FileData::hasContentFiles(file.path, system.extensions))
					queue(index, [this, path = file.path] { FolderListings::readText(scan, path); });
			}
		}

		std::string systemBeingRead() const
		{
			for (size_t i = 0; i < systems.size(); i++)
				if (pending[i] > 0)
					return systems[i].fullName;

			return "";
		}

		float progress() const
		{
			int left = unfinished;
			return 1 - left / (float)queued;
		}

		const std::vector<GameFolder>& systems;
		std::vector<std::atomic<int>> pending;
		std::atomic<int> unfinished;
		std::atomic<int> queued;
		int scan;
		bool readPlaylists;
		Utils::ThreadPool pool;
	};

	static void readFolders(const std::vector<GameFolder>& systems, int scan, bool readPlaylists, const ProgressCallback& showProgress)
	{
		{
			FolderQueue folders(systems, scan, readPlaylists);
			for (size_t i = 0; i < systems.size(); i++)
				folders.queue(i, [&folders, &systems, i] { folders.readFolder(i, systems[i].path, 0); });

			folders.pool.start();

			auto nextUpdate = std::chrono::steady_clock::now() + PROGRESS_INTERVAL;
			while (folders.unfinished > 0)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
				if (std::chrono::steady_clock::now() < nextUpdate)
					continue;

				showProgress(folders.systemBeingRead(), folders.progress());
				nextUpdate = std::chrono::steady_clock::now() + PROGRESS_INTERVAL;
			}
		}

		if (!mCancelled)
			FolderListings::finish(scan);
	}

	static void run(Window* window, AsyncNotificationComponent* notification, const std::vector<GameFolder>& systems, int scan, bool readPlaylists)
	{
		readFolders(systems, scan, readPlaylists, [notification](const std::string&, float progress) { notification->updatePercent(progress * 100); });

		if (mCancelled)
			return;

		window->postToUiThread([window, notification]
		{
			notification->close();
			mThread.join();
			mRunning = false;

			window->reloadGamelistsWhenMenusClose();

			if (mRequestedAgain)
				start(window);
		});
	}

	void read(const std::vector<GameFolder>& systems, const ProgressCallback& showProgress)
	{
		readFolders(systems, FolderListings::begin(), Settings::RemoveMultiDiskContent(), showProgress);
	}

	void start(Window* window)
	{
		if (mRunning)
		{
			mRequestedAgain = true;
			return;
		}

		mRequestedAgain = false;

		if (mUpdateRequested)
		{
			mUpdateRequested = false;
			mUpdating = true;
		}

		if (!mUpdating && Settings::ParseGamelistOnly())
		{
			window->reloadGamelistsWhenMenusClose();
			return;
		}

		mRunning = true;

		auto notification = window->createAsyncNotificationComponent();
		notification->updateTitle(ICONINDEX + _("UPDATING GAMELISTS"));
		notification->updateText(_("Searching for games..."));

		mThread = std::thread(run, window, notification, SystemData::getGameFolders(), FolderListings::begin(), mUpdating || Settings::RemoveMultiDiskContent());
	}

	void update(Window* window)
	{
		mUpdateRequested = true;
		start(window);
	}

	void reload(Window* window)
	{
		if ((mUpdating || !Settings::ParseGamelistOnly()) && !FolderListings::isReady())
		{
			start(window);
			return;
		}

		bool update = mUpdating;
		mUpdating = false;

		FolderListings::Use listings;
		GuiMenu::reloadGameLists(window, update);
	}

	void stop()
	{
		mCancelled = true;
		if (mThread.joinable())
			mThread.detach();
	}
}
