#pragma once

#if defined(_MSC_VER)
#include <excpt.h>
#endif

namespace Framework {
	// Runs `body` and says whether it got to its end. A crash or a throw stops it where it was: nothing it held is
	// released. Safe on an audio thread. Only MSVC can catch a crash.
	template <typename Body>
	bool RanWithoutCrash(const Body& body) {
#if defined(_MSC_VER)
		__try {
			body();
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
#else
		body();
		return true;
#endif
	}
}
