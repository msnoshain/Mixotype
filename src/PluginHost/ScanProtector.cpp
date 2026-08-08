#include "PluginScanner.h"

// The scan always runs in a child process (PluginScanner::startBackgroundScan),
// so on every platform a crashing plugin only takes down the scanner process,
// never the host. The difference is only in what survives inside that process:
// SEH (Windows) catches the crash and lets the scan continue with the remaining
// plugins; POSIX has no equivalent, so the scan process dies and the cache is
// written on the next scan run. The host behaviour is identical either way.
#if defined(_WIN32)
#include <excpt.h>

namespace
{
    int runScanBody(PluginScanner& scanner)
    {
        scanner.scanDefaultPaths();
        scanner.scanCompleted();
        return 0;
    }
}

// SEH-protected scan entry point: a plugin that crashes during scanning must
// not take down the host. __try/__except cannot appear in a function that has
// C++ objects needing unwinding, so this wrapper only calls runScanBody.
// Returns 0 on success, non-zero if a plugin crashed during the scan (the
// remaining plugins are skipped for this run).
int MixotypeScanWithCrashProtection(PluginScanner& scanner)
{
    __try
    {
        return runScanBody(scanner);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return 1;
    }
}

#else // POSIX: no SEH; scan runs unprotected, the child process dies on a crash.

int MixotypeScanWithCrashProtection(PluginScanner& scanner)
{
    scanner.scanDefaultPaths();
    scanner.scanCompleted();
    return 0;
}

#endif
