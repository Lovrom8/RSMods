#pragma once

namespace CrowdControl::StartupPolicy {
	enum class Action {
		None,
		StartConnection,
		WaitForClient,
		StartConnectedServices
	};

	// Without Twitch set up there is nothing to connect to; the configurator asks for a connection once it listens.
	constexpr Action OnServerStart(bool twitchConfigured) noexcept {
		return twitchConfigured ? Action::StartConnection : Action::WaitForClient;
	}

	constexpr Action OnConnectionResult(bool connected, bool servicesAlreadyRequested) noexcept {
		return connected && !servicesAlreadyRequested ? Action::StartConnectedServices : Action::None;
	}
}
