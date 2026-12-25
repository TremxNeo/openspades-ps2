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
#include <Core/Settings.h>
#include <Core/Strings.h>
#include <Core/ThreadLocalStorage.h>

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
		item->value = static_cast<float>(std::atof(item->string.c_str()));
		item->intValue = std::atoi(item->string.c_str());
		item->defaults = true;
	}
	Settings::ItemHandle::operator std::string() { return item->string; }
	Settings::ItemHandle::operator float() { return item->value; }
	Settings::ItemHandle::operator int() { return item->intValue; }
	Settings::ItemHandle::operator bool() { return item->intValue != 0; }
} // namespace spades
