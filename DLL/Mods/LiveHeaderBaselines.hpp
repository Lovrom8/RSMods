#pragma once

#include "LiveHeaderEdits.hpp"

#include <map>
#include <set>
#include <stop_token>
#include <string>

// The packaged song headers a loose header overrides.
namespace LiveHeaderBaselines {
	// Worker thread only: it opens and inflates every song package. For each wanted member name, the strings of the
	// header with that name in the first package that holds a valid one. A member no package has is left out.
	std::map<std::string, LiveHeaderEdits::Entries> Read(const std::set<std::string>& members, std::stop_token stop);
}
