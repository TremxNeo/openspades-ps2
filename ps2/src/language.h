// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// The texts are in translations.txt.
#pragma once

#include <string>

namespace ps2 {
	enum { English, Spanish, Portuguese, NumLanguages };
	/** What each of them calls itself. */
	extern const char *const LanguageNames[NumLanguages];

	void SetLanguage(int language);
	/** The same in the player's language. What nobody has translated stays as it is. */
	const char *Tr(const char *english);
	inline const char *Tr(const std::string &english) { return Tr(english.c_str()); }

	/** Puts something in the place of "{0}" and "{1}". */
	std::string Fill(const char *text, const std::string &first, const std::string &second = "");
	/** Both at once. */
	inline std::string Say(const char *english, const std::string &first,
	                       const std::string &second = "") {
		return Fill(Tr(english), first, second);
	}

	/** For checks: texts that went through `Tr` without a translation. */
	std::string GetUntranslated();
} // namespace ps2
