#ifndef _VERSIONNUMBER_H
#define _VERSIONNUMBER_H

/*** Version numbers ***/

// "1.2.0" to 1002000, so that versions compare as numbers and 1.10.0 is newer
// than 1.9.0, and anything that is not a version number to -1. Up to three
// groups, a missing one counts as 0.
inline long parseVersion(const std::string& text)
{
	size_t i = 0;

	long part[3] = { 0, 0, 0 };
	int n = 0;
	bool anyDigit = false;
	while(n < 3)
	{
		if(i >= text.length() || !isdigit(static_cast<unsigned char>(text[i]))) break;
		long value = 0;
		while(i < text.length() && isdigit(static_cast<unsigned char>(text[i])))
		{
			value = value * 10 + (text[i++] - '0');
			if(value > 999) return -1;
		}
		part[n++] = value;
		anyDigit = true;
		if(i < text.length() && text[i] == '.') ++i;
		else break;
	}

	if(!anyDigit || i != text.length()) return -1;

	return part[0] * 1000000 + part[1] * 1000 + part[2];
}

#endif
