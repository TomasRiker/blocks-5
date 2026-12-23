// record.cpp - makes the released blocks5.exe 1.1.2 step a level and write down
// what changes in it, in the words of TestHooks::logicLog(). record.sh builds
// it and puts it beside the program, as two of the libraries that loads.
//
// The program is the one in blocks-5-1.1.2-setup.exe and no other: every number
// below is an address or an offset in it, read out of its machine code. It was
// built with Visual C++ 2013, whose std::string, std::vector and calling
// conventions these are.

#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#define EXPORT extern "C" __declspec(dllexport)
#define THISCALL __attribute__((thiscall))

// As wininet.dll: there is no website to ask for an update.
EXPORT void* WINAPI InternetOpenA(const char*, DWORD, const char*, const char*, DWORD) { return 0; }
EXPORT void* WINAPI InternetOpenUrlA(void*, const char*, const char*, DWORD, DWORD, DWORD_PTR) { return 0; }
EXPORT BOOL WINAPI InternetReadFile(void*, void*, DWORD, DWORD* p_read) { if(p_read) *p_read = 0; return FALSE; }
EXPORT BOOL WINAPI InternetCloseHandle(void*) { return TRUE; }

// As OpenAL32.dll: a device that plays nothing, since Wine may have none and the
// game doesn't start without. Its sources never stop: the game deletes a sound
// that did, also one that something still holds on to.
EXPORT void* alcOpenDevice(const char*) { return reinterpret_cast<void*>(1); }
EXPORT char alcCloseDevice(void*) { return 1; }
EXPORT void* alcCreateContext(void*, const int*) { return reinterpret_cast<void*>(1); }
EXPORT void alcDestroyContext(void*) {}
EXPORT char alcMakeContextCurrent(void*) { return 1; }
EXPORT void alcSuspendContext(void*) {}
EXPORT void alcProcessContext(void*) {}
EXPORT int alcGetError(void*) { return 0; }
EXPORT const char* alcGetString(void*, int) { return "none\0"; }
EXPORT void alcGetIntegerv(void*, int, int n, int* p_values) { while(n-- > 0) p_values[n] = 0; }
EXPORT void* alcCaptureOpenDevice(const char*, unsigned, int, int) { return 0; }
EXPORT char alcCaptureCloseDevice(void*) { return 1; }
EXPORT void alcCaptureStart(void*) {}
EXPORT void alcCaptureStop(void*) {}
EXPORT void alcCaptureSamples(void*, void*, int) {}
static void giveNames(int n, unsigned* p_names) { static unsigned last = 0; while(n-- > 0) *p_names++ = ++last; }
EXPORT int alGetError() { return 0; }
EXPORT void alGenBuffers(int n, unsigned* p_names) { giveNames(n, p_names); }
EXPORT void alDeleteBuffers(int, const unsigned*) {}
EXPORT void alBufferData(unsigned, int, const void*, int, int) {}
EXPORT void alGenSources(int n, unsigned* p_names) { giveNames(n, p_names); }
EXPORT void alDeleteSources(int, const unsigned*) {}
EXPORT void alSourcei(unsigned, int, int) {}
EXPORT void alSourcef(unsigned, int, float) {}
EXPORT void alGetSourcei(unsigned, int name, int* p_value) { *p_value = name == 0x1010 ? 0x1012 : 0; }
EXPORT void alSourcePlay(unsigned) {}
EXPORT void alSourceStop(unsigned) {}
EXPORT void alSourcePause(unsigned) {}
EXPORT void alSourceQueueBuffers(unsigned, int, const unsigned*) {}
EXPORT void alSourceUnqueueBuffers(unsigned, int, unsigned*) {}

// ---------------------------------------------------------------- the program

typedef unsigned int u32;

template<class T> static T& at(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }

struct OldString
{
	union { char small[16]; const char* p_large; };
	u32 length, capacity;
	const char* text() const { return capacity >= 16 ? p_large : small; }
};

static void patch(u32 address, const void* p_data, int size)
{
	DWORD old;
	VirtualProtect(reinterpret_cast<void*>(address), size, PAGE_EXECUTE_READWRITE, &old);
	memcpy(reinterpret_cast<void*>(address), p_data, size);
}

static void patchJump(u32 address, void* p_function)
{
	unsigned char jump[5] = {0xE9};
	*reinterpret_cast<int*>(jump + 1) = static_cast<int>(reinterpret_cast<u32>(p_function) - address - 5);
	patch(address, jump, 5);
}

static void* newLevel() { return reinterpret_cast<void* (THISCALL*)(void*)>(0x44a340)(calloc(1, 0x388)); }
static bool load(void* p_level, const OldString& filename) { return reinterpret_cast<bool (THISCALL*)(void*, const OldString*, int)>(0x44a7e0)(p_level, &filename, 0); }
static void update(void* p_level) { reinterpret_cast<void (THISCALL*)(void*)>(0x448c00)(p_level); }

// The sort of the objects, which 1.1.2 did where it painted a level and so
// before every tick. The compiler gave that function a convention of its own.
static void sortObjects(void* p_level)
{
	void* p_begin = at<void*>(p_level, 0x2C0);
	void* p_end = at<void*>(p_level, 0x2C4);
	int n = (static_cast<char*>(p_end) - static_cast<char*>(p_begin)) / 4;
	__asm__ __volatile__("pushl $0\n\tpushl %2\n\tmovl $0x41b000, %%eax\n\tcall *%%eax\n\taddl $8, %%esp"
						 : "+c"(p_begin), "+d"(p_end), "+S"(n) : : "eax", "memory", "cc");
}

// The log knows an object by its address (1.1.2 numbers them all over again for
// every batch), so nothing may move into the place of one that is gone.
static void __cdecl dontDelete(void*) {}

// ---------------------------------------------------------------- Bob's keys

static std::set<std::string> tapped, released;
static bool THISCALL isActionDown(void*, const OldString* p_name) { return tapped.count(p_name->text()) != 0; }
static bool THISCALL wasActionReleased(void*, const OldString* p_name) { return released.count(p_name->text()) != 0; }

// ---------------------------------------------------------------- the log, as testhooks.cpp writes it

typedef std::map<std::string, std::string> State;

struct Sighting
{
	std::string type;
	int x, y;
	State state;
};

static std::string number(int n) { char s[16]; sprintf(s, "%d", n); return s; }
static std::string cellName(int x, int y) { return number(x) + "," + number(y); }

static void look(void* p_object, Sighting& s)
{
	s.type = at<OldString>(p_object, 0x2C).text();
	s.x = at<int>(p_object, 0x44);
	s.y = at<int>(p_object, 0x48);
	if(at<double>(p_object, 0xC8) != 0.0) s.state["teleporting"] = "1";
	if(at<double>(p_object, 0xE0) > 0.0) s.state["falling"] = "1";

	// Only what can change in play: the others never get into the log.
	const u32 flags = at<u32>(p_object, 0x60);
	if(s.type == "Arrow") s.state["dir"] = number(at<int>(p_object, 0x178) % 4);
	if(s.type == "Cannon") s.state["dir"] = number(at<int>(p_object, 0x17C));
	if(s.type == "Elevator") s.state["dir"] = number(at<int>(p_object, 0x178));
	if(s.type == "Barrage" || s.type == "Barrage2") s.state["up"] = number(at<bool>(p_object, 0x178));
	if(s.type == "E_Barrage") s.state["up"] = number(at<bool>(p_object, 0x198));
	if(s.type == "Player") s.state["active"] = number(at<bool>(p_object, 0x180));
	if(s.type == "Bomb" && !(flags & 0x2)) s.state["lit"] = "1";
	if(flags & 0x100000)
		for(void** pp_pin = at<void**>(p_object, 0x18C); pp_pin != at<void**>(p_object, 0x190); pp_pin++)
			s.state["out"] += number(at<int>(*pp_pin, 0x20));
}

static void lookAtLevel(void* p_level, State& state)
{
	state["diamonds"] = number(at<int>(p_level, 0x300));
	state["electricity"] = number(at<bool>(p_level, 0x304));
	state["night"] = number(at<bool>(p_level, 0x305));
	state["finished"] = number(at<bool>(p_level, 8));
	const u32* p_tiles = at<u32*>(p_level, 0x270);
	for(int y = 0; y < 25; y++)
		for(int x = 0; x < 40; x++) state["tile " + cellName(x, y)] = number(p_tiles[(25 + y) * 40 + x] & 0xFF);
}

// The sparks the teleports threw in the last tick. In 1.1.2 they share a list
// with everything else that flies about, but only they turn from blue to yellow.
static int countNewSparks(void* p_level)
{
	int n = 0;
	void* const p_end = at<void*>(at<void*>(p_level, 0x2EC), 4);
	for(void* p_node = at<void*>(p_end, 0); p_node != p_end; p_node = at<void*>(p_node, 0))
		if(at<int>(p_node, 48) == 59 && at<float>(p_node, 68) > 0.0f && at<float>(p_node, 76) < 0.0f) n++;
	return n;
}

static void addChanges(const std::string& of, const State& before, const State& now, std::vector<std::string>& changes)
{
	for(State::const_iterator i = now.begin(); i != now.end(); ++i)
	{
		const State::const_iterator old = before.find(i->first);
		if(old == before.end() || old->second != i->second) changes.push_back(of + i->first + "=" + i->second);
	}
	for(State::const_iterator i = before.begin(); i != before.end(); ++i)
		if(!now.count(i->first)) changes.push_back(of + i->first + "=0");
}

static void record(const std::string& levelFilename, const std::string& keysFilename, int numTicks, FILE* p_log)
{
	std::map<int, std::set<std::string> > taps;
	std::ifstream keys(keysFilename.c_str());
	for(std::string line; std::getline(keys, line); )
	{
		std::istringstream words(line);
		int tick;
		if(!(words >> tick)) continue;
		for(std::string action; words >> action; ) taps[tick].insert(action);
	}

	OldString filename;
	filename.p_large = levelFilename.c_str();
	filename.length = levelFilename.length();
	filename.capacity = std::max<u32>(filename.length, 16);
	void* p_level = newLevel();
	if(!load(p_level, filename)) { fprintf(p_log, "cannot load the level\n"); return; }
	sortObjects(p_level);

	int numSparks = 0;
	std::map<u32, Sighting> before;
	State levelBefore;
	for(int tick = -1; tick < numTicks; tick++)
	{
		if(tick >= 0)
		{
			released = taps[tick - 1];
			tapped = taps[tick];
			update(p_level);
			sortObjects(p_level);
			numSparks += countNewSparks(p_level);
		}

		std::map<u32, Sighting> now;
		for(void** pp = at<void**>(p_level, 0x2C0); pp != at<void**>(p_level, 0x2C4); pp++)
			if(at<double>(*pp, 0x70) == 1.0) look(*pp, now[reinterpret_cast<u32>(*pp)]);
		State levelNow;
		lookAtLevel(p_level, levelNow);

		if(tick >= 0)
		{
			std::vector<std::string> changes;
			for(std::map<u32, Sighting>::const_iterator i = now.begin(); i != now.end(); ++i)
			{
				const std::map<u32, Sighting>::const_iterator old = before.find(i->first);
				const Sighting& s = i->second;
				const std::string cell(cellName(s.x, s.y));
				if(old == before.end()) { changes.push_back("+" + s.type + " " + cell); continue; }
				const std::string oldCell(cellName(old->second.x, old->second.y));
				if(oldCell != cell) changes.push_back(s.type + " " + oldCell + ">" + cell);
				addChanges(s.type + " " + cell + " ", old->second.state, s.state, changes);
			}
			for(std::map<u32, Sighting>::const_iterator i = before.begin(); i != before.end(); ++i)
				if(!now.count(i->first)) changes.push_back("-" + i->second.type + " " + cellName(i->second.x, i->second.y));
			addChanges("", levelBefore, levelNow, changes);
			std::sort(changes.begin(), changes.end());
			for(size_t i = 0; i < changes.size(); i++)
				fprintf(p_log, "%s%s", i ? "; " : (number(tick) + ": ").c_str(), changes[i].c_str());
			if(!changes.empty()) fprintf(p_log, "\n");
		}
		before.swap(now);
		levelBefore.swap(levelNow);
	}
	fprintf(p_log, "%d: end, %d sparks\n", numTicks, numSparks);
}

// In the place of the loading screen's update: B5_RECORD names a list with four
// lines to a level - the ticks, the level, Bob's keys and where the log goes.
static void THISCALL recordAll(void*)
{
	std::ifstream list(getenv("B5_RECORD"));
	std::string ticks, level, keys, log;
	while(std::getline(list, ticks) && std::getline(list, level) && std::getline(list, keys) && std::getline(list, log))
	{
		FILE* p_log = fopen(log.c_str(), "wb");
		record(level, keys, atoi(ticks.c_str()), p_log);
		fclose(p_log);
	}
	TerminateProcess(GetCurrentProcess(), 0);
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void*)
{
	// Loaded twice, under two names, and once is enough.
	static const char NAME[] = "B5_RECORD_READY";
	if(reason != DLL_PROCESS_ATTACH || !getenv("B5_RECORD") || GetEnvironmentVariableA(NAME, 0, 0)) return TRUE;
	SetEnvironmentVariableA(NAME, "1");

	const void* p_update = reinterpret_cast<const void*>(recordAll);
	patch(0x4a1368, &p_update, 4);
	const void* p_delete = reinterpret_cast<const void*>(dontDelete);
	patch(0x49e23c, &p_delete, 4);
	patchJump(0x47b410, reinterpret_cast<void*>(isActionDown));
	patchJump(0x47f900, reinterpret_cast<void*>(isActionDown));       // wasActionPressed
	patchJump(0x47b450, reinterpret_cast<void*>(wasActionReleased));
	const unsigned char noSound[] = {0x31, 0xC0, 0xC2, 0x18, 0x00};    // Engine::playSound: return 0
	patch(0x47f9b0, noSound, 5);
	return TRUE;
}
