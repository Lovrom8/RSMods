#pragma once

namespace UplayLoginError {
	void Install();

	inline const char* Reason(unsigned http, unsigned code) noexcept {
		if (http == 401 && code == 1214)
			return "Authentication forbidden because of suspicious activity.";
		if (http == 401 && code == 3)
			return "Invalid email or password.";
		if (http == 401 || http == 403)
			return "Ubisoft rejected the sign-in request.";
		if (http == 429)
			return "Too many sign-in attempts. Please try again later.";
		if (http >= 500)
			return "Ubisoft service unavailable. Please try again later.";
		return "Ubisoft sign-in failed.";
	}
}
