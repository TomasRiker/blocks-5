#include "pch.h"
#include "updatecheck.h"

// Nothing at all in the browser; updatecheck.h says why.
#ifndef __EMSCRIPTEN__

#include "versionnumber.h"
#ifdef _WIN32
#include <wininet.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#endif

extern const char* p_localVersion;

namespace
{
	// The limit handed to each tool: to curl for the whole question, to wget
	// and WinINet for each step of it - the lookup, the connection, every
	// read - so only curl is sure to keep to it. The game gives up two seconds
	// later and kills what is still running; a curl given up on ends with its
	// own error first. Both count anew for the second try, the one over HTTP.
	const uint TIMEOUT_SECONDS = 10;
	const uint GIVE_UP_MS = (TIMEOUT_SECONDS + 2) * 1000;

	// An answer this long is no version number, whatever follows: three
	// groups of three digits and a line break fit in thirteen bytes.
	const size_t MAX_ANSWER = 16;

	UpdateCheck::State state = UpdateCheck::STATE_IDLE;
	std::string newVersion;
	uint startTicks = 0;

	// Whether the request running is the first of a check, the one over HTTPS.
	bool overHTTPS = false;

	// Empty for the game's own; see getVersion().
	std::string versionOverride;

	// The agent string tells the server log which version is asking, and on
	// which platform. How it begins must stay: over HTTP the website answers
	// only "Scherfgen-Software Blocks 5" and sends everybody else to HTTPS.
	std::string userAgent()
	{
#ifdef _WIN32
		const char* p_platform = "Windows";
#else
		const char* p_platform = "Linux";
#endif
		return std::string("Scherfgen-Software Blocks 5 (") + UpdateCheck::getVersion() + "; " + p_platform + ")";
	}

	// Where to ask, over HTTPS first. HTTP is for a system whose encryption is
	// too old for the website, such as a Windows 7 without updates. What it
	// answers could be forged on the way, and is no more than a number to
	// compare: the download page's address is the game's own, and HTTPS.
	std::string versionURL(bool https)
	{
#ifdef BLOCKS5_TEST_HOOKS
		// A server of the harness's own, which answers whatever a test needs:
		// a newer version, the same one, garbage, an error or nothing at all.
		// Without an address for the second try there is none, so that a test
		// never asks the website.
		const char* p_url = getenv("B5_UPDATE_URL");
		const char* p_httpURL = getenv("B5_UPDATE_HTTP_URL");
		if(p_url && *p_url) return https ? p_url : p_httpURL ? p_httpURL : "";
#endif
		return https ? "https://www.david-scherfgen.de/stuff/blocks-5/version.txt"
					 : "http://www.david-scherfgen.de/stuff/blocks-5/version.txt";
	}

	// The text without whitespace around it, nor the byte order mark an
	// editor saving the file as UTF-8 may put in front.
	std::string trimmed(const std::string& text)
	{
		size_t first = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
		size_t last = text.length();
		while(first < last && isspace(static_cast<unsigned char>(text[first]))) ++first;
		while(last > first && isspace(static_cast<unsigned char>(text[last - 1]))) --last;
		return text.substr(first, last - first);
	}

	void fail(const char* p_why)
	{
		printfLog("Update check failed: %s\n", p_why);
		state = UpdateCheck::STATE_FAILED;
	}

	// The state the server's answer leads to. Compared as numbers, not
	// strings: a trailing line break, or "1.10.0" against "1.9.0", would
	// otherwise offer an update to somebody who has the newest. What is not a
	// version number - an error page, "1.3.0-beta" - fails the check rather
	// than passing for the newest.
	void conclude(const std::string& answer)
	{
		const long latest = parseVersion(trimmed(answer));
		if(latest < 0)
		{
			fail("the answer is no version number");
		}
		else if(latest > parseVersion(UpdateCheck::getVersion()))
		{
			// For the tooltip, without what may stand around it.
			newVersion = trimmed(answer);
			printfLog("Update check: version %s is available.\n", newVersion.c_str());
			state = UpdateCheck::STATE_AVAILABLE;
		}
		else
		{
			printfLog("Update check: up to date.\n");
			state = UpdateCheck::STATE_UP_TO_DATE;
		}
	}

	bool timedOut()
	{
		// Unsigned, so a tick count that wraps round in between still works.
		return SDL_GetTicks() - startTicks >= GIVE_UP_MS;
	}

#ifdef _WIN32
	// One check's thread and what it hands back. Freed by whichever of the two
	// lets go last, the game or the thread: the game gives up after
	// GIVE_UP_MS, and the thread may still be about to write its answer then.
	struct Task
	{
		Task(const std::string& url, const std::string& agent) : url(url), agent(agent), complete(false),
			tooLong(false), status(0), error(0), refs(2)
		{
		}

		static void release(Task* p_task)
		{
			if(InterlockedDecrement(&p_task->refs) == 0) delete p_task;
		}

		static DWORD WINAPI threadProc(void* p_param)
		{
			Task* p_task = reinterpret_cast<Task*>(p_param);
			p_task->fetch();
			release(p_task);
			return 0;
		}

		// The whole of what the server sent into answer, or why not: an
		// answer too long, the HTTP status of one that was no answer, or
		// WinINet's error. Logged by poll() on the game's thread, since
		// printfLog() is no thread's but that one's.
		void fetch()
		{
			HINTERNET inet = InternetOpenA(agent.c_str(), INTERNET_OPEN_TYPE_PRECONFIG, 0, 0, 0);
			if(!inet)
			{
				error = GetLastError();
				return;
			}

			// WinINet's own limits run to minutes, and a thread the game has
			// given up on would hang on for them.
			DWORD timeout = TIMEOUT_SECONDS * 1000;
			InternetSetOptionA(inet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
			InternetSetOptionA(inet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
			InternetSetOptionA(inet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));

			// They leave the server nothing but the agent string: no cookie
			// goes along, nothing stays in the user's cache or is answered from
			// a cache on the way, and no dialog comes up, which a thread of its
			// own must never show. INTERNET_FLAG_SECURE is not among them: the
			// https scheme implies it, and the second try must go without.
			const DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_CACHE_WRITE |
								INTERNET_FLAG_PRAGMA_NOCACHE | INTERNET_FLAG_NO_UI;
			HINTERNET request = InternetOpenUrlA(inet, url.c_str(), 0, 0, flags, 0);
			if(!request) error = GetLastError();
			else
			{
				// An error page is no answer, whatever it says: WinINet hands
				// it over like the file, where curl -f and wget refuse it, and
				// a body of "404" would read as a version.
				DWORD code = 0, size = sizeof(code);
				if(!HttpQueryInfoA(request, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &code, &size, 0)) error = GetLastError();
				else if(code != 200) status = code;
				else
				{
					char buffer[MAX_ANSWER];
					DWORD numBytesRead = 0;
					for(;;)
					{
						if(!InternetReadFile(request, buffer, sizeof(buffer), &numBytesRead))
						{
							error = GetLastError();
							break;
						}
						// Zero bytes from a successful read is the end of the file.
						if(numBytesRead == 0)
						{
							complete = true;
							break;
						}
						answer.append(buffer, numBytesRead);
						if(answer.length() >= MAX_ANSWER)
						{
							tooLong = true;
							break;
						}
					}
				}
				InternetCloseHandle(request);
			}
			InternetCloseHandle(inet);
		}

		const std::string url;
		const std::string agent;
		std::string answer;
		bool complete;
		bool tooLong;
		DWORD status;
		DWORD error;
		volatile LONG refs;
	};

	Task* p_task = 0;
	HANDLE thread = 0;

	// Lets go of the running check, whether its thread has ended or not.
	void endTask()
	{
		CloseHandle(thread);
		thread = 0;
		Task::release(p_task);
		p_task = 0;
	}
#else
	// The tool's process and the read end of what it writes.
	pid_t pid = -1;
	int fd = -1;
	std::string output;

	// Closes the pipe and reaps the process; its exit code, or -1 where it did
	// not exit on its own or could not be reaped - with SIGCHLD ignored the
	// system reaps it, and nothing says how it ended. One being given up is
	// killed first, or waitpid() would wait for it.
	int endProcess(bool giveUp)
	{
		if(giveUp) ::kill(pid, SIGKILL);
		::close(fd);
		int status = 0;
		pid_t reaped;
		while((reaped = ::waitpid(pid, &status, 0)) < 0 && errno == EINTR) {}
		const bool exited = reaped == pid && WIFEXITED(status);
		pid = -1;
		fd = -1;
		return exited ? WEXITSTATUS(status) : -1;
	}
#endif

	// Sets one request off, which poll() then watches.
	void request(bool https)
	{
#ifdef _WIN32
		Task* p_newTask = new Task(versionURL(https), userAgent());
		DWORD threadID;
		thread = CreateThread(0, 0, Task::threadProc, p_newTask, 0, &threadID);
		if(!thread)
		{
			delete p_newTask;
			fail("no thread");
			return;
		}
		p_task = p_newTask;
#else
		// Everything the child needs is built before the fork: the game has
		// threads, and between fork() and exec() the child may only make
		// async-signal-safe calls, which an allocation is not. execlp() is not on
		// POSIX's list of them, but glibc's and musl's allocate nothing. The tool
		// is run directly, with no shell in between, so nothing needs quoting.
		const std::string agent(userAgent()), url(versionURL(https));
		char seconds[16];
		sprintf(seconds, "%u", TIMEOUT_SECONDS);

		// Closed on exec, so that no program the game starts later - xdg-open
		// and the browser it starts, a file dialog - holds the read end for as
		// long as it runs.
		int fds[2];
		if(::pipe2(fds, O_CLOEXEC) != 0)
		{
			fail("no pipe");
			return;
		}

		const pid_t child = ::fork();
		if(child < 0)
		{
			::close(fds[0]);
			::close(fds[1]);
			fail("no process");
			return;
		}
		if(child == 0)
		{
			::dup2(fds[1], STDOUT_FILENO);
			::close(fds[0]);
			::close(fds[1]);

			// Nothing to read, and the tools' complaints do not belong in the
			// game's terminal; the menu says that the check failed.
			const int devNull = ::open("/dev/null", O_RDWR);
			if(devNull >= 0)
			{
				::dup2(devNull, STDIN_FILENO);
				::dup2(devNull, STDERR_FILENO);
				if(devNull > STDERR_FILENO) ::close(devNull);
			}

			// curl where it is installed, wget where not: execlp() returns only
			// where the program is missing. -q, which only counts first, keeps
			// curl from reading a .curlrc, where an --include would put the
			// headers in front of the answer. -f makes an HTTP error an exit code
			// rather than an error page on stdout, and -L follows a redirect, as
			// wget and WinINet do of their own accord.
			::execlp("curl", "curl", "-q", "-fsL", "--max-time", seconds, "-A", agent.c_str(),
					 url.c_str(), static_cast<char*>(0));
			::execlp("wget", "wget", "-q", "-T", seconds, "-t", "1", "-U", agent.c_str(),
					 "-O", "-", url.c_str(), static_cast<char*>(0));
			::_exit(127);
		}

		::close(fds[1]);
		// Non-blocking, or poll()'s read() would stop the game until the tool is
		// done.
		::fcntl(fds[0], F_SETFL, ::fcntl(fds[0], F_GETFL, 0) | O_NONBLOCK);
		fd = fds[0];
		pid = child;
		output = "";
#endif

		overHTTPS = https;
		startTicks = SDL_GetTicks();
		state = UpdateCheck::STATE_CHECKING;
	}

	// The running request, over by now, got nothing from the server: on to
	// HTTP after HTTPS, and the end of the check after HTTP. An answer that is
	// no version number does not come here, since asking again would only get it
	// again.
	void requestFailed(const char* p_why)
	{
		if(!overHTTPS || versionURL(false).empty())
		{
			fail(p_why);
			return;
		}
		printfLog("Update check over HTTPS failed: %s. Trying HTTP ...\n", p_why);
		request(false);
	}
}

bool UpdateCheck::isPossible()
{
#ifdef _WIN32
	return true;
#else
	return haveProgram("curl") || haveProgram("wget");
#endif
}

void UpdateCheck::start()
{
	if(state == STATE_CHECKING) return;

	printfLog("Checking for updates ...\n");
	newVersion = "";

	request(true);
}

void UpdateCheck::poll()
{
	if(state != STATE_CHECKING) return;

#ifdef _WIN32
	// The answer counts only once the thread is seen to have ended: then its
	// writes are done, and the wait is what makes them visible here.
	if(WaitForSingleObject(thread, 0) == WAIT_OBJECT_0)
	{
		const std::string answer(p_task->answer);
		const bool complete = p_task->complete, tooLong = p_task->tooLong;
		const DWORD status = p_task->status, error = p_task->error;
		endTask();
		char why[80];
		if(complete) conclude(answer);
		else if(tooLong) fail("the answer is too long for a version number");
		else if(status)
		{
			sprintf(why, "the server answered with status %lu", static_cast<unsigned long>(status));
			requestFailed(why);
		}
		else
		{
			sprintf(why, "no answer from the server (WinINet error %lu)", static_cast<unsigned long>(error));
			requestFailed(why);
		}
		return;
	}
#else
	for(;;)
	{
		char buffer[64];
		const ssize_t numBytesRead = ::read(fd, buffer, sizeof(buffer));
		if(numBytesRead > 0)
		{
			output.append(buffer, numBytesRead);
			if(output.length() >= MAX_ANSWER)
			{
				endProcess(true);
				fail("the answer is too long for a version number");
				return;
			}
		}
		else if(numBytesRead == 0)
		{
			// The end of the pipe: the tool is done, and its exit code says
			// whether what it wrote is the file. 127 is the child above
			// finding neither tool.
			const int exitCode = endProcess(false);
			if(exitCode == 127) fail("neither curl nor wget is installed");
			else if(exitCode != 0) requestFailed("no answer from the server");
			else conclude(output);
			return;
		}
		else if(errno == EAGAIN || errno == EWOULDBLOCK) break;
		else if(errno != EINTR)
		{
			endProcess(true);
			fail("the pipe broke");
			return;
		}
	}
#endif

	// Asked after the answer, so that one which came in time but was not
	// polled until later still counts.
	if(timedOut())
	{
#ifdef _WIN32
		endTask();
#else
		endProcess(true);
#endif
		requestFailed("no answer in time");
	}
}

void UpdateCheck::abort()
{
	if(state != STATE_CHECKING) return;

#ifdef _WIN32
	endTask();
#else
	endProcess(true);
#endif
	state = STATE_IDLE;
}

UpdateCheck::State UpdateCheck::getState()
{
	return state;
}

const std::string& UpdateCheck::getNewVersion()
{
	return newVersion;
}

void UpdateCheck::setVersion(const std::string& version)
{
	const long parsed = parseVersion(trimmed(version));
	if(parsed < 0)
	{
		printfLog("Update check: \"%s\" is no version number, so the game's own stands.\n", version.c_str());
		return;
	}
	// As it was read, three groups and nothing around them: shown on the
	// button and sent to the server, where a space or a dot the parser
	// let pass would be part of the version.
	char text[40];
	sprintf(text, "%ld.%ld.%ld", parsed / 1000000, parsed / 1000 % 1000, parsed % 1000);
	printfLog("Update check: taking %s for the version running.\n", text);
	versionOverride = text;
}

const std::string& UpdateCheck::getVersion()
{
	static const std::string own(p_localVersion);
	if(versionOverride.empty()) return own;
	return versionOverride;
}

#endif
