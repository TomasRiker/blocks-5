#include "pch.h"
#include "fatalerror.h"
#include "mailaddress.h"
#include "engine.h"
#include "filesystem.h"
#include <sstream>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#elif defined(_WIN32)
#include <Windows.h>
#include <Shellapi.h>
#include <SDL_syswm.h>
#include "resource1.h"
#else
#include <csignal>
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#endif

extern const char* p_localVersion;

namespace
{
	// Everything the window shows, in the player's language and in UTF-8.
	struct Report
	{
		std::string title;
		std::string message;
		std::string instructions;
		std::string toLabel;
		std::string subjectLabel;
		std::string subject;
		std::string body;
		std::string copyLineButton;		// beside the address and the subject
		std::string copyButton;
		std::string mailButton;
		std::string closeButton;
		// What the new mail holds until the text is pasted: a whole log is
		// too long for the address that opens the mail program.
		std::string pasteHint;
		std::string noMailProgram;
	};

	// The language of config.xml, else the system's. Read here and not asked
	// of the engine, which may not have got as far as that, and which the
	// process that reports a crash never sets up.
	bool inGerman()
	{
		std::string language(Engine::detectSystemLanguage());
		TiXmlDocument doc;
		if(doc.LoadFile(FileSystem::inst().getAppHomeDirectory() + "config.xml"))
		{
			TiXmlElement* p_config = doc.FirstChildElement("Config");
			TiXmlElement* p_language = p_config ? p_config->FirstChildElement("Language") : 0;
			if(p_language && p_language->GetText()) language = p_language->GetText();
		}
		return language == "de";
	}

	// Valid UTF-8 as it is, and every other byte taken for Latin-1. The log is
	// a mixture of the two, and zenity shows nothing at all of a text with one
	// wrong byte in it.
	std::string toUtf8(const std::string& text)
	{
		std::string out;
		for(size_t i = 0; i < text.length();)
		{
			const uchar c = static_cast<uchar>(text[i]);
			size_t length = 0;
			if(c < 0x80) length = 1;
			else if(c >= 0xC2 && c < 0xE0) length = 2;
			else if(c >= 0xE0 && c < 0xF0) length = 3;
			else if(c >= 0xF0 && c < 0xF5) length = 4;
			bool valid = length > 0 && i + length <= text.length();
			for(size_t j = 1; valid && j < length; j++) valid = (static_cast<uchar>(text[i + j]) & 0xC0) == 0x80;

			if(valid)
			{
				// A NUL would end the text in every one of the windows.
				if(c) out.append(text, i, length);
				i += length;
			}
			else out += FileSystem::latin1ToUtf8(text.substr(i++, 1));
		}
		return out;
	}

	std::string readLog()
	{
		// With the C library, as printfLog() writes it: a FileSystem that is
		// inside data.zip, or has failed to get there, plays no part.
		std::string log;
		FILE* p_file = fopen((FileSystem::inst().getAppHomeDirectory() + "log.txt").c_str(), "rt");
		if(!p_file) return log;
		char buffer[4096];
		size_t n;
		while((n = fread(buffer, 1, sizeof(buffer), p_file)) > 0) log.append(buffer, n);
		fclose(p_file);

		// After hours of playing, the start says what machine it is and the
		// end what went wrong.
		const size_t HEAD = 20000, TAIL = 40000;
		if(log.length() > HEAD + TAIL) log = log.substr(0, HEAD) + "\n[...]\n" + log.substr(log.length() - TAIL);
		return log;
	}

	std::string describeSystem()
	{
#ifdef __EMSCRIPTEN__
		return emscripten_run_script_string("navigator.userAgent");
#elif defined(_WIN32)
		// Not GetVersionEx(), which tells a program without a manifest that
		// every newer Windows is Windows 8.
		typedef LONG (WINAPI* RtlGetVersionFunction)(OSVERSIONINFOW*);
		OSVERSIONINFOW info;
		ZeroMemory(&info, sizeof(info));
		info.dwOSVersionInfoSize = sizeof(info);
		const HMODULE module = GetModuleHandleA("ntdll.dll");
		RtlGetVersionFunction p_getVersion = module ? reinterpret_cast<RtlGetVersionFunction>(GetProcAddress(module, "RtlGetVersion")) : 0;
		if(!p_getVersion || p_getVersion(&info) != 0) return "Windows";
		char text[64];
		sprintf(text, "Windows %u.%u.%u", static_cast<uint>(info.dwMajorVersion),
				static_cast<uint>(info.dwMinorVersion), static_cast<uint>(info.dwBuildNumber));
		return text;
#else
		utsname name;
		if(uname(&name) != 0) return "Linux";
		return std::string(name.sysname) + " " + name.release + " " + name.machine;
#endif
	}

	Report makeReport(bool german,
					  const std::string& message)
	{
		const std::string game(std::string("Blocks 5 v") + p_localVersion);
#ifdef __EMSCRIPTEN__
		const std::string where(german ? "in meinem Browser" : "in my browser");
		const std::string keys;
#else
		const std::string where(german ? "auf meinem Computer" : "on my computer");
		const std::string keys(german ? " (Strg+V)" : " (Ctrl+V)");
#endif
		// No log where the folder for it could not be made.
		std::string log(readLog());
		if(log.empty()) log = message;

		Report report;
		report.message = message;
		if(german)
		{
			report.title = "Blocks 5 funktioniert nicht richtig";
			// One line in both languages: the dialog of resources.rc has room for no more.
			report.instructions = "Wenn du Hilfe brauchst, maile bitte den Text unten an den Autor, David Scherfgen:";
			report.toLabel = "An:";
			report.subjectLabel = "Betreff:";
			report.subject = game + " funktioniert nicht richtig";
			report.body = "Hallo David,\n\n" + game + " funktioniert " + where + " nicht richtig.\n\n"
						  "[Bitte beschreibe hier, was du gerade gemacht hast und was dir aufgefallen ist.]";
			report.copyLineButton = "Kopieren";
			report.copyButton = "Text kopieren";
			report.mailButton = "E-Mail schreiben";
			report.closeButton = "Schlie\xC3\x9F" "en";
			report.pasteHint = "[Bitte hier den kopierten Text einf\xC3\xBCgen" + keys + ".]";
			report.noMailProgram = "Es wurde kein E-Mail-Programm gefunden. Der Text ist kopiert, du kannst ihn also auch auf der "
								   "Website deines E-Mail-Anbieters einf\xC3\xBCgen" + keys + ".";
		}
		else
		{
			report.title = "Blocks 5 doesn't work correctly";
			report.instructions = "If you need help, please e-mail the text below to the author, David Scherfgen:";
			report.toLabel = "To:";
			report.subjectLabel = "Subject:";
			report.subject = game + " doesn't work correctly";
			report.body = "Hi David,\n\n" + game + " doesn't work correctly " + where + ".\n\n"
						  "[Please describe here what you were doing and what you noticed.]";
			report.copyLineButton = "Copy";
			report.copyButton = "Copy text";
			report.mailButton = "Write e-mail";
			report.closeButton = "Close";
			report.pasteHint = "[Please paste the copied text here" + keys + ".]";
			report.noMailProgram = "No e-mail program was found. The text has been copied, so you can also paste it on your "
								   "e-mail provider's website" + keys + ".";
		}
		report.body += "\n\n----------\n" + describeSystem() + "\n\n" + toUtf8(log);
		return report;
	}

	// No sound goes on under the window: a loop would, and the music would
	// break off where its buffers run dry.
	void silence()
	{
		if(alcGetCurrentContext()) alListenerf(AL_GAIN, 0.0f);
	}

#if defined(__EMSCRIPTEN__) || defined(_WIN32)
	std::string percentEncoded(const std::string& text)
	{
		std::string out;
		for(size_t i = 0; i < text.length(); i++)
		{
			char code[8];
			sprintf(code, "%%%02X", static_cast<uint>(static_cast<uchar>(text[i])));
			out += code;
		}
		return out;
	}

	// What opens the mail program with a new mail.
	std::string mailLink(const Report& report)
	{
		return std::string("mailto:") + MAIL_ADDRESS + "?subject=" + percentEncoded(report.subject) +
			   "&body=" + percentEncoded(report.pasteHint);
	}
#endif

#ifdef __EMSCRIPTEN__

	void show(const Report& report)
	{
		emscripten_cancel_main_loop();

		// A single apostrophe inside EM_ASM is a broken character literal, since
		// the body goes through the C preprocessor - double quotes only, and no
		// comma outside of parentheses.
		//
		// The overlay hangs off <body> and needs no exitFullscreen(): this game
		// puts the fullscreen on the root element, so everything on the page stays
		// inside it. textContent and not innerHTML - the message carries driver
		// strings this code did not write.
		EM_ASM({
			var box = document.createElement("div");
			box.id = "blocks5-fatal";
			box.setAttribute("style",
				"position:fixed;left:0;top:0;width:100%;height:100%;z-index:2147483647;" +
				"background:#101820;color:#d0d8e0;font:16px sans-serif;line-height:1.4;padding:24px;" +
				"box-sizing:border-box;overflow:auto;display:flex;flex-direction:column;gap:12px;" +
				"-webkit-user-select:text;user-select:text;touch-action:auto");
			function add(tag, text, style) {
				var element = document.createElement(tag);
				element.textContent = text;
				element.setAttribute("style", "flex:none;" + style);
				box.appendChild(element);
				return element;
			}
			add("div", UTF8ToString($0), "font-size:20px;font-weight:bold;color:#ff9090");
			add("div", UTF8ToString($1), "white-space:pre-wrap;overflow-wrap:anywhere");
			add("div", UTF8ToString($2), "");
			var buttonStyle = "font:16px sans-serif;border:0;border-radius:4px;background:#3070c0;color:#ffffff;" +
				"text-decoration:none;cursor:pointer;padding:";
			// execCommand() and not navigator.clipboard, which only a page
			// served over https has.
			function copiesSelection(button, select) {
				var label = button.textContent;
				button.addEventListener("click", function() {
					select();
					if(!document.execCommand("copy")) return;
					button.style.minWidth = button.offsetWidth + "px";
					button.textContent = String.fromCharCode(0x2713);
					setTimeout(function() { button.textContent = label; }, 1500);
				});
			}
			var lines = add("div", "", "display:grid;grid-template-columns:minmax(0,auto) auto;" +
				"justify-content:start;align-items:center;gap:6px 12px");
			function addLine(label, value) {
				var line = lines.appendChild(add("div", label + " ", "overflow-wrap:anywhere"));
				var element = line.appendChild(add("span", value, "color:#ffffff"));
				copiesSelection(lines.appendChild(add("button", UTF8ToString($7), buttonStyle + "4px 12px")), function() {
					getSelection().selectAllChildren(element);
				});
			}
			addLine(UTF8ToString($3), UTF8ToString($4));
			addLine(UTF8ToString($5), UTF8ToString($6));
			var text = add("textarea", "",
				"flex:1 0 180px;width:100%;box-sizing:border-box;resize:none;padding:8px;" +
				"font:13px monospace;background:#ffffff;color:#000000;border:0");
			text.value = UTF8ToString($8);
			text.spellcheck = false;
			var row = add("div", "", "display:flex;gap:12px;flex-wrap:wrap");
			var copy = row.appendChild(add("button", UTF8ToString($9), buttonStyle + "8px 16px"));
			var mail = row.appendChild(add("a", UTF8ToString($10), buttonStyle + "8px 16px"));
			mail.href = UTF8ToString($11);
			copiesSelection(copy, function() {
				text.focus();
				text.select();
			});
			mail.addEventListener("click", function() { copy.click(); });
			// The game's handlers are still on the document and would cancel
			// what is typed or scrolled here.
			("keydown keypress keyup mousedown mouseup mousemove wheel touchstart touchmove touchend").split(" ").forEach(function(type) {
				box.addEventListener(type, function(e) { e.stopPropagation(); });
			});
			document.body.appendChild(box);
		}, report.title.c_str(), report.message.c_str(), report.instructions.c_str(),
		   report.toLabel.c_str(), MAIL_ADDRESS, report.subjectLabel.c_str(), report.subject.c_str(), report.copyLineButton.c_str(),
		   report.body.c_str(), report.copyButton.c_str(), report.mailButton.c_str(), mailLink(report).c_str());
	}

#elif defined(_WIN32)

	// The wide calls by name, whatever the player's code page: the project is
	// MultiByte, and a German text would lose its umlauts on, say, a Polish
	// Windows.
	std::wstring toWide(const std::string& utf8)
	{
		// An edit control breaks a line at CR LF only.
		std::string text;
		for(size_t i = 0; i < utf8.length(); i++)
		{
			if(utf8[i] == '\n') text += '\r';
			if(utf8[i] != '\r') text += utf8[i];
		}
		const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, 0, 0);
		if(size <= 1) return std::wstring();
		std::vector<wchar_t> buffer(static_cast<size_t>(size));
		MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &buffer[0], size);
		return std::wstring(&buffer[0]);
	}

	// What stands in one of the edit controls, with what the player has added.
	void copyText(HWND dialog, int control)
	{
		const HWND edit = GetDlgItem(dialog, control);
		const size_t size = static_cast<size_t>(GetWindowTextLengthW(edit)) + 1;
		const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size * sizeof(wchar_t));
		if(!memory) return;
		GetWindowTextW(edit, static_cast<wchar_t*>(GlobalLock(memory)), static_cast<int>(size));
		GlobalUnlock(memory);

		bool copied = false;
		if(OpenClipboard(dialog))
		{
			EmptyClipboard();
			copied = SetClipboardData(CF_UNICODETEXT, memory) != 0;
			CloseClipboard();
		}
		// The clipboard owns what it took.
		if(!copied) GlobalFree(memory);
	}

	RECT placeOf(HWND control, HWND dialog)
	{
		RECT rect;
		GetWindowRect(control, &rect);
		MapWindowPoints(0, dialog, reinterpret_cast<POINT*>(&rect), 2);
		return rect;
	}

	// Makes the message's place as high as the message is and moves
	// everything under it. A driver's compiler can have a lot to say, so not
	// beyond a third of the screen: the rest stands in the log below.
	void fitMessage(HWND dialog)
	{
		const HWND label = GetDlgItem(dialog, IDC_REPORT_MESSAGE);
		const RECT place = placeOf(label, dialog);

		std::vector<wchar_t> text(static_cast<size_t>(GetWindowTextLengthW(label)) + 1);
		GetWindowTextW(label, &text[0], static_cast<int>(text.size()));
		RECT needed = { 0, 0, place.right - place.left, 0 };
		const HDC dc = GetDC(label);
		const HGDIOBJ oldFont = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(label, WM_GETFONT, 0, 0)));
		DrawTextW(dc, &text[0], -1, &needed, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
		SelectObject(dc, oldFont);
		ReleaseDC(label, dc);

		RECT screen;
		SystemParametersInfoW(SPI_GETWORKAREA, 0, &screen, 0);
		const LONG most = (screen.bottom - screen.top) / 3;
		const LONG extra = (needed.bottom < most ? needed.bottom : most) - (place.bottom - place.top);
		if(extra <= 0) return;

		SetWindowPos(label, 0, 0, 0, place.right - place.left, place.bottom - place.top + extra, SWP_NOMOVE | SWP_NOZORDER);
		for(HWND child = GetWindow(dialog, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
		{
			const RECT rect = placeOf(child, dialog);
			if(rect.top >= place.bottom) SetWindowPos(child, 0, rect.left, rect.top + extra, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
		}
		RECT window;
		GetWindowRect(dialog, &window);
		SetWindowPos(dialog, 0, window.left, window.top - extra / 2, window.right - window.left,
					 window.bottom - window.top + extra, SWP_NOZORDER);
	}

	INT_PTR CALLBACK reportProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
	{
		if(message == WM_INITDIALOG)
		{
			const Report& report = *reinterpret_cast<const Report*>(lParam);
			SetWindowLongPtrW(dialog, DWLP_USER, static_cast<LONG_PTR>(lParam));
			SetWindowTextW(dialog, toWide(report.title).c_str());
			SetDlgItemTextW(dialog, IDC_REPORT_MESSAGE, toWide(report.message).c_str());
			SetDlgItemTextW(dialog, IDC_REPORT_INSTRUCTIONS, toWide(report.instructions).c_str());
			SetDlgItemTextW(dialog, IDC_REPORT_TO_LABEL, toWide(report.toLabel).c_str());
			SetDlgItemTextW(dialog, IDC_REPORT_TO, toWide(MAIL_ADDRESS).c_str());
			SetDlgItemTextW(dialog, IDC_REPORT_SUBJECT_LABEL, toWide(report.subjectLabel).c_str());
			SetDlgItemTextW(dialog, IDC_REPORT_SUBJECT, toWide(report.subject).c_str());
			// Zero is the most a control can take; the default of 32K
			// characters would stop the player from typing into a long log.
			SendDlgItemMessageW(dialog, IDC_REPORT_BODY, EM_LIMITTEXT, 0, 0);
			const std::wstring body(toWide(report.body));
			SetDlgItemTextW(dialog, IDC_REPORT_BODY, body.c_str());
			SetDlgItemTextW(dialog, IDC_REPORT_COPY_TO, toWide(report.copyLineButton).c_str());
			SetDlgItemTextW(dialog, IDC_REPORT_COPY_SUBJECT, toWide(report.copyLineButton).c_str());
			SetDlgItemTextW(dialog, IDC_REPORT_COPY, toWide(report.copyButton).c_str());
			SetDlgItemTextW(dialog, IDC_REPORT_MAIL, toWide(report.mailButton).c_str());
			SetDlgItemTextW(dialog, IDCANCEL, toWide(report.closeButton).c_str());
			SendDlgItemMessageW(dialog, IDC_REPORT_ICON, STM_SETICON,
								reinterpret_cast<WPARAM>(LoadIconW(0, MAKEINTRESOURCEW(32513))), 0);	// IDI_ERROR
			fitMessage(dialog);
			MessageBeep(MB_ICONERROR);
			SetForegroundWindow(dialog);

			// The placeholder selected, so that typing replaces it.
			const HWND edit = GetDlgItem(dialog, IDC_REPORT_BODY);
			SetFocus(edit);
			SendMessageW(edit, EM_SETSEL, static_cast<WPARAM>(body.find(L'[')), static_cast<LPARAM>(body.find(L']') + 1));
			return FALSE;
		}

		if(message != WM_COMMAND) return FALSE;
		const Report& report = *reinterpret_cast<const Report*>(GetWindowLongPtrW(dialog, DWLP_USER));
		switch(LOWORD(wParam))
		{
		case IDC_REPORT_COPY_TO:
			copyText(dialog, IDC_REPORT_TO);
			return TRUE;
		case IDC_REPORT_COPY_SUBJECT:
			copyText(dialog, IDC_REPORT_SUBJECT);
			return TRUE;
		case IDC_REPORT_COPY:
			copyText(dialog, IDC_REPORT_BODY);
			return TRUE;
		case IDC_REPORT_MAIL:
			copyText(dialog, IDC_REPORT_BODY);
			// Everything up to 32 is an error.
			if(reinterpret_cast<INT_PTR>(ShellExecuteA(dialog, "open", mailLink(report).c_str(), 0, 0, SW_SHOWNORMAL)) <= 32)
				MessageBoxW(dialog, toWide(report.noMailProgram).c_str(), toWide(report.title).c_str(), MB_OK | MB_ICONINFORMATION);
			return TRUE;
		case IDCANCEL:
			EndDialog(dialog, 0);
			return TRUE;
		}
		return FALSE;
	}

	void show(const Report& report)
	{
		// The game's window may be the WS_POPUP fullscreen already, and a
		// window behind that is a hang as far as the player can tell.
		if(SDL_WasInit(SDL_INIT_VIDEO))
		{
			SDL_SysWMinfo info;
			SDL_VERSION(&info.version);
			if(SDL_GetWMInfo(&info) && info.window) ShowWindow(info.window, SW_HIDE);
		}

		if(DialogBoxParamW(GetModuleHandleW(0), MAKEINTRESOURCEW(IDD_REPORT), 0, reportProc, reinterpret_cast<LPARAM>(&report)) == -1)
		{
			MessageBoxW(0, toWide(report.message + "\n\n" + MAIL_ADDRESS).c_str(), toWide(report.title).c_str(),
						MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
		}
	}

#else

	void show(const Report& report)
	{
		// The game's window can fill the whole screen.
		if(SDL_WasInit(SDL_INIT_VIDEO) && SDL_GetVideoSurface()) SDL_WM_IconifyWindow();

		// All in one text, since neither program has a window with a text to
		// copy and anything beside it.
		const std::string text(report.message + "\n\n" + report.instructions + "\n\n" + report.toLabel + " " + MAIL_ADDRESS + "\n" +
							   report.subjectLabel + " " + report.subject + "\n\n" + report.body);

		char filename[] = "/tmp/blocks5-report-XXXXXX";
		const int file = mkstemp(filename);
		bool shown = false;
		if(file >= 0)
		{
			const bool written = write(file, text.data(), text.length()) == static_cast<ssize_t>(text.length());
			close(file);

			// zenity under GNOME, kdialog under KDE - the pair transfer.cpp already
			// depends on for the file dialogs. execlp() and not system(): an
			// argument handed straight to the program needs no quoting.
			for(int attempt = 0; attempt < 2 && written && !shown; attempt++)
			{
				const pid_t pid = fork();
				if(pid < 0) break;
				if(pid == 0)
				{
					if(attempt == 0)
					{
						execlp("zenity", "zenity", "--text-info",
							   "--title", report.title.c_str(), "--filename", filename,
							   "--width", "760", "--height", "560",
							   static_cast<char*>(0));
					}
					else
					{
						execlp("kdialog", "kdialog",
							   "--title", report.title.c_str(), "--textbox", filename, "760", "560",
							   static_cast<char*>(0));
					}
					// execlp() returns only where the program is not installed.
					_exit(127);
				}

				int status = 0;
				if(waitpid(pid, &status, 0) < 0) break;
				// 127 is the child above saying so. Every other end - including the
				// player closing the window, which zenity reports as 1 - means the
				// message was on the screen.
				shown = !(WIFEXITED(status) && WEXITSTATUS(status) == 127);
			}
			unlink(filename);
		}

		// Neither installed. A terminal is then the only thing left, and somebody
		// who started the game from one will see it.
		if(!shown) fprintf(stderr, "%s\n\n%s\n", report.title.c_str(), text.c_str());
	}

#endif
}

void fatalError(const std::string& english,
				const std::string& german,
				const std::string& details)
{
	// Into the log first, which the window then shows. A line at a time:
	// printfLog() cuts what is longer than its buffer.
	std::istringstream lines("FATAL: " + english + "\n" + details);
	std::string line;
	while(std::getline(lines, line)) printfLog("%s\n", line.c_str());

	const bool playerIsGerman = inGerman();
	std::string message(playerIsGerman ? german : english);
	if(!details.empty()) message += "\n\n" + toUtf8(details);
	silence();
	show(makeReport(playerIsGerman, message));

#ifdef __EMSCRIPTEN__
	exit(1);
#elif defined(_WIN32)
	// Neither exit() nor _exit(), since both run the destructors of the DLLs,
	// after Windows has stopped their threads. OpenAL32.dll with a sound output
	// open calls abort() there, which shows an error window of its own.
	TerminateProcess(GetCurrentProcess(), 1);
#else
	// Not exit(), whose static destructors would shut down an engine that
	// stopped at any point, maybe half way into a level.
	_exit(1);
#endif
}

void graphicsError(const std::string& english,
				   const std::string& german,
				   const std::string& details)
{
#ifdef __EMSCRIPTEN__
	const char* const p_adviceEn = "Please update your browser and/or your graphics driver, and turn on "
								   "hardware acceleration in the browser's settings.";
	const char* const p_adviceDe = "Bitte aktualisiere deinen Browser und/oder deinen Grafiktreiber und schalte in den "
								   "Einstellungen des Browsers die Hardwarebeschleunigung ein.";
#else
	const char* const p_adviceEn = "This usually means that no graphics driver is installed, or that the game is running through "
								   "a remote desktop session. Please install or update the driver for your graphics card.";
	const char* const p_adviceDe = "Das bedeutet meistens, dass kein Grafiktreiber installiert ist oder dass das Spiel \xC3\xBC" "ber eine "
								   "Remotedesktop-Verbindung l\xC3\xA4uft. Bitte installiere oder aktualisiere den Treiber deiner Grafikkarte.";
#endif
	fatalError(english + "\n\n" + p_adviceEn, german + "\n\n" + p_adviceDe, details);
}

void missingFileError(const std::string& filename)
{
#ifdef __EMSCRIPTEN__
	fatalError("One of the game's files is missing or damaged. Please reload the page.",
			   "Eine Datei des Spiels fehlt oder ist besch\xC3\xA4" "digt. Bitte lade die Seite neu.", filename);
#else
	fatalError("One of the game's files is missing or damaged. Please install Blocks 5 again.",
			   "Eine Datei des Spiels fehlt oder ist besch\xC3\xA4" "digt. Bitte installiere Blocks 5 neu.", filename);
#endif
}

void showCrashReport()
{
	const bool german = inGerman();
	show(makeReport(german, german ? "In Blocks 5 ist ein Fehler aufgetreten, und das Spiel musste beendet werden."
								   : "Blocks 5 ran into an error and had to close."));
}

#ifdef _WIN32

void launchCrashReport()
{
	char filename[MAX_PATH] = "";
	const DWORD length = GetModuleFileNameA(0, filename, MAX_PATH);
	if(!length || length >= MAX_PATH) return;

	std::string commandLine(std::string("\"") + filename + "\" -crashreport");
	STARTUPINFOA startup;
	ZeroMemory(&startup, sizeof(startup));
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process;
	if(!CreateProcessA(filename, &commandLine[0], 0, 0, FALSE, 0, 0, 0, &startup, &process)) return;
	// Its window may come to the front, which Windows otherwise allows only
	// the program the player is using.
	AllowSetForegroundWindow(process.dwProcessId);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
}

#elif defined(__EMSCRIPTEN__)

// pre.js calls it where the game has stopped with an exception, whose text
// then lies in Module.b5_crashText.
extern "C" EMSCRIPTEN_KEEPALIVE void blocks5_crashed()
{
	printfLog("FATAL: the game has crashed.\n%s\n", emscripten_run_script_string("Module.b5_crashText"));
	silence();
	showCrashReport();
}

#else

namespace
{
	// What the signal handler needs, made ready beforehand: in a crashed
	// process the C++ library, printfLog() with it, may hang.
	char crashLogFilename[1024] = "";
	char crashStack[64 * 1024];

	void handleCrash(int signalNumber)
	{
		// Should anything below hang after all, this ends the process. The older
		// SDL 1.2 has the signal ignored.
		signal(SIGALRM, SIG_DFL);
		alarm(10);

		const int file = open(crashLogFilename, O_WRONLY | O_APPEND | O_CREAT, 0644);
		if(file >= 0)
		{
			char line[] = "\nFATAL: the game has crashed (signal 00).\n";
			char* const p_digits = strchr(line, '0');
			p_digits[0] = static_cast<char>('0' + signalNumber / 10);
			p_digits[1] = static_cast<char>('0' + signalNumber % 10);
			if(write(file, line, sizeof(line) - 1) > 0)
			{
				void* p_frames[64];
				backtrace_symbols_fd(p_frames, backtrace(p_frames, 64), file);
			}
			close(file);
		}

		// The system call and not fork(), which waits for malloc()'s lock: a
		// crash inside of malloc() holds it.
		if(syscall(SYS_clone, SIGCHLD, 0, 0, 0, 0) == 0)
		{
			// The connection to the X server among them, which would keep the
			// dead game's window on the screen.
			for(int i = 3; i < 1024; i++) close(i);
			// The signal is blocked while its handler runs, and execl() hands
			// that on.
			sigset_t none;
			sigemptyset(&none);
			sigprocmask(SIG_SETMASK, &none, 0);
			execl("/proc/self/exe", "blocks5", "-crashreport", static_cast<char*>(0));
			_exit(127);
		}

		// SA_RESETHAND has put the default back, which ends the process the
		// way it would have ended without this.
		raise(signalNumber);
	}
}

void installCrashHandler()
{
	const std::string filename(FileSystem::inst().getAppHomeDirectory() + "log.txt");
	if(filename.length() >= sizeof(crashLogFilename)) return;
	strcpy(crashLogFilename, filename.c_str());

	// The first call loads a library.
	void* p_frame;
	backtrace(&p_frame, 1);

	// A stack of its own, for the crash that comes of having none left.
	stack_t stack = {};
	stack.ss_sp = crashStack;
	stack.ss_size = sizeof(crashStack);
	sigaltstack(&stack, 0);

	struct sigaction action = {};
	action.sa_handler = handleCrash;
	action.sa_flags = SA_ONSTACK | SA_RESETHAND;
	const int signals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
	for(size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); i++) sigaction(signals[i], &action, 0);
}

#endif
