#include "../../CC/ControlServerStartupPolicy.hpp"

#include <cstdio>

static int failures = 0;

static void Check(bool condition, const char* message) {
	if (!condition) {
		std::printf("FAIL: %s\n", message);
		++failures;
	}
}

int main() {
	using CrowdControl::StartupPolicy::Action;
	using CrowdControl::StartupPolicy::OnConnectionResult;
	using CrowdControl::StartupPolicy::OnServerStart;

	Check(OnServerStart() == Action::StartConnection,
		"boot starts only the connection worker");
	Check(OnConnectionResult(false, false) == Action::None,
		"a failed connection starts no services");
	Check(OnConnectionResult(true, false) == Action::StartConnectedServices,
		"the first successful connection starts connected services");
	Check(OnConnectionResult(true, true) == Action::None,
		"a reconnect does not start connected services twice");

	return failures == 0 ? 0 : 1;
}
