#include "PluginScanner.h"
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
