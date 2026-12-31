#pragma once
// The player's speech as text: the microphone, when to stop, and the recognizer that comes with Windows (the local model is in main.cpp).
// All on this PC: the sound stays only in memory, never goes to a file or to the network. The microphone only opens when the player asks, and closes by itself.
#include "../common/pieces.h"
#include "names.h"

#include <mmdeviceapi.h>
#include <mmddk.h>
#include <mmsystem.h>
#include <propsys.h>
#pragma warning(push)
#pragma warning(disable : 4996)
#include <sapi.h>
#pragma warning(pop)

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#pragma comment(lib, "winmm")
#pragma comment(lib, "sapi")
#pragma comment(lib, "ole32")

namespace dictation
{
	constexpr int RATE = 16000;
	constexpr std::size_t STEP = RATE / 50;  // 20 ms

	struct ListenTo
	{
		float silence{ 0 };       // seconds of silence to stop by itself; 0 = only stops when told
		float giveUp{ 8 };        // seconds with nobody talking
		float maximum{ 30 };        // of the whole recording
		float sensitivity{ 5 };       // 1 (only a loud, close voice) to 10 (even a whisper)
	};

	// A laugh or a sigh often comes before the words, and too low to count as a voice: whoever listens for the tone gets this much more, 1.5 s.
	constexpr std::size_t EARLY = 75;

	// When the person started talking and how long ago they went quiet. Compares every 20 ms with the background noise of the last seconds,
	// so a fan and low music do not count as a voice.
	class Voice
	{
	public:
		explicit Voice(float a_sensitivity) :
			times(5.5F - 0.4F * std::clamp(a_sensitivity, 1.0F, 10.0F)), minimum(260.0F - 22.0F * std::clamp(a_sensitivity, 1.0F, 10.0F))
		{}
		// A step of 20 ms.
		void Hear(const std::int16_t* a_p, std::size_t a_n)
		{
			double q = 0, m = 0;
			for (std::size_t i = 0; i < a_n; ++i) {
				m += a_p[i];
			}
			m /= static_cast<double>(std::max<std::size_t>(a_n, 1));  // some microphones have their zero out of place
			for (std::size_t i = 0; i < a_n; ++i) {
				q += (a_p[i] - m) * (a_p[i] - m);
			}
			const auto e = static_cast<float>(std::sqrt(q / static_cast<double>(std::max<std::size_t>(a_n, 1))));
			strength[n % BACKGROUND] = e;
			++n;
			// The background is the lowest of the last 3 s, without the very minimum, which may be a gap.
			auto v = strength;
			const auto howManyOf = std::min(n, BACKGROUND);
			const auto k = howManyOf / 10;
			std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.begin() + static_cast<std::ptrdiff_t>(howManyOf));
			// After the person starts, the background only rises slowly: a long vowel cannot become background. In the first 3 s, neither can someone who opens it already talking.
			background = std::min({ v[k], n < BACKGROUND ? 150.0F : 1200.0F, spoke ? std::max(background, 10.0F) * 1.005F : 1200.0F });
			const auto limit = std::max(minimum, background * times);
			const bool voice = e > (spoke ? limit * 0.7F : limit);
			inARow = voice ? inARow + 1 : std::max(0, inARow - 2);
			if (!spoke && inARow >= 5) {  // 100 ms: a click of the controller is shorter
				spoke = true;
				beginning = n - 5;
			}
			if (spoke && voice) {
				finishAt = n;
			}
			levelOf = std::clamp(static_cast<int>(std::lround(20.0F * std::log2(1.0F + std::max(0.0F, e - background) / 220.0F))), 0, 100);
		}
		bool Spoke() const { return spoke; }
		float Silent() const { return static_cast<float>(n - (spoke ? finishAt : 0)) * 0.02F; }  // seconds
		int LevelOf() const { return levelOf; }
		// In steps of 20 ms, since this object exists.
		std::size_t Beginning() const { return beginning; }
		std::size_t FinishAt() const { return finishAt; }
		void Restart()  // the next sentence; the background noise already learned stays
		{
			spoke = false;
			inARow = 0;
		}
		// Only the part with a voice, with a breath on both sides.
		std::vector<std::int16_t> Cut(const std::vector<std::int16_t>& a_s, std::size_t a_before = 15) const
		{
			if (!spoke) {
				return a_s;
			}
			const auto origin = std::min((beginning > EARLY ? beginning - std::min(a_before, EARLY) : 0) * STEP, a_s.size()), until = std::min((finishAt + 20) * STEP, a_s.size());
			return { a_s.begin() + static_cast<std::ptrdiff_t>(origin), a_s.begin() + static_cast<std::ptrdiff_t>(std::max(origin, until)) };
		}

	private:
		static constexpr std::size_t BACKGROUND = 150;
		std::array<float, BACKGROUND> strength{};
		std::size_t n{ 0 }, beginning{ 0 }, finishAt{ 0 };
		float times, minimum, background{ 0 };
		int inARow{ 0 }, levelOf{ 0 };
		bool spoke{ false };
	};

	// Is it enough? The part of the wait that does not depend on the microphone, so it can be tested.
	inline bool Arrive(const Voice& a_v, const ListenTo& a_e)
	{
		return a_e.silence > 0 && a_v.Silent() >= (a_v.Spoke() ? a_e.silence : a_e.giveUp);
	}

	inline std::string Period(const std::string& a_p) { return !a_p.empty() && std::string_view(".,!?;:").find(a_p.back()) != std::string_view::npos ? std::string(1, a_p.back()) : std::string{}; }

	// "[Whispering]Who is there?[/Whispering] [Pause_long]" = "whispering": how it was said, in the order heard. An ordinary voice has no mark;
	// pauses and accents say nothing about the moment. Three are enough, and what does not look like a mark stays out.
	inline std::string MarksOf(std::string_view a_raw)
	{
		std::vector<std::string> v;
		for (std::size_t i = 0; v.size() < 3 && (i = a_raw.find('[', i)) != a_raw.npos;) {
			const auto until = a_raw.find(']', i);
			if (until == a_raw.npos) {
				break;
			}
			std::string t(a_raw.substr(i + 1, until - i - 1));
			i = until;
			for (auto& c : t) {
				c = c == '_' ? ' ' : c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
			}
			const bool aMark = t.size() >= 3 && t.size() <= 24 && std::all_of(t.begin(), t.end(), [](char c) { return c == ' ' || (c >= 'a' && c <= 'z'); });
			if (aMark && !t.starts_with("pause") && !t.starts_with("accent") && t != "calm" && t != "neutral" && std::find(v.begin(), v.end(), t) == v.end()) {
				v.push_back(std::move(t));
			}
		}
		std::string r;
		for (const auto& x : v) {
			r += (r.empty() ? "" : ", ") + x;
		}
		return r;
	}

	// The marks of each piece of a line, "whispering" and "sigh, whispering", in one: "whispering, sigh". Three at most, as above.
	inline std::string JoinMarks(const std::vector<std::string>& a_pieces)
	{
		std::string raw;
		for (const auto& x : a_pieces) {
			std::istringstream f(x);
			for (std::string l; std::getline(f, l, ',');) {
				raw += "[" + l.substr(std::min(l.size(), l.find_first_not_of(' '))) + "]";
			}
		}
		return MarksOf(raw);
	}

	// For the model that accepts a list before listening. The separator is the comma.
	inline std::string NameList(const std::string& a_nameList, std::size_t a_max)
	{
		std::vector<std::string> v;
		std::istringstream f(a_nameList);
		for (std::string l; v.size() < a_max && std::getline(f, l);) {
			if (auto x = names::NameOnly(l); x.size() >= 3 && x.find_first_of(",;\"\\[]") == x.npos && std::find(v.begin(), v.end(), x) == v.end()) {
				v.push_back(std::move(x));
			}
		}
		std::string r;
		for (const auto& x : v) {
			r += (r.empty() ? "" : ", ") + x;
		}
		return r;
	}
	template <class T>
	struct Com
	{
		T* p{ nullptr };
		Com() = default;
		Com(const Com&) = delete;
		Com& operator=(const Com&) = delete;
		~Com()
		{
			if (p) {
				p->Release();
			}
		}
		T* operator->() const { return p; }
		void** V() { return reinterpret_cast<void**>(&p); }
	};

	// The languages of the menu, with the number Windows gives each one.
	inline std::vector<std::wstring> Codes(std::string_view a_language)
	{
		constexpr std::pair<std::string_view, const wchar_t*> allOf[]{ { "English", L"409" }, { "Brazilian Portuguese", L"416" }, { "Spanish", L"C0A" }, { "French", L"40C" }, { "German", L"407" }, { "Italian", L"410" }, { "Polish", L"415" }, { "Russian", L"419" }, { "Simplified Chinese", L"804" }, { "Japanese", L"411" }, { "Korean", L"412" } };
		for (const auto& [name, c] : allOf) {
			if (name == a_language) {
				return { c };
			}
		}
		wchar_t b[8]{};  // the same as the player's: the one of their Windows, and if it is not there, English
		std::swprintf(b, std::size(b), L"%X", static_cast<unsigned>(LANGIDFROMLCID(GetUserDefaultLCID())));
		return { b, L"409" };
	}

	// The short code of the language of the menu; empty = the player's, which the model finds out by itself.
	inline std::string Brief(std::string_view a_language)
	{
		constexpr std::pair<std::string_view, const char*> allOf[]{ { "English", "en" }, { "Brazilian Portuguese", "pt" }, { "Spanish", "es" }, { "French", "fr" }, { "German", "de" }, { "Italian", "it" }, { "Polish", "pl" }, { "Russian", "ru" }, { "Simplified Chinese", "zh" }, { "Japanese", "ja" }, { "Korean", "ko" } };
		for (const auto& [name, c] : allOf) {
			if (name == a_language) {
				return c;
			}
		}
		return {};
	}

	// The recognizer installed for the language. False = there is none.
	inline bool Recognizer(ISpObjectToken** a_t, std::string_view a_language, const wchar_t* a_category = SPCAT_RECOGNIZERS)
	{
		for (const auto& c : Codes(a_language)) {
			Com<ISpObjectTokenCategory> k;
			Com<IEnumSpObjectTokens> e;
			if (SUCCEEDED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, __uuidof(ISpObjectTokenCategory), k.V())) &&
				SUCCEEDED(k->SetId(a_category, FALSE)) && SUCCEEDED(k->EnumTokens((L"Language=" + c).c_str(), nullptr, &e.p)) && e->Next(1, a_t, nullptr) == S_OK) {
				return true;
			}
		}
		return false;
	}

	struct Heard
	{
		bool ok{ false };      // the recognizer worked (even if it found no words)
		std::wstring text;
	};

	// One channel, 16 bits, 16 kHz. Takes less time than the speech.
	inline Heard WriteDown(const std::vector<std::int16_t>& a_sound, std::string_view a_language = "English", const wchar_t* a_category = SPCAT_RECOGNIZERS)
	{
		Heard r;
		const bool comStarted = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
		[&] {
			Com<ISpObjectToken> t;
			Com<ISpRecognizer> q;
			Com<ISpRecoContext> c;
			Com<ISpRecoGrammar> g;
			Com<ISpStream> s;
			Com<IStream> m;
			if (!Recognizer(&t.p, a_language, a_category) || FAILED(CoCreateInstance(CLSID_SpInprocRecognizer, nullptr, CLSCTX_ALL, __uuidof(ISpRecognizer), q.V())) ||
				FAILED(q->SetRecognizer(t.p)) || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &m.p))) {
				return;
			}
			auto sound = a_sound;
			sound.insert(sound.begin(), RATE / 4, 0);  // a breath before and after: without it the first word is lost
			sound.insert(sound.end(), RATE / 2, 0);
			WAVEFORMATEX f{ WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 16, 0 };
			if (FAILED(m->Write(sound.data(), static_cast<ULONG>(sound.size() * 2), nullptr)) || FAILED(m->Seek({}, STREAM_SEEK_SET, nullptr)) ||
				FAILED(CoCreateInstance(CLSID_SpStream, nullptr, CLSCTX_ALL, __uuidof(ISpStream), s.V())) || FAILED(s->SetBaseStream(m.p, SPDFID_WaveFormatEx, &f)) ||
				FAILED(q->SetInput(s.p, TRUE)) || FAILED(q->CreateRecoContext(&c.p)) || FAILED(c->SetNotifyWin32Event()) ||
				FAILED(c->SetInterest(SPFEI(SPEI_RECOGNITION) | SPFEI(SPEI_END_SR_STREAM), SPFEI(SPEI_RECOGNITION) | SPFEI(SPEI_END_SR_STREAM))) ||
				FAILED(c->CreateGrammar(1, &g.p)) || FAILED(g->LoadDictation(nullptr, SPLO_STATIC)) || FAILED(g->SetDictationState(SPRS_ACTIVE))) {
				return;
			}
			const auto finishAt = GetTickCount64() + 20000;
			for (bool finished = false; !finished && GetTickCount64() < finishAt;) {
				c->WaitForNotifyEvent(200);
				SPEVENT e{};
				ULONG n = 0;
				while (c->GetEvents(1, &e, &n) == S_OK && n) {
					if (e.eEventId == SPEI_END_SR_STREAM) {
						finished = r.ok = true;
					} else if (e.eEventId == SPEI_RECOGNITION && e.lParam) {
						const auto o = reinterpret_cast<ISpRecoResult*>(e.lParam);
						wchar_t* p = nullptr;
						if (SUCCEEDED(o->GetText(static_cast<ULONG>(SP_GETWHOLEPHRASE), static_cast<ULONG>(SP_GETWHOLEPHRASE), TRUE, &p, nullptr)) && p) {
							r.text += (r.text.empty() ? L"" : L" ") + std::wstring(p);
							CoTaskMemFree(p);
						}
						o->Release();
					}
					n = 0;
				}
			}
			g->SetDictationState(SPRS_INACTIVE);
		}();
		if (comStarted) {
			CoUninitialize();
		}
		while (!r.text.empty() && r.text.back() == L' ') {
			r.text.pop_back();
		}
		return r;
	}

	// ---- the microphones of this PC
	struct Input
	{
		std::wstring id, name;  // the id is the one from Windows: it stays the same when another device is plugged in
		UINT number{ WAVE_MAPPER };
	};
	inline std::vector<Input> Inputs()
	{
		std::vector<Input> r;
		const bool comStarted = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
		{
			Com<IMMDeviceEnumerator> everyone;
			CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), everyone.V());
			for (UINT i = 0, n = waveInGetNumDevs(); i < n; ++i) {
				WAVEINCAPSW c{};
				if (waveInGetDevCapsW(i, &c, sizeof(c)) != MMSYSERR_NOERROR) {
					continue;
				}
				Input e{ {}, c.szPname, i };  // this name comes cut at 31 letters
				ULONG bytes = 0;
				const auto h = reinterpret_cast<HWAVEIN>(static_cast<UINT_PTR>(i));
				if (waveInMessage(h, DRV_QUERYFUNCTIONINSTANCEIDSIZE, reinterpret_cast<DWORD_PTR>(&bytes), 0) == MMSYSERR_NOERROR && bytes >= 4 && bytes < 4096) {
					std::wstring id(bytes / 2, L'\0');
					if (waveInMessage(h, DRV_QUERYFUNCTIONINSTANCEID, reinterpret_cast<DWORD_PTR>(id.data()), bytes) == MMSYSERR_NOERROR) {
						e.id = id.c_str();
					}
				}
				Com<IMMDevice> d;
				Com<IPropertyStore> p;
				constexpr PROPERTYKEY MENU_ID{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };  // PKEY_Device_FriendlyName
				PROPVARIANT v{};
				if (everyone.p && !e.id.empty() && SUCCEEDED(everyone->GetDevice(e.id.c_str(), &d.p)) && SUCCEEDED(d->OpenPropertyStore(STGM_READ, &p.p)) && SUCCEEDED(p->GetValue(MENU_ID, &v))) {
					if (v.vt == VT_LPWSTR && v.pwszVal && *v.pwszVal) {
						e.name = v.pwszVal;
					}
					PropVariantClear(&v);
				}
				r.push_back(std::move(e));
			}
		}
		if (comStarted) {
			CoUninitialize();
		}
		return r;
	}
	// The chosen one, if it is still connected; if not, the Windows default.
	inline UINT WhichInput(const std::vector<Input>& a_e, std::wstring_view a_id)
	{
		const auto i = std::find_if(a_e.begin(), a_e.end(), [&](const Input& e) { return !a_id.empty() && e.id == a_id; });
		return i == a_e.end() ? WAVE_MAPPER : i->number;
	}

	// What the test says about the volume. a_peak: 0 to 32767.
	inline const wchar_t* Volume(int a_peak, std::size_t a_cutOffs)
	{
		return a_peak < 200 ? L"No sound came in. Check that it is not muted." :
		       a_cutOffs > 40 ? L"Too loud: the sound is breaking up. Lower the microphone volume in Windows." :
		       a_peak < 2500  ? L"Too quiet. Raise the microphone volume in Windows, or speak closer." :
		                        L"Good volume.";
	}

	// Opens the microphone a_input and hands over the sound every 100 ms while a_goesOn says so. The rest, shorter, comes at the end.
	// False = there is no microphone, or Windows refused. a_proof: a file in its place, followed by silence.
	template <class S, class R>
	bool Capture(UINT a_input, const std::vector<std::int16_t>* a_proof, S&& a_goesOn, R&& a_receive)
	{
		if (a_proof) {
			std::vector<std::int16_t> b(RATE / 10);
			for (std::size_t k = 0; a_goesOn();) {
				Sleep(100);
				for (auto& x : b) {
					x = k < a_proof->size() ? (*a_proof)[k++] : static_cast<std::int16_t>(0);
				}
				a_receive(b.data(), b.size(), false);
			}
			return true;
		}
		bool has = false;
		const auto ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		WAVEFORMATEX f{ WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 16, 0 };
		HWAVEIN h = nullptr;
		if (waveInOpen(&h, a_input, &f, reinterpret_cast<DWORD_PTR>(ev), 0, CALLBACK_EVENT | (a_input == WAVE_MAPPER ? 0 : WAVE_MAPPED)) == MMSYSERR_NOERROR) {
			std::vector<std::int16_t> b[4];
			WAVEHDR c[4]{};
			for (int i = 0; i < 4; ++i) {
				b[i].resize(RATE / 10);
				c[i].lpData = reinterpret_cast<LPSTR>(b[i].data());
				c[i].dwBufferLength = static_cast<DWORD>(b[i].size() * 2);
				waveInPrepareHeader(h, &c[i], sizeof(WAVEHDR));
				waveInAddBuffer(h, &c[i], sizeof(WAVEHDR));
			}
			has = waveInStart(h) == MMSYSERR_NOERROR;
			int turn = 0;
			while (has && a_goesOn()) {
				WaitForSingleObject(ev, 100);
				for (; c[turn].dwFlags & WHDR_DONE; turn = (turn + 1) % 4) {
					a_receive(b[turn].data(), static_cast<std::size_t>(c[turn].dwBytesRecorded / 2), false);
					c[turn].dwBytesRecorded = 0;
					waveInAddBuffer(h, &c[turn], sizeof(WAVEHDR));
				}
			}
			waveInReset(h);  // returns what was already half recorded
			for (int k = 0; has && k < 4; ++k, turn = (turn + 1) % 4) {
				a_receive(b[turn].data(), static_cast<std::size_t>(c[turn].dwBytesRecorded / 2), true);
			}
			for (auto& x : c) {
				waveInUnprepareHeader(h, &x, sizeof(x));
			}
			waveInClose(h);
		}
		CloseHandle(ev);
		return has;
	}

	// One line: records while a_holding is true, or until the person goes quiet. a_has false = no microphone.
	// a_level: ten times a second, the volume of the voice.
	template <class F>
	std::vector<std::int16_t> Record(const std::atomic<bool>& a_holding, bool& a_has, const ListenTo& a_e, Voice& a_voice, F&& a_levelOf, UINT a_input, const std::vector<std::int16_t>* a_proof = nullptr)
	{
		std::vector<std::int16_t> r;
		const auto maximum = static_cast<std::size_t>(std::clamp(a_e.maximum, 3.0F, 60.0F) * RATE);
		std::size_t iHeard = 0;
		a_has = Capture(a_input, a_proof, [&] { return a_holding && r.size() < maximum && !Arrive(a_voice, a_e); }, [&](const std::int16_t* a_p, std::size_t a_n, bool a_finishAt) {
			r.insert(r.end(), a_p, a_p + a_n);
			if (a_finishAt) {
				return;
			}
			int tall = 0;
			for (; iHeard + STEP <= r.size(); iHeard += STEP) {
				a_voice.Hear(r.data() + iHeard, STEP);
				tall = std::max(tall, a_voice.LevelOf());
			}
			a_levelOf(tall);
		});
		return r;
	}

	// The microphone that stays open: cuts the sound into sentences and hands over each one. What does not reach the volume of a voice is lost right here.
	class Vigil
	{
	public:
		Vigil(const ListenTo& a_e) :
			voice(a_e.sensitivity), silence(a_e.silence > 0 ? std::clamp(a_e.silence, 0.4F, 5.0F) : 1.0F), maximum(std::clamp(a_e.maximum, 3.0F, 20.0F))
		{}
		// The sound that arrived. Returns the sentence that just ended, or nothing.
		std::vector<std::int16_t> Hear(const std::int16_t* a_p, std::size_t a_n, bool a_deaf)
		{
			std::vector<std::int16_t> sentence;
			early.clear();
			sound.insert(sound.end(), a_p, a_p + a_n);
			levelOf = 0;
			for (; iHeard + STEP <= sound.size(); iHeard += STEP) {
				voice.Hear(sound.data() + iHeard, STEP);
				++n;
				if (a_deaf) {
					voice.Restart();
				}
				levelOf = voice.Spoke() ? std::max(levelOf, std::max(voice.LevelOf(), 1)) : levelOf;
				if (voice.Spoke() && (voice.Silent() >= silence || static_cast<float>(n - voice.Beginning()) * 0.02F >= maximum)) {
					if (voice.FinishAt() - voice.Beginning() >= 12) {  // a quarter of a second: less than that is not a word
						const auto origin = std::max(voice.Beginning(), takenOut + 15) - 15 - takenOut, until = voice.FinishAt() + 20 - takenOut;
						const auto sooner = std::max(voice.Beginning(), takenOut + EARLY) - EARLY - takenOut;
						early.assign(sound.begin() + static_cast<std::ptrdiff_t>(sooner * STEP), sound.begin() + static_cast<std::ptrdiff_t>(std::max(sooner, origin) * STEP));
						sentence.assign(sound.begin() + static_cast<std::ptrdiff_t>(origin * STEP), sound.begin() + static_cast<std::ptrdiff_t>(std::min(until * STEP, iHeard + STEP)));
					}
					voice.Restart();
					levelOf = 0;
				}
			}
			// Outside a sentence, only the last two seconds stay in memory.
			if (constexpr std::size_t STORE = EARLY + 25; !voice.Spoke() && iHeard / STEP > STORE) {
				const auto k = iHeard / STEP - STORE;
				sound.erase(sound.begin(), sound.begin() + static_cast<std::ptrdiff_t>(k * STEP));
				iHeard -= k * STEP;
				takenOut += k;
			}
			return sentence;
		}
		int LevelOf() const { return levelOf; }  // 0 = nobody is talking
		std::size_t Stored() const { return sound.size(); }
		const std::vector<std::int16_t>& Early() const { return early; }  // what came right before the sentence just returned

	private:
		Voice voice;
		std::vector<std::int16_t> sound, early;
		std::size_t iHeard{ 0 }, takenOut{ 0 }, n{ 0 };  // in sound; steps already thrown away; steps in all
		float silence, maximum;
		int levelOf{ 0 };
	};

	// Did they call any of them? a_whom: "Hawthorne, Old Tom". The names were already put right by names::Correct. Empty = it was not for them.
	inline std::string CalledThem(const std::string& a_t, const std::string& a_whom)
	{
		// Words of letters and numbers only, in lower case, with a space around each: "Hawthorne's" = " hawthorne s ".
		const auto plain = [](std::string_view a_s) {
			std::string r = " ";
			for (const char c : a_s) {
				if (const auto u = static_cast<unsigned char>(c); u >= 0x80 || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9')) {
					r += c;
				} else if (u >= 'A' && u <= 'Z') {
					r += static_cast<char>(c + 32);
				} else if (r.back() != ' ') {
					r += ' ';
				}
			}
			return r + (r.back() == ' ' ? "" : " ");
		};
		const auto said = plain(a_t);
		std::istringstream f(a_whom);
		for (std::string one; std::getline(f, one, ',');) {
			if (const auto name = plain(one); name.size() > 2 && said.find(name) != said.npos) {
				return a_t;
			}
		}
		return {};
	}
}
