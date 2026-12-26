// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "language.h"

#include <cstring>

#ifndef _EE
#include <set>
#endif

namespace ps2 {
	namespace {
#include "translations_gen.h"
		static_assert(sizeof(Translations[0]) / sizeof(Translations[0][0]) == NumLanguages,
		              "translations.txt has other languages");

		int current = English;

#ifndef _EE
		std::set<std::string> untranslated;
#endif
	} // namespace

	const char *const LanguageNames[NumLanguages] = {"English", "Español", "Português"};

	void SetLanguage(int language) { current = language; }

	const char *Tr(const char *english) {
#ifdef _EE
		if (current == English)
			return english;
#endif
		int low = 0, high = NumTranslations;
		while (low < high) {
			const int middle = (low + high) / 2, order = std::strcmp(english, Translations[middle][0]);
			if (order == 0)
				return Translations[middle][current];
			if (order < 0)
				high = middle;
			else
				low = middle + 1;
		}
#ifndef _EE
		if (*english)
			untranslated.insert(english);
#endif
		return english;
	}

	std::string Fill(const char *text, const std::string &first, const std::string &second) {
		std::string out;
		for (; *text; text++) {
			if (text[0] == '{' && (text[1] == '0' || text[1] == '1') && text[2] == '}') {
				out += text[1] == '0' ? first : second;
				text += 2;
			} else {
				out += *text;
			}
		}
		return out;
	}

	std::string GetUntranslated() {
		std::string out;
#ifndef _EE
		for (const std::string &text : untranslated)
			out += text + '\n';
#endif
		return out;
	}
} // namespace ps2
