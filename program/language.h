#pragma once
// In which language the player wrote: by the alphabet and by everyday words. Covers all the languages of the menu.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#pragma comment(lib, "user32.lib")

#include "words.h"

namespace language
{
	// The lists in use: those of this program, or those the game sent when it connected, in its order. They only change before the first line.
	inline std::vector<std::pair<std::wstring, std::wstring>>& Lists()
	{
		static std::vector<std::pair<std::wstring, std::wstring>> l = [] {
			std::vector<std::pair<std::wstring, std::wstring>> r;
			for (const auto& c : COMMON) {
				r.emplace_back(c.code, c.words);
			}
			return r;
		}();
		return l;
	}

	// The other alphabets already tell the language. Kana before the ideograms: Japanese uses both.
	inline std::wstring ByAlphabet(std::wstring_view a_t)
	{
		int russian = 0, korean = 0, japanese = 0, chinese = 0;
		for (const auto c : a_t) {
			russian += c >= 0x400 && c < 0x530;
			korean += (c >= 0xAC00 && c < 0xD7A4) || (c >= 0x1100 && c < 0x1200) || (c >= 0x3130 && c < 0x3190);
			japanese += c >= 0x3040 && c < 0x3100;
			chinese += c >= 0x4E00 && c < 0xA000;
		}
		return korean ? L"ko" : japanese ? L"ja" : chinese ? L"zh" : russian > 1 ? L"ru" : L"";
	}
	// a_talk: the language in use so far; empty = first line. Nothing here asks Windows: its detector got short sentences wrong.
	inline std::wstring Which(std::wstring_view a_t, const std::wstring& a_talk)
	{
		if (auto a = ByAlphabet(a_t); !a.empty()) {
			return a;
		}
		const auto& lists = Lists();
		std::vector<int> n(lists.size());
		// Letters only one of them uses count as a word.
		constexpr std::pair<const wchar_t*, const wchar_t*> LETTERS[]{ { L"pt", L"\u00E3\u00F5" }, { L"es", L"\u00F1\u00BF\u00A1" }, { L"de", L"\u00DF\u00E4" }, { L"fr", L"\u0153\u00F9\u00EB" }, { L"pl", L"\u0142\u017C\u0105\u0119\u015B\u0107\u017A\u0144" } };
		for (const auto& [codeOf, letters] : LETTERS) {
			for (std::size_t i = 0; i < lists.size(); ++i) {
				n[i] += lists[i].first == codeOf && a_t.find_first_of(letters) != a_t.npos;
			}
		}
		std::wstring p;
		const auto account = [&] {
			if (!p.empty()) {
				CharLowerW(p.data());
				for (std::size_t i = 0; i < lists.size(); ++i) {
					n[i] += lists[i].second.find(L" " + p + L" ") != std::wstring::npos;
				}
				p.clear();
			}
		};
		for (const auto c : a_t) {
			if (IsCharAlphaW(c) || ((c == L'\'' || c == 0x2019) && !p.empty())) {
				p += c == 0x2019 ? L'\'' : c;
			} else {
				account();
			}
		}
		account();
		const auto m = n.empty() ? 0 : *std::max_element(n.begin(), n.end());
		const auto restOf = a_talk.empty() ? std::wstring(L"en") : a_talk;
		if (!m) {
			return restOf;
		}
		// On a tie: the one of the conversation, English, the first of the list.
		const wchar_t* firstOne = nullptr;
		bool english = false;
		for (std::size_t i = 0; i < lists.size(); ++i) {
			if (n[i] == m) {
				if (a_talk == lists[i].first) {
					return a_talk;
				}
				english = english || lists[i].first == L"en";
				firstOne = firstOne ? firstOne : lists[i].first.c_str();
			}
		}
		return english ? L"en" : firstOne;
	}

	inline std::wstring FromWindows()
	{
		wchar_t b[LOCALE_NAME_MAX_LENGTH]{};
		GetUserDefaultLocaleName(b, LOCALE_NAME_MAX_LENGTH);
		const std::wstring c(b);
		return c.substr(0, c.find(L'-'));
	}

	// "pt" -> "Portuguese". With the region of their Windows when the language is the same: "Portuguese (Brazil)".
	inline std::wstring Name(const std::wstring& a_c)
	{
		wchar_t mine[LOCALE_NAME_MAX_LENGTH]{}, n[128]{};
		GetUserDefaultLocaleName(mine, LOCALE_NAME_MAX_LENGTH);
		const bool same = a_c == FromWindows();
		return GetLocaleInfoEx(same ? mine : a_c.c_str(), same ? LOCALE_SENGLISHDISPLAYNAME : LOCALE_SENGLISHLANGUAGENAME, n, 128) ? n : L"English";
	}
}
