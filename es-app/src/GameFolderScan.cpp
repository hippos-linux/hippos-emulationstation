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

	static std::thread mThread;
	static std::atomic<bool> mCancelled(false);
	static bool mRunning = false;
	static bool mRequestedAgain = false;

	struct FolderQueue
	{
		FolderQueue(int scanId, bool playlists) :
			pool("scanGameFolders", -SCAN_THREADS), scan(scanId), readPlaylists(playlists), queued(0), done(0) { }

		void queue(const std::function<void()>& work)
		{
			queued++;
			pool.queueWorkItem([this, work]
			{
				struct Finished
				{
					std::atomic<int>& count;
					~Finished() { count++; }
				} finished{ done };

				if (!mCancelled)
					work();
			});
		}

		void readFolder(const GameFolder& system, const std::string& path, int depth)
		{
			auto files = FolderListings::read(scan, path);
			if (!files.has_value())
				return;

			MergedDrive::prepareFolder(path);

			bool readSubfolders = system.maxDepth == 0 || depth < system.maxDepth;

			for (const auto& file : files.value())
			{
				if (file.directory)
				{
					std::string extension = Utils::String::toLower(Utils::FileSystem::getExtension(file.path));
					if (readSubfolders && system.extensions.count(extension) == 0 && SystemData::mayContainGames(system.name, file.path))
						queue([this, &system, path = file.path, depth] { readFolder(system, path, depth + 1); });
				}
				else if (readPlaylists && !file.hidden && FileData::hasContentFiles(file.path, system.extensions))
					queue([this, path = file.path] { FolderListings::readText(scan, path); });
			}
		}

		Utils::ThreadPool pool;
		int scan;
		bool readPlaylists;
		std::atomic<int> queued;
		std::atomic<int> done;
	};

	static void run(Window* window, AsyncNotificationComponent* notification, const std::vector<GameFolder>& systems, bool readPlaylists)
	{
		int scan = FolderListings::begin();

		{
			FolderQueue folders(scan, readPlaylists);
			for (const auto& system : systems)
				folders.queue([&folders, &system] { folders.readFolder(system, system.path, 0); });

			folders.pool.start();
			while (folders.done < folders.queued)
			{
				notification->updatePercent(folders.done * 100 / folders.queued);
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			}
		}

		if (mCancelled)
			return;

		FolderListings::finish(scan);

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

	void start(Window* window)
	{
		if (mRunning)
		{
			mRequestedAgain = true;
			return;
		}

		mRequestedAgain = false;

		if (Settings::ParseGamelistOnly())
		{
			window->reloadGamelistsWhenMenusClose();
			return;
		}

		mRunning = true;

		auto notification = window->createAsyncNotificationComponent();
		notification->updateTitle(ICONINDEX + _("UPDATING GAMELISTS"));
		notification->updateText(_("Searching for games..."));

		mThread = std::thread(run, window, notification, SystemData::getGameFolders(), Settings::RemoveMultiDiskContent());
	}

	void reload(Window* window)
	{
		if (!Settings::ParseGamelistOnly() && !FolderListings::isReady())
		{
			start(window);
			return;
		}

		FolderListings::Use listings;
		GuiMenu::updateGameLists(window, false);
	}

	void stop()
	{
		mCancelled = true;
		if (mThread.joinable())
			mThread.detach();
	}
}
