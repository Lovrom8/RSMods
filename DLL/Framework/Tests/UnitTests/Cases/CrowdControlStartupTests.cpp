#include "CC/ControlServerStartupPolicy.hpp"

namespace {
	using CrowdControl::StartupPolicy::Action;
	using CrowdControl::StartupPolicy::OnConnectionResult;
	using CrowdControl::StartupPolicy::OnServerStart;
}

// Boot connects only when Twitch is set up.
static_assert(OnServerStart(true) == Action::StartConnection);
static_assert(OnServerStart(false) == Action::WaitForClient);


TEST(CrowdControlStartup, ConnectionResult) {
	EXPECT_TRUE(OnConnectionResult(false, false) == Action::None)
		<< "a failed connection starts no services";
	EXPECT_TRUE(OnConnectionResult(true, false) == Action::StartConnectedServices)
		<< "the first successful connection starts connected services";
	EXPECT_TRUE(OnConnectionResult(true, true) == Action::None)
		<< "a reconnect does not start connected services twice";
}
