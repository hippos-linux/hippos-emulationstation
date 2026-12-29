#pragma once
#ifndef ES_APP_GAME_FOLDER_SCAN_H
#define ES_APP_GAME_FOLDER_SCAN_H

#include <functional>
#include <string>
#include <vector>

class Window;
struct GameFolder;

namespace GameFolderScan
{
	typedef std::function<void(const std::string& systemName, float progress)> ProgressCallback;

	void read(const std::vector<GameFolder>& systems, const ProgressCallback& showProgress);
	void start(Window* window);
	void update(Window* window);
	void reload(Window* window);
	void stop();
}

#endif // ES_APP_GAME_FOLDER_SCAN_H
