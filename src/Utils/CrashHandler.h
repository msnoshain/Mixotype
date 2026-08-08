#pragma once

// Pure Win32 crash handler installed as early as possible (before any JUCE
// code runs) so that even a crash during static initialisation produces a
// minidump and a crash report with a symbol-resolved stack.
//
// On an unhandled exception it writes (next to the executable, which is the
// app's portable data directory - see Utils/AppDirectory.h):
//   <exe>\crashes\mixotype-<timestamp>.dmp   (minidump)
//   <exe>\crashes\mixotype-<timestamp>.txt   (crash report)
//
// It deliberately does not use JUCE: it may run before JUCE's static
// initialisation has completed.
void installCrashHandler();
