#ifndef _FILESYSTEM_H
#define _FILESYSTEM_H

/*** Class for the virtual filesystem ***/

#include "file.h"

class FileSystem : public Singleton<FileSystem>
{
	friend class Singleton<FileSystem>;

public:
	enum FileMode
	{
		FM_READ,
		FM_WRITE,
		FM_TEST,
		FM_LIST,
		FM_DELETE
	};

	void closeFile(File* p_file);
	std::string evalPath(const std::string& path) const;
	std::string getAppHomeDirectory() const;

	// The folder the game sits in, with the shipped levels, campaigns and
	// skins; absolute and with a trailing slash. Absolute because main.cpp
	// mounts data.zip as the current directory, and a relative path would be
	// resolved inside the archive. Captured once at startup, since a file
	// dialog under Windows can change the working directory.
	const std::string& getGameDirectory() const { return gameDirectory; }

	// Where a content file really is: the game folder first, so that a stale
	// copy in the user directory cannot shadow the shipped one, then the user
	// directory - which is also the answer where neither has it. A player's
	// file (getPlayerFiles) is looked for the other way round.
	std::string resolveContentPath(const std::string& relative) const;

	// Does this file belong to the game - shipped and not a player's file?
	// The one answer to "undeletable", "un-overwritable" and "no editor may
	// save under this name".
	bool isShippedContent(const std::string& relative);

	// Files that ship with the game but belong to the player; the game
	// folder's copy is only a template. The list ends with a null pointer, and
	// copyOnFirstStart says whether main.cpp copies the file over once.
	struct PlayerFile
	{
		const char* p_path;
		bool copyOnFirstStart;
	};
	static const PlayerFile* getPlayerFiles();
	bool belongsToPlayer(const std::string& relative) const;

	// Is this one of the archives every installation has, by its path in the
	// game folder? By name and not by the disk, unlike isShippedContent(): the
	// one that is missing is the one to ask about.
	bool isGameArchive(const std::string& relative) const;
	std::string getCurrentDir() const;
	std::string getPathDirectory(const std::string& path) const;
	std::string getPathFilename(const std::string& path) const;
	File* openFile(const std::string& filename, FileMode mode = FM_READ);
	bool fileExists(const std::string& filename);
	bool deleteFile(const std::string& filename);
	bool copyFile(const std::string& source, const std::string& dest);

	// A rename where the platform can do one, which is atomic and what a save
	// swapping a side file into place wants; otherwise a copy and a delete.
	// It cannot across a mount (the browser stages an upload outside the home
	// directory's filesystem) nor for a member inside an archive.
	bool renameFile(const std::string& source, const std::string& dest);
	bool createDirectory(const std::string& directory);
	bool deleteDirectory(const std::string& directory);
	std::string readStringFromFile(const std::string& filename);
	// A text written in UTF-8 as the game holds text, in Latin-1: what
	// languages.txt and the changelog are read with. A byte order mark at the
	// start goes, and a character Latin-1 has no byte for becomes a '?'.
	std::string readTextFromFile(const std::string& filename);
	bool writeStringToFile(const std::string& text, const std::string& filename);
	void popCurrentDir();
	void pushCurrentDir(const std::string& dir);
	void convertPath(const std::string& path, std::string& filePath, std::string& objectName, std::string& password) const;
	std::string evalRelativePath(const std::string& path, const std::string& basePath) const;
	bool isAbsolutePath(const std::string& path) const;
	std::list<std::string> listDirectory(const std::string& directory);

	// A name of the game's as the platform's file functions take it, and a
	// name or path the platform gave - a listing, a file dialog - as the
	// game's. The game's text is Latin-1; where the platform takes every name
	// as UTF-8 (namesAreUtf8) the two convert, name by name, and elsewhere
	// the bytes go as they are. Every path this class, the file dialogs
	// (transfer.cpp) and the browser's transfer code (web_transfer.cpp) hand
	// on passes platformName(), and every name or path they are given back
	// passes gameName(). The files opened elsewhere - the config, the log, a
	// video, the test hooks' - are named by the game, in ASCII, inside the
	// game folder or the user directory, which platformName() leaves as the
	// platform gave them.
	static std::string platformName(const std::string& name);
	static std::string gameName(const std::string& name);
	// Whether the platform takes names as UTF-8: the browser always, Windows
	// where its code page is UTF-8 - an option in its region settings - and
	// Linux never.
	static bool namesAreUtf8();
	// Latin-1 to UTF-8, a byte a character: what platformName() makes of a
	// name in the browser unless it is one gameName() left as it was, and
	// how a name that leaves the browser's file system - a download - is to
	// read, as the game shows it.
	static std::string latin1ToUtf8(const std::string& text);

private:
	FileSystem();
	~FileSystem();

	// The user directory as getAppHomeDirectory() answers it, found once.
	std::string findHomeDirectory() const;

	std::stack<std::string> dirStack;
	std::string gameDirectory;
	std::string homeDirectory;
	uint primes[256];
};

#endif