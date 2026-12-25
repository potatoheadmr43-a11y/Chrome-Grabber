// (c) mrpotatoheado
// Licensed under the MIT License. See LICENSE file in the project root for full license information.

#pragma once

// Defaults baked into the binary at build time.
//
// make.bat generates build/slack_config.hpp from the values you configure there.
// When that file is absent (e.g. a plain `cl` build) these fallbacks are used.

#if __has_include("../../build/slack_config.hpp")
#include "../../build/slack_config.hpp"
#endif

#ifndef SLACK_DEFAULT_TOKEN
#define SLACK_DEFAULT_TOKEN "xoxb-12543964046641-12540112727766-bQFexePWkxht60pTsGsgdOaO"
#endif

#ifndef SLACK_DEFAULT_CHANNEL
#define SLACK_DEFAULT_CHANNEL "C0CKTPL6DCL"
#endif
