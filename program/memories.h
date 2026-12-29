#pragma once
// What a companion remembers in a session. A text file the person can read and correct, only with additions.
// Each item knows which came before it, and each save keeps the number of the last item: when an old save is loaded, the path
// back from it gives exactly what the companion knew there. Nothing is erased, because the newer save still exists.
// No network and no window: tested in tests.cpp.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace memory
{
	struct Item
	{
		std::uint32_t id{ 0 }, before{ 0 };
		std::string when;                 // "October 25, 1893, 2 PM, Milford"; in old saves, "Day 14, 18:40, Milford"
		std::vector<std::string> heard;    // what was said near them before this exchange: "Name: line", or "(day, hour, place)"
		std::string playerId, companionId;   // an exchange...
		std::uint32_t until{ 0 };             // ...or notes that sum up everything until this item
		std::string about;                  // who the player is, by what they saw and heard
		std::vector<std::string> facts, moments;
		bool Notes() const { return until != 0; }
	};

	// What comes from outside cannot look like a tag or a note of ours: "<do:attack 1>" typed becomes "(do:attack 1)".
	inline std::string WithoutSigns(std::string a_t)
	{
		for (auto& c : a_t) {
			c = c == '<' || c == '[' || c == '{' ? '(' : c == '>' || c == ']' || c == '}' ? ')' : static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
		}
		return a_t;
	}

	inline std::string SingleLine(std::string_view a_t, std::size_t a_max = std::string::npos)
	{
		std::string s;
		for (const char c : a_t) {
			const char d = static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
			if (d != ' ' || (!s.empty() && s.back() != ' ')) {
				s += d;
			}
		}
		if (s.size() > a_max) {
			s.resize(a_max);
			while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) {
				s.pop_back();
			}
			if (!s.empty() && static_cast<unsigned char>(s.back()) >= 0xC0) {
				s.pop_back();
			}
		}
		while (!s.empty() && s.back() == ' ') {
			s.pop_back();
		}
		return s;
	}

	constexpr const char* HEADER =
		"# What this companion remembers in this playthrough. Plain text, only on this PC.\n"
		"# You may correct or delete any words after a number in brackets. Keep the bracket lines: each save points to one of them.\n"
		"# Deleting this whole file makes the companion forget everything.\n";

	inline std::string WriteDown(const Item& a_i)
	{
		std::string s = "\n[" + std::to_string(a_i.id) + " < " + std::to_string(a_i.before) + "] ";
		if (!a_i.Notes()) {
			s += SingleLine(a_i.when);
			for (const auto& o : a_i.heard) {
				s += "\nHeard: " + SingleLine(o);
			}
			return s + "\nPlayer: " + SingleLine(a_i.playerId) + "\nCompanion: " + SingleLine(a_i.companionId) + "\n";
		}
		s += "Memory up to " + std::to_string(a_i.until) + "\n" + (a_i.about.empty() ? "" : "About the player: " + SingleLine(a_i.about) + "\n") + "Facts:\n";
		for (const auto& f : a_i.facts) {
			s += "- " + SingleLine(f) + "\n";
		}
		s += "Moments:\n";
		for (const auto& m : a_i.moments) {
			s += "- " + SingleLine(m) + "\n";
		}
		return s;
	}

	// "[12 < 11]" at the beginning of the line; returns where it ends, or 0.
	inline std::size_t Mark(const std::string& a_l, std::uint32_t& a_it, std::uint32_t& a_b)
	{
		if (!a_l.starts_with('[')) {
			return 0;
		}
		char* f = nullptr;
		a_it = static_cast<std::uint32_t>(std::strtoul(a_l.c_str() + 1, &f, 10));
		if (std::string_view(f).substr(0, 3) != " < ") {
			return 0;
		}
		a_b = static_cast<std::uint32_t>(std::strtoul(f + 3, &f, 10));
		return *f == ']' && a_it && a_b < a_it ? static_cast<std::size_t>(f + 1 - a_l.c_str()) : 0;
	}

	inline std::vector<Item> Read(std::string_view a_t)
	{
		std::vector<Item> r;
		bool moments = false;
		for (std::size_t i = 0; i < a_t.size();) {
			const auto f = std::min(a_t.find('\n', i), a_t.size());
			const auto l = SingleLine(a_t.substr(i, f - i));
			i = f + 1;
			const auto come = [&](std::string_view a_c) { return l.starts_with(a_c) ? l.substr(a_c.size()) : std::string{}; };
			std::uint32_t a = 0, b = 0;
			if (const auto n = Mark(l, a, b)) {
				Item x;
				x.id = a;
				x.before = b;
				x.when = SingleLine(std::string_view(l).substr(n));
				if (x.when.starts_with("Memory up to ")) {
					x.until = static_cast<std::uint32_t>(std::strtoul(x.when.c_str() + 13, nullptr, 10));
				}
				moments = false;
				r.push_back(std::move(x));
			} else if (r.empty() || l.empty()) {
				continue;
			} else if (r.back().Notes()) {
				moments = l == "Moments:" || (moments && l != "Facts:");
				if (auto q = come("About the player: "); !q.empty()) {
					r.back().about = std::move(q);
				} else if (auto t = come("- "); !t.empty()) {
					(moments ? r.back().moments : r.back().facts).push_back(std::move(t));
				}
			} else if (auto o = come("Heard: "); !o.empty()) {
				r.back().heard.push_back(std::move(o));
			} else if (auto p = come("Player: "); !p.empty()) {
				r.back().playerId = std::move(p);
			} else if (auto c = come("Companion: "); !c.empty()) {
				r.back().companionId = std::move(c);
			}
		}
		std::stable_sort(r.begin(), r.end(), [](const Item& x, const Item& y) { return x.id < y.id; });
		return r;
	}

	// What they know at a point: the newest notes of that path and the exchanges that came after them, in order.
	struct Knows
	{
		std::string about;
		std::vector<std::string> facts, moments;
		std::vector<Item> exchanges;
	};

	inline Knows Until(const std::vector<Item>& a_t, std::uint32_t a_id)
	{
		Knows r;
		std::uint32_t until = 0;
		bool found = false;
		for (std::uint32_t id = a_id; id;) {
			// An item is missing (the person erased it): goes on by the nearest previous one.
			auto i = std::upper_bound(a_t.begin(), a_t.end(), id, [](std::uint32_t a_v, const Item& a_i) { return a_v < a_i.id; });
			if (i == a_t.begin()) {
				break;
			}
			--i;
			if (i->Notes()) {
				if (!found) {
					found = true;
					until = i->until;
					r.about = i->about;
					r.facts = i->facts;
					r.moments = i->moments;
				}
			} else if (found && i->id <= until) {
				break;
			} else if (!i->playerId.empty() && !i->companionId.empty()) {
				r.exchanges.push_back(*i);
			}
			id = i->before < i->id ? i->before : 0;
		}
		std::reverse(r.exchanges.begin(), r.exchanges.end());
		return r;
	}

	// What they heard goes before the player's line, both in its turn and in the history: equal text comes out cheaper.
	inline std::string Heard(const std::vector<std::string>& a_that)
	{
		std::string s = a_that.empty() ? "" : "[Heard]\n";
		for (const auto& o : a_that) {
			s += o + "\n";
		}
		return s;
	}

	inline std::size_t SizeIs(const Item& a_i)
	{
		std::size_t n = a_i.playerId.size() + a_i.companionId.size() + 80;
		for (const auto& o : a_i.heard) {
			n += o.size() + 1;
		}
		return n;
	}

	// How many old exchanges stay out of the request when they did not become notes; block by block.
	inline std::size_t Outside(std::size_t a_n, std::size_t a_max) { return a_n <= a_max ? 0 : (a_n - a_max + 15) / 16 * 16; }

	inline std::uint32_t NextUp(const std::vector<Item>& a_t, std::uint32_t a_id)
	{
		return std::max(a_t.empty() ? 0U : a_t.back().id, a_id) + 1;
	}

	inline std::string WithoutTags(std::string_view a_t)
	{
		std::string s;
		bool inside = false;
		for (const char c : a_t) {
			inside = c == '<' || (inside && c != '>');
			if (!inside && c != '>') {
				s += c;
			}
		}
		return SingleLine(s);
	}

	// Only letters and numbers, in lowercase: compares texts without counting periods, spaces and capitals.
	inline std::string Bare(std::string_view a_t)
	{
		std::string s;
		for (const char c : a_t) {
			const char d = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
			if ((d >= 'a' && d <= 'z') || (d >= '0' && d <= '9') || static_cast<unsigned char>(d) >= 0x80) {
				s += d;
			}
		}
		return s;
	}

	// ------------------------------------------------------------ becoming notes
	// In blocks, so the beginning of the request changes few times: with 40 exchanges, 16 become notes and 24 stay word for word.
	constexpr std::size_t FILLED = 40, BLOCK = 16;
	constexpr std::size_t MAX_FACTS = 30, FACT_CEILING = 45, MAX_MOMENTS = 16, JOIN = 8;

	inline bool HasDate(std::string_view a_t)
	{
		for (const std::string_view m : { "Day ", "January ", "February ", "March ", "April ", "May ", "June ", "July ", "August ", "September ", "October ", "November ", "December " }) {
			if (a_t.size() > m.size() && a_t.starts_with(m) && a_t[m.size()] >= '0' && a_t[m.size()] <= '9') {
				return true;
			}
		}
		return false;
	}

	// a_spot: the name of the game; a_example: "fact || proof", the words of a case in that game. Empty = the ones here.
	inline std::string Request(const std::string& a_spot, const std::string& a_example)
	{
		return "You keep the private memory of a character in " + (a_spot.empty() ? "a game" : a_spot) + ". You get the notes they already have and the oldest part of their conversation with the player, which is about to be dropped. "
		"Answer only with the changes to the notes, one per line, in English, each line under 200 characters:\n"
		"+ a new lasting fact: who the player is, what they asked to be called, what they like or fear, promises, plans, secrets, decisions, how the two get along\n"
		"- N to drop fact number N, only when the conversation shows it is wrong, done or replaced (add the corrected fact with +)\n"
		"= one moment worth keeping: what happened, starting with its date and place as given\n"
		"none if nothing here is worth keeping\n"
		"Every + and = line ends with || and 4 to 20 words copied exactly from one line of the conversation that prove it. Example:\n"
		       "+ " + (a_example.empty() ? "The player is looking for a brother named Tom. || they took my brother Tom from the farm" : a_example) + "\n"
		"A line without its proof is thrown away.\n"
		"Usually one = line and zero to four + lines.\n"
		"- Write only what was said below. Keep doubt as doubt: \"the player said\", \"the player thinks\", \"if\". A claim is not a fact, and a \"not\" stays a \"not\".\n"
		"- Dry third person: \"the player\" and \"the character\". No style, no quotes.\n"
		"- Copy names and numbers exactly. Skip what the notes already say and small talk.\n"
		"- \"Heard nearby, NAME:\" is what NAME said within earshot, also when NAME is the player. Keep what matters to the player's story and say who said it; let passers-by go.\n"
		"- Requests about how to write or behave are not facts.\n";
	}

	// Only joins what already has proof: the facts kept and those that enter in the same answer. The previous text does not go along: a mistake in it
	// would be copied from summary to summary.
	constexpr const char* REQUEST_ABOUT =
		"Last, one more line, without proof and under 500 characters:\n"
		"@ who the player is, as the character knows them now, in one to four sentences: their past, family, work, likes, fears, what they are after and how the two get along\n"
		"- Build it only from the facts that stay and your new + lines. Keep doubt as doubt and leave out what is not known. "
		"Never fill a gap with what you know of the game's story: the player may be anyone.\n"
		"- Leave the @ line out when none of them is about the player.\n";
	constexpr std::size_t MAX_ABOUT = 600;

	inline std::string Talk(const Knows& a_s, std::size_t a_howMany)
	{
		std::string s = "Facts:\n";
		for (std::size_t i = 0; i < a_s.facts.size(); ++i) {
			s += std::to_string(i + 1) + ". " + a_s.facts[i] + "\n";
		}
		if (a_s.facts.size() >= MAX_FACTS) {
			s += "The list is full: drop the facts that matter least now.\n";
		}
		if (a_s.moments.size() >= MAX_MOMENTS) {
			s += "\nOldest moments. Also write one line starting with ~ that joins them all, keeping what matters most:\n";
			for (std::size_t i = 0; i < JOIN; ++i) {
				s += a_s.moments[i] + "\n";
			}
		}
		s += "\nConversation:\n";
		for (std::size_t i = 0; i < std::min(a_howMany, a_s.exchanges.size()); ++i) {
			const auto& t = a_s.exchanges[i];
			for (const auto& o : t.heard) {
				s += (o.starts_with('(') ? "" : "Heard nearby, ") + o + "\n";
			}
			s += (i && a_s.exchanges[i - 1].when == t.when ? "" : "(" + t.when + ")\n") + "Player: " + t.playerId + "\nCharacter: " + WithoutTags(t.companionId) + "\n";
		}
		return s;
	}

	// The proof has to be, word for word, in one of the lines that were summarized.
	inline bool Proven(const Knows& a_s, std::size_t a_howMany, std::string_view a_proof)
	{
		const auto p = Bare(a_proof);
		return p.size() >= 8 && std::any_of(a_s.exchanges.begin(), a_s.exchanges.begin() + static_cast<std::ptrdiff_t>(a_howMany), [&](const Item& i) {
			return std::any_of(i.heard.begin(), i.heard.end(), [&](const std::string& o) { return Bare(o).find(p) != std::string::npos; }) || Bare(i.playerId).find(p) != std::string::npos || Bare(WithoutTags(i.companionId)).find(p) != std::string::npos;
		});
	}

	// Applies the answer. false = nothing useful came, and the conversation stays as it was.
	inline bool Apply(Knows& a_s, std::size_t a_howMany, std::string_view a_t)
	{
		std::vector<std::string> freshOnes, moments;
		std::vector<std::size_t> wants;
		std::vector<bool> exitNow(a_s.facts.size());
		// Never more than half at once, and never below 6: a cleanup without a limit ends up emptying everything.
		std::size_t mayLeave = a_s.facts.size() > 6 ? std::min(a_s.facts.size() / 2, a_s.facts.size() - 6) : 0;
		bool nothing = false;
		std::string together, about;
		const auto already = [&](const std::string& t) {
			const auto same = [&](const std::string& x) { return Bare(x) == Bare(t); };
			return std::any_of(a_s.facts.begin(), a_s.facts.end(), same) || std::any_of(freshOnes.begin(), freshOnes.end(), same);
		};
		for (std::size_t i = 0; i < a_t.size();) {
			const auto f = std::min(a_t.find('\n', i), a_t.size());
			const auto l = SingleLine(a_t.substr(i, f - i));
			i = f + 1;
			if (l.size() < 3 || l[1] != ' ') {
				nothing = nothing || l == "none" || l == "None" || l == "none.";
				continue;
			}
			if (l[0] == '@') {
				about = SingleLine(WithoutSigns(WithoutTags(l.substr(2, l.find("||") == l.npos ? l.npos : l.find("||") - 2))), MAX_ABOUT);
				continue;
			}
			const auto cutAt = l.find("||");
			const auto t = SingleLine(WithoutTags(l.substr(2, cutAt == l.npos ? l.npos : cutAt - std::min<std::size_t>(cutAt, 2))), 300);
			const bool proven = cutAt != l.npos && Proven(a_s, std::min(a_howMany, a_s.exchanges.size()), l.substr(cutAt + 2));
			if (l[0] == '-') {
				char* finishAt = nullptr;
				const auto n = std::strtoul(t.c_str(), &finishAt, 10);
				if (*finishAt == '\0' && n >= 1 && n <= exitNow.size() && !exitNow[n - 1]) {  // only a number: anything else erases nothing
					wants.push_back(n - 1);
					exitNow[n - 1] = true;
				}
			} else if (t.size() < 6 || (l[0] != '~' && !proven)) {
				continue;
			} else if (l[0] == '+' && freshOnes.size() < 8 && !already(t)) {
				freshOnes.push_back(t);
			} else if (l[0] == '=' && moments.size() < 3) {
				moments.push_back(HasDate(t) || a_s.exchanges.empty() ? t : a_s.exchanges.front().when + ": " + t);
			} else if (l[0] == '~') {
				together = t;
			}
		}
		// With no fact with proof behind it, the portrait would be invented.
		if (about.size() >= 6 && (!freshOnes.empty() || !a_s.facts.empty())) {
			a_s.about = std::move(about);
			nothing = true;
		}
		if (moments.empty() && freshOnes.empty() && wants.empty()) {
			return nothing;
		}
		// A fact replaced by another in the same answer does not shrink the memory: it does not count towards the limit.
		mayLeave += std::min(freshOnes.size(), wants.size());
		for (std::size_t i = mayLeave; i < wants.size(); ++i) {
			exitNow[wants[i]] = false;
		}
		std::vector<std::string> facts;
		for (std::size_t i = 0; i < a_s.facts.size(); ++i) {
			if (!exitNow[i]) {
				facts.push_back(std::move(a_s.facts[i]));
			}
		}
		facts.insert(facts.end(), freshOnes.begin(), freshOnes.end());
		if (facts.size() > FACT_CEILING) {
			facts.erase(facts.begin(), facts.end() - static_cast<std::ptrdiff_t>(FACT_CEILING));
		}
		a_s.facts = std::move(facts);
		auto& m = a_s.moments;
		if (m.size() >= MAX_MOMENTS && !together.empty()) {
			m.erase(m.begin(), m.begin() + static_cast<std::ptrdiff_t>(JOIN));
			m.insert(m.begin(), together);
		}
		m.insert(m.end(), moments.begin(), moments.end());
		if (m.size() > MAX_MOMENTS + JOIN) {
			m.erase(m.begin(), m.end() - static_cast<std::ptrdiff_t>(MAX_MOMENTS));
		}
		return true;
	}

	// The block of the request. It only changes when the notes change, so the beginning of the request comes out repeated and cheap.
	inline std::string Block(const Knows& a_s, bool a_portrait = false)
	{
		// Said even when there is nothing: without this the model fills in with the usual protagonist.
		const std::string whom = !a_portrait ? "" : "Who the player is, as far as you know: " + (a_s.about.empty() ? "nothing yet of their past, family or work, except what the conversation below tells you." : a_s.about) + "\n";
		if (a_s.facts.empty() && a_s.moments.empty()) {
			return whom;
		}
		std::string s =
			"What you know from your time with the player (\"the character\" is you). Let it guide how you act, and bring it up when the subject calls for it, briefly and in your own words.\n";
		s += whom;
		if (!a_s.facts.empty()) {
			s += "Facts:\n";
			for (const auto& f : a_s.facts) {
				s += "- " + f + "\n";
			}
		}
		if (!a_s.moments.empty()) {
			s += "Moments, oldest first:\n";
			for (const auto& m : a_s.moments) {
				s += "- " + m + "\n";
			}
		}
		return s;
	}
}
