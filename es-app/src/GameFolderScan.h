#pragma once
#ifndef ES_APP_GAME_FOLDER_SCAN_H
#define ES_APP_GAME_FOLDER_SCAN_H

class Window;

namespace GameFolderScan
{
	void start(Window* window);
	void reload(Window* window);
	void stop();
}

#endif // ES_APP_GAME_FOLDER_SCAN_H
