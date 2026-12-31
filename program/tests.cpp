#undef NDEBUG
#include <cassert>
#include "language.h"
#define NOMINMAX
#include <Windows.h>
#include "dictation.h"
#include "chatgpt.h"
#include "context.h"
#include "cost.h"
#include "formats.h"
#include <fstream>
#include "memories.h"
#include "text.h"
#include "timbre.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#define OK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
static std::vector<std::string> Everything(const std::string& t, std::size_t step)
{
	Sentences f; std::vector<std::string> r;
	for (std::size_t i = 0; i < t.size(); i += step) for (auto& s : f.More(t.substr(i, step))) r.push_back(s);
	for (auto& s : f.FinishAt()) r.push_back(s);
	return r;
}
int main()
{
	{
		using language::Which;
		assert(Which(L"Kill Walter.", L"") == L"en" && Which(L"Follow me.", L"pt") == L"en" && Which(L"no", L"pt") == L"pt" && Which(L"no", L"") == L"en" && Which(L"ok", L"") == L"en" && Which(L"ok", L"fr") == L"fr" && Which(L"", L"de") == L"de");
		assert(Which(L"Vamos.", L"") == L"pt" && Which(L"Vamos.", L"es") == L"es" && Which(L"Warte hier.", L"") == L"de" && Which(L"Seguimi.", L"en") == L"it" && Which(L"Czekaj tutaj.", L"") == L"pl" && Which(L"Attends ici.", L"") == L"fr");
		assert(Which(L"\u0416\u0434\u0438.", L"en") == L"ru" && Which(L"\u3053\u3053\u3067\u5F85\u3063\u3066", L"en") == L"ja" && Which(L"\u5728\u8FD9\u91CC\u7B49\u7740", L"") == L"zh" && Which(L"\uAE30\uB2E4\uB824", L"") == L"ko");
		Sentences f;  // Chinese and Japanese: the wide punctuation ends the sentence
		auto r = f.More("\xE5\x9C\xA8\xE8\xBF\x99\xE9\x87\x8C\xE7\xAD\x89\xE7\x9D\x80\xE3\x80\x82\xE6\x88\x91\xEF\xBC\x9F");
		for (auto& x : f.FinishAt()) r.push_back(x);
		assert(r.size() == 2 && r[0].ends_with(".") && r[1].ends_with("?"));
	}
	{
		const std::string n = "Hadsworth\nTessa\n\nLantern Hills\nWalter Garvin\nBandit\nHatter\n";
		const names::Words w{ "wait", "here", "is", "that", "worth", "it", "a", "card", "cards", "what", "do", "you", "think", "tell", "me", "attack", "the", "come", "how", "i", "look", "general", "coward", "stop", "two", "and", "hats", "on", "paper", "car", "lantern", "hills", "go", "to", "she", "tests", "test", "her", "ran", "door", "war", "dear", "he", "good" };
		const auto fix = [&](const std::string& a_t) { return names::Correct(a_t, n, w); };
		OK(names::FarAway(names::Sounds("cait"), names::Sounds("kate")) < 0.1F && names::Sounds("phone") == "fon" && names::Sounds("dance") == names::Sounds("danse") && names::Sounds("strange") == "stranj");
		OK(fix("Hadler, come here.") == "Hadsworth, come here." && fix("Hey hadswur, how do I look?") == "Hey Hadsworth, how do I look?" && fix("Hey Tesser, come here.") == "Hey Tessa, come here." && fix("What do you think, Had is worth?") == "What do you think, Hadsworth?");
		OK(fix("Coward, stop it.") == "Coward, stop it." && fix("General, come here.") == "General, come here." && fix("Tell her to go.") == "Tell her to go." && fix("She tests it.") == "She tests it.");
		OK(fix("Go to Lantern Hills.") == "Go to Lantern Hills." && fix("Go to Lanton Hill.") == "Go to Lantern Hills." && fix("Attack the Bendit!") == "Attack the Bandit!" && fix("What do you think, T. Sa?") == "What do you think, Tessa?" && fix("I have a TV.") == "I have a TV.");
		OK(names::Correct("Vem aqui, Hadsuorte.", n, w) == "Vem aqui, Hadsworth." && names::Correct("Ele foi embora ontem.", n, w) == "Ele foi embora ontem." && names::Correct("Gehe zum Banditen.", n, w, "de") == "Gehe zum Banditen.");
		OK(names::Correct("Badsworth, wait here.", n, w) == "Hadsworth, wait here." && names::Correct("Is that hads worth?", n, w) == "Is that Hadsworth?");
		const std::string m = "Warder\nWardens\nLantern Hills\nWarder = warded, war dear\nTimber Wolf = x\r\n";
		OK(names::Correct("He warded the door, war dear.", m, w) == "He warded the door, war dear." && names::Correct("The wardenz ran", m, w) == "The Wardens ran" && names::Correct("a wardar", m, w) == "a Warder");
		OK(names::Correct("Hadsworth's and Badsworths, two bandits.", n, w) == "Hadsworth's and Hadsworths, two Bandits.");
		OK(dictation::NameList(m, 9) == "Warder, Wardens, Lantern Hills, Timber Wolf" && dictation::NameList(m, 1) == "Warder" && dictation::NameList("", 9).empty());
		{
			const std::string q = "Hadsworth, Tessa, Old Tom";
			OK(dictation::CalledThem("Hadsworth, wait here.", q) == "Hadsworth, wait here." && dictation::CalledThem("Wait for old Tom!", q) == "Wait for old Tom!");
			OK(dictation::CalledThem("It is Hadsworth's hat", q) == "It is Hadsworth's hat" && dictation::CalledThem("hey tessa", q) == "hey tessa" && dictation::CalledThem("Hadsworthy hats", q).empty());
			OK(names::Correct("Tesser, come here.", "Hadsworth, Tessa\n\nBandit\n", w) == "Tessa, come here." && names::Correct("Hadler, come here.", "Hadsworth, Tessa\n\nBandit\n", w) == "Hadsworth, come here.");
			OK(dictation::CalledThem("Wait here, Tom.", q).empty() && dictation::CalledThem("", q).empty() && dictation::CalledThem("Hadsworth", "").empty());
			// Silence, sentence, silence, sentence, a click; ears covered at the end.
			std::vector<std::int16_t> sound;
			const auto put = [&](double a_s, int a_tall) { for (int i = 0; i < static_cast<int>(a_s * dictation::RATE); ++i) sound.push_back(static_cast<std::int16_t>(a_tall * std::sin(i * 0.12) + (i * 7919 % 41) - 20)); };
			put(4, 0); put(1.2, 6000); put(2, 0); put(0.7, 5000); put(1.5, 0); put(0.06, 9000); put(2, 0); put(1, 6000); put(2, 0);
			dictation::Vigil v(dictation::ListenTo{ 1.0F, 8.0F, 30.0F, 5.0F });
			std::vector<double> went; std::size_t filled = 0; int tall = 0;
			for (std::size_t i = 0; i + 1600 <= sound.size(); i += 1600) {
				const auto f = v.Hear(sound.data() + i, 1600, i > 16000 * 11);
				if (!f.empty()) went.push_back(static_cast<double>(f.size()) / dictation::RATE);
				filled = std::max(filled, v.Stored()); tall = std::max(tall, v.LevelOf());
			}
			OK(went.size() == 2 && went[0] > 1.3 && went[0] < 2.1 && went[1] > 0.8 && went[1] < 1.6 && tall > 20 && v.LevelOf() == 0 && v.Stored() <= 16000 * 2 + 3200 && filled < 16000 * 5);
		}
		OK(dictation::MarksOf("[Whispering]Who is there?[/Whispering] [Pause_long] [Accent='portuguese'] [Sigh][Whispering]") == "whispering, sigh");
		OK(dictation::JoinMarks({ "whispering", "", "sigh, whispering" }) == "whispering, sigh" && dictation::JoinMarks({}).empty() && dictation::JoinMarks({ "", "" }).empty());
		OK(dictation::MarksOf("[Calm] Fine.").empty() && dictation::MarksOf("no marks [").empty() && dictation::MarksOf("[<do:stop>] [x] [Very_Happy]") == "very happy" && dictation::MarksOf("[sad][angry][gasp][cough]") == "sad, angry, gasp");
		OK(dictation::Brief("Brazilian Portuguese") == "pt" && dictation::Brief("").empty());
		{
			// make-believe speech: a 150 Hz tone that trembles, with background noise underneath
			const auto proof = [](float a_before, float a_speech, float a_after, int a_voice, int a_noise, const dictation::ListenTo& a_e, float a_gap = 0) {
				dictation::Voice v(a_e.sensitivity);
				std::vector<std::int16_t> s;
				unsigned r = 1;
				const int total = static_cast<int>((a_before + a_speech + a_after) * 50);
				for (int i = 0; i < total; ++i) {
					const float t = static_cast<float>(i) / 50 - a_before;
					const bool speech = t >= 0 && t < a_speech && !(a_gap > 0 && t > a_speech / 2 && t < a_speech / 2 + a_gap);
					for (std::size_t k = 0; k < dictation::STEP; ++k) {
						r = r * 1103515245 + 12345;
						s.push_back(static_cast<std::int16_t>((static_cast<int>(r >> 16) % (a_noise * 2 + 1)) - a_noise + (speech ? std::lround(a_voice * std::sin(static_cast<double>(s.size()) * 0.0589)) : 0)));
					}
					v.Hear(s.data() + s.size() - dictation::STEP, dictation::STEP);
					if (dictation::Arrive(v, a_e)) {
						return std::pair{ static_cast<float>(i + 1) / 50 - a_before - a_speech, static_cast<float>(v.Cut(s).size()) / dictation::RATE };
					}
				}
				return std::pair{ 99.0F, static_cast<float>(v.Cut(s).size()) / dictation::RATE };
			};
			dictation::ListenTo e{ 1.5F, 6, 30, 5 };
			auto x = proof(1, 3, 5, 3000, 40, e);
			std::printf("silence: %.2f s, left over %.2f s\n", x.first, x.second);
			OK(std::abs(x.first - 1.5F) < 0.1F && x.second > 3 && x.second < 4.6F);  // stops 1.5 s after the last word
			x = proof(1, 3, 5, 3000, 40, e, 1.0F);
			OK(std::abs(x.first - 1.5F) < 0.1F);  // a pause shorter than the silence asked for does not cut
			x = proof(1, 4, 5, 3000, 40, e, 1.8F);
			OK(x.first < 0);  // a longer one cuts
			x = proof(1, 3, 5, 3000, 600, e);
			OK(std::abs(x.first - 1.5F) < 0.15F);  // with loud steady noise
			x = proof(0, 0, 9, 0, 600, e);
			OK(std::abs(x.first - 6) < 0.1F);  // nobody spoke: gives up, even with noise
			e.silence = 0;
			OK(proof(1, 3, 9, 3000, 40, e).first == 99.0F);  // off: only stops when told
			e.silence = 0.5F;
			OK(std::abs(proof(0, 2, 5, 3000, 40, e).first - 0.5F) < 0.1F);  // already started talking
		}
		OK(names::Correct("Hards worth what do you think", n, w) == "Hadsworth what do you think");
		OK(names::Correct("tell me Hadsworth", n, w) == "tell me Hadsworth" && names::Correct("Attack the bandit", n, w) == "Attack the Bandit");
		OK(names::Correct("is it worth a card", n, w) == "is it worth a card" && names::Correct("a paper on the car", n, w) == "a paper on the car" && names::Correct("", n, w).empty() && names::Correct("wait here", "", w) == "wait here");
	}
	json::ValueOf v;
	const std::string j1 = R"({"choices":[{"delta":{"content":"Ol\u00e1 \ud83d\ude00 \"sir\"\n"}}],"n":-1.5e2,"x":null,"b":true})";
	OK(json::Reader(j1).Read(v));
	OK(v["choices"][0]["delta"]["content"].text == "Ol\xC3\xA1 \xF0\x9F\x98\x80 \"sir\"\n" && v["n"].number == -150 && v["b"].number == 1 && v["nothing"][3]["x"].text.empty());
	for (const auto* r : { "", "{", "{\"a\"", "[1,]", "{\"a\":1}x", "\"\\u12\"", "\"abc" }) { json::ValueOf z; OK(!json::Reader(r).Read(z)); }
	{ json::ValueOf z; OK(!json::Reader(std::string(5000, '[')).Read(z)); }
	{ json::ValueOf z; OK(json::Reader(json::Quotes("a\"\\\n\x01 \xC3\xA9")).Read(z) && z.text == "a\"\\\n\x01 \xC3\xA9"); }
	const std::string t = "Ah, there you are, sir! I spoke to Mr. Barker today. *whirs and spins his arms around* It was \xE2\x80\x9Creally\xE2\x80\x9D *quite* dreadful\xE2\x80\x94truly \xF0\x9F\x98\x80 awful\xE2\x80\xA6 Shall we go? Yes.";
	const auto a = Everything(t, 1);
	for (std::size_t p = 2; p < 40; ++p) OK(Everything(t, p) == a);  // where the network cuts changes nothing
	for (auto& s : a) std::printf("[%s]\n", s.c_str());
	OK(a.size() == 4 && a[0] == "Ah, there you are, sir!" && a[1] == "I spoke to Mr. Barker today.");
	std::string together; for (auto& s : a) together += s + " ";
	OK(together.find('*') == std::string::npos && together.find("whirs") == std::string::npos && together.find("quite") != std::string::npos && together.find("Mr. Barker today.") != std::string::npos);
	const auto longOne = Everything(std::string(40, 'a') + ", " + [] { std::string s; for (int i = 0; i < 90; ++i) s += "word "; return s; }(), 7);
	for (auto& s : longOne) OK(s.size() <= 260);
	OK(longOne.size() >= 2 && Everything("...", 1).empty() && Everything("*bows deeply to you*", 3).empty() && Everything("a * b", 1).size() == 1);
	{
		// Gestures in the middle of the speech: the same answer in pieces of any size gives the same sentences, clean, with each mark in place.
		const std::string r = "<look:player>Quite right, sir.<emote:scan high> I would not go near <look:2>that one, <face:sad>truly! Good <look:1>. <emote:yes>";
		std::vector<std::string> base; std::string bs;
		for (std::size_t p = 1; p < 40; ++p) {
			Tags k; Sentences f; std::vector<std::string> v; int m = 0;
			const auto put = [&](std::vector<std::string> x) { for (auto& y : x) v.push_back(y); };
			for (std::size_t i = 0; i < r.size(); i += p) for (auto& x : k.More(r.substr(i, p))) { if (x.tag) f.Mark(m++); else put(f.More(x.text)); }
			put(f.FinishAt());
			const auto bare = f.LeftOver();
			if (p == 1) { base = v; bs = bare; }
			OK(m == 6 && v == base && bare == bs);
		}
		OK(base.size() == 3 && base[0] == "\x0EQuite right, sir." && base[1] == "\x0FI would not go near \x10that one, \x11truly!" && base[2] == "Good \x12. \x13" && bs.empty());
		OK(Everything("Plain \x0E words here, sir. And more of them.", 3) == Everything("Plain words here, sir. And more of them.", 3));  // the model cannot write a mark
	}
	int n = 0; Events e; std::string lastId;
	const std::string sse = ": keep-alive\r\n\r\ndata: {\"a\":1}\r\n\r\ndata: [DONE]\n\n";
	for (const char c : sse) e.More(std::string(1, c), [&](std::string_view l) { ++n; lastId = l; });
	OK(n == 2 && lastId == "[DONE]");
	{
		const std::string r = "<Voice:Worried><do:{attack 3}>Oh my, sir! <voice:calm>Two < three, <b>they</b> say. <do:follow";
		std::string base;
		for (std::size_t p = 1; p < 30; ++p) {
			Tags k; std::string d, q;
			for (std::size_t i = 0; i < r.size(); i += p) for (auto& x : k.More(r.substr(i, p))) (x.tag ? q : d) += x.text + (x.tag ? "|" : "");
			OK(q == "voice:worried|do:attack 3|voice:calm|");
			OK(d.find('<') == std::string::npos && d.find("attack") == std::string::npos && d.find("follow") == std::string::npos && d.starts_with("Oh my, sir! "));
			OK(base.empty() || d == base); base = d;
		}
	}
	{
		std::string plan; for (int i = 0; i < 31; ++i) plan += "0 ";
		std::string grave = "-30 -30 -30 "; for (int i = 3; i < 31; ++i) grave += "0 ";
		for (const int hz : { 24000, 44100 }) {
			const auto t = static_cast<std::uint32_t>(hz);
			const auto levelOf = [&](const timbre::Filter& f, double q) { double a = 0, b = 0; for (std::size_t i = 0; i < f.size(); ++i) { a += f[i] * std::cos(6.283185307 * q * i / hz); b += f[i] * std::sin(6.283185307 * q * i / hz); } return 20 * std::log10(std::sqrt(a * a + b * b)); };
			const auto p = timbre::Build(plan, t), g = timbre::Build(grave, t);
			OK(p.size() == 511 && std::abs(levelOf(p, 150)) < 0.1 && std::abs(levelOf(p, 3000)) < 0.1);
			OK(levelOf(g, 150) < -24 && std::abs(levelOf(g, 1500)) < 0.5);
			OK(timbre::Build("1 2 3", t).empty() && timbre::Build("", t).empty() && timbre::Build("nan " + plan, t).empty() && timbre::Build("99 " + plan, t).empty());
			for (const double strength : { 300.0, 9000.0 }) {
				std::vector<std::int16_t> x(t);
				for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<std::int16_t>(strength * std::sin(6.283185307 * 500 * static_cast<double>(i) / hz));
				timbre::Adjust(x, t, p);
				double q = 0; int m = 0; for (const auto v : x) { q += double(v) * v; m = std::max(m, std::abs(int(v))); }
				q = std::sqrt(q / hz); OK(m <= 31600 && x.size() == t && (strength < 1000 ? q > 1500 && q < 1800 : q > 7000 && q < 7400));
			}
			{ std::vector<std::int16_t> x(t, 200); for (std::size_t i = 0; i < x.size(); i += 2) x[i] = -200; for (std::size_t i = 300; i < x.size(); i += 3000) x[i] = 30000;
				timbre::Adjust(x, t, {});
				int m = 0; for (const auto v : x) m = std::max(m, std::abs(int(v))); OK(m > 31000 && m <= 31600 && std::abs(x[300] + 150 * x[1000]) < 200); }
			{	// bit by bit: the same sound as whole, whatever size the chunk comes in
				std::vector<std::int16_t> x(t * 3);
				for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<std::int16_t>((i / (t / 4) % 3 ? 5000.0 : 20.0) * std::sin(6.283185307 * 300 * static_cast<double>(i) / hz) + (i % 977 ? 0 : 900));
				auto right = x; timbre::Adjust(right, t, g);
				for (const std::size_t n : { std::size_t(777), std::size_t(t / 2), x.size() }) {
					timbre::Stream c(t, g, 0); std::vector<std::int16_t> y;
					for (std::size_t i = 0; i < x.size(); i += n) { const auto m = std::min(n, x.size() - i); const auto z = c.More(x.data() + i, m, i + m == x.size()); y.insert(y.end(), z.begin(), z.end()); }
					int worst = 0; for (std::size_t i = x.size() * 2 / 3; i < x.size(); ++i) worst = std::max(worst, std::abs(int(y[i]) - right[i]));
					OK(y.size() == x.size() && worst < 700);
					int jump = 0; for (std::size_t i = 1; i < y.size(); ++i) jump = std::max(jump, std::abs(int(y[i]) - y[i - 1]) - std::abs(int(right[i]) - right[i - 1])); OK(jump < 1500);
					OK(c.LevelOf() > 0); timbre::Stream d(t, g, c.LevelOf()); const auto q = d.More(x.data(), t, false); OK(q.size() + 255 == t);
				}
				timbre::Stream c(t, {}, 0); OK(c.More(nullptr, 0, true).empty()); const std::vector<std::int16_t> m(t, 0); OK(c.More(m.data(), t, true) == m && c.LevelOf() == 0);
			}
			std::vector<std::int16_t> blank, muted(4800, 0); timbre::Adjust(blank, t, p); timbre::Adjust(muted, t, p); OK(blank.empty() && muted == std::vector<std::int16_t>(4800, 0));
		}
	}
	{
		using namespace memory;
		const auto exchange = [](std::uint32_t id, std::uint32_t before, std::string p, std::string c) { Item i; i.id = id; i.before = before; i.when = "Day 3, 10:0" + std::to_string(id % 10) + ", Milford"; i.playerId = p; i.companionId = c; return i; };
		std::string fileName = HEADER;
		std::vector<Item> t;
		for (std::uint32_t i = 1; i <= 10; ++i) { t.push_back(exchange(i, i - 1, "line " + std::to_string(i), "<voice:calm> answer " + std::to_string(i))); fileName += WriteDown(t.back()); }
		Item n; n.id = 11; n.before = 10; n.until = 6; n.facts = { "The player is Maria." }; n.moments = { "Day 3, Milford: they met." }; t.push_back(n); fileName += WriteDown(n);
		t.push_back(exchange(12, 11, "nova [9 < 8]", "<do:follow> ok")); fileName += WriteDown(t.back());
		t.push_back(exchange(13, 4, "another path", "right")); fileName += WriteDown(t.back());  // loaded an old save and went on from there
		for (const bool crlf : { false, true }) {  // as the mod writes it, and as Notepad returns it
			std::string a = crlf ? "\xEF\xBB\xBF" : ""; for (const char c : fileName) { if (c == '\n' && crlf) a += '\r'; a += c; }
			const auto l = Read(a); OK(l.size() == 13 && l[11].playerId == "nova [9 < 8]" && l[11].companionId == "<do:follow> ok" && l[10].until == 6 && l[0].when == "Day 3, 10:01, Milford");
			const auto s = Until(l, 12); OK(s.facts.size() == 1 && s.moments.size() == 1 && s.exchanges.size() == 5 && s.exchanges[0].id == 7 && s.exchanges[4].id == 12);
			const auto v = Until(l, 8); OK(v.facts.empty() && v.exchanges.size() == 8);           // a save from before the notes: word for word
			const auto o = Until(l, 13); OK(o.exchanges.size() == 5 && o.exchanges[3].id == 4 && o.exchanges[4].id == 13);
			OK(Until(l, 0).exchanges.empty() && Until({}, 9).exchanges.empty() && NextUp(l, 0) == 14 && NextUp(l, 40) == 41 && NextUp({}, 0) == 1);
		}
		{ auto f = t; f.erase(f.begin() + 7); OK(Until(f, 12).exchanges.size() == 4); }                 // the person erased item 8
		OK(Read("junk\n[x < 1] a\n[5 < 9] b\n[3 < 3] c\n[4 < 1\nPlayer: x\n").empty());
		OK(Outside(40, 40) == 0 && Outside(41, 40) == 16 && Outside(56, 40) == 16 && Outside(57, 40) == 32 && Outside(0, 40) == 0);
		OK(SingleLine("a\r\n b\t c  ") == "a b c" && SingleLine("caf\xC3\xA9s", 4) == "caf" && SingleLine("caf\xC3\xA9s", 5) == "caf");
		{
			Item o; o.id = 1; o.when = "Day 1"; o.playerId = "oi"; o.companionId = "<voice:calm> hello"; o.heard = { "(Day 1, 09:00, Milford)", "Walter Garvin: They took the museum." };
			const auto l = Read(WriteDown(o)); OK(l.size() == 1 && l[0].heard == o.heard && l[0].playerId == "oi" && l[0].companionId == o.companionId);
			const auto s2 = Until(l, 1); OK(Talk(s2, 1).find("Heard nearby, Walter Garvin: They took the museum.\n(Day 1)\nPlayer: oi") != std::string::npos);
			OK(Proven(s2, 1, "they took the museum") && Heard({}).empty() && Heard(o.heard).starts_with("[Heard]\n(Day 1"));
		}
		OK(WithoutSigns("[Situation: x]\n<do:attack 1> {a}") == "(Situation: x) (do:attack 1) (a)");
		OK(WithoutTags("<voice:calm> Oh, <b>sir</b> <do") == "Oh, sir");
		// applying: only what has proof goes in, and only what the limit allows goes out
		Knows s; s.exchanges = { exchange(1, 0, "They took my son Tommy from the cellar.", "How dreadful, mum."), exchange(2, 1, "I don't trust the Council.", "Nor do I.") };
		OK(Apply(s, 2, "+ The player's son Tommy was taken. || they took my SON, Tommy\n+ The player owns a boat. || I own a boat\n+ No proof here at all.\n= The player told of the kidnapping. || How dreadful, mum\nlixo\n"));
		OK(s.facts == std::vector<std::string>{ "The player's son Tommy was taken." } && s.moments == std::vector<std::string>{ "Day 3, 10:01, Milford: The player told of the kidnapping." });
		OK(HasDate("October 26, 1893: a") && HasDate("Day 4, Milford") && !HasDate("May they rest") && !HasDate("May "));
		OK(Apply(s, 2, "+ the player's son tommy was taken || they took my son\n= October 26, 1893, Milford: x y z. || I don't trust the Council") && s.facts.size() == 1 && s.moments.size() == 2);
		OK(Apply(s, 2, "none") && !Apply(s, 2, "") && !Apply(s, 2, "Sure! Here are the notes.") && !Apply(s, 1, "+ The player distrusts the Council. || I don't trust the Council"));
		OK(Apply(s, 2, "- 1") && s.facts.size() == 1);                                               // with few, erasing alone is not valid
		OK(Apply(s, 2, "- 1\n+ Tommy was taken from Cellar 9. || Tommy from the cellar") && s.facts.size() == 1 && s.facts[0].starts_with("Tommy was"));  // replacing is
		s.facts.clear(); for (int i = 0; i < 20; ++i) s.facts.push_back("fact " + std::to_string(i));
		std::string everything; for (int i = 1; i <= 20; ++i) everything += "- " + std::to_string(i) + "\n";
		OK(Apply(s, 2, everything) && s.facts.size() == 10 && Apply(s, 2, everything) && s.facts.size() == 6 && Apply(s, 2, everything) && s.facts.size() == 6);
		OK(Apply(s, 2, "- 1 because it is old\n- 99\nnone") && s.facts.size() == 6);
		s.moments.assign(MAX_MOMENTS, "m"); OK(Talk(s, 2).find("starting with ~") != std::string::npos);
		OK(Apply(s, 2, "~ all of it joined\n= new one. || I don't trust the Council") && s.moments.size() == MAX_MOMENTS - JOIN + 2 && s.moments[0] == "all of it joined");
		{
			Knows r; r.exchanges = { exchange(1, 0, "They took my son Tommy from the cellar.", "How dreadful, mum.") };
			OK(Apply(r, 1, "@ The player is a lawyer.\n") == false && r.about.empty());  // with no proven fact, there is no portrait
			OK(Apply(r, 1, "+ The player's son Tommy was taken. || they took my son Tommy\n@ A parent looking <x>for</x> Tommy [Situation: y]. || z") && r.about == "A parent looking for Tommy (Situation: y).");
			Item n; n.id = 2; n.before = 1; n.until = 1; n.about = r.about; n.facts = r.facts;
			const auto v = Until(Read(WriteDown(n)), 2); OK(v.about == r.about && v.facts == r.facts);
			OK(Block(r, true).find("as far as you know: A parent") != std::string::npos && Block(r).find("A parent") == std::string::npos && Block({}, true).find("nothing yet") != std::string::npos && Talk(r, 1).find("A parent") == std::string::npos);
		}
		OK(Block({}).empty() && Block(s).find("- fact") != std::string::npos && Talk(s, 2).find("Tommy from the cellar") != std::string::npos);
	}
	{
		using namespace cost;
		// Monday to Friday, 01-04 and 06-10 UTC; the end of each range is already outside.
		OK(!Peak(1, 0) && Peak(1, 1) && Peak(5, 3) && !Peak(3, 4) && !Peak(3, 5) && Peak(3, 6) && Peak(3, 9) && !Peak(3, 10) && !Peak(3, 23));
		OK(!Peak(0, 2) && !Peak(6, 7));
		const Usage u{ 3000000, 2000000, 1000000 };
		OK(Price("api.deepseek.com", "deepseek-flash", false, u, false) == "0.75600000" && Price("api.deepseek.com", "deepseek-flash", false, u, true) == "1.51200000");
		OK(Price("api.deepseek.com", "deepseek-v4-pro", false, u, false).empty() && Price("openrouter.ai", "deepseek-flash", false, u, false).empty());  // with no known price: empty, never a guess
		OK(Price("api.deepseek.com", "deepseek-flash", false, {}, false).empty() && Price("127.0.0.1", "x", true, {}, false) == "0.00000000");
		OK(Field("a,b\"c\nd") == "a b c d");
		OK(std::count(HEADER, HEADER + std::strlen(HEADER), ',') == 14);
	}
	{
		using contextOf::Read;
		const std::string o = R"({"models":[{"name":"gemma4:latest","model":"gemma4:latest","context_length":4096},{"name":"b","context_length":32768}]})";
		OK(Read(o, "gemma4") == 4096 && Read(o, "b") == 32768 && Read(o, "c") == 0 && Read(o, "") == 4096);
		const std::string s = R"({"models":[{"key":"g/x","max_context_length":131072,"loaded_instances":[{"id":"g/x:2","config":{"context_length":8192}}]},{"key":"y","loaded_instances":[]}]})";
		OK(Read(s, "g/x") == 8192 && Read(s, "g/x:2") == 8192 && Read(s, "y") == 0 && Read(s, "") == 8192);
		OK(Read(R"({"default_generation_settings":{"n_ctx":1024}})", "z") == 1024 && Read(R"({"models":[]})", "") == 0 && Read("Not Found", "") == 0 && Read(R"({"models":[{"name":"b","context_length":-5}]})", "b") == 0);
	}
	{
		using namespace formatOf;
		OK(From(L"/v1/messages") == kAnthropic && From(L"/v1/responses/") == kAnswers && From(L"/v1/chat/completions?x=/messages") == kShared);
		const std::string talk = R"({"role":"system","content":"Rules \"a\"\nb"},{"role":"user","content":"Hi"},{"role":"assistant","content":"<voice:calm>Hello."},{"role":"user","content":""},{"role":"user","content":"Go"})";
		{ const std::string right = R"({"model":"claude-haiku-5-5","thinking":{"type":"disabled"},"output_config":{"effort":"low"},"stream":true,"max_tokens":160,"system":[{"type":"text","text":"Rules \"a\"\nb","cache_control":{"type":"ephemeral"}}],"messages":[{"role":"user","content":[{"type":"text","text":"Hi"}]},{"role":"assistant","content":[{"type":"text","text":"<voice:calm>Hello.","cache_control":{"type":"ephemeral"}}]},{"role":"user","content":[{"type":"text","text":"Go"}]}]})"; OK(Body(kAnthropic, "claude-haiku-5-5", talk, 160, false) == right); }
		const auto opus = Body(kAnthropic, "claude-opus-5-6", talk, 160, false);
		OK(Has(opus, R"("max_tokens":4160,"fallbacks":"default")") && !Has(opus, "thinking") && !Has(Body(kAnthropic, "claude-haiku-4-5", talk, 160, false), "effort"));
		{ const std::string right = R"({"model":"gpt-6-luna","reasoning":{"effort":"none"},"stream":true,"store":false,"max_output_tokens":160,"instructions":"Rules \"a\"\nb","input":[{"role":"user","content":"Hi"},{"role":"assistant","content":"<voice:calm>Hello."},{"role":"user","content":"Go"}]})"; OK(Body(kAnswers, "gpt-6-luna", talk, 160, false) == right); }
		const auto plan = Body(kAnswers, "gpt-6.2-sol", talk, 160, true);
		OK(!Has(plan, "max_output_tokens") && Has(plan, R"("effort":"low")") && Has(plan, R"("store":false)") && !Has(plan, "temperature"));
		OK(!Has(WithoutSettings(kAnswers, "gpt-6.2-sol", plan), "reasoning") && WithoutSettings(kAnswers, "gpt-6.2-sol", WithoutSettings(kAnswers, "gpt-6.2-sol", plan)).empty());
		const std::string photo = R"({"role":"user","content":[{"type":"text","text":"See"},{"type":"image_url","image_url":{"url":"data:image/jpeg;base64,/9j/AA=="}}]})";
		OK(Has(Body(kAnthropic, "claude-haiku-5-5", photo, 9, false), R"([{"type":"text","text":"See"},{"type":"image","source":{"type":"base64","media_type":"image/jpeg","data":"/9j/AA=="}}])"));
		OK(Has(Body(kAnswers, "gpt-6-luna", photo, 9, false), R"([{"type":"input_text","text":"See"},{"type":"input_image","image_url":"data:image/jpeg;base64,/9j/AA=="}])"));
		OK(Body(kAnthropic, "x", "{", 9, false).empty());
		const auto read = [](Which q, const char* t, cost::Usage& u) { json::ValueOf v; OK(json::Reader(t).Read(v)); return Read(q, v, u); };
		cost::Usage u;
		read(kAnthropic, R"({"type":"message_start","message":{"usage":{"input_tokens":10,"cache_creation_input_tokens":200,"cache_read_input_tokens":3000,"output_tokens":1}}})", u);
		OK(u.input == 3210 && u.cache == 3000);
		OK(read(kAnthropic, R"({"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"Hey"}})", u).text == "Hey" && read(kAnthropic, R"({"type":"content_block_delta","index":0,"delta":{"type":"thinking_delta","thinking":"hmm"}})", u).text.empty());
		OK(read(kAnthropic, R"({"type":"message_delta","delta":{"stop_reason":"max_tokens"},"usage":{"output_tokens":42}})", u).cutOff && u.output == 42 && read(kAnthropic, R"({"type":"message_delta","delta":{"stop_reason":"refusal"},"usage":{"output_tokens":2}})", u).errorText == kRefused);
		OK(read(kAnthropic, R"({"type":"error","error":{"type":"overloaded_error","message":"x"}})", u).errorText == 503 && read(kAnthropic, R"({"type":"message_stop"})", u).finishAt);
		OK(read(kAnswers, R"({"type":"response.output_text.delta","delta":"Yo"})", u).text == "Yo" && read(kAnswers, R"({"type":"response.failed","response":{"error":{"code":"subscription_sharing_usage_limit_exceeded"}}})", u).errorText == kPlanLimit);
		const auto f = read(kAnswers, R"({"type":"response.completed","response":{"incomplete_details":null,"usage":{"input_tokens":900,"input_tokens_details":{"cached_tokens":512},"output_tokens":7}}})", u);
		OK(f.finishAt && !f.cutOff && !f.errorText && u.input == 900 && u.cache == 512 && u.output == 7 && read(kAnswers, R"({"type":"response.incomplete","response":{"incomplete_details":{"reason":"max_output_tokens"}}})", u).cutOff);
		OK(read(kShared, R"({"choices":[{"delta":{"content":"A"},"finish_reason":"length"}],"usage":{"prompt_tokens":5,"prompt_tokens_details":{"cached_tokens":2},"completion_tokens":1}})", u).cutOff && u.input == 5 && u.cache == 2);
		OK(Ratio(R"({"type":"error","error":{"type":"invalid_request_error","message":"Your credit balance is too low"}})") == 402 && Ratio(R"({"error":{"code":"insufficient_quota","type":"insufficient_quota"}})") == 402 && Ratio(R"({"detail":"x"})") == 0 && Ratio("nothing") == 0);
		json::ValueOf ms; OK(json::Reader(R"({"models":[{"slug":"hidden-luna","visibility":"hide"},{"slug":"gpt-6.2-sol","visibility":"list"},{"slug":"gpt-6-luna","visibility":"list"}]})").Read(ms) && Choose(ms) == "gpt-6-luna" && Choose({}).empty());
	}
	{
		using namespace chatgpt;
		std::string x; OK(Base64Url("\xFF\xEE?") == "_-4_" && FromBase64Url("_-4_", x) && x == "\xFF\xEE?" && !FromBase64Url("a+b", x));
		OK(Base64Url(Sha256("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk")) == "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM");  // the example of RFC 7636
		OK(FromSearch("code=a%2Fb+c&state=x&code2=n", "code") == "a/b c" && FromSearch("code2=n", "code").empty() && FromSearch("a=%4", "a") == "%4" && FromSearch("a=%41", "a") == "A" && Url("a b/ç") == "a%20b%2F%C3%A7");
		OK(HasWord("openid chatgpt.tokens.use.direct email", USE) && !HasWord("chatgpt.tokens.use.directo", USE));
		const auto pc = NewPc(); OK(pc.size() == 45 && pc.starts_with("urn:uuid:") && pc[23] == '4' && pc != NewPc());
		Account c; c.pc = pc; Attempt t; OK(Begin(t, 1455) && t.comeBack == "http://127.0.0.1:1455/auth/callback");
		auto l = Login(EMITTER, c, t); OK(l.find("client_id=dynamic_agent_client&agent_name_hint=AI%20Companion%20Framework") != l.npos && l.find("id_token_hint") == l.npos && l.find(t.proof) == l.npos);
		c.clientId = "oaiapp_1"; c.id = "ID"; l = Login(EMITTER, c, t); OK(l.find("client_id=oaiapp_1&id_token_hint=ID") != l.npos && l.find("agent_name_hint") == l.npos); c.id.assign(1500, 'x'); l = Login(EMITTER, c, t); OK(l.size() < 2000 && l.find("id_token_hint") == l.npos); c.id = "ID";
		c.renew = "secret-r"; c.access = "secret-a"; c.whom = "eu"; c.until = 1800000000;
		const auto p = std::filesystem::temp_directory_path() / ("chatgpt-proof-" + std::to_string(GetCurrentProcessId()) + ".bin");
		OK(Store(p, c)); { std::ifstream a(p, std::ios::binary); const std::string b(std::istreambuf_iterator<char>(a), {}); OK(!b.empty() && b.find("secret") == b.npos); }
		auto d = Open(p); OK(d.PoweredOn() && d.pc == pc && d.renew == "secret-r" && d.until == 1800000000 && d.whom == "eu"); d.ExitNow(); OK(!d.PoweredOn() && d.clientId == "oaiapp_1" && d.id.empty());
		std::filesystem::remove(p); OK(!Open(p).PoweredOn());
		bool can = false; OK(ReadExchange(R"({"access_token":"n","expires_in":3600,"scope":"openid chatgpt.tokens.use.direct"})", 100, c, can) && can && c.renew == "secret-r" && c.access == "n" && c.until == 3700 && !ReadExchange("{}", 1, c, can));
		OK(Finished(R"({"error":"invalid_grant"})") && Finished(R"({"error":{"code":"refresh_token_reused"}})") && !Finished(R"({"error":"invalid_client"})") && !Finished("<html>"));
		OK(Check("a.b", "{}", EMITTER, "c", "n", 1).empty() && Check("e30.e30.AA", R"({"keys":[]})", EMITTER, "c", "n", 1).empty());
	}
	std::puts("TEXT RIGHT");
}
