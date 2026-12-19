#pragma once

// Forced into every test source (/FI), so a case never includes it itself. Only heavy headers that
// most cases use belong here; <windows.h> stays out, so the host-agnostic cases don't see its macros.

#include <gtest/gtest.h>

#include "Lib/Json/json.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>
