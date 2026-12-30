#pragma once
// The recognizer does not know the names of the game: "Hawthorne" comes out as "Hall thorn", "Paul Torn" or "Halter". There is no list of mistakes here.
// Each word is turned into sounds and compared with the sounds of the names. What makes a word suspicious is general too: it is not an everyday word,
// or the recognizer itself wrote it as a name, or it is where people put the name of who they are talking to ("Halter, come here.").
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace names
{
	using Words = std::unordered_set<std::string>;  // everyday English words, in lower case

	inline std::string Bare(std::string_view a_s)
	{
		std::string r;
		for (const char c : a_s) {
			if (const char m = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); m >= 'a' && m <= 'z') {
				r += m;
			}
		}
		return r;
	}
	inline bool Vowel(char c) { return std::string_view("aeiouy").find(c) != std::string_view::npos; }

	// How a word sounds, more or less: one letter for each consonant or group of vowels. C = ch, S = sh, T = th. Takes the result of Bare.
	inline std::string Sounds(std::string_view p)
	{
		std::string r;
		const bool silentE = p.size() > 3 && p.back() == 'e' && !Vowel(p[p.size() - 2]);
		const auto n = p.size() - (silentE ? 1 : 0);
		const auto at = [&](std::size_t i) { return i < p.size() ? p[i] : '\0'; };
		for (std::size_t i = 0; i < n;) {
			const char c = p[i], d = at(i + 1);
			const auto put = [&](std::string_view a_s, std::size_t a_n) {
				for (const char x : a_s) {
					if (r.empty() || r.back() != x) {
						r += x;
					}
				}
				i += a_n;
			};
			if (c == 't' && d == 'c' && at(i + 2) == 'h') {
				put("C", 3);
			} else if (d == 'h' && (c == 'c' || c == 's' || c == 'p' || c == 't' || c == 'w')) {
				put(c == 'c' ? "C" : c == 's' ? "S" : c == 'p' ? "f" : c == 't' ? "T" : "w", 2);
			} else if (c == 'g' && d == 'h') {
				put(i ? "" : "g", 2);
			} else if (c == 'c' && d == 'k') {
				put("k", 2);
			} else if (c == 'd' && d == 'g') {
				put("j", 2);
			} else if (!i && ((c == 'w' && d == 'r') || (c == 'r' && d == 'h'))) {
				put("r", 2);
			} else if (!i && c == 'k' && d == 'n') {
				put("n", 2);
			} else if (c == 'q') {
				put(d == 'u' ? "kw" : "k", d == 'u' ? 2 : 1);
			} else if (c == 'x') {
				put("ks", 1);
			} else if (Vowel(c) && !(c == 'y' && !i && Vowel(d))) {
				auto k = i;
				while (k < n && Vowel(p[k])) {
					++k;
				}
				const auto t = p.substr(i, k - i);
				put(t == "au" || t[0] == 'o' ? "o" : t[0] == 'u' ? "u" : t[0] == 'a' && t != "ai" && t != "ay" ? "a" : "i", k - i);
			} else {
				put(c == 'c' ? d == 'e' || d == 'i' || d == 'y' ? "s" : "k" : c == 'g' && silentE && i + 1 == n ? "j" : std::string_view(&c, 1), 1);
			}
		}
		return r;
	}

	// "Q. Ray", "QAE": letters said one by one, written as they sound. Any other word comes back as it is.
	inline std::string Spelled(const std::string& a_w)
	{
		constexpr const char* how[]{ "ay", "bee", "see", "dee", "ee", "ef", "jee", "aitch", "eye", "jay", "kay", "el", "em", "en", "oh", "pee", "ku", "ar", "es", "tee", "u", "vee", "double", "ex", "why", "zee" };
		std::string r;
		std::size_t letters = 0;
		for (const char c : a_w) {
			if (c >= 'A' && c <= 'Z') {
				r += how[c - 'A'];
				++letters;
			} else if (c >= 'a' && c <= 'z') {
				return a_w;
			}
		}
		return letters < 1 || letters > 4 || (letters == 1 && (a_w[0] == 'A' || a_w[0] == 'I')) ? a_w : r;
	}

	// From 0, the same sounds, up. Vowels weigh little: they are what an accent changes the most.
	inline float FarAway(std::string_view a, std::string_view b)
	{
		const auto vowel = [](char c) { return c == 'a' || c == 'i' || c == 'o' || c == 'u'; };
		const auto lose = [&](char c) { return vowel(c) || c == 'w' || c == 'y' || c == 'h' ? 0.35F : 0.8F; };
		const auto change = [&](char x, char y) {
			if (x == y) {
				return 0.0F;
			}
			if (vowel(x) || vowel(y)) {
				return vowel(x) && vowel(y) ? 0.25F : x == 'w' || x == 'y' || y == 'w' || y == 'y' ? 0.7F : 1.1F;
			}
			for (const std::string_view g : { "tdT", "szT", "fvT", "kg", "pb", "CSj", "mn", "wv", "rlw", "tC", "zj" }) {
				if (g.find(x) != g.npos && g.find(y) != g.npos) {
					return 0.35F;
				}
			}
			return (x == 's' && y == 'S') || (x == 'S' && y == 's') ? 0.3F : 1.0F;
		};
		if (a.empty() || b.empty()) {
			return 9;
		}
		std::vector<float> v(b.size() + 1);
		for (std::size_t k = 0; k < b.size(); ++k) {
			v[k + 1] = v[k] + lose(b[k]);
		}
		for (const char x : a) {
			auto corner = v[0];
			v[0] += lose(x);
			for (std::size_t k = 0; k < b.size(); ++k) {
				const auto exchange = corner + change(x, b[k]);
				corner = v[k + 1];
				v[k + 1] = std::min({ corner + lose(x), v[k] + lose(b[k]), exchange });
			}
		}
		return (v.back() + (change(a[0], b[0]) > 0.35F ? 0.4F : 0.0F)) / static_cast<float>(std::max(a.size(), b.size()));  // the first sound is the one people hear best
	}

	// "Name = word, two words" also says what must never become that name.
	inline std::string NameOnly(const std::string& a_line)
	{
		const auto s = a_line.substr(0, a_line.find('='));
		const auto a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
		return a == s.npos ? std::string{} : s.substr(a, b - a + 1);
	}

	// a_nameList: one per line. Those before the first empty line are close to the player, and the first line is who they are talking to, "Hawthorne, Tessa" if it may be any
	// of them. An empty line first = nobody is close.
	// a_language: "en", another one, or empty if it is not known.
	inline std::string Correct(const std::string& a_t, const std::string& a_nameList, const Words& a_everyday, std::string_view a_language = {})
	{
		struct Name
		{
			std::string written, bare, sounds;
			std::vector<std::string> never;
			float close;
		};
		std::vector<Name> all;
		std::unordered_set<std::string> exact;
		std::istringstream n(a_nameList), f(a_t);
		std::vector<std::pair<std::string, float>> lines;  // each name and how close it is
		float close = 0.11F;
		for (std::string l; std::getline(n, l);) {
			if (NameOnly(l).empty()) {
				close = 0;
			} else if (close > 0.1F && l.find('=') == l.npos) {
				std::istringstream who(l);
				for (std::string w; std::getline(who, w, ',');) {
					lines.emplace_back(w, close);
				}
			} else {
				lines.emplace_back(l, close);
			}
			close = std::min(close, 0.05F);
		}
		for (const auto& [l, nearness] : lines) {
			const auto x = NameOnly(l);
			auto b = Bare(x);
			std::istringstream words(x);
			for (std::string w; words >> w;) {
				if (auto y = Bare(w); !a_everyday.contains(y)) {
					exact.insert(std::move(y));
				}
			}
			const bool plain = std::none_of(x.begin(), x.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80 || (c >= '0' && c <= '9'); });
			if (b.size() < 4 || !plain) {
				continue;
			}
			exact.insert(b);
			auto same = std::find_if(all.begin(), all.end(), [&](const Name& a) { return a.bare == b; });
			if (same == all.end()) {
				auto s = Sounds(b);
				all.push_back({ x, std::move(b), std::move(s), {}, nearness });
				same = all.end() - 1;
			}
			if (const auto i = l.find('='); i != l.npos) {
				std::istringstream q(l.substr(i + 1));
				for (std::string w; std::getline(q, w, ',');) {
					same->never.push_back(Bare(w));
				}
			}
		}
		std::vector<std::string> p;
		for (std::string x; f >> x;) {
			p.push_back(std::move(x));
		}
		const auto known = [&](const std::string& a_w) {
			const auto b = Bare(a_w.substr(0, a_w.find('\'')));  // "I'm", "they've"
			return b.empty() || b == "i" || a_everyday.contains(b) || (b.size() > 2 && b.back() == 's' && a_everyday.contains(b.substr(0, b.size() - 1)));
		};
		// In a language whose words are not known here, an unknown word says nothing.
		const auto howMany = static_cast<std::size_t>(std::count_if(p.begin(), p.end(), known));
		const bool english = !a_everyday.empty() && (a_language == "en" || (a_language.empty() && (p.size() < 3 || howMany * 2 >= p.size())));
		const auto period = [](const std::string& a_w) { const auto i = a_w.find_last_not_of(".,!?;:"); return a_w.substr(i == a_w.npos ? 0 : i + 1); };
		const auto isExact = [&](const std::string& a_w) { const auto b = Bare(a_w); return exact.contains(b) || (b.size() > 3 && b.back() == 's' && exact.contains(b.substr(0, b.size() - 1))); };
		const auto greeting = [](std::string_view b) { return b == "hey" || b == "hi" || b == "hello" || b == "oh" || b == "okay" || b == "thanks"; };
		std::string r;
		for (std::size_t i = 0; i < p.size();) {
			std::string best;
			float smallest = 99;
			std::size_t uses = 1;
			const bool begins = !i || std::string_view(".!?").find(p[i - 1].back()) != std::string_view::npos;
			std::string glued;
			for (std::size_t u = 1; u <= 3 && i + u <= p.size() && (u == 1 ? !isExact(p[i]) : (period(p[i + u - 2]).empty() || (p[i + u - 2].size() == 2 && p[i + u - 2][1] == '.')) && !isExact(p[i + u - 1])); ++u) {
				const auto& last = p[i + u - 1];
				glued += Spelled(last);
				const auto b = Bare(glued);
				bool unknown = false, capital = false;
				for (std::size_t k = i; k < i + u; ++k) {
					const auto& w = p[k];
					capital = capital || (w[0] >= 'A' && w[0] <= 'Z' && !(w[0] == 'I' && (w.size() == 1 || w[1] == '\'' || w[1] == ',')) && !(k == i && begins) && a_language != "de");  // in German, all nouns have one
					unknown = unknown || (english ? !known(w) : w[0] >= 'A' && w[0] <= 'Z' && !(k == i && begins) && a_language != "de");
				}
				const auto before = i ? Bare(p[i - 1]) : "";
				if (u == 2 && greeting(Bare(p[i]))) {
					break;  // "Hey" is never the start of a name
				}
				const bool calls = (begins || !period(p[i - 1]).empty() || greeting(before)) &&
				                   (!period(last).empty() || i + u == p.size());
				const bool owner = last.size() > 2 && last.find("'s") != last.npos;
				for (int plural = owner ? 1 : 0; plural < 2; ++plural) {
					if (b.size() < 3 || (plural && (b.back() != 's' || b.size() < 5))) {
						continue;
					}
					const auto root = plural ? b.substr(0, b.size() - 1) : b;
					const auto s = Sounds(root);
					for (const auto& x : all) {
						const auto size = x.sounds.size();
						if (plural && !owner && (x.bare.back() == 's' || (x.close > 0.1F && calls))) {
							continue;
						}
						// How different it may be: a lot if there is no such word and it was written as a name, less if only one of the two. A short name needs one of the two: "tess" in lower case is no Tess. Everyday words only give way
						// when two or three of them together sound like a long name, or when they are where one calls somebody.
						const bool who = x.close > 0.1F && calls, named = capital || (x.close > 0 && calls);
						auto limit = unknown && (named || size >= 5) ? (named ? 0.27F : 0.13F) - (size < 5 ? 0.08F : 0.0F) - (u > 1 ? 0.04F : 0.0F) + (x.close > 0 && named ? 0.05F : 0.0F) + (who ? 0.06F : 0.0F) : capital ? u > 1 ? 0.045F : 0.1F : u > 1 && size >= 6 ? 0.045F : -1.0F;
						if (who) {
							limit = std::max(limit, u > 1 && size >= 6 ? 0.18F : 0.13F);
						}
						const auto apart = s.size() > size ? s.size() - size : size - s.size();
						if (limit < 0 || static_cast<float>(apart) * 0.35F > limit * static_cast<float>(std::max(s.size(), size)) || std::find(x.never.begin(), x.never.end(), b) != x.never.end() ||
							std::find(x.never.begin(), x.never.end(), root) != x.never.end()) {
							continue;
						}
						const auto d = FarAway(s, x.sounds);  // people call who is in front of them, not somebody far away with a closer name
						if (u > 1 && d <= limit && FarAway(Sounds(std::string_view(root).substr(std::min(root.size(), Bare(Spelled(p[i])).size()))), x.sounds) <= d) {
							continue;  // the name starts at the next word: "a Hawthorn"
						}
						if (const auto rank = d - (who ? 0.3F : x.close) + 0.01F * static_cast<float>(plural); d <= limit && rank < smallest) {
							smallest = rank;
							best = x.written + (plural ? owner ? "'s" : "s" : "") + period(last);
							uses = u;
						}
					}
				}
			}
			if (best.empty()) {  // already right, perhaps without its capital letter
				best = p[i];
				for (const auto& x : all) {
					const auto b = Bare(p[i]);
					const bool plural = b == x.bare + "s";
					if ((b == x.bare || plural) && !a_everyday.contains(b) && x.written.find(' ') == x.written.npos) {
						best = x.written + (plural ? p[i].find("'s") != p[i].npos ? "'s" : "s" : "") + period(p[i]);
						break;
					}
				}
			}
			r += (r.empty() ? "" : " ") + best;
			i += uses;
		}
		return r;
	}
}
