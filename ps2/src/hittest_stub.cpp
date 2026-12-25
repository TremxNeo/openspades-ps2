// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// `HitTestDebugger` renders debug screenshots with the desktop software
// renderer. It is off by default on the desktop and left out here.

#include <Client/HitTestDebugger.h>
#include <Client/IRenderer.h>

namespace spades {
	namespace client {
		class HitTestDebugger::Port : public RefCountedObject {};

		HitTestDebugger::HitTestDebugger(World *world) : world(world) {}
		HitTestDebugger::~HitTestDebugger() {}
		void HitTestDebugger::SaveImage(const std::map<int, PlayerHit> &,
		                                const std::vector<Vector3> &) {}
	} // namespace client
} // namespace spades
