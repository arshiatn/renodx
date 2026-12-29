// What tests.cpp and its driver library share.
#pragma once
#include <windows.h>

// 'C' the interface made, 'M' the mode set (1 on, 2 off, and the limit), 'U' the delay, 'R' the interface let go; the test's own:
// 'P' the game's present, 'I' the game polls its input.
struct Call {
  char what;
  unsigned int mode;
  unsigned int limit;
  bool operator==(const Call&) const = default;
};
struct FakeDriver {
  void (*note)(Call) = nullptr;
  HRESULT create_answer = S_OK;
  HRESULT mode_answer = S_OK;
  HRESULT delay_answer = S_OK;
};
