// Included by every module of a test (exe and DLLs: each has its own CRT). Never a dialog, never a pass past a CRT
// report: in a debug build every assert or error report (an assert, an STL debug check, a debug heap error such as
// __acrt_first_block) writes its line to stderr and ends the process with exit code 3 at once (a report hook: some of
// these reports return and let the process run on otherwise); abort() exits 3 without a WER report; a fault ends the
// process with its exception code, no fault box.
#pragma once
#include <windows.h>

#include <crtdbg.h>

#include <cstdio>
#include <cstdlib>

namespace renodx_test {

inline int FatalCrtReport(int type, char* message, int*) {
  if (type == _CRT_WARN) return FALSE;
  std::fputs(message, stderr);
  std::fflush(stderr);
  _exit(3);
}

[[maybe_unused]] static const bool NO_DIALOGS = [] {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
  _set_error_mode(_OUT_TO_STDERR);
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
  _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
  _CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, FatalCrtReport);
  return true;
}();

}  // namespace renodx_test
