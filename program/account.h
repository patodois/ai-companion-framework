#pragma once
// The service with an account: instead of a key, the player connects this PC to their account, and instead of a finished text the program sends only the
// fields of the character. The rules, the model and the size of the context belong to the server. Here the texts are only built and read; the network is
// in main.cpp. Off by default: it only exists when the program is compiled with AICF_ACCOUNT (docs/BUILDING.md).
#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "memories.h"
#include "text.h"

namespace account
{
#ifdef AICF_ACCOUNT
	constexpr bool POWERED_ON = true;
#else
	constexpr bool POWERED_ON = false;
#endif
	constexpr int CONTEXT_TOKENS = 8000;  // fixed on the server
	constexpr int SECONDS_OF = 60;    // the longest answer it accepts

	// The maximum of each field, on the server. A longer field gets the whole request refused, so the cut is made here.
	constexpr std::size_t MAX_SITUATION = 6000, MAX_GESTURES = 800, MAX_PROFILE = 6000, MAX_ACTIONS = 2000, MAX_NOTES = 600, MAX_SPEECH = 2000, MAX_ANSWER = 4000, MAX_WHEN = 160,
		MAX_HEARD = 600, MAX_HEARD_LINES = 60, MAX_ABOUT = 900, MAX_FACT = 300, MAX_FACTS = 60, MAX_MOMENT = 400, MAX_MOMENTS = 32, MAX_EXCHANGES = 200, MAX_OCCASIONS = 20, MAX_IMAGE = 600000;

	// Without splitting a character in the middle. In bytes, which are never fewer than the letters the server counts.
	inline std::string Until(std::string a_t, std::size_t a_max)
	{
		if (a_t.size() > a_max) {
			while (a_max && (static_cast<unsigned char>(a_t[a_max]) & 0xC0) == 0x80) {
				--a_max;
			}
			a_t.resize(a_max);
		}
		return a_t;
	}

	// Between our brackets the server accepts no others, and no line break.
	inline std::string WithoutBrackets(std::string a_t, std::size_t a_max)
	{
		for (auto& c : a_t) {
			c = c == '[' ? '(' : c == ']' ? ')' : static_cast<unsigned char>(c) < 0x20 || c == 0x7F ? ' ' : c;
		}
		return Until(std::move(a_t), a_max);
	}

	// A list "a, b, c" cut between two names, never in the middle of one.
	inline std::string List(const std::string& a_t, std::size_t a_max)
	{
		if (a_t.size() <= a_max) {
			return a_t;
		}
		const auto i = a_t.rfind(", ", a_max);
		return i == a_t.npos ? std::string{} : a_t.substr(0, i);
	}

	// Only letters, spaces and parentheses: "Chinese (Simplified, China)" becomes "Chinese (Simplified China)".
	inline std::string Language(const std::string& a_t)
	{
		std::string s;
		for (const char c : a_t) {
			const auto u = static_cast<unsigned char>(c);
			s += u >= 0x80 || (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || c == '(' || c == ')' ? std::string(1, c) : c == ',' || c == '\'' || c == '.' ? "" : " ";
		}
		s = memory::SingleLine(s, 40);
		return s.empty() ? "English" : s;
	}

	struct World
	{
		std::string name, feelings, languageNote, imageNote, example, nobodyKnows;
	};
	struct Character
	{
		World world;
		std::string profile;
		std::vector<std::string> occasions;
		double temperature{ 1.0 };
		int secondsOf{ 60 };
		bool speech{ true };  // false = an animal: it only goes when false, and the server uses the short rules
		bool memory{ true }, about{ true }, age{ false }, feel{ true }, see{ true }, mirror{ true }, sides{ true }, look{ false }, come{ false };
		std::string actions, actionNotes, gestures, faces;
		double lettersPerToken{ 3.0 };
	};
	struct Speech
	{
		std::vector<std::string> heard;
		std::string situation, language, text;
		bool moment{ false };  // nobody talked to them: something happened
	};

	inline std::string Texts(const std::vector<std::string>& a_v, std::size_t a_max, std::size_t a_howManyOf)  // the newest are at the end
	{
		std::string s = "[";
		for (auto i = a_v.size() > a_howManyOf ? a_v.size() - a_howManyOf : 0; i < a_v.size(); ++i) {
			s += (s.size() > 1 ? "," : "") + json::Quotes(Until(a_v[i], a_max));
		}
		return s + "]";
	}

	// a_from, a_until: the exchanges that go. Those the server would leave out anyway do not even leave here.
	inline std::string Body(const char* a_kind, const Character& a_p, const memory::Knows& a_s, std::size_t a_from, std::size_t a_until, const std::string& a_restOf)
	{
		const auto field = [](const char* k, const std::string& v) { return "\"" + std::string(k) + "\":" + json::Quotes(v); };
		const auto key = [](const char* k, bool v) { return ",\"" + std::string(k) + "\":" + (v ? "true" : "false"); };
		std::string world;
		const auto put = [&](const char* k, const std::string& v) { world += v.empty() ? "" : (world.empty() ? "" : ",") + field(k, v); };
		put("name", Until(a_p.world.name, 80));
		put("feelings", List(a_p.world.feelings, 300));
		put("languageNote", WithoutBrackets(a_p.world.languageNote, 300));
		put("pictureNote", Until(a_p.world.imageNote, 500));
		put("memoryExample", Until(a_p.world.example, 300));
		put("nobodyKnows", WithoutBrackets(a_p.world.nobodyKnows, 600));
		char n[64]{};
		std::snprintf(n, sizeof(n), "\"temperature\":%.1f,\"maxSeconds\":%d", std::clamp(a_p.temperature, 0.0, 1.5), std::clamp(a_p.secondsOf, 10, SECONDS_OF));
		std::string b = "{" + field("kind", a_kind) + ",\"world\":{" + world + "}," + field("profile", Until(a_p.profile, MAX_PROFILE)) + (a_p.speech ? "" : ",\"speech\":false") + ",\"occasions\":" + Texts(a_p.occasions, 30, MAX_OCCASIONS) +
		                ",\"settings\":{" + n + key("memory", a_p.memory) + key("aboutPlayer", a_p.about) + key("actions", a_p.age) + "," + field("actionList", Until(a_p.actions, MAX_ACTIONS)) + "," +
		                field("actionNotes", Until(a_p.actionNotes, MAX_NOTES)) + key("feelings", a_p.feel) + key("sight", a_p.see) + key("mirror", a_p.mirror) + key("lookAround", a_p.sides) +
		                key("look", a_p.look) + key("come", a_p.come) + "," + field("emotes", List(a_p.gestures, MAX_GESTURES)) + "," + field("faces", List(a_p.faces, MAX_GESTURES)) +
		                "},\"memory\":{" + field("about", Until(a_s.about, MAX_ABOUT)) + ",\"facts\":" + Texts(a_s.facts, MAX_FACT, MAX_FACTS) + ",\"moments\":" + Texts(a_s.moments, MAX_MOMENT, MAX_MOMENTS) + ",\"exchanges\":[";
		a_until = std::min(a_until, a_s.exchanges.size());
		a_from = std::max(a_from, a_until > MAX_EXCHANGES ? a_until - MAX_EXCHANGES : 0);
		for (auto i = a_from; i < a_until; ++i) {
			const auto& t = a_s.exchanges[i];
			b += (i > a_from ? ",{" : "{") + field("when", WithoutBrackets(t.when, MAX_WHEN)) + ",\"heard\":" + Texts(t.heard, MAX_HEARD, MAX_HEARD_LINES) + "," + field("player", Until(t.playerId, MAX_SPEECH)) + "," + field("character", Until(t.companionId, MAX_ANSWER)) + "}";
		}
		std::snprintf(n, sizeof(n), "]},\"bytesPerToken\":%.6f", std::clamp(a_p.lettersPerToken, 1.0, 3.0));
		return b + n + a_restOf + "}";
	}

	inline std::string Line(const Speech& a_f)
	{
		return ",\"line\":{\"heard\":" + Texts(a_f.heard, MAX_HEARD, MAX_HEARD_LINES) + ",\"situation\":" + json::Quotes(WithoutBrackets(a_f.situation, MAX_SITUATION)) + ",\"language\":" + json::Quotes(Language(a_f.language)) + "," +
		       (a_f.moment ? "\"moment\":" : "\"player\":") + json::Quotes(Until(a_f.text, MAX_SPEECH)) + "}";
	}

	// a_jpg: in base64; empty = the game could not get the image, or the model did not want it.
	inline std::string View(const std::string& a_target, const std::string& a_jpg)
	{
		return ",\"view\":{\"target\":" + json::Quotes(a_target) + ",\"jpeg\":" + (a_jpg.empty() || a_jpg.size() > MAX_IMAGE ? "null" : "\"" + a_jpg + "\"") + "}";
	}

	// ------------------------------------------------------------ connecting the account
	struct Requested
	{
		std::string secret;  // only for this program; never shown on the screen or in the log
		std::string code;   // what the player reads and confirms on the page
		std::string page;
		int lasts{ 0 }, waiting{ 5 };
	};

	// The page only opens in the browser if it belongs to the same address, and with nothing Windows could read as something else.
	inline bool ValidPage(const std::string& a_url, const std::string& a_source)
	{
		return a_url.size() < 300 && a_url.size() > a_source.size() && a_url.starts_with(a_source) && a_url[a_source.size()] == '/' &&
		       std::all_of(a_url.begin(), a_url.end(), [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::string_view(":/?=&-_.~").find(static_cast<char>(c)) != std::string_view::npos; });
	}

	inline bool ReadRequested(std::string_view a_t, const std::string& a_source, Requested& a_p)
	{
		json::ValueOf v;
		if (!json::Reader(a_t).Read(v)) {
			return false;
		}
		a_p = { v["deviceCode"].text, v["userCode"].text, v["url"].text, std::clamp(static_cast<int>(v["expiresIn"].number), 0, 3600), std::clamp(static_cast<int>(v["interval"].number), 2, 60) };
		return !a_p.secret.empty() && !a_p.code.empty() && a_p.code.size() <= 20 && a_p.lasts && ValidPage(a_p.page, a_source);
	}

	// A key only goes into the header if it is a single word: nothing that could become another line of it.
	inline bool ValidKey(const std::string& a_k)
	{
		return a_k.size() >= 20 && a_k.size() <= 200 && std::all_of(a_k.begin(), a_k.end(), [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; });
	}

	struct Quota
	{
		int used{ 0 }, total{ 0 };
		std::string renew;  // "January 1"
		int Remains() const { return std::max(0, total - used); }
	};
	inline bool ReadQuota(std::string_view a_t, Quota& a_c)
	{
		json::ValueOf v;
		if (!json::Reader(a_t).Read(v) || v["total"].number <= 0) {
			return false;
		}
		a_c = { static_cast<int>(v["used"].number), static_cast<int>(v["total"].number), {} };
		constexpr const char* MONTHS[]{ "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
		int a = 0, m = 0, d = 0;
		if (sscanf_s(v["renews"].text.c_str(), "%4d-%2d-%2d", &a, &m, &d) == 3 && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
			a_c.renew = std::string(MONTHS[m - 1]) + " " + std::to_string(d);
		}
		return true;
	}

	// a_spot: the address of the site, without https. The server only sends the code; the sentence is ours.
	inline std::string Explain(int a_code, const std::string& a_spot, const Quota& a_c = {})
	{
		switch (a_code) {
		case 0: case -1: return "Could not reach " + a_spot + ". Check your connection.";
		case 400: return "This line was too big, or this mod is out of date.";
		case 401: return "This PC is not connected to your account any more. Connect it again with the AI Key button in the menu.";
		case 402: return "Your account has used all its replies for now." + (a_c.renew.empty() ? "" : " They renew on " + a_c.renew + ".") + " See " + a_spot + "/games.";
		case 403: return "Your account cannot use this yet. See " + a_spot + "/games.";
		case 409: return "The last reply is still ending. Try again in a moment.";
		case 410: return "The code expired or was refused. Press Connect for a new one.";
		case 429: return "Too many tries, or the service is busy. Try again in a moment.";
		default: return "The service is having trouble. Try again in a moment.";
		}
	}
}
