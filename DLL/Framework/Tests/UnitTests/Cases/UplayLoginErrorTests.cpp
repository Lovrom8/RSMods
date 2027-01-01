#include "Mods/UplayLoginError.hpp"

TEST(UplayLoginError, DistinguishesUnauthorizedResponses) {
	using UplayLoginError::Reason;
	EXPECT_STREQ(Reason(401, 1214), "Authentication forbidden because of suspicious activity.");
	EXPECT_STREQ(Reason(401, 3), "Invalid email or password.");
	EXPECT_STREQ(Reason(401, 999), "Ubisoft rejected the sign-in request.");
	EXPECT_STREQ(Reason(429, 0), "Too many sign-in attempts. Please try again later.");
	EXPECT_STREQ(Reason(503, 0), "Ubisoft service unavailable. Please try again later.");
}
