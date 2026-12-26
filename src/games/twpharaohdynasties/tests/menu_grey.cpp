/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Pharaoh's grey picture behind an open menu: menu_grey.hpp (Troy's folder) on this add-on.
 * Run by test/tw_expeditions_unit -Game twpharaohdynasties (after the twpharaohdynasties target).
 */

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-designated-field-initializers"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
#include "../addon.cpp"

#include "../../twtroy/tests/menu_grey.hpp"

int main(int argc, char** argv) { return menu_grey_test::Run(argc, argv); }
