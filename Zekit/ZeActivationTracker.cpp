#include "ZeActivationTracker.h"

namespace Plat {
	namespace {
		bool g_applicationActive = false;
	}

	ActivationEdge NoteWindowActivated() {
		if (g_applicationActive) return ActivationEdge::None;
		g_applicationActive = true;
		return ActivationEdge::Gained;
	}

	ActivationEdge NoteWindowDeactivated() {
		if (!g_applicationActive) return ActivationEdge::None;
		g_applicationActive = false;
		return ActivationEdge::Lost;
	}

	void NoteWindowForgotten(bool wasActive) {
		if (wasActive) g_applicationActive = false;
	}

	bool ApplicationActive() {
		return g_applicationActive;
	}
}
