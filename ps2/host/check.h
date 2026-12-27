// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "../src/assets.h"
#include "../src/audio.h"
#include "gfx_host.h"

/** How many checks have failed so far. */
extern int failures;
void Check(bool ok, const char *what);

namespace check {
	/** What `ps2::GetFreeMemory` says. */
	extern std::size_t freeMemory;
} // namespace check

/** Only remembers what was played. */
class LogAudio : public ps2::Audio {
public:
	struct Entry {
		ps2::SoundId id;
		float gain, pan;
		/** From behind something. */
		bool blocked;
	};
	std::vector<Entry> log;
	ps2::Echo echo;

	bool Has(ps2::SoundId first, ps2::SoundId last) const {
		return std::any_of(log.begin(), log.end(), [&](const Entry &e) {
			return e.id >= first && e.id <= last && e.gain > 0.05f;
		});
	}
	bool Has(ps2::SoundId id) const { return Has(id, id); }

protected:
	void Start(ps2::SoundId id, float gain, float pan, Way way) override {
		log.push_back({id, gain, pan, way == Way::Blocked});
	}
	void SetEcho(const ps2::Echo &e) override { echo = e; }
};

void CheckApp(const std::vector<unsigned char> &vxl, const ps2::Assets &assets, ps2::HostGfx &gfx,
              const std::string &out);
void CheckNetwork();
void CheckCorpses();
void CheckPieMenu();
void CheckServerParts(ps2::HostGfx &gfx, const ps2::Assets &assets, const std::string &out);
void CheckNight(const std::vector<unsigned char> &vxl, ps2::HostGfx &gfx, const ps2::Assets &assets,
                const std::string &out);
void CheckWorld(const std::vector<unsigned char> &vxl, ps2::HostGfx &gfx, const std::string &out);
#ifdef OPENSPADES_WEBRTC
void CheckWebRtc();
/** This needs a friend's room: its code, and the password after a blank. */
void CheckRoom(const std::vector<unsigned char> &vxl, const ps2::Assets &assets, ps2::HostGfx &gfx,
               const std::string &out, const std::string &code);
#endif
/** These need a private test server. */
void CheckAppOnline(const std::vector<unsigned char> &vxl, const ps2::Assets &assets,
                    ps2::HostGfx &gfx, const std::string &out);
int CheckOnline(const char *address, const ps2::Assets &assets, ps2::HostGfx &gfx,
                const std::string &out);
int CheckExtensions(const char *address, const ps2::Assets &assets, ps2::HostGfx &gfx,
                    const std::string &out);
int CheckMarkers(const char *address, const ps2::Assets &assets, ps2::HostGfx &gfx,
                 const std::string &out);
