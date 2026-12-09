// Included by every module of a test (exe and DLLs: each has its own CRT): in a debug build an assert, an STL debug
// check or a CRT error writes its line to stderr (the report-file route) and abort() ends the process with exit code 3,
// never a dialog or a WER report; a fault ends it with its exception code, no fault box. Exit codes stay non-zero.
#pragma once
#include <windows.h>

#include <crtdbg.h>

#include <cstdlib>

namespace renodx_test {

[[maybe_unused]] static const bool NO_DIALOGS = [] {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
  _set_error_mode(_OUT_TO_STDERR);
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
  _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
  return true;
}();

}  // namespace renodx_test
