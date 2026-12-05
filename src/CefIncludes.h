#pragma once

// Thin include shim so that every translation unit that touches CEF sees the
// exact same Windows and CEF configuration. Include this before any JUCE module
// header.

#if ! defined (_WIN32)
 #error "BrowserToVST embeds CEF on Windows only."
#endif

#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
 #define NOMINMAX
#endif

#include <windows.h>

#include "include/cef_app.h"
#include "include/cef_audio_handler.h"
#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/cef_command_line.h"
#include "include/cef_display_handler.h"
#include "include/cef_life_span_handler.h"
#include "include/cef_load_handler.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_helpers.h"
