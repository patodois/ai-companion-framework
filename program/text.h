#pragma once
// Minimal JSON, cleaning of the answer and cutting into sentences. No network and no window: tested in tests.cpp.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace json
{
	inline std::string Quotes(std::string_view a_t)
	{
		static constexpr char H[] = "0123456789abcdef";
		std::string r = "\"";
		for (const char ch : a_t) {
			const auto c = static_cast<unsigned char>(ch);
			if (c == '"' || c == '\\') {
				r += '\\';
				r += ch;
			} else if (c == '\n') {
				r += "\\n";
			} else if (c < 0x20) {
				r += "\\u00";
				r += H[c >> 4];
				r += H[c & 15];
			} else {
				r += ch;
			}
		}
		return r + '"';
	}

	inline void Utf8(std::string& a_s, std::uint32_t a_c)
	{
		if (a_c < 0x80) {
			a_s += static_cast<char>(a_c);
		} else if (a_c < 0x800) {
			a_s += static_cast<char>(0xC0 | (a_c >> 6));
			a_s += static_cast<char>(0x80 | (a_c & 63));
		} else if (a_c < 0x10000) {
			a_s += static_cast<char>(0xE0 | (a_c >> 12));
			a_s += static_cast<char>(0x80 | ((a_c >> 6) & 63));
			a_s += static_cast<char>(0x80 | (a_c & 63));
		} else {
			a_s += static_cast<char>(0xF0 | (a_c >> 18));
			a_s += static_cast<char>(0x80 | ((a_c >> 12) & 63));
			a_s += static_cast<char>(0x80 | ((a_c >> 6) & 63));
			a_s += static_cast<char>(0x80 | (a_c & 63));
		}
	}

	struct ValueOf
	{
		enum Kind { kNothing, kBool, kNumber, kText, kList, kObjectOf } kind{ kNothing };
		double number{ 0 };
		std::string text;
		std::vector<ValueOf> list;
		std::map<std::string, ValueOf> objectOf;

		const ValueOf& operator[](const char* a_k) const
		{
			static const ValueOf nothing;
			const auto i = objectOf.find(a_k);
			return i == objectOf.end() ? nothing : i->second;
		}
		const ValueOf& operator[](int a_i) const
		{
			static const ValueOf nothing;
			return a_i >= 0 && static_cast<std::size_t>(a_i) < list.size() ? list[static_cast<std::size_t>(a_i)] : nothing;
		}
	};

	class Reader
	{
	public:
		explicit Reader(std::string_view a_t) : t(a_t) {}
		bool Read(ValueOf& a_v) { return One(a_v, 0) && (SpaceOf(), i == t.size()); }

	private:
		std::string_view t;
		std::size_t i{ 0 };

		void SpaceOf()
		{
			while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) {
				++i;
			}
		}
		bool Come(char a_c)
		{
			SpaceOf();
			if (i < t.size() && t[i] == a_c) {
				++i;
				return true;
			}
			return false;
		}
		bool HexText(std::uint32_t& a_v)
		{
			if (i + 4 > t.size()) {
				return false;
			}
			a_v = 0;
			for (int k = 0; k < 4; ++k) {
				const char c = t[i++];
				const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
				if (d < 0) {
					return false;
				}
				a_v = a_v * 16 + static_cast<std::uint32_t>(d);
			}
			return true;
		}
		bool Text(std::string& a_s)
		{
			if (!Come('"')) {
				return false;
			}
			while (i < t.size()) {
				const char c = t[i++];
				if (c == '"') {
					return true;
				}
				if (c != '\\') {
					a_s += c;
					continue;
				}
				if (i >= t.size()) {
					return false;
				}
				const char e = t[i++];
				if (e == 'u') {
					std::uint32_t a = 0, b = 0;
					if (!HexText(a)) {
						return false;
					}
					if (a >= 0xD800 && a < 0xDC00 && t.substr(i, 2) == "\\u") {
						i += 2;
						if (!HexText(b)) {
							return false;
						}
						a = b >= 0xDC00 && b < 0xE000 ? 0x10000 + ((a - 0xD800) << 10) + (b - 0xDC00) : 0xFFFD;
					} else if (a >= 0xD800 && a < 0xE000) {
						a = 0xFFFD;
					}
					Utf8(a_s, a);
				} else {
					a_s += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
				}
			}
			return false;
		}
		bool One(ValueOf& a_v, int a_background)
		{
			SpaceOf();
			if (i >= t.size() || a_background > 32) {
				return false;
			}
			const char c = t[i];
			if (c == '"') {
				a_v.kind = ValueOf::kText;
				return Text(a_v.text);
			}
			if (c == '{') {
				++i;
				a_v.kind = ValueOf::kObjectOf;
				if (Come('}')) {
					return true;
				}
				do {
					std::string k;
					if (!Text(k) || !Come(':') || !One(a_v.objectOf[k], a_background + 1)) {
						return false;
					}
				} while (Come(','));
				return Come('}');
			}
			if (c == '[') {
				++i;
				a_v.kind = ValueOf::kList;
				if (Come(']')) {
					return true;
				}
				do {
					if (!One(a_v.list.emplace_back(), a_background + 1)) {
						return false;
					}
				} while (Come(','));
				return Come(']');
			}
			for (const auto* p : { "true", "false", "null" }) {
				if (t.substr(i, std::char_traits<char>::length(p)) == p) {
					i += std::char_traits<char>::length(p);
					a_v.kind = *p == 'n' ? ValueOf::kNothing : ValueOf::kBool;
					a_v.number = *p == 't';
					return true;
				}
			}
			const auto a = i;
			while (i < t.size() && (std::string_view("+-.eE0123456789").find(t[i]) != std::string_view::npos)) {
				++i;
			}
			if (i == a) {
				return false;
			}
			a_v.kind = ValueOf::kNumber;
			a_v.number = std::strtod(std::string(t.substr(a, i - a)).c_str(), nullptr);
			return true;
		}
	};
}

// Receives the answer bit by bit and returns sentences ready to be spoken.
// Separates the <name:value> tags the model puts in the answer from what is to be said.
class Tags
{
public:
	struct Part
	{
		bool tag;
		std::string text;  // of the tag: "name:value", in lowercase
	};
	std::vector<Part> More(std::string_view a_t)
	{
		std::vector<Part> r;
		const auto say = [&](char c) {
			if (r.empty() || r.back().tag) {
				r.push_back({ false, {} });
			}
			r.back().text += c;
		};
		for (const char c : a_t) {
			if (c == '<') {
				isOpen = true;  // another left open is junk: gone
				inside.clear();
			} else if (!isOpen) {
				say(c);
			} else if (c == '>') {
				isOpen = false;
				if (inside.find(':') != std::string::npos) {
					r.push_back({ true, inside });
				}
			} else if (c == '{' || c == '}') {
				// the model copied the braces of the rules: what is inside counts
			} else if (inside.size() < 60) {
				inside += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
			} else {
				isOpen = false;  // too long for a tag: never read aloud
			}
		}
		return r;
	}

private:
	bool isOpen{ false };
	std::string inside;
};

class Sentences
{
public:
	explicit Sentences(std::size_t a_longOne = 220) :
		longOne(a_longOne) {}
	// A gesture in the middle of the speech becomes an invisible letter in the exact place: MARK + its number. It travels with the text until the sentence goes out.
	static constexpr char MARK = 0x0E;
	static constexpr int MARKS = 0x20 - MARK;
	static bool IsMark(char c) { return c >= MARK && c < 0x20; }
	void Mark(int a_n) { raw += static_cast<char>(MARK + a_n); }
	// Those left without a sentence after them.
	std::string LeftOver() { return std::exchange(leftOver, {}); }

	std::vector<std::string> More(std::string_view a_t)
	{
		std::copy_if(a_t.begin(), a_t.end(), std::back_inserter(raw), [](char c) { return !IsMark(c); });
		Clean(false);
		return Cut(false);
	}
	std::vector<std::string> FinishAt()
	{
		Clean(true);
		return Cut(true);
	}

private:
	std::string raw;    // there may still be half a letter or half a *gesture*
	std::string cleaned;  // ready to cut
	std::string leftOver;  // marks waiting for the next sentence
	bool firstOne{ true };
	std::size_t longOne;  // what the voice can take at once

	static void Letter(std::string& a_s, std::uint32_t a_c, std::string_view a_original)
	{
		switch (a_c) {
		case 0x2018: case 0x2019: case 0x02BC: a_s += '\''; return;
		case 0x201C: case 0x201D: a_s += '"'; return;
		case 0x2013: case 0x2014: a_s += ", "; return;
		case 0x2026: a_s += "..."; return;
		// The wide punctuation of Chinese and Japanese: without this the sentence never ends and the voice does not read it.
		case 0x3002: a_s += ". "; return;
		case 0xFF01: a_s += "! "; return;
		case 0xFF1F: a_s += "? "; return;
		case 0xFF0C: case 0x3001: a_s += ", "; return;
		case 0xFF1A: a_s += ": "; return;
		case 0xFF1B: a_s += "; "; return;
		case 0x300C: case 0x300D: a_s += '"'; return;
		case 0x00A0: case 0x202F: case 0x3000: case '\n': case '\r': case '\t': a_s += ' '; return;
		case '#': case '`': case '_': case '~': return;
		default: break;
		}
		if (a_c < 0x20 && IsMark(static_cast<char>(a_c))) {
			a_s += static_cast<char>(a_c);
			return;
		}
		if (a_c < 0x20 || (a_c >= 0x2190 && a_c < 0x2C00) || a_c >= 0xE000) {
			return;  // drawings and emojis: the voice does not read them and the subtitle does not show them
		}
		a_s += a_original;
	}

	void Clean(bool a_finishAt)
	{
		std::size_t i = 0;
		while (i < raw.size()) {
			const auto c = static_cast<unsigned char>(raw[i]);
			if (c == '*') {
				// *gesture* goes out whole; *emphasis* of one or two words stays without the asterisks.
				std::size_t a = i;
				while (a < raw.size() && raw[a] == '*') {
					++a;
				}
				if (a == raw.size() && !a_finishAt) {
					break;
				}
				const auto f = raw.find('*', a);
				if (f == std::string::npos) {
					if (!a_finishAt && raw.size() - a < 200) {
						break;
					}
					i = a;
					continue;
				}
				const auto inside = raw.substr(a, f - a);
				std::size_t spaces = 0;
				for (const char d : inside) {
					spaces += d == ' ';
				}
				std::size_t after = f;
				while (after < raw.size() && raw[after] == '*') {
					++after;
				}
				if (spaces < 2) {
					raw.replace(i, after - i, inside);
				} else {
					raw.erase(i, after - i);
				}
				continue;
			}
			const std::size_t n = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
			if (i + n > raw.size()) {
				if (!a_finishAt) {
					break;
				}
				i = raw.size();
				break;
			}
			std::uint32_t v = n == 1 ? c : c & (0xFF >> (n + 1));
			for (std::size_t k = 1; k < n; ++k) {
				v = (v << 6) | (static_cast<unsigned char>(raw[i + k]) & 63);
			}
			if (!(n == 1 && c >= 0x80)) {
				Letter(cleaned, v, std::string_view(raw).substr(i, n));
			}
			i += n;
		}
		raw.erase(0, i);
		std::string s;
		for (const char ch : cleaned) {
			// The marks always stay after the space, attached to the next word: they do not disturb the cut or double spaces.
			auto m = s.size();
			while (m > 0 && IsMark(s[m - 1])) {
				--m;
			}
			if (ch == ' ') {
				if (m > 0 && s[m - 1] != ' ') {
					s.insert(m, 1, ' ');
				}
				continue;
			}
			if (ch == ',' && m > 0 && s[m - 1] == ' ') {
				s.erase(m - 1, 1);
			}
			s += ch;
		}
		cleaned = std::move(s);
	}

	static bool Shortened(std::string_view a_t)
	{
		for (const auto* p : { "Mr.", "Mrs.", "Ms.", "Dr.", "Dra.", "Sr.", "Sra.", "Srta.", "St.", "vs.", "No.", "Sgt.", "Gen.", "Col.", "Capt.", "Lt." }) {
			const std::string_view v(p);
			if (a_t.size() >= v.size() && a_t.substr(a_t.size() - v.size()) == v && (a_t.size() == v.size() || a_t[a_t.size() - v.size() - 1] == ' ')) {
				return true;
			}
		}
		return false;
	}

	std::vector<std::string> Cut(bool a_finishAt)
	{
		std::vector<std::string> r;
		std::size_t a = 0, comma = 0;
		for (std::size_t i = 0; i < cleaned.size(); ++i) {
			const char c = cleaned[i];
			if ((c == ',' || c == ';' || c == ':') && i + 1 < cleaned.size() && cleaned[i + 1] == ' ') {
				comma = i + 1;
			}
			std::size_t cutAt = 0;
			if (c == '.' || c == '!' || c == '?') {
				std::size_t f = i + 1;
				while (f < cleaned.size() && (cleaned[f] == '"' || cleaned[f] == '\'' || cleaned[f] == ')')) {
					++f;
				}
				if (f < cleaned.size() && cleaned[f] == ' ' && f - a >= (firstOne ? 12U : 24U) && !Shortened(std::string_view(cleaned).substr(a, i + 1 - a))) {
					cutAt = f;
				}
			}
			if (!cutAt && i - a >= longOne && c == ' ') {
				cutAt = comma > a + 24 ? comma : i;
			}
			if (cutAt) {
				Store(r, cleaned.substr(a, cutAt - a));
				firstOne = false;  // the first may be short: it is the one that makes people wait
				a = cutAt;
				i = cutAt;
			}
		}
		cleaned.erase(0, a);
		if (a_finishAt) {
			Store(r, cleaned);
			cleaned.clear();
		}
		return r;
	}

	void Store(std::vector<std::string>& a_r, std::string a_s)
	{
		a_s.insert(0, std::exchange(leftOver, {}));
		while (!a_s.empty() && a_s.front() == ' ') {
			a_s.erase(0, 1);
		}
		while (!a_s.empty() && a_s.back() == ' ') {
			a_s.pop_back();
		}
		for (const char c : a_s) {
			if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 0x80) {
				a_r.push_back(std::move(a_s));
				return;
			}
		}
		std::copy_if(a_s.begin(), a_s.end(), std::back_inserter(leftOver), IsMark);
	}
};

// "data: {...}" lines that arrive cut at any point.
class Events
{
public:
	template <class F>
	void More(std::string_view a_t, F&& a_f)
	{
		b.append(a_t);
		std::size_t i = 0, f = 0;
		while ((f = b.find('\n', i)) != std::string::npos) {
			auto l = std::string_view(b).substr(i, f - i);
			if (!l.empty() && l.back() == '\r') {
				l.remove_suffix(1);
			}
			if (l.substr(0, 5) == "data:") {
				l.remove_prefix(5);
				while (!l.empty() && l.front() == ' ') {
					l.remove_prefix(1);
				}
				a_f(l);
			}
			i = f + 1;
		}
		b.erase(0, i);
	}

private:
	std::string b;
};
