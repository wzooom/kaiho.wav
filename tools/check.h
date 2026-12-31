// Test bench shared by every plugin. A plugin adds its own tests and demos in
// plugins/<Name>/tests.h, and can use everything in the headers below.
#pragma once
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include "gs.h"
#include "audio.h"
#include "test_signals.h"
#include "plugin_runner.h"
#include "bench.h"
