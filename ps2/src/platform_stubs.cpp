// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Small stand-ins for the parts of `Core/` that lean on SDL, the desktop file
// system or AngelScript, so the simulation code can be linked unchanged.

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <Core/Debug.h>
#include <Core/RefCountedObject.h>
#include <Core/ServerAddress.h>
#include <Core/Settings.h>
#include <Core/Stopwatch.h>
#include <Core/Strings.h>
#include <Core/ThreadLocalStorage.h>
#include <Core/VersionInfo.h>
#include <enet/enet.h>

#include "platform.h"
#ifdef OPENSPADES_WEBRTC
#include "../webrtc/room.h"
#endif

/** Servers show this to players who ask what somebody plays with. */
std::string VersionInfo::GetVersionInfo() { return "PlayStation 2 port"; }

namespace spades {
	// --- the two string conversions `Core/Exception.cpp` formats with ------------
	template <> std::string ToString<std::string>(const std::string &s) { return s; }
	template <> std::string ToString<const char *>(const char *const &s) { return s; }

	// --- logging and backtraces -------------------------------------------------
	namespace reflection {
		namespace {
			Backtrace globalBacktrace;
		}
		Backtrace *Backtrace::GetGlobalBacktrace() { return &globalBacktrace; }
		std::string Backtrace::ToString() const { return std::string(); }
		BacktraceEntryAdder::BacktraceEntryAdder(const BacktraceEntry &) : bt(nullptr) {}
		BacktraceEntryAdder::~BacktraceEntryAdder() {}
	} // namespace reflection

	void LogMessage(const char *file, int line, const char *format, ...) {
		std::va_list args;
		va_start(args, format);
		std::printf("[%s:%d] ", file, line);
		std::vprintf(format, args);
		std::printf("\n");
		va_end(args);
	}

	// --- reference counting (the game runs on one thread) -----------------------
	RefCountedObject::RefCountedObject() { refCount = 1; }
	RefCountedObject::~RefCountedObject() {}
	void RefCountedObject::AddRef() { refCount.fetch_add(1); }
	void RefCountedObject::Release() {
		if (refCount.fetch_sub(1) == 1)
			delete this;
	}

	// --- thread local storage ---------------------------------------------------
	namespace {
		class SingleThreadStorage : public ThreadLocalStorageImpl {
			void *value = nullptr;

		public:
			void Set(void *v) override { value = v; }
			void *Get() override { return value; }
		};
	} // namespace
	ThreadLocalStorageImpl *ThreadLocalStorageImpl::Create() { return new SingleThreadStorage(); }

	// --- settings: there is no config file, every setting keeps its default ----
	Settings::ItemHandle::ItemHandle(const std::string &name,
	                                 const SettingItemDescriptor *descriptor)
	    : item(new Item()) {
		item->name = name;
		item->descriptor = descriptor;
		item->string = descriptor ? descriptor->defaultValue : std::string();
		// the font has no more than ASCII, so let servers know
		if (name == "cg_unicode")
			item->string = "0";
		item->value = static_cast<float>(std::atof(item->string.c_str()));
		item->intValue = std::atoi(item->string.c_str());
		item->defaults = true;
	}
	Settings::ItemHandle::operator std::string() { return item->string; }
	Settings::ItemHandle::operator float() { return item->value; }
	Settings::ItemHandle::operator int() { return item->intValue; }
	Settings::ItemHandle::operator bool() { return item->intValue != 0; }

	// --- translations: there are none ---------------------------------------------
	CatalogDomainHandle defaultDomain("openspades");
	CatalogDomainHandle::CatalogDomainHandle(const std::string &name) : domain(name) {}
	std::string GetTextRaw(const std::string &, const std::string &, const std::string &text,
	                       int) {
		return text;
	}
	std::string GetTextRawPlural(const std::string &, const std::string &,
	                             const std::string &text, const std::string &textPlural,
	                             int plural) {
		return plural == 1 ? text : textPlural;
	}
	std::string GetCurrentLocaleAndRegion() { return "en"; }

	// --- time ---------------------------------------------------------------------
	Stopwatch::Stopwatch() { Reset(); }
	void Stopwatch::Reset() { start = ps2::GetSeconds(); }
	double Stopwatch::GetTime() { return ps2::GetSeconds() - start; }

	// --- server addresses, without <regex>, which is a quarter of a megabyte ----------
	ServerAddress::ServerAddress(std::string address, ProtocolVersion version)
	    : mAddress(address), mVersion(version) {
#ifdef OPENSPADES_WEBRTC
		if (ps2::IsRoom(address))
			return;
#endif
		// "host:port:0.76" also says which version it is for
		const std::size_t colon = address.rfind(':');
		if (colon == std::string::npos)
			return;
		std::string end = address.substr(colon + 1);
		if (end.size() > 2 && end[0] == '0')
			end.erase(0, 1);
		if (end.size() > 2 && end[0] == '.')
			end.erase(0, 1);
		if (end == "75" || end == "76") {
			mVersion = end == "75" ? ProtocolVersion::v075 : ProtocolVersion::v076;
			mAddress = address.substr(0, colon);
		}
	}

	std::string ServerAddress::StripProtocol(const std::string &address) {
		if (address.find("aos:///") == 0)
			return address.substr(7);
		if (address.find("aos://") == 0)
			return address.substr(6);
		return address;
	}

	ENetAddress ServerAddress::GetENetAddress() const {
#ifdef OPENSPADES_WEBRTC
		if (ps2::IsRoom(mAddress))
			return ps2::ChooseRoom(mAddress);
#endif
		std::string address = StripProtocol(mAddress);
		ENetAddress out;
		out.port = 32887;
		const std::size_t colon = address.find(':');
		if (colon != std::string::npos) {
			out.port = static_cast<enet_uint16>(std::atoi(address.c_str() + colon + 1));
			address = address.substr(0, colon);
		}
		if (address.find('.') != std::string::npos) {
			if (enet_address_set_host(&out, address.c_str()) < 0)
				SPRaise("Could not find %s.", address.c_str());
		} else {
			// all four numbers in one, the first of them lowest
			out.host = static_cast<enet_uint32>(std::strtoul(address.c_str(), nullptr, 10));
		}
		return out;
	}

	std::string ServerAddress::ToString(bool includeProtocol) const {
		return includeProtocol ? mAddress : StripProtocol(mAddress);
	}
} // namespace spades
