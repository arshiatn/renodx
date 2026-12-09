// Every module of the test (exe, partner and old DLLs: each has its own CRT): an assert, an STL debug check or an abort
// in a debug build ends the process with its line on stderr, never a dialog (the parent prints FAIL for the part).
#pragma once
#include <windows.h>

#include <crtdbg.h>

#include <cstdlib>

namespace view_filter_test {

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

}  // namespace view_filter_test
