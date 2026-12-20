#pragma once
// ConfigLine.h - comment handling for one line of loggercfg.txt.
//
// A '#' starts a comment only at the start of the line or straight after a
// space or tab. A '#' inside a value ("pass#word") is part of the value.
// Before this, the first '#' anywhere cut the line, so a Wi-Fi password
// containing '#' was saved whole and then read back cut short.
//
// Limit: a value that itself starts with '#', or holds a space followed by
// '#', is still cut. Fixing that needs quoting in the file format.

// Cuts the comment (if any) off 'line' in place by writing a '\0'.
inline void stripConfigComment(char* line) {
  if (!line) return;
  for (char* p = line; *p; ++p) {
    if (*p == '#' && (p == line || p[-1] == ' ' || p[-1] == '\t')) {
      *p = '\0';
      return;
    }
  }
}
