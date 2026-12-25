// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "memory_card.h"

#include <cstdio>
#include <cstring>

#include <kernel.h>
#include <libmc.h>
#include <loadfile.h>

namespace ps2 {
	namespace {
		/** The network's thread and the game's may both want something from the card. */
		class Lock {
		public:
			Lock() { WaitSema(Semaphore()); }
			~Lock() { SignalSema(Semaphore()); }

		private:
			static int Semaphore() {
				static const int id = [] {
					ee_sema_t info = {};
					info.init_count = info.max_count = 1;
					return CreateSema(&info);
				}();
				return id;
			}
		};

		/** Loads the drivers that are in the console's ROM. */
		bool IsReady() {
			static const bool ready = SifLoadModule("rom0:MCMAN", 0, nullptr) >= 0 &&
			                          SifLoadModule("rom0:MCSERV", 0, nullptr) >= 0 &&
			                          mcInit(MC_TYPE_MC) >= 0;
			return ready;
		}

		int Finish(int started) {
			int result = -1;
			if (started != 0)
				return -1;
			mcSync(MC_WAIT, nullptr, &result);
			return result;
		}

		bool IsCardThere(int port) {
			int type = 0, freeClusters = 0, format = 0;
			// anything but -1 and -2 (no card, not formatted) is fine: a card that was
			// not looked at yet gives -1 as "changed", so ask twice
			for (int i = 0; i < 2; i++) {
				Finish(mcGetInfo(port, 0, &type, &freeClusters, &format));
				if (type == MC_TYPE_PS2 && format)
					return true;
			}
			return false;
		}
	} // namespace

	int ReadCardFile(int port, const char *path, void *out, std::size_t capacity) {
		const Lock lock;
		if (!IsReady() || !IsCardThere(port))
			return -1;
		const int file = Finish(mcOpen(port, 0, path, sceMcFileAttrReadable));
		if (file < 0)
			return -1;
		static char buffer[4096] __attribute__((aligned(64)));
		const int wanted = static_cast<int>(capacity < sizeof(buffer) ? capacity : sizeof(buffer));
		const int size = Finish(mcRead(file, buffer, wanted));
		Finish(mcClose(file));
		if (size > 0)
			std::memcpy(out, buffer, size);
		return size;
	}

	bool WriteCardFile(int port, const char *folder, const char *name, const void *data,
	                   std::size_t size) {
		const Lock lock;
		static char buffer[4096] __attribute__((aligned(64)));
		if (!IsReady() || !IsCardThere(port) || size > sizeof(buffer))
			return false;
		std::memcpy(buffer, data, size);
		// fails if it is there already
		Finish(mcMkDir(port, 0, folder));
		char path[64];
		std::snprintf(path, sizeof(path), "%s/%s", folder, name);
		// a longer old file would keep its end
		Finish(mcDelete(port, 0, path));
		const int file = Finish(mcOpen(port, 0, path,
		                                sceMcFileAttrWriteable | sceMcFileCreateFile));
		if (file < 0)
			return false;
		const int written = Finish(mcWrite(file, buffer, static_cast<int>(size)));
		return Finish(mcClose(file)) >= 0 && written == static_cast<int>(size);
	}
} // namespace ps2
