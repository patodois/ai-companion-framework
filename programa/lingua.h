#pragma once
// Em que lingua o jogador escreveu: pelo alfabeto e pelas palavras de todo dia. Cobre todas as linguas do menu.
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

#include "palavras.h"

namespace lingua
{
	// As listas em uso: as deste programa, ou as que o jogo mandou ao se ligar, na ordem dele. So mudam antes da primeira fala.
	inline std::vector<std::pair<std::wstring, std::wstring>>& Listas()
	{
		static std::vector<std::pair<std::wstring, std::wstring>> l = [] {
			std::vector<std::pair<std::wstring, std::wstring>> r;
			for (const auto& c : COMUNS) {
				r.emplace_back(c.codigo, c.palavras);
			}
			return r;
		}();
		return l;
	}

	// Os outros alfabetos ja dizem a lingua. Kana antes dos ideogramas: o japones usa os dois.
	inline std::wstring PeloAlfabeto(std::wstring_view a_t)
	{
		int russo = 0, coreano = 0, japones = 0, chines = 0;
		for (const auto c : a_t) {
			russo += c >= 0x400 && c < 0x530;
			coreano += (c >= 0xAC00 && c < 0xD7A4) || (c >= 0x1100 && c < 0x1200) || (c >= 0x3130 && c < 0x3190);
			japones += c >= 0x3040 && c < 0x3100;
			chines += c >= 0x4E00 && c < 0xA000;
		}
		return coreano ? L"ko" : japones ? L"ja" : chines ? L"zh" : russo > 1 ? L"ru" : L"";
	}
	// a_conversa: a lingua que vinha sendo usada; vazio = primeira fala. Nada aqui pergunta ao Windows: o detector dele errava frases curtas.
	inline std::wstring Qual(std::wstring_view a_t, const std::wstring& a_conversa)
	{
		if (auto a = PeloAlfabeto(a_t); !a.empty()) {
			return a;
		}
		const auto& listas = Listas();
		std::vector<int> n(listas.size());
		// Letras que so uma delas usa valem como uma palavra.
		constexpr std::pair<const wchar_t*, const wchar_t*> LETRAS[]{ { L"pt", L"\u00E3\u00F5" }, { L"es", L"\u00F1\u00BF\u00A1" }, { L"de", L"\u00DF\u00E4" }, { L"fr", L"\u0153\u00F9\u00EB" }, { L"pl", L"\u0142\u017C\u0105\u0119\u015B\u0107\u017A\u0144" } };
		for (const auto& [cod, letras] : LETRAS) {
			for (std::size_t i = 0; i < listas.size(); ++i) {
				n[i] += listas[i].first == cod && a_t.find_first_of(letras) != a_t.npos;
			}
		}
		std::wstring p;
		const auto conta = [&] {
			if (!p.empty()) {
				CharLowerW(p.data());
				for (std::size_t i = 0; i < listas.size(); ++i) {
					n[i] += listas[i].second.find(L" " + p + L" ") != std::wstring::npos;
				}
				p.clear();
			}
		};
		for (const auto c : a_t) {
			if (IsCharAlphaW(c) || ((c == L'\'' || c == 0x2019) && !p.empty())) {
				p += c == 0x2019 ? L'\'' : c;
			} else {
				conta();
			}
		}
		conta();
		const auto m = n.empty() ? 0 : *std::max_element(n.begin(), n.end());
		const auto resto = a_conversa.empty() ? std::wstring(L"en") : a_conversa;
		if (!m) {
			return resto;
		}
		// No empate: a da conversa, o ingles, a primeira da lista.
		const wchar_t* primeira = nullptr;
		bool ingles = false;
		for (std::size_t i = 0; i < listas.size(); ++i) {
			if (n[i] == m) {
				if (a_conversa == listas[i].first) {
					return a_conversa;
				}
				ingles = ingles || listas[i].first == L"en";
				primeira = primeira ? primeira : listas[i].first.c_str();
			}
		}
		return ingles ? L"en" : primeira;
	}

	inline std::wstring DoWindows()
	{
		wchar_t b[LOCALE_NAME_MAX_LENGTH]{};
		GetUserDefaultLocaleName(b, LOCALE_NAME_MAX_LENGTH);
		const std::wstring c(b);
		return c.substr(0, c.find(L'-'));
	}

	// "pt" -> "Portuguese". Com a regiao do Windows dele quando a lingua e a mesma: "Portuguese (Brazil)".
	inline std::wstring Nome(const std::wstring& a_c)
	{
		wchar_t meu[LOCALE_NAME_MAX_LENGTH]{}, n[128]{};
		GetUserDefaultLocaleName(meu, LOCALE_NAME_MAX_LENGTH);
		const bool igual = a_c == DoWindows();
		return GetLocaleInfoEx(igual ? meu : a_c.c_str(), igual ? LOCALE_SENGLISHDISPLAYNAME : LOCALE_SENGLISHLANGUAGENAME, n, 128) ? n : L"English";
	}
}
