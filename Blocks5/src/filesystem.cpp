#include "pch.h"
#include "filesystem.h"
#include "fatalerror.h"
#include "file_real.h"
#include "file_archived.h"
#include <new>

#ifdef _WIN32
#include <Shlobj.h>
#endif
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#endif

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
namespace
{
	// Windows starts a double-clicked program in the program's own folder, a
	// Linux desktop in the player's home folder.
	bool enterProgramFolder()
	{
		char path[1024] = "";
		if(::readlink("/proc/self/exe", path, sizeof(path) - 1) <= 0) return false;
		const std::string folder(path, strrchr(path, '/') + 1);
		return ::access((folder + "data.zip").c_str(), F_OK) == 0 && ::chdir(folder.c_str()) == 0;
	}
}
#endif

FileSystem::FileSystem()
{
	// compute the first 256 prime numbers for decrypting passwords
	generatePrimes(primes, 256);

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
	// A working tree has the program outside the game folder and starts it
	// inside. Where this finds no data.zip either, main() reports it missing.
	if(::access("data.zip", F_OK) != 0) enterProgramFolder();
#endif

	// The working directory at startup is the game folder, since the game
	// opens data.zip relative to it; captured while that is still true.
	char path[1024] = "";
#ifdef _WIN32
	if(!GetCurrentDirectoryA(sizeof(path), path)) path[0] = 0;
#else
	if(!::getcwd(path, sizeof(path))) path[0] = 0;
#endif
	gameDirectory = path;
	for(std::string::iterator i = gameDirectory.begin(); i != gameDirectory.end(); ++i)
	{
		if(*i == '\\') *i = '/';
	}
	if(gameDirectory.empty() || gameDirectory[gameDirectory.length() - 1] != '/') gameDirectory += '/';

	homeDirectory = findHomeDirectory();
}

namespace
{
	// Files that ship with the game but belong to the player: examples to
	// change and save, readmes about the player's folders. They are looked for
	// in the user directory first and never count as shipped - the two go
	// together, or a save could never be read back. Written out, because a
	// working tree holds the forty-two campaign sources beside the examples.
	// Only the readmes are copied on the first start, since nothing in the
	// game reads them; an example stays the newest shipped one until the
	// player saves their own.
	const FileSystem::PlayerFile p_playerFiles[] =
	{
		{ "levels/example01.xml",        false },
		{ "levels/example02.xml",        false },
		{ "levels/readme.txt",           true  },
		{ "levels/campaigns/readme.txt", true  },
		{ "levels/skins/readme.txt",     true  },
		{ "screenshots/readme.txt",      true  },
		{ "videos/readme.txt",           true  },
		{ 0,                             false }
	};

	// The archives every installation has. data.zip goes by the relative path
	// under which main() pushes it.
	const char* const p_gameArchives[] =
	{
		"data.zip",
		"levels/campaigns/blocks.zip",
		"levels/skins/blocks_01.zip",
		"levels/skins/blocks_02.zip",
		"levels/skins/blocks_03.zip",
		"levels/skins/blocks_04.zip",
		"levels/skins/space.zip",
		0
	};
}

const FileSystem::PlayerFile* FileSystem::getPlayerFiles()
{
	return p_playerFiles;
}

bool FileSystem::belongsToPlayer(const std::string& relative) const
{
	// Case-insensitive, as the file system under Windows is.
	for(const PlayerFile* p_file = p_playerFiles; p_file->p_path; p_file++)
	{
		if(equalsNoCase(relative.c_str(), p_file->p_path)) return true;
	}
	return false;
}

std::string FileSystem::resolveContentPath(const std::string& relative) const
{
	// fileExists() opens a file and so is not const, but it is still only a
	// question.
	FileSystem* p_this = const_cast<FileSystem*>(this);
	const std::string own(getAppHomeDirectory() + relative);

	// A player's file: the game folder's copy stands in only while the player
	// has none of their own.
	if(belongsToPlayer(relative) && p_this->fileExists(own)) return own;

	const std::string shipped(gameDirectory + relative);
	if(p_this->fileExists(shipped)) return shipped;
	return own;
}

bool FileSystem::isShippedContent(const std::string& relative)
{
	if(belongsToPlayer(relative)) return false;
	return fileExists(gameDirectory + relative);
}

bool FileSystem::isGameArchive(const std::string& relative) const
{
	for(const char* const* pp_archive = p_gameArchives; *pp_archive; pp_archive++)
	{
		if(relative == *pp_archive) return true;
	}
	return false;
}

FileSystem::~FileSystem()
{
}

void FileSystem::closeFile(File* p_file)
{
	delete p_file;
}

std::string FileSystem::evalPath(const std::string& path) const
{
	std::string result = evalRelativePath(path, isAbsolutePath(path) ? "" : getCurrentDir());

	// Unify the slashes and remove doubled ones - but not a leading pair,
	// which is a network path under Windows (\\server\share, where a
	// redirected Documents folder can lie) rather than a doubling.
	std::string clean;
	bool slash = false;
	for(uint i = 0; i < result.length(); i++)
	{
		if(result[i] == '/' || result[i] == '\\')
		{
			result[i] = '/';
			if(slash && i > 1) continue;
			slash = true;
		}
		else slash = false;
		clean += result[i];
	}

	return clean;
}

std::string FileSystem::getAppHomeDirectory() const
{
	return homeDirectory;
}

std::string FileSystem::findHomeDirectory() const
{
#ifdef _WIN32
	// MAX_PATH is the size the call is specified for. Without a Documents
	// folder, a folder beside the game, as under Linux without HOME - and
	// S_OK is the test, not SUCCEEDED: the ANSI call answers a folder that
	// does not exist with S_FALSE, a success code.
	char path[MAX_PATH];
	if(SHGetFolderPathA(NULL, CSIDL_MYDOCUMENTS, 0, 0, path) != S_OK) return gameDirectory + "Blocks 5/";
	return std::string(path) + "/Blocks 5/";
#elif defined(__EMSCRIPTEN__)
	// Mounted by the page as IDBFS, so that saved games and the player's own
	// levels survive a reload.
	return "/blocks5_home/";
#else
	// The XDG Base Directory Specification: $XDG_DATA_HOME, or where that is
	// not set, $HOME/.local/share. Lowercase and without a space, because here
	// the name is a path component and not a title shown in a file manager.
	// A relative one is to be ignored, the specification says, and here it
	// would do harm: once main() has mounted data.zip as the current
	// directory, every relative path is resolved inside the archive, and the
	// player's files would be written into it.
	if(const char* p_xdg = ::getenv("XDG_DATA_HOME"))
	{
		if(*p_xdg == '/') return std::string(p_xdg) + "/blocks5/";
	}
	if(const char* p_home = ::getenv("HOME"))
	{
		if(*p_home == '/') return std::string(p_home) + "/.local/share/blocks5/";
	}
	// Without a usable HOME, a folder beside the game, and absolute for the
	// same reason.
	return gameDirectory + "blocks5_home/";
#endif
}

std::string FileSystem::getCurrentDir() const
{
	if(dirStack.empty()) return "";
	else return dirStack.top();
}

// Both split the path at the last slash.
std::string FileSystem::getPathDirectory(const std::string& path) const
{
	const size_t slash = path.find_last_of('/');
	if(slash == std::string::npos) return "";
	return path.substr(0, slash);
}

std::string FileSystem::getPathFilename(const std::string& path) const
{
	const size_t slash = path.find_last_of('/');
	if(slash == std::string::npos) return path;
	return path.substr(slash + 1);
}

namespace
{
	// The characters of UTF-8 text, or false for bytes that are no UTF-8.
	bool decodeUtf8(const std::string& text, std::vector<uint>& codes)
	{
		codes.clear();
		for(size_t i = 0; i < text.length();)
		{
			const uint lead = static_cast<unsigned char>(text[i]);
			size_t length = 1;
			uint code = lead;
			if(lead >= 0xC2 && lead <= 0xDF) { length = 2; code = lead & 0x1F; }
			else if(lead >= 0xE0 && lead <= 0xEF) { length = 3; code = lead & 0x0F; }
			else if(lead >= 0xF0 && lead <= 0xF4) { length = 4; code = lead & 0x07; }
			else if(lead >= 0x80) return false;
			if(i + length > text.length()) return false;
			for(size_t j = 1; j < length; j++)
			{
				const uint next = static_cast<unsigned char>(text[i + j]);
				if((next & 0xC0) != 0x80) return false;
				code = (code << 6) | (next & 0x3F);
			}
			// The shortest form only, which is all UTF-8 allows, and no
			// half of a UTF-16 surrogate pair, which the browser and Windows
			// decode to U+FFFD.
			if((length == 3 && (code < 0x800 || (code >= 0xD800 && code <= 0xDFFF))) ||
			   (length == 4 && (code < 0x10000 || code > 0x10FFFF)))
				return false;
			codes.push_back(code);
			i += length;
		}
		return true;
	}

	bool beyondLatin1(const std::vector<uint>& codes)
	{
		for(size_t i = 0; i < codes.size(); i++)
		{
			if(codes[i] > 0xFF) return true;
		}
		return false;
	}

	// One name of a path, between its slashes, as platformName() takes it.
	std::string componentToPlatform(const std::string& name)
	{
		std::vector<uint> codes;
		if(decodeUtf8(name, codes) && beyondLatin1(codes)) return name;
		return FileSystem::latin1ToUtf8(name);
	}

	// And as gameName() takes it: a character Latin-1 has no byte for leaves
	// the name as it came, so that platformName() finds the file by it again.
	std::string componentToGame(const std::string& name)
	{
		std::vector<uint> codes;
		if(!decodeUtf8(name, codes) || beyondLatin1(codes)) return name;

		std::string converted;
		for(size_t i = 0; i < codes.size(); i++) converted += static_cast<char>(codes[i]);
		return converted;
	}

	bool isSeparator(char c)
	{
#ifdef _WIN32
		return c == '/' || c == '\\';
#else
		return c == '/';
#endif
	}

	// Name by name, so that a folder is the same folder whatever follows it;
	// the separators stay as they stand.
	std::string eachName(const std::string& path, std::string (*convert)(const std::string&))
	{
		std::string converted;
		size_t start = 0;
		for(size_t i = 0; i <= path.length(); i++)
		{
			if(i < path.length() && !isSeparator(path[i])) continue;
			converted += convert(path.substr(start, i - start));
			if(i < path.length()) converted += path[i];
			start = i + 1;
		}
		return converted;
	}

	// How long a start of the path is that names the folder, either slash
	// matching either, since evalPath() turns a backslash Windows handed over
	// into a slash; 0 where it does not start with it.
	size_t startsWithFolder(const std::string& path, const std::string& folder)
	{
		if(folder.empty() || path.length() < folder.length()) return 0;
		for(size_t i = 0; i < folder.length(); i++)
		{
			if(path[i] != folder[i] && !(isSeparator(path[i]) && isSeparator(folder[i]))) return 0;
		}
		return folder.length();
	}

#ifdef __EMSCRIPTEN__
	// Over 255 bytes, a name is kept by the browser's file system but cut
	// short in every listing of it - getdents64 hands out 256 bytes with the
	// end - so that no list of the game's would find it again. Linux refuses
	// such a name at the open; in the browser the game does.
	bool tooLongToList(const std::string& platformPath)
	{
		const size_t slash = platformPath.rfind('/');
		return platformPath.length() - (slash == std::string::npos ? 0 : slash + 1) > 255;
	}
#endif
}

bool FileSystem::namesAreUtf8()
{
#if defined(__EMSCRIPTEN__)
	return true;
#elif defined(_WIN32)
	// "Beta: Use Unicode UTF-8 for worldwide language support" in Windows'
	// region settings makes UTF-8 the code page, in which the ANSI calls
	// this game makes take every name.
	static const bool utf8 = GetACP() == CP_UTF8;
	return utf8;
#elif defined(BLOCKS5_TEST_HOOKS)
	// So that dialogs.sh can try under Linux what only Windows does.
	static const bool utf8 = ::getenv("B5_UTF8_NAMES") != 0;
	return utf8;
#else
	// A name under Linux is the bytes the game wrote, and a file it saved
	// before would not be found under a converted name.
	return false;
#endif
}

std::string FileSystem::latin1ToUtf8(const std::string& text)
{
	std::string converted;
	for(size_t i = 0; i < text.length(); i++)
	{
		const uint c = static_cast<unsigned char>(text[i]);
		if(c < 0x80) converted += static_cast<char>(c);
		else
		{
			converted += static_cast<char>(0xC0 | (c >> 6));
			converted += static_cast<char>(0x80 | (c & 0x3F));
		}
	}
	return converted;
}

std::string FileSystem::platformName(const std::string& name)
{
	if(!namesAreUtf8()) return name;

	// UTF-8 with a character beyond Latin-1 is a name gameName() left as the
	// platform listed it, and goes back unchanged: its file system can hold
	// names the game's Latin-1 has no letters for - "B", U+FFFD, "r" among
	// them - and the game must be able to open what it listed. A name typed
	// in the game is such UTF-8 only where its letters beyond ASCII all
	// happen to make UTF-8 and one of them a character beyond Latin-1, as
	// "\xD6\xB0" does; it goes and comes back unchanged as well, under a name
	// no converted name can be.
	//
	// The game folder and the user directory are the platform's own words for
	// them, already in its encoding - a Documents folder in a user folder
	// named after the player - and the game builds every path of its own on
	// one of them, so what a path starts with of them goes on as it stands.
	const FileSystem& fs = inst();
	const size_t keep = max(startsWithFolder(name, fs.gameDirectory), startsWithFolder(name, fs.homeDirectory));
	return name.substr(0, keep) + eachName(name.substr(keep), componentToPlatform);
}

std::string FileSystem::gameName(const std::string& name)
{
	if(!namesAreUtf8()) return name;
	return eachName(name, componentToGame);
}

File* FileSystem::openFile(const std::string& filename,
						   FileMode mode)
{
	// examine the file path
	std::string filePath, objectName, password;
	convertPath(evalPath(filename), filePath, objectName, password);

	// A normal file or an archive object? A member's name stays the game's:
	// the archive keeps its bytes, and no file system ever sees it.
	File* p_file = 0;
	if(!filePath.empty())
	{
		const std::string platform(platformName(filePath));
#ifdef __EMSCRIPTEN__
		if(mode == FM_WRITE && tooLongToList(platform))
		{
			printfLog("+ ERROR: \"%s\" is a name too long to list; not written.\n", filePath.c_str());
			return 0;
		}
#endif
		if(objectName.empty()) p_file = new File_Real(platform, mode);
		else p_file = new File_Archived(platform, objectName, password, mode);
	}

	// Did an error occur? Nothing is constructed where convertPath() gives an
	// empty filePath - an empty path, but only before main() pushes data.zip:
	// after that an empty path is the current directory, data.zip itself.
	if(!p_file) return 0;

	// What the game reads out of its own archives is there, unless the
	// installation is broken: what need not be there is looked for with
	// fileExists(). To go on without it would end in a crash, now or in the
	// middle of a level. The one name that comes from outside is that of a
	// "blocks:" track, which anybody's level can get wrong.
	const int error = p_file->getError();
	if(mode == FM_READ && !objectName.empty() && (error || p_file->isDamaged()))
	{
		const bool inGameFolder = filePath.compare(0, gameDirectory.length(), gameDirectory) == 0;
		const std::string archive(inGameFolder ? filePath.substr(gameDirectory.length()) : filePath);
		const bool wrongName = error == File_Archived::NO_SUCH_MEMBER && archive != "data.zip";
		if(isGameArchive(archive) && !wrongName) missingFileError(archive + "/" + objectName);
	}

	if(error)
	{
		closeFile(p_file);
		return 0;
	}
	else return p_file;
}

bool FileSystem::fileExists(const std::string& filename)
{
	File* p_file = openFile(filename, FM_TEST);
	if(p_file)
	{
		closeFile(p_file);
		return true;
	}
	else return false;
}

bool FileSystem::deleteFile(const std::string& filename)
{
	File* p_file = openFile(filename, FM_DELETE);
	if(p_file)
	{
		closeFile(p_file);
		return true;
	}
	else return false;
}

bool FileSystem::copyFile(const std::string& source,
						  const std::string& dest)
{
	File* p_source = openFile(source, FM_READ);
	if(!p_source) return false;
	uint size = p_source->getSize();
	char* p_buffer = new char[size];
	uint numBytesRead = p_source->read(p_buffer, size);
	closeFile(p_source);

	if(numBytesRead != size)
	{
		delete[] p_buffer;
		return false;
	}

	File* p_dest = openFile(dest, FM_WRITE);
	if(!p_dest)
	{
		delete[] p_buffer;
		return false;
	}

	// finish() and not only the write: a member of an archive is compressed
	// and written there, and a plain file reaches the disk there.
	const uint numBytesWritten = p_dest->write(p_buffer, size);
	const bool finished = p_dest->finish();
	closeFile(p_dest);
	delete[] p_buffer;

	return finished && numBytesWritten == size;
}

bool FileSystem::renameFile(const std::string& source,
							const std::string& dest)
{
	// Both plain files? An archive member has no name on the disk for
	// rename() to move.
	std::string sourcePath, sourceObject, sourcePassword;
	std::string destPath, destObject, destPassword;
	convertPath(evalPath(source), sourcePath, sourceObject, sourcePassword);
	convertPath(evalPath(dest), destPath, destObject, destPassword);

	if(!sourcePath.empty() && sourceObject.empty() &&
	   !destPath.empty() && destObject.empty())
	{
		// The destination is replaced in one step and never deleted first,
		// which would open a window in which neither name exists: rename()
		// does that under POSIX, and under Windows, whose rename() refuses an
		// existing destination, MoveFileEx.
#ifdef _WIN32
		if(MoveFileExA(platformName(sourcePath).c_str(), platformName(destPath).c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
#else
		const std::string to(platformName(destPath));
#ifdef __EMSCRIPTEN__
		// Nor moved to such a name (openFile).
		if(tooLongToList(to))
		{
			printfLog("+ ERROR: \"%s\" is a name too long to list; not written.\n", destPath.c_str());
			return false;
		}
#endif
		if(rename(platformName(sourcePath).c_str(), to.c_str()) == 0) return true;
#endif
	}

	// The copy has to be complete before the original goes, or a failure
	// halfway would leave neither.
	if(!copyFile(source, dest)) return false;
	return deleteFile(source);
}

bool FileSystem::createDirectory(const std::string& directory)
{
	const std::string platform(platformName(directory));
#ifdef _WIN32
	BOOL result = CreateDirectoryA(platform.c_str(), 0);
	if(!result && GetLastError() == ERROR_ALREADY_EXISTS) return true;
	else return result != 0;
#else
	// The parents along with it: under Windows the user directory lies in
	// "My Documents", which always exists, but under Linux even the "share"
	// of ~/.local/share may be missing.
	std::string path;
	for(size_t i = 0; i <= platform.length(); i++)
	{
		if(i == platform.length() || platform[i] == '/')
		{
			if(!path.empty() && ::mkdir(path.c_str(), 0755) != 0 && errno != EEXIST) return false;
		}
		if(i < platform.length()) path += platform[i];
	}
	return true;
#endif
}

bool FileSystem::deleteDirectory(const std::string& directory)
{
#ifdef _WIN32
	return RemoveDirectoryA(platformName(directory).c_str()) != 0;
#else
	return ::rmdir(platformName(directory).c_str()) == 0;
#endif
}

std::string FileSystem::readStringFromFile(const std::string& filename)
{
	File* p_file = openFile(filename, FM_READ);
	if(!p_file) return "";
	uint size = p_file->getSize();
	if(!size)
	{
		closeFile(p_file);
		return "";
	}
	// Without the memory the file reads as empty: nothing up the stack
	// catches a throwing allocation.
	char* p_buffer = new(std::nothrow) char[size + 1];
	if(!p_buffer)
	{
		printfLog("+ ERROR: No memory to read \"%s\" (%u bytes).\n", filename.c_str(), size);
		closeFile(p_file);
		return "";
	}
	const uint numBytesRead = p_file->read(p_buffer, size);
	p_buffer[min(size, numBytesRead)] = 0;
	const std::string text(p_buffer);
	delete[] p_buffer;
	closeFile(p_file);

	return text;
}

std::string FileSystem::readTextFromFile(const std::string& filename)
{
	std::string text(readStringFromFile(filename));
	if(text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);

	// Bytes that are no UTF-8 are taken for the Latin-1 an editor may have
	// saved the file in.
	std::vector<uint> codes;
	if(!decodeUtf8(text, codes))
	{
		printfLog("+ WARNING: \"%s\" is not UTF-8.\n", filename.c_str());
		return text;
	}

	text.clear();
	text.reserve(codes.size());
	for(size_t i = 0; i < codes.size(); i++) text += codes[i] <= 0xFF ? static_cast<char>(codes[i]) : '?';
	return text;
}

bool FileSystem::writeStringToFile(const std::string& text,
								   const std::string& filename)
{
	File* p_file = openFile(filename, FM_WRITE);
	if(!p_file) return false;
	const uint numBytesToWrite = static_cast<uint>(text.length());
	const uint numBytesWritten = p_file->write(text.c_str(), numBytesToWrite);
	bool r = p_file->finish();
	closeFile(p_file);
	return r && numBytesWritten == numBytesToWrite;
}

void FileSystem::popCurrentDir()
{
	if(!dirStack.empty()) dirStack.pop();
}

void FileSystem::pushCurrentDir(const std::string& dir)
{
	dirStack.push(evalPath(dir + "/"));
}

namespace
{
	// Asked of the disk itself: the virtual file system would read such a
	// path as an archive, which is the question being decided.
	bool isDirectoryOnDisk(const std::string& path)
	{
#ifdef _WIN32
		const DWORD attributes = GetFileAttributesA(FileSystem::platformName(path).c_str());
		return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
		struct stat info;
		return ::stat(FileSystem::platformName(path).c_str(), &info) == 0 && S_ISDIR(info.st_mode);
#endif
	}
}

void FileSystem::convertPath(const std::string& path,
							 std::string& filePath,
							 std::string& objectName,
							 std::string& password) const
{
	std::string temp(path);
	// i + 5 <= length, not i < length - 5, which underflows on a path shorter
	// than five characters; this form also tests the last position, so a path
	// ending exactly in ".zip/" is recognised. ".zip" in any case, since an
	// archive picked in a file dialog can be called CAMPAIGN.ZIP - but in any
	// other case than the game's own only where it is not a folder, or a
	// Windows domain profile such as "bob.ZIP" would turn the whole user
	// directory into an archive.
	for(uint i = 0; i + 5 <= temp.length(); i++)
	{
		if(!equalsNoCase(temp.substr(i, 4).c_str(), ".zip")) continue;
		if(temp.compare(i, 4, ".zip") != 0 && isDirectoryOnDisk(temp.substr(0, i + 4))) continue;
		const char marker = temp[i + 4];
		if(marker == '/')
		{
			// archived file
			filePath = temp.substr(0, i + 4);
			objectName = temp.substr(i + 5);
			password = "";
			return;
		}
		else if(marker == '<')
		{
			// archived file with a plaintext password
			for(uint j = i + 5; j < temp.length(); j++)
			{
				if(temp[j] == '>')
				{
					// Only "archive.zip<password>/member" is this syntax. An
					// imported file is named by whoever made it, and one like
					// "a.zip[1]" ends on the bracket with no member after it:
					// such a path is a plain name.
					if(j + 1 >= temp.length() || temp[j + 1] != '/') break;
					filePath = temp.substr(0, i + 4);
					objectName = temp.substr(j + 2);
					password = temp.substr(i + 5, j - (i + 5));
					return;
				}
			}
		}
		else if(marker == '[')
		{
			// archived file with an encrypted password
			for(uint j = i + 5; j < temp.length(); j++)
			{
				if(temp[j] == ']')
				{
					// as with the plaintext form above
					if(j + 1 >= temp.length() || temp[j + 1] != '/') break;
					filePath = temp.substr(0, i + 4);
					objectName = temp.substr(j + 2);

					// Text that decrypts to nothing leaves the password empty:
					// a member stored without one still opens, any other fails
					// as under a wrong password.
					decryptPassword(temp.substr(i + 5, j - (i + 5)), password, primes);
					return;
				}
			}
		}
	}

#ifdef WIN32
	for(uint i = 0; i < temp.length(); i++)
	{
		if(temp[i] == '/') temp[i] = '\\';
	}
#endif

	filePath = temp;
	objectName = "";
	password = "";
}

std::string FileSystem::evalRelativePath(const std::string& path,
										 const std::string& basePath) const
{
	std::string result = basePath;
	for(uint i = 0; i < path.length();)
	{
		if(i + 3 <= path.length() &&
		   path.substr(i, 3) == "../")
		{
			// go up one level in the directory tree
			if(result.length() <= 1) return "[INVALID]";
			char* p_temp = new char[result.length() + 1];
			strcpy(p_temp, result.c_str());
			uint j = static_cast<uint>(result.length() - 2);
			while(j && p_temp[j] != '/') j--;
			p_temp[j] = 0;
			result = p_temp;
			delete[] p_temp;
			result += '/';
			i += 3;
		}
		else if(i + 2 <= path.length() &&
				path.substr(i, 2) == "./")
		{
			// ignore it
			i += 2;
		}
		else
		{
			// append the character
			result += path[i];
			i++;
		}
	}

	return result;
}

bool FileSystem::isAbsolutePath(const std::string& path) const
{
	if(path.empty()) return false;
	else return path[0] == '/' || path[0] == '\\' || (path.length() >= 2 && path[1] == ':');
}

std::list<std::string> FileSystem::listDirectory(const std::string& directory)
{
	std::list<std::string> result;

	File* p_file = openFile(directory, FM_LIST);
	if(p_file)
	{
		result = p_file->listDirectory();
		closeFile(p_file);
	}

	return result;
}