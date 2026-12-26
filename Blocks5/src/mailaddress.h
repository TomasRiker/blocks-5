#ifndef _MAILADDRESS_H
#define _MAILADDRESS_H

// Where the window of fatalError() has players write. On its own here because
// an AI assistant's privacy guard can refuse to open a file with an address in
// it, and that should not cost it the rest of fatalerror.cpp.
const char* const MAIL_ADDRESS = "d.scherfgen@googlemail.com";

#endif
