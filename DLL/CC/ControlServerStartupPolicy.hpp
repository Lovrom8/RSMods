#pragma once

namespace CrowdControl::StartupPolicy {
	enum class Action {
		None,
		StartConnection,
		StartConnectedServices
	};

	constexpr Action OnServerStart() noexcept {
		return Action::StartConnection;
	}

	constexpr Action OnConnectionResult(bool connected, bool servicesAlreadyRequested) noexcept {
		return connected && !servicesAlreadyRequested ? Action::StartConnectedServices : Action::None;
	}
}
