// Lets the GUI app print to the console it was started from (for --selftest and --screenshot).
// Kept apart from JUCE so windows.h does not meet JUCE's headers.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>

namespace take::app
{
void attachParentConsole()
{
    if (AttachConsole (ATTACH_PARENT_PROCESS))
    {
        FILE* stream = nullptr;
        freopen_s (&stream, "CONOUT$", "w", stdout);
        freopen_s (&stream, "CONOUT$", "w", stderr);
    }
}

void printLine (const char* utf8)
{
    std::fputs (utf8, stdout);
    std::fputs ("\n", stdout);
    std::fflush (stdout);
}
} // namespace take::app
