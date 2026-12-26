// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "key_names.h"

#include <cctype>
#include <cstring>

#include "language.h"

namespace ps2 {
	namespace {
		struct Key {
			const char *name, *button;
			/** Scripts wait for this one, so "[E]" alone is enough to know what is meant. */
			bool scripted;
		};
		constexpr Key Keys[] = {
		  {"E", "D-pad down", true},    {"V", "Select + R1", true}, {"R", "Square", false},
		  {"F", "D-pad right", false},  {"M", "D-pad up", false}, {"SPACEBAR", "Cross", false},
		  {"SPACE", "Cross", false},    {"CTRL", "Circle", false}, {"SHIFT", "L3", false},
		};

		/** Letters of other alphabets have several bytes, all of them from 0x80. */
		bool InWord(const std::string &text, std::size_t i) {
			const unsigned char c = i < text.size() ? static_cast<unsigned char>(text[i]) : ' ';
			return isalnum(c) || c >= 0x80;
		}

		/** Is `word` there, whatever its case, and does it end there? */
		bool WordAt(const std::string &text, std::size_t i, const char *word) {
			const std::size_t length = strlen(word);
			for (std::size_t k = 0; k < length; k++) {
				if (i + k >= text.size() ||
				    toupper(static_cast<unsigned char>(text[i + k])) != toupper(word[k]))
					return false;
			}
			return !InWord(text, i + length);
		}

		std::string WordBefore(const std::string &text, std::size_t end) {
			while (end > 0 && text[end - 1] == ' ')
				end--;
			std::size_t start = end;
			while (start > 0 && InWord(text, start - 1))
				start--;
			return text.substr(start, end - start);
		}

		/** Is what lies from `start` to `end` the name of a key, or just a letter? */
		bool IsMeant(const std::string &text, std::size_t start, std::size_t end, bool scripted) {
			static const char *const pairs[] = {"[]", "<>", "()", "''", "\"\""};
			bool brackets = false;
			for (const char *pair : pairs) {
				if (start > 0 && end < text.size() && text[start - 1] == pair[0] &&
				    text[end] == pair[1]) {
					brackets = pair[0] == '[' || pair[0] == '<';
					start--;
					end++;
					break;
				}
			}
			if (brackets && scripted)
				return true;
			if (end < text.size() && text[end] == ' ' && WordAt(text, end + 1, "key"))
				return true;
			const std::string before = WordBefore(text, start);
			for (const char *word : {"press", "pressing", "hold", "holding", "tap", "hit", "key"}) {
				if (before.size() == strlen(word) && WordAt(before, 0, word))
					return true;
			}
			return false;
		}
	} // namespace

	std::string WithButtons(const std::string &text, bool holdsBlock) {
		std::string out;
		for (std::size_t i = 0; i < text.size();) {
			const Key *found = nullptr;
			if (i == 0 || !InWord(text, i - 1)) {
				for (const Key &key : Keys) {
					if (WordAt(text, i, key.name) &&
					    IsMeant(text, i, i + strlen(key.name), key.scripted)) {
						found = &key;
						break;
					}
				}
			}
			if (!found) {
				out += text[i++];
				continue;
			}
			// D-pad down is for choosing a colour then, and Square copies one
			const char *const button =
			  holdsBlock && !strcmp(found->name, "E") ? "Square" : found->button;
			// what is printed on the controller stays as it is
			const bool printed = !strcmp(button, "L3") || !strcmp(button, "Select + R1");
			out += printed ? button : Tr(button);
			i += strlen(found->name);
		}
		return out;
	}
} // namespace ps2
