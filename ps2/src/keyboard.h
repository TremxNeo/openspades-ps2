// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "ui.h"

namespace ps2 {
	/** Types with a controller. */
	class Keyboard {
	public:
		enum class Result { None, Done, Cancelled };

		/**
		 * @param options are what L1 switches between, if there are any.
		 * @param phrases can be used instead of typing. SELECT opens the list.
		 */
		void Open(const std::string &title, const std::string &text, std::size_t longest,
		          std::vector<std::string> options = {}, int option = 0,
		          const char *const *phrases = nullptr, int numPhrases = 0);
		void Close() { open = false; }
		bool IsOpen() const { return open; }

		/** Closes itself when it returns something other than `None`. */
		Result Update(float dt, const MenuInput::Buttons &buttons);
		void Draw(Gfx &gfx, bool wide) const;

		const std::string &GetText() const { return text; }
		int GetOption() const { return option; }

	private:
		bool open = false;
		std::string title, text;
		std::size_t longest = 0;
		std::vector<std::string> options;
		int option = 0;
		const char *const *phrases = nullptr;
		int numPhrases = 0;

		int row = 0, column = 0;
		bool shift = false;
		/** The list of phrases is shown instead of the keys. */
		bool choosing = false;
		int phrase = 0;
		float time = 0.f;

		void Type(char c);
	};
} // namespace ps2
