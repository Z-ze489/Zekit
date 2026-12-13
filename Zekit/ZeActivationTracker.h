#pragma once
// Application-scope activation state shared by the Wayland / X11 / Win32 / mobile backends.
// EventKind::Activated and EventKind::Deactivated are emitted only on the edges this returns.

namespace Plat {

	// Result of feeding one native transition into the tracker.
	enum class ActivationEdge {
		None = 0,   // application state unchanged: emit nothing
		Gained,     // emit EventKind::Activated
		Lost,       // emit EventKind::Deactivated
	};

	// A native window of this process became the active window.
	ActivationEdge NoteWindowActivated();

	// A native window of this process stopped being the active window.
	// Callers that know activation moved to another of our own windows must not call this.
	ActivationEdge NoteWindowDeactivated();

	// A native window is being destroyed; wasActive = it held activation when it went away.
	void NoteWindowForgotten(bool wasActive);

	// Whether the application currently holds activation. Diagnostics only.
	bool ApplicationActive();
}
