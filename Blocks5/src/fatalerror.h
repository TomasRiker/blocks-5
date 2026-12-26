#ifndef _FATALERROR_H
#define _FATALERROR_H

/*** The one way the game gives up ***/

// Put a message in front of the player, with a mail to the author they only
// have to send, and end the program, at the start as well as in the middle of
// a level. Does not return.
//
// printfLog() alone reaches nobody here: a Release build is a Windows-subsystem
// binary with no console, a Linux player starts the game from a launcher, and a
// browser keeps its console behind the developer tools. So the few things worth
// stopping for need a window of their own. It holds the whole mail, log
// included, because hardly anybody finds a file they are told to attach.
//
// The message comes in both languages, in UTF-8 and without languages.txt,
// which may not be loaded yet or be the very thing that is missing. The
// details - what a driver said, a path - follow it as they are. The log gets
// the English one.
//
// Implemented three times in fatalerror.cpp - a dialog of resources.rc under
// Windows, zenity or kdialog under Linux (the pair the file dialogs already
// reach for), a DOM overlay in the browser.
void fatalError(const std::string& english, const std::string& german, const std::string& details = "");

// The same where the graphics are at fault, with what the player can do about
// it under the message: in a browser that is not what it is on a desktop.
void graphicsError(const std::string& english, const std::string& german, const std::string& details = "");

// The same for a file the game ships with, given by its name, that is missing
// or damaged.
void missingFileError(const std::string& filename);

// The same after a crash. Natively in a new process, "blocks5 -crashreport",
// because nothing in the crashed one is to be trusted: launchCrashReport()
// starts it, and showCrashReport() is all it does. In the browser there is
// only the one, and the page asks it (blocks5_crashed).
void showCrashReport();
#ifdef _WIN32
void launchCrashReport();
#elif !defined(__EMSCRIPTEN__)
// Windows' handler stands in main.cpp, with its stack trace.
void installCrashHandler();
#endif

#endif
