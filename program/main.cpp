// AI Companion Framework: the program that runs beside a game. It knows nothing about any game: everything comes through the link (common/protocol.h).
//   /window <section>  the window of the program: service (the one of the chosen service), key, plan, account or microphone; with /settings "<x=y, one per line>", the game's settings.
//                    Without arguments, the one of the service. If it is already open, it only changes section.
//   /run <pid of the game>  starts the voice, waits for the lines from the game, calls the model and returns the speech
//   Both accept /data <folder>: memory, voices and settings.ini. /run also accepts /logs <folder> and /characters <folder of the profiles>.
// The key only exists in the Windows safe and in the header sent to the address of the model. It never goes to a log.
#define NOMINMAX
#include <winsock2.h>
#include <Windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincred.h>
#include <winhttp.h>
#include <ws2tcpip.h>

#include "../common/pieces.h"
#include "../common/protocol.h"
#include "chatgpt.h"
#include "account.h"
#include "context.h"
#include "cost.h"
#include "dictation.h"
#include "formats.h"
#include "language.h"
#include "memories.h"
#include "text.h"
#include "timbre.h"
#include "vision.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#pragma comment(lib, "winhttp")
#pragma comment(lib, "ws2_32")
#pragma comment(lib, "advapi32")
#pragma comment(lib, "user32")
#pragma comment(lib, "gdi32")
#pragma comment(lib, "shell32")
#pragma comment(lib, "ole32")
#pragma comment(lib, "comctl32")

namespace fs = std::filesystem;
using namespace std::string_literals;

namespace
{
	// ------------------------------------------------------------ utilities
	fs::path g_folder;    // the program's own
	fs::path g_personal;  // /data: what belongs only to this PC
	fs::path g_whoTheyAre;  // /characters: a folder per character, with profile.txt
	fs::path g_bundledEngine;  // the engine and the voice the game brought
	std::mutex g_logGuard;
	std::ofstream g_log;

	std::string U8(const std::wstring& a_w)
	{
		std::string s(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, a_w.data(), static_cast<int>(a_w.size()), nullptr, 0, nullptr, nullptr)), '\0');
		WideCharToMultiByte(CP_UTF8, 0, a_w.data(), static_cast<int>(a_w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
		return s;
	}
	std::wstring W(const std::string& a_s)
	{
		std::wstring w(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, a_s.data(), static_cast<int>(a_s.size()), nullptr, 0)), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, a_s.data(), static_cast<int>(a_s.size()), w.data(), static_cast<int>(w.size()));
		return w;
	}

	template <class... A>
	void Log(const char* a_f, A... a_it)
	{
		char b[600];
		std::snprintf(b, sizeof(b), a_f, a_it...);
		SYSTEMTIME t;
		GetLocalTime(&t);
		char h[32];
		std::snprintf(h, sizeof(h), "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
		std::scoped_lock l(g_logGuard);
		if (g_log) {
			g_log << h << b << std::endl;
		}
	}

	std::string LoadFile(const fs::path& a_p)
	{
		std::ifstream f(a_p, std::ios::binary);
		std::string s(std::istreambuf_iterator<char>(f), {});
		while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') {
			s.pop_back();
		}
		return s;
	}

	// What came from the game, as "Section.name": what the player chose, and what does not change until the game closes. The key never passes through here.
	std::mutex g_menuGuard;
	std::map<std::wstring, std::wstring> g_menu, g_fromGameFixed;

	std::wstring IniValue(const wchar_t* a_sectionOf, const wchar_t* a_k, const wchar_t* a_d)
	{
		{
			std::scoped_lock l(g_menuGuard);
			for (const auto* m : { &g_menu, &g_fromGameFixed }) {
				if (const auto i = m->find(std::wstring(a_sectionOf) + L"." + a_k); i != m->end() && !i->second.empty()) {
					return i->second;
				}
			}
		}
		// What the person wrote in their own file counts more than the default, and updating does not erase it.
		wchar_t b[1024]{};
		GetPrivateProfileStringW(a_sectionOf, a_k, L"", b, 1024, (g_personal / "settings.ini").c_str());
		if (!b[0]) {
			GetPrivateProfileStringW(a_sectionOf, a_k, a_d, b, 1024, (g_folder / "AICompanionFramework.ini").c_str());
		}
		return b;
	}

	// The pieces only the game knows: its name, the actions it accepts... Empty = without that piece.
	std::string FromGame(const wchar_t* a_k) { return U8(IniValue(L"World", a_k, L"")); }

	// Card or processor, by the menu.
	bool OnTheProcessor(const wchar_t* a_sectionOf) { return IniValue(a_sectionOf, L"device", L"") == L"cpu" || IniValue(a_sectionOf, L"backend", L"") == L"cpu"; }

	// ------------------------------------------------------------ tally of the session (only numbers, never what was said)
	struct Tally
	{
		std::atomic<int> speeches{ 0 }, playerLetters{ 0 }, answers{ 0 }, voiceLetters{ 0 }, voiceMs{ 0 }, input{ 0 }, repeated{ 0 }, output{ 0 };
	} g_account;
	std::uint64_t g_startOf = 0;
	fs::path g_logEntries;
	std::string g_playSession;  // when this game opened

	std::string Now(const SYSTEMTIME& a_t, const char* a_f = "%04d-%02d-%02d %02d:%02d:%02d")
	{
		char b[64];
		std::snprintf(b, sizeof(b), a_f, a_t.wYear, a_t.wMonth, a_t.wDay, a_t.wHour, a_t.wMinute, a_t.wSecond);
		return b;
	}

	// A line in the cost log. It never opens with what was said, and never erases what was already there.
	struct Requested
	{
		SYSTEMTIME utc{}, local{};
		std::uint64_t tick{ GetTickCount64() };
		Requested()
		{
			GetSystemTime(&utc);
			GetLocalTime(&local);
		}
	};
	void NoteCost(const Requested& a_p, const char* a_kind, const std::string& a_restOf)
	{
		static std::mutex guard;
		if (IniValue(L"Model", L"costLog", L"1") == L"0") {
			return;
		}
		std::scoped_lock l(guard);
		const auto p = g_logEntries / "AICompanionFramework-calls.csv";
		std::error_code ec;
		const bool fresh = !fs::exists(p, ec);
		std::ofstream f(p, std::ios::app | std::ios::binary);
		char min[32];
		std::snprintf(min, sizeof(min), "%.2f", static_cast<double>(a_p.tick - g_startOf) / 60000.0);
		f << (fresh ? cost::HEADER : "") << Now(a_p.utc) << ',' << Now(a_p.local) << ',' << g_playSession << ',' << min << ',' << a_kind << ',' << a_restOf << '\n';
	}
	constexpr const char* NO_REQUEST = ",,,,,,,,,";

	void CloseIt(const char* a_reason)
	{
		static std::once_flag single;
		std::call_once(single, [&] {
			const double min = static_cast<double>(GetTickCount64() - g_startOf) / 60000.0;
			Log("%s; %.1f min, %d lines, %d letters of voice", a_reason, min, g_account.speeches.load(), g_account.voiceLetters.load());
			NoteCost({}, "session_end", NO_REQUEST);
			if (!g_account.speeches) {
				return;
			}
			const auto p = g_logEntries / "AICompanionFramework-usage.csv";
			std::error_code ec;
			const bool fresh = !fs::exists(p, ec);
			std::ofstream f(p, std::ios::app);
			if (fresh) {
				f << "date,minutes,player_lines,player_chars,replies,voice_chars,voice_seconds,tokens_in,tokens_in_cached,tokens_out\n";
			}
			SYSTEMTIME d;
			GetLocalTime(&d);
			char b[256];
			std::snprintf(b, sizeof(b), "%04d-%02d-%02d %02d:%02d,%.1f,%d,%d,%d,%d,%.1f,%d,%d,%d\n", d.wYear, d.wMonth, d.wDay, d.wHour, d.wMinute, min, g_account.speeches.load(), g_account.playerLetters.load(), g_account.answers.load(), g_account.voiceLetters.load(), g_account.voiceMs.load() / 1000.0, g_account.input.load(), g_account.repeated.load(), g_account.output.load());
			f << b;
		});
		ExitProcess(0);
	}

	// ------------------------------------------------------------ network
	struct AddressOf
	{
		std::wstring host, pathTo;
		INTERNET_PORT port{ 0 };
		bool https{ false };
		bool Local() const { return host == L"127.0.0.1" || host == L"localhost" || host == L"[::1]"; }
	};

	bool Open(const std::wstring& a_url, AddressOf& a_e)
	{
		wchar_t h[256]{}, c[4096]{};
		URL_COMPONENTS u{};
		u.dwStructSize = sizeof(u);
		u.lpszHostName = h;
		u.dwHostNameLength = 256;
		u.lpszUrlPath = c;
		u.dwUrlPathLength = 4096;
		if (!WinHttpCrackUrl(a_url.c_str(), 0, 0, &u)) {
			return false;
		}
		a_e = { h, c, u.nPort, u.nScheme == INTERNET_SCHEME_HTTPS };
		return !a_e.host.empty();
	}

	constexpr int MODEL_WAIT = 30000;  // until the first word of the answer

	// Returns the HTTP code, or 0 if it did not even get there. a_receive returns false to give up in the middle.
	int Ask(const AddressOf& a_e, const wchar_t* a_verb, const std::wstring& a_headers, const std::string& a_body, int a_waiting, const std::function<bool(int, std::string_view)>& a_receive)
	{
		// Proxy only for the outside: the voice server is on this computer.
		const auto s = WinHttpOpen(L"AICompanionFramework/0.2", a_e.Local() ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
		if (!s) {
			return 0;
		}
		WinHttpSetTimeouts(s, 8000, 8000, 15000, a_waiting);
		int code = 0;
		const auto c = WinHttpConnect(s, a_e.host.c_str(), a_e.port, 0);
		const auto r = c ? WinHttpOpenRequest(c, a_verb, a_e.pathTo.c_str(), nullptr, nullptr, nullptr, a_e.https ? WINHTTP_FLAG_SECURE : 0) : nullptr;
		if (r) {
			// Without following redirects: the key cannot end up at another address.
			DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
			WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
			const auto n = static_cast<DWORD>(a_body.size());
			if (WinHttpSendRequest(r, a_headers.c_str(), static_cast<DWORD>(-1), n ? const_cast<char*>(a_body.data()) : nullptr, n, n, 0) && WinHttpReceiveResponse(r, nullptr)) {
				DWORD v = 0, t = sizeof(v);
				WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &v, &t, nullptr);
				code = static_cast<int>(v);
				char b[16384];
				for (;;) {
					// Asks how much has arrived: a direct ReadData would wait to fill the whole memory.
					DWORD there = 0, l = 0;
					if (!WinHttpQueryDataAvailable(r, &there) || (there && !WinHttpReadData(r, b, std::min<DWORD>(there, sizeof(b)), &l))) {
						code = code == 200 ? -1 : code;  // dropped in the middle
						break;
					}
					if (!l || !a_receive(code, std::string_view(b, l))) {
						break;
					}
				}
			}
			WinHttpCloseHandle(r);
		}
		if (c) {
			WinHttpCloseHandle(c);
		}
		WinHttpCloseHandle(s);
		return code;
	}

	// ------------------------------------------------------------ model and key
	struct Model
	{
		std::wstring url;
		AddressOf where;
		std::string name;
		bool right{ false };
		bool account{ false };  // the player's account on a service that builds the request (account.h); url = the beginning of its addresses
		bool plan{ false };  // the ChatGPT plan of whoever plays (chatgpt.h), instead of a key
		formatOf::Which formatOf{ formatOf::kShared };
		bool NeedsKey() const { return account || plan || !where.Local(); }
		AddressOf In(const wchar_t* a_finishAt) const
		{
			auto e = where;
			e.pathTo += a_finishAt;
			return e;
		}
		std::string Source() const
		{
			const bool shared = where.port == (where.https ? 443 : 80);
			return (where.https ? "https://" : "http://") + U8(where.host) + (shared ? "" : ":" + std::to_string(where.port));
		}
		std::wstring Safe() const { return IniValue(L"Key", L"entry", L"AICompanionFramework") + L":" + where.host; }  // the name of the key in the Credential Manager
	};

	bool UsesAccount() { return IniValue(L"Model", L"kind", L"") == L"account"; }

	bool UsesPlan() { return IniValue(L"Model", L"kind", L"") == L"chatgpt"; }

	Model BuildModel(bool a_account, bool a_plan, const std::wstring& a_url, const std::string& a_called)
	{
		Model m;
		m.account = a_account;
		m.plan = a_plan;
		m.url = a_url;
		m.right = Open(m.url, m.where) && (m.where.https || m.where.Local());  // a key never leaves without encryption
		m.right = m.right && (!m.plan || m.where.Local() || m.url == chatgpt::API);  // the ChatGPT sign-in only goes to OpenAI
		m.formatOf = m.plan ? formatOf::kAnswers : m.account ? formatOf::kShared : formatOf::From(m.where.pathTo);
		m.name = m.account ? "account" : a_called;
		return m;
	}
	Model ReadModel()
	{
		const bool plan = UsesPlan(), withAccount = UsesAccount();
		const auto fallback = withAccount ? IniValue(L"Account", L"url", L"") : plan ? chatgpt::API : L"https://api.deepseek.com/chat/completions";
		return BuildModel(withAccount, plan, IniValue(L"Model", L"url", fallback.c_str()), U8(IniValue(L"Model", L"model", plan ? L"auto" : L"deepseek-flash")));
	}

	void NoteRequest(const Requested& a_p, const char* a_kind, const Model& a_m, int a_turn, const char* a_finishAt, int a_code, const cost::Usage& a_u)
	{
		const auto route = U8(a_m.where.host);
		const bool peak = cost::HasPrice(route, a_m.name) && cost::Peak(a_p.utc.wDayOfWeek, a_p.utc.wHour);
		const auto n = [&](int a_n) { return a_u.Came() ? std::to_string(a_n) : std::string{}; };
		NoteCost(a_p, a_kind, cost::Field(a_m.name) + "," + cost::Field(route) + "," + std::to_string(a_turn) + "," + a_finishAt + "," + std::to_string(a_code) + "," + n(a_u.input) + "," + n(a_u.cache) + "," + n(a_u.output) + "," + (peak ? "1" : "0") + "," + cost::Price(route, a_m.name, a_m.where.Local(), a_u, peak));
	}

	std::wstring ReadKey(const Model& a_m)
	{
		PCREDENTIALW c = nullptr;
		std::wstring k;
		if (CredReadW(a_m.Safe().c_str(), CRED_TYPE_GENERIC, 0, &c)) {
			k.assign(reinterpret_cast<const wchar_t*>(c->CredentialBlob), c->CredentialBlobSize / sizeof(wchar_t));
			SecureZeroMemory(c->CredentialBlob, c->CredentialBlobSize);
			CredFree(c);
		}
		return k;
	}

	bool StoreKey(const Model& a_m, std::wstring& a_k)
	{
		CREDENTIALW c{};
		const auto target = a_m.Safe();
		c.Type = CRED_TYPE_GENERIC;
		c.TargetName = const_cast<wchar_t*>(target.c_str());
		c.UserName = const_cast<wchar_t*>(L"api-key");
		c.CredentialBlob = reinterpret_cast<BYTE*>(a_k.data());
		c.CredentialBlobSize = static_cast<DWORD>(a_k.size() * sizeof(wchar_t));
		c.Persist = CRED_PERSIST_LOCAL_MACHINE;
		return CredWriteW(&c, 0) != 0;
	}

	// ------------------------------------------------------------ the ChatGPT plan
	struct OnlyOne  // the game and the window may be open together, and what renews the sign-in is only valid once
	{
		HANDLE h{ CreateMutexW(nullptr, FALSE, L"Local\\AICompanionFramework-ChatGPT") };
		OnlyOne() { WaitForSingleObject(h, 40000); }
		~OnlyOne()
		{
			ReleaseMutex(h);
			CloseHandle(h);
		}
	};
	fs::path PlanSafe() { return g_personal / "chatgpt.bin"; }
	std::string Emitter()  // another address only on this PC, for the tests
	{
		const auto u = IniValue(L"ChatGPT", L"auth", L"");
		AddressOf e;
		return !u.empty() && Open(u, e) && e.Local() ? U8(u) : chatgpt::EMITTER;
	}
	int RequestForm(const std::string& a_url, const std::string& a_body, std::string& a_r)
	{
		AddressOf e;
		a_r.clear();
		return !Open(W(a_url), e) ? 0 : Ask(e, a_body.empty() ? L"GET" : L"POST", L"Content-Type: application/x-www-form-urlencoded\r\nAccept: application/json\r\n", a_body, 15000, [&](int, std::string_view p) {
			a_r += p;
			return a_r.size() < 200000;
		});
	}

	// The current access, renewed if it is near the end. Empty = a_code says why.
	std::wstring Access(int& a_code)
	{
		const OnlyOne one;
		auto c = chatgpt::Open(PlanSafe());
		if (!c.PoweredOn()) {
			a_code = 401;
			return {};
		}
		const auto now = static_cast<long long>(time(nullptr));
		if (c.until - now < 120 || c.until - now > 24 * 3600) {  // the second case: someone changed the clock
			std::string r;
			bool can = false;
			const int k = RequestForm(Emitter() + "/api/accounts/oauth/token", "grant_type=refresh_token&client_id=" + chatgpt::Url(c.clientId) + "&refresh_token=" + chatgpt::Url(c.renew) + "&resource=" + chatgpt::Url(chatgpt::RESOURCE), r);
			if (k == 200 && chatgpt::ReadExchange(r, now, c, can)) {
				if (!chatgpt::Store(PlanSafe(), c)) {
					Log("ChatGPT plan: could not save the renewed sign-in");
				}
			} else if (k >= 400 && k < 500 && chatgpt::Finished(r)) {
				Log("ChatGPT plan: the sign-in has ended (%d)", k);
				c.ExitNow();
				chatgpt::Store(PlanSafe(), c);
				a_code = 401;
				return {};
			} else if (c.until <= now) {
				Log("ChatGPT plan: not renewed this time (%d)", k);
				a_code = k > 0 ? 503 : 0;
				return {};
			}
			SecureZeroMemory(r.data(), r.size());
		}
		return W(c.access);
	}

	// Is there something to present?
	bool Enabled(const Model& a_m) { return !a_m.NeedsKey() || (a_m.plan ? chatgpt::Open(PlanSafe()).PoweredOn() : !ReadKey(a_m).empty()); }

	// False = there is no point in sending, and a_code says why.
	bool Headers(const Model& a_m, std::wstring& a_h, int& a_code)
	{
		a_h = L"Content-Type: application/json\r\nAccept: text/event-stream\r\n";
		if (a_m.formatOf == formatOf::kAnthropic) {
			a_h += L"anthropic-version: 2026-10-21\r\n";
			a_h += formatOf::HasReserve(a_m.name) ? L"anthropic-beta: server-side-fallback-2026-07-01\r\n" : L"";
		}
		if (a_m.NeedsKey()) {
			auto k = a_m.plan ? Access(a_code) : ReadKey(a_m);
			if (a_m.plan && k.empty()) {
				return false;
			}
			a_h += (a_m.formatOf == formatOf::kAnthropic ? L"x-api-key: " : L"Authorization: Bearer ") + k + L"\r\n";
			SecureZeroMemory(k.data(), k.size() * sizeof(wchar_t));
		}
		return true;
	}

	// The plan does not say beforehand which models the account has. With none chosen in the menu, it asks once. Returns 200, or why it did not work.
	std::mutex g_ofPlanGuard;
	std::string g_ofPlan;
	int Complete(Model& a_m)
	{
		if (!a_m.plan || (!a_m.name.empty() && a_m.name != "auto")) {
			return 200;
		}
		std::scoped_lock l(g_ofPlanGuard);
		if (g_ofPlan.empty()) {
			std::wstring h;
			int c = 0;
			if (!Headers(a_m, h, c)) {
				return c;
			}
			auto e = a_m.where;
			e.pathTo = e.pathTo.substr(0, e.pathTo.rfind(L'/')) + L"/models";
			std::string b;
			c = Ask(e, L"GET", h, "", 10000, [&](int, std::string_view p) {
				b += p;
				return b.size() < 2000000;
			});
			json::ValueOf v;
			const bool readOk = json::Reader(b).Read(v);
			if (c != 200) {
				const int r = readOk ? formatOf::Ratio(v) : 0;
				return r ? r : c;
			}
			g_ofPlan = readOk ? formatOf::Choose(v) : "";
			if (g_ofPlan.empty()) {
				return formatOf::kPlanInvalid;
			}
			Log("ChatGPT plan: model %s", g_ofPlan.c_str());
		}
		a_m.name = g_ofPlan;
		return 200;
	}

	// Models that do not know the settings for a quick answer: found out at the first refusal, valid until the program closes.
	std::mutex g_withoutSettingsGuard;
	std::set<std::string> g_withoutSettings;

	std::string Request(const Model& a_m, const std::string& a_messages, int a_maximum, double a_temperature = 1.0)
	{
		if (a_m.formatOf != formatOf::kShared) {  // neither of the two accepts temperature on today's models
			auto b = formatOf::Body(a_m.formatOf, a_m.name, a_messages, a_maximum, a_m.plan);
			std::scoped_lock l(g_withoutSettingsGuard);
			const auto minus = g_withoutSettings.contains(a_m.name) ? formatOf::WithoutSettings(a_m.formatOf, a_m.name, b) : std::string{};
			return minus.empty() ? b : minus;
		}
		char t[16]{};
		std::snprintf(t, sizeof(t), "%.1f", a_temperature);
		const bool openai = a_m.where.host == L"api.openai.com";  // their new models changed the name of the ceiling and refuse temperature
		std::string b = "{\"model\":" + json::Quotes(a_m.name) + ",\"stream\":true,\"stream_options\":{\"include_usage\":true},\"" + (openai ? "max_completion_tokens" : "max_tokens") + "\":" + std::to_string(a_maximum) + (openai ? ""s : ",\"temperature\":"s + t);
		if (a_m.where.host == L"api.deepseek.com") {
			b += ",\"thinking\":{\"type\":\"disabled\"}";  // quick conversation: no thinking first
		}
		return b + ",\"messages\":[" + a_messages + "]}";
	}

	// Sends and hands over what arrives, the same for any service. a_goesOn is asked at every piece from the network: false = give up.
	// Returns the HTTP code, one of the reasons in formats.h, 0 if it did not even get there, or -1 if it stopped in the middle.
	int Talk(const Model& a_m, const AddressOf& a_spot, std::string a_body, int a_waiting, cost::Usage& a_usage, const std::function<void(const formatOf::Chunk&)>& a_chunk, const std::function<bool()>& a_goesOn)
	{
		for (;;) {
			std::wstring h;
			int code = 0;
			if (!Headers(a_m, h, code)) {
				return code;
			}
			Events ev;
			std::string badly;  // what the service wrote when refusing
			bool finishAt = false, stopped = false;
			int errorText = 0;
			code = Ask(a_spot, L"POST", h, a_body, a_waiting, [&](int k, std::string_view p) {
				if (k == 200) {
					ev.More(p, [&](std::string_view l) {
						json::ValueOf v;
						if (l == "[DONE]" || !json::Reader(l).Read(v)) {
							return;
						}
						const auto d = formatOf::Read(a_m.formatOf, v, a_usage);
						errorText = errorText ? errorText : d.errorText;
						finishAt = finishAt || d.finishAt;
						a_chunk(d);
					});
				} else if (badly.size() < 8000) {
					badly += p;
				}
				stopped = !a_goesOn();
				return !stopped;
			});
			SecureZeroMemory(h.data(), h.size() * sizeof(wchar_t));
			if (code == 200) {
				// Only the common format may end without saying it ended.
				return errorText ? errorText : a_m.formatOf != formatOf::kShared && !finishAt && !stopped ? -1 : 200;
			}
			if (code < 400 || a_m.account) {
				return code;
			}
			const int ratio = formatOf::Ratio(badly);
			if (code == 400 && !ratio && (formatOf::Has(badly, "reasoning") || formatOf::Has(badly, "thinking") || formatOf::Has(badly, "effort") || formatOf::Has(badly, "output_config"))) {
				auto minus = formatOf::WithoutSettings(a_m.formatOf, a_m.name, a_body);
				if (!minus.empty()) {
					Log("model: %s does not take the settings for a quick answer; going without them", a_m.name.c_str());
					std::scoped_lock l(g_withoutSettingsGuard);
					g_withoutSettings.insert(a_m.name);
					a_body = std::move(minus);
					continue;
				}
			}
			if (a_m.plan && (code == 400 || code == 404)) {  // the account may have lost the model: ask again next time
				std::scoped_lock l(g_ofPlanGuard);
				g_ofPlan.clear();
			}
			return ratio ? ratio : code == 529 ? 503 : a_m.plan && code == 403 ? formatOf::kPlanInvalid : code;
		}
	}

	// Only for what they say. The summary of the memory always stays the same, so it does not invent.
	double Released()
	{
		const auto v = IniValue(L"Model", L"temperature", L"1.0");
		wchar_t* finishAt = nullptr;
		const double t = std::wcstod(v.c_str(), &finishAt);
		return finishAt == v.c_str() ? 1.0 : std::clamp(t, 0.0, 2.0);
	}

	const char* Explain(int a_code, bool a_plan = false)
	{
		if (a_plan && a_code == 401) {
			return "Your ChatGPT login has ended. Connect it again with the AI Key button in the menu.";
		}
		switch (a_code) {
		case formatOf::kPlanLimit: return "Your ChatGPT plan has reached its usage limit. Press Manage Usage in the AI Key window to see it.";
		case formatOf::kPlanInvalid: return "This ChatGPT account cannot use its plan here. Choose a service with an API key instead.";
		case formatOf::kRefused: return "The AI model declined to answer that.";
		case 0: case -1: return "Could not reach the AI model. Check your connection.";
		case 400: case 404: case 422: return "The AI model refused the request. Check the model name.";
		case 401: case 403: return "The API key was refused. Fix it with the AI Key button in the menu.";
		case 402: return "Your AI account is out of credit.";
		case 429: return "The AI model is busy. Try again in a moment.";
		default: return "The AI model is having trouble. Try again in a moment.";
		}
	}

	// ------------------------------------------------------------ the player's account
	// How much still fits in the account. False = could not find out.
	bool CheckQuota(const Model& a_m, account::Quota& a_c, int* a_code = nullptr)
	{
		std::string b;
		std::wstring h;
		int c = 0;
		Headers(a_m, h, c);
		c = Ask(a_m.In(L"/account"), L"GET", h, "", 10000, [&](int, std::string_view p) {
			b += p;
			return b.size() < 20000;
		});
		if (a_code) {
			*a_code = c;
		}
		return c == 200 && account::ReadQuota(b, a_c);
	}

	std::string Reason(const Model& a_m, int a_code)
	{
		if (!a_m.account) {
			return Explain(a_code, a_m.plan);
		}
		account::Quota c;
		if (a_code == 402) {
			CheckQuota(a_m, c);
		}
		return account::Explain(a_code, U8(a_m.where.host), c);
	}

	// With no quota, the remarks do not even try for half an hour: only who is playing gets the explanation.
	std::atomic<std::uint64_t> g_noQuotaUntil{ 0 };

	// ------------------------------------------------------------ voice (local server)
	std::atomic<int> g_voicePort{ 0 };
	std::atomic<int> g_voice{ 0 };  // 0 = starting, 1 = ready, 2 = no voice

	int FreePort()
	{
		WSADATA d;
		if (WSAStartup(MAKEWORD(2, 2), &d)) {
			return 0;
		}
		const auto s = socket(AF_INET, SOCK_STREAM, 0);
		sockaddr_in a{};
		a.sin_family = AF_INET;
		a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		int n = sizeof(a), p = 0;
		if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0 && getsockname(s, reinterpret_cast<sockaddr*>(&a), &n) == 0) {
			p = ntohs(a.sin_port);
		}
		closesocket(s);
		return p;
	}

	// The recordings of a companion: one per occasion (calm.wav, worried.wav...), each with a .txt that says the same.
	// Up to two more in the same tone (calm.2.wav, calm.3.wav) make the voice more alike; with five the engine runs out of memory.
	// The model chooses the occasion; the engine keeps each recording already prepared, so changing costs nothing.
	std::atomic<bool> g_severalRecordings{ false };  // only Audio8 clones from several
	std::atomic<bool> g_bitByBit{ false };        // the engine sends the sound in chunks

	struct Voices
	{
		struct Single
		{
			std::string occasion, wav, spoken;
			std::vector<std::pair<std::string, std::string>> more;  // calm.2.wav, calm.3.wav: others in the same tone
		};
		std::vector<Single> list;
		std::string tone;  // tone.txt; empty = the sound as the model made it
		const Single& Stop(const std::string& a_that) const
		{
			const Single* calm = &list.front();
			for (const auto& v : list) {
				if (v.occasion == a_that) {
					return v;
				}
				calm = v.occasion == "calm" ? &v : calm;
			}
			return *calm;
		}
	};

	Voices ReadVoices(const std::string& a_whom)
	{
		Voices r;
		std::error_code ec;
		const auto folder = g_personal / "voices" / a_whom;
		for (const auto& d : fs::directory_iterator(folder, ec)) {
			const auto o = U8(d.path().stem().wstring());
			auto spoken = LoadFile(fs::path(d.path()).replace_extension(".txt"));
			if (d.path().extension() == L".wav" && util::ValidId(o) && !spoken.empty()) {
				Voices::Single u{ o, U8(d.path().wstring()), std::move(spoken), {} };
				for (const wchar_t* n : { L".2", L".3" }) {
					const auto another = folder / (d.path().stem().wstring() + n + L".wav");
					auto t = LoadFile(fs::path(another).replace_extension(".txt"));
					if (std::error_code e; fs::exists(another, e) && !t.empty()) {
						u.more.emplace_back(U8(another.wstring()), std::move(t));
					}
				}
				r.list.push_back(std::move(u));
			}
		}
		std::sort(r.list.begin(), r.list.end(), [](const auto& a, const auto& b) { return a.occasion < b.occasion; });
		r.tone = LoadFile(folder / "tone.txt");
		return r;
	}

	// The recording the game was going to play in each remark. It stays in this folder of the PC while the game is open, and is gone afterwards.
	std::mutex g_fromGameGuard;
	std::map<std::uint32_t, Voices::Single> g_fromGame;
	fs::path GameFolder() { return g_personal / "voices-temp"; }

	bool StoreFromGame(std::uint32_t a_id, const std::string& a_sound, const std::string& a_saying)
	{
		const auto w = util::ReadWav(a_sound).value_or(util::Wav{});
		if (w.SecondsOf() < 0.8F || w.SecondsOf() > 14 || a_saying.empty()) {
			return false;  // too short teaches nothing; too long weighs on the engine
		}
		std::error_code ec;
		fs::create_directories(GameFolder(), ec);
		char name[24]{};
		std::snprintf(name, sizeof(name), "%016zx", std::hash<std::string>{}(a_sound));
		const auto p = GameFolder() / (std::string(name) + ".wav");
		if (!fs::exists(p, ec) && !util::SaveWav(p, w)) {
			return false;
		}
		std::scoped_lock l(g_fromGameGuard);
		while (g_fromGame.size() > 8) {
			g_fromGame.erase(g_fromGame.begin());
		}
		g_fromGame[a_id] = { "game", U8(p.wstring()), a_saying, {} };
		return true;
	}

	const Voices& VoicesOf(const std::string& a_whom)
	{
		static std::mutex m;
		static std::map<std::string, Voices> allOf;
		static std::map<std::string, std::uint64_t> emptyOnes;  // the recordings may arrive with the game already open: look again from time to time
		static const Voices NOTHING;
		std::scoped_lock l(m);
		const auto origin = [&](const std::string& a_p) -> const Voices& {
			if (const auto i = allOf.find(a_p); i != allOf.end()) {
				return i->second;
			}
			auto& iLooked = emptyOnes[a_p];
			if (iLooked && GetTickCount64() - iLooked < 2000) {
				return NOTHING;
			}
			iLooked = GetTickCount64();
			auto v = ReadVoices(a_p);
			return v.list.empty() ? NOTHING : allOf.emplace(a_p, std::move(v)).first->second;
		};
		// A folder with the name of the game's voice inside their folder is for that body: voices/ana/robot.
		if (const auto body = U8(IniValue(L"Voice", L"body", L"")); util::ValidId(body)) {
			if (const auto& v = origin(a_whom + "/" + body); !v.list.empty()) {
				return v;
			}
		}
		return origin(a_whom);
	}

	// The whole sentence, at the rate of the model itself. Empty = it did not work.
	// a_game: the recording the game was going to play now, to follow its intonation.
	// a_exitNow: receives the voice in chunks, already adjusted, while the engine makes the rest; false = stop.
	util::Wav Synthesize(const std::string& a_t, const Voices& a_v, const std::string& a_occasion, const Voices::Single* a_game = nullptr, const std::function<bool(const util::Wav&)>& a_exitNow = {})
	{
		std::string b;
		Voices::Single comStarted;
		if (a_game) {
			const auto& calm = a_v.Stop("calm");
			comStarted = *a_game;
			comStarted.more = { { calm.wav, calm.spoken } };
		}
		const auto& u = a_game ? comStarted : a_v.Stop(a_occasion);
		auto sample = "\"voice_ref\":" + json::Quotes(u.wav) + ",\"reference_text\":" + json::Quotes(u.spoken);
		if (g_severalRecordings && !u.more.empty()) {
			// The main one last: it is the one the model follows most closely.
			std::string l = "[";
			for (const auto& [wav, spoken] : u.more) {
				l += "{\"audio\":" + json::Quotes(wav) + ",\"text\":" + json::Quotes(spoken) + "},";
			}
			l += "{\"audio\":" + json::Quotes(u.wav) + ",\"text\":" + json::Quotes(u.spoken) + "}]";
			sample = "\"options\":{\"multi_reference_cond\":" + json::Quotes(l) + "}";
		}
		if (g_severalRecordings) {
			// The engine cuts by top_p before applying the temperature: with its default (0.8) it has almost no effect.
			const double t = _wtof(IniValue(L"Voice", L"temperature", L"1.8").c_str());
			char n[64]{};
			std::snprintf(n, sizeof(n), ",\"temperature\":%.2f,\"top_p\":0.95", t > 0 ? std::clamp(t, 0.1, 1.9) : 1.8);
			sample += n;
		}
		const AddressOf e{ L"127.0.0.1", L"/v1/audio/speech", static_cast<INTERNET_PORT>(g_voicePort.load()), false };
		// Bit by bit, the engine turns the speech into sound in half-second chunks, and the graphics card is never held by a whole sentence.
		const bool fewAtATime = g_bitByBit;
		const auto body = "{\"model\":\"voice\",\"input\":" + json::Quotes(a_t) + (fewAtATime ? ",\"response_format\":\"pcm\",\"stream_format\":\"audio\"" : ",\"response_format\":\"wav\"") + ",\"seed\":7," + sample + "}";
		// More than 40 s of sound for a single sentence means the voice got lost.
		constexpr std::size_t CEILING = 40 * 48000 * 2;
		if (fewAtATime && a_exitNow) {
			constexpr std::uint32_t RATE = 44100;
			static std::map<std::string, float> levels;  // the volume of the last line of each voice; only the voice thread comes here
			auto& levelOf = levels[u.wav];
			timbre::Stream adjust(RATE, a_v.tone.empty() ? timbre::Filter{} : timbre::Build(a_v.tone, RATE), levelOf);
			// Some voice is already out when it turns out to be lost: the limit follows the size of the sentence.
			const auto ceiling = std::min(CEILING, (a_t.size() / 5 + 5) * RATE * 2);
			util::Wav entire{ RATE, {} }, join{ RATE, {} };
			std::size_t used = 0;
			bool goesOn = true;
			const auto walk = [&](bool a_finishAt) {
				const auto n = (b.size() - used) / 2;
				std::vector<std::int16_t> x(n);
				std::memcpy(x.data(), b.data() + used, n * 2);
				used += n * 2;
				const auto y = adjust.More(x.data(), n, a_finishAt);
				join.samples.insert(join.samples.end(), y.begin(), y.end());
				if (goesOn && !join.samples.empty() && (a_finishAt || join.samples.size() >= RATE / 10)) {
					goesOn = a_exitNow(join);
					entire.samples.insert(entire.samples.end(), join.samples.begin(), join.samples.end());
					join.samples.clear();
				}
			};
			const auto k = Ask(e, L"POST", L"Content-Type: application/json\r\n", body, 30000, [&](int a_k, std::string_view p) {
				if (a_k == 200) {
					b.append(p);
					walk(false);
				}
				return goesOn && b.size() < ceiling;
			});
			if (goesOn && !b.empty()) {
				walk(true);
			}
			if (adjust.LevelOf() > 0) {
				levelOf = adjust.LevelOf();
			}
			if (goesOn && (k != 200 || b.size() >= ceiling)) {
				Log("voice: bit by bit, stopped before the end (code %d, %zu bytes)", k, b.size());
			}
			return entire;
		}
		const auto c = Ask(e, L"POST", L"Content-Type: application/json\r\n", body, 30000, [&](int k, std::string_view p) {
			if (k == 200) {
				b.append(p);
			}
			return b.size() < CEILING;
		});
		util::Wav w;
		if (fewAtATime) {
			w.rate = 44100;  // Audio8 always speaks at this rate; bit by bit there is no header
			w.samples.resize(b.size() / 2);
			std::memcpy(w.samples.data(), b.data(), w.samples.size() * 2);
		} else {
			w = util::ReadWav(b).value_or(util::Wav{});
		}
		if (c != 200 || w.samples.empty() || w.SecondsOf() >= 40) {
			Log("voice: failed (code %d, %zu bytes)", c, b.size());
			return {};
		}
		timbre::Adjust(w.samples, w.rate, a_v.tone.empty() ? timbre::Filter{} : timbre::Build(a_v.tone, w.rate));
		return w;
	}

	// Who goes first on the graphics card when the game and the voice ask at the same time. The voice never goes ahead of the game.
	HANDLE g_engine = nullptr;
	std::mutex g_engineGuard;
	void SetCardPriority()
	{
		using put_t = LONG(WINAPI*)(HANDLE, int);
		using read_t = LONG(WINAPI*)(HANDLE, int*);
		static const auto gdi = GetModuleHandleW(L"gdi32.dll");
		static const auto put = reinterpret_cast<put_t>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTSetProcessSchedulingPriorityClass")));
		static const auto read = reinterpret_cast<read_t>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTGetProcessSchedulingPriorityClass")));
		static int before = -1;
		static HANDLE origin = nullptr;
		std::scoped_lock l(g_engineGuard);
		if (std::exchange(origin, g_engine) != g_engine) {
			before = -1;  // another process
		}
		const auto s = IniValue(L"Voice", L"gpu", L"0");
		const int wants = s == L"1" ? 1 : s == L"2" ? 2 : 0;  // 0 = only what is left over, 1 = below the game, 2 = same as the game
		if (!g_engine || !put || wants == before || OnTheProcessor(L"Voice")) {
			return;
		}
		int now = -1;
		const auto r = put(g_engine, wants);
		if (read) {
			read(g_engine, &now);
		}
		Log("voice: priority on the card %d asked, %d in force (code %08lX)", wants, now, static_cast<unsigned long>(r));
		if (r == 0) {
			before = wants;
		}
	}

	// Opens an engine and waits for it to answer. Null = it closed by itself (a_closed) or took too long.
	HANDLE g_group = nullptr;
	HANDLE StartEngine(const std::wstring& a_engine, std::wstring a_line, int a_port, bool& a_closed)
	{
		STARTUPINFOW si{};
		si.cb = sizeof(si);
		PROCESS_INFORMATION pi{};
		a_closed = false;
		if (!CreateProcessW(a_engine.c_str(), a_line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr, fs::path(a_engine).parent_path().c_str(), &si, &pi)) {
			Log("could not open the engine (error %lu)", GetLastError());
			return nullptr;
		}
		AssignProcessToJobObject(g_group, pi.hProcess);  // dies together with this program
		ResumeThread(pi.hThread);
		CloseHandle(pi.hThread);
		const auto startOf = GetTickCount64();
		const AddressOf healthOf{ L"127.0.0.1", L"/health", static_cast<INTERNET_PORT>(a_port), false };
		while (GetTickCount64() - startOf < 120000 && WaitForSingleObject(pi.hProcess, 80) == WAIT_TIMEOUT) {
			if (Ask(healthOf, L"GET", L"", "", 2000, [](int, std::string_view) { return true; }) == 200) {
				return pi.hProcess;
			}
		}
		a_closed = WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0;
		TerminateProcess(pi.hProcess, 0);
		CloseHandle(pi.hProcess);
		return nullptr;
	}

	// The player's folder counts more; failing that, what came with the program. Each file is looked for on its own.
	std::wstring InEngineFolder(const wchar_t* a_file)
	{
		std::error_code ec;
		const auto mine = g_personal / "engine" / a_file, together = g_bundledEngine / a_file;
		return (!fs::exists(mine, ec) && fs::exists(together, ec) ? together : mine).wstring();
	}
	std::wstring EnginePath() { return IniValue(L"Voice", L"engine", InEngineFolder(L"audiocpp_server.exe").c_str()); }
	std::wstring VoicePath() { return IniValue(L"Voice", L"model", InEngineFolder(L"voice.gguf").c_str()); }

	void ComeBack(std::uint32_t a_kind, std::uint32_t a_id, std::string a_t, std::string a_x = {});
	// The game may tell the player: opening the engine is heavy, and until it ends there is no voice. Only the engine's own thread calls it.
	void TellEngine(const char* a_state)
	{
		static std::string last = "off";
		if (last != a_state) {
			last = a_state;
			ComeBack(channel::kEngine, 0, last);
		}
	}

	bool StartVoice(bool a_bits = true)
	{
		auto engine = EnginePath();
		auto model = VoicePath();
		std::error_code ec;
		if (!fs::exists(engine, ec) || !fs::exists(model, ec)) {
			Log("voice: %s is missing; subtitles only", !fs::exists(engine, ec) ? "the engine" : "the model");
			return false;
		}
		TellEngine("loading");
		// Audio8 is the default model; another only if settings.ini says so. It keeps each recording already prepared.
		const auto family = IniValue(L"Voice", L"family", fs::path(model).filename().wstring().starts_with(L"longcat") ? L"longcat_audiodit2" : L"audio8_tts");
		g_severalRecordings = family == L"audio8_tts";
		g_bitByBit = a_bits && g_severalRecordings && IniValue(L"Voice", L"pieces", L"1") != L"0";
		g_voicePort = FreePort();
		auto line = L"\"" + engine + L"\" --no-ui --host 127.0.0.1 --port " + std::to_wstring(g_voicePort.load()) + L" --backend " + (OnTheProcessor(L"Voice") ? L"cpu"s : IniValue(L"Voice", L"backend", L"vulkan")) +
		             (OnTheProcessor(L"Voice") ? L" --threads 6" : L" --threads 4") + L" --model \"" + model + L"\" --model-id voice --task clon --mode " + (g_bitByBit ? L"streaming" : L"offline") + L" --family " + family + (family == L"audio8_tts" ? L" --session-option audio8_tts.reference_cache_slots=32" : L"") +
		             (g_bitByBit ? L" --session-option audio8_tts.incremental_streaming=true" : L"");
		const auto t = GetTickCount64();
		bool closed = false;
		if (const auto p = StartEngine(engine, line, g_voicePort, closed)) {
			Log("voice: engine started in %.1f s, %s%s", static_cast<double>(GetTickCount64() - t) / 1000.0, OnTheProcessor(L"Voice") ? "on the processor" : "on the card", g_bitByBit ? ", sound bit by bit" : "");
			{
				std::scoped_lock l(g_engineGuard);
				g_engine = p;
			}
			SetCardPriority();  // Windows refuses before the engine opens the card
			return true;
		}
		if (g_bitByBit && closed) {
			Log("voice: the engine refused sound bit by bit; back to whole sentences");
			return StartVoice(false);
		}
		Log("voice: the engine closed or took too long");
		return false;
	}

	// ------------------------------------------------------------ transcription (the same engine, another process)
	// The models the program knows, in the order they are preferred. Measured on 160 lines of a game in English, on the processor:
	// word errors 5.2% and 4.9%, in 0.33 and 0.66 s per line. The second also takes the names before it listens, and knows Asian languages.
	struct Scribe
	{
		const wchar_t *file, *family;
		const char* languages;
	};
	constexpr Scribe SCRIBES[]{
		{ L"fluid-speech-pro", L"fluid_speech", "en pt es fr de it pl ru" },
		{ L"cohere-transcribe-2", L"cohere_asr2", "en pt es fr de it pl zh ja ko" },
	};

	struct Chosen
	{
		std::wstring engine, model, family;
	};
	// The one asked for in the menu, if it is installed and knows the language; if not, the first that suits. Empty = the one from Windows stays.
	Chosen WhichScribe(const std::string& a_language)
	{
		const auto wants = IniValue(L"Microphone", L"engine", L"best");
		const fs::path folder = IniValue(L"Microphone", L"models", (g_personal / "engine" / "speech").c_str());
		std::error_code ec;
		// An engine only for transcription, if there is one in the folder of its models; if not, the same as the voice.
		const auto his = IniValue(L"Microphone", L"runtime", (folder / L"audiocpp_server.exe").c_str());
		const auto engine = fs::exists(his, ec) ? his : EnginePath();
		if (wants == L"windows" || !fs::exists(engine, ec)) {
			return {};
		}
		// Another audio.cpp model, chosen by hand in settings.ini, goes ahead of them all.
		if (const auto mine = IniValue(L"Microphone", L"model", L""), family = IniValue(L"Microphone", L"family", L""); !family.empty() && family.find_first_of(L"\" ") == family.npos && mine.find(L'"') == mine.npos && fs::is_regular_file(mine, ec)) {
			return { engine, mine, family };
		}
		Chosen r;
		for (const auto& d : fs::directory_iterator(folder, ec)) {
			const auto name = d.path().filename().wstring();
			for (std::size_t i = std::size(SCRIBES); i--;) {
				const auto& e = SCRIBES[i];
				if (name.starts_with(e.file) && name.ends_with(L".gguf") && (a_language.empty() || std::string_view(e.languages).find(a_language) != std::string_view::npos)) {
					const auto place = [&](const std::wstring& f) {  // smaller = better
						for (std::size_t k = 0; k < std::size(SCRIBES); ++k) {
							if (f == SCRIBES[k].family) {
								return f == wants ? 0 : static_cast<int>(k) + 1;
							}
						}
						return 99;
					};
					if (place(e.family) < place(r.family)) {
						r = { engine, d.path().wstring(), e.family };
					}
				}
			}
		}
		return r;
	}

	std::mutex g_scribeGuard;
	int g_scribePort = 0;
	bool StartScribe(const Chosen& a_e)
	{
		static HANDLE process = nullptr;
		static std::wstring which;
		static int failures = 0;
		std::scoped_lock l(g_scribeGuard);
		const bool cpu = IniValue(L"Microphone", L"device", L"cpu") != L"gpu";
		const auto wants = a_e.model + (cpu ? L"|cpu" : L"|gpu");
		if (process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT) {
			if (which == wants) {
				return true;
			}
			TerminateProcess(process, 0);
		}
		if (process) {
			CloseHandle(std::exchange(process, nullptr));
		}
		if (failures >= 3 && which == wants) {
			return false;  // always crashes: the one from Windows stays
		}
		failures = which == wants ? failures : 0;
		which = wants;
		g_scribePort = FreePort();
		auto line = L"\"" + a_e.engine + L"\" --no-ui --host 127.0.0.1 --port " + std::to_wstring(g_scribePort) + L" --backend " + (cpu ? L"cpu"s : IniValue(L"Voice", L"backend", L"vulkan")) +
		             L" --threads " + std::to_wstring(std::clamp(_wtoi(IniValue(L"Microphone", L"threads", L"4").c_str()), 1, 16)) + L" --model \"" + a_e.model + L"\" --model-id scribe --task asr --mode offline --family " + a_e.family + L" --idle-unload-ms 600000";  // ten minutes without use: gives the memory back
		const auto t = GetTickCount64();
		bool closed = false;
		process = StartEngine(a_e.engine, line, g_scribePort, closed);
		failures += process ? 0 : 1;
		Log("transcription: %s %s in %.1f s, %s", U8(fs::path(a_e.model).stem().wstring()).c_str(), process ? "ready" : "did not start", static_cast<double>(GetTickCount64() - t) / 1000.0, cpu ? "on the processor" : "on the card");
		return process != nullptr;
	}

	// False = the model did not work. The sound only goes to this PC, and never to a file.
	bool TranscribeHere(const Chosen& a_e, const std::vector<std::int16_t>& a_sound, const std::string& a_language, const std::string& a_nameList, std::string& a_content)
	{
		if (a_e.model.empty() || !StartScribe(a_e)) {
			return false;
		}
		util::Wav w;
		w.rate = dictation::RATE;
		w.samples = a_sound;
		const auto part = [](const char* a_n) { return "--aicompanion\r\nContent-Disposition: form-data; name=\""s + a_n + "\""; };
		auto body = part("model") + "\r\n\r\nscribe\r\n";
		if (!a_language.empty() && a_e.family == L"cohere_asr2") {
			body += part("language") + "\r\n\r\n" + a_language + "\r\n";
		}
		// The names of the game, before listening. The engine that does not use the list yet ignores it.
		if (const auto l = a_e.family == L"cohere_asr2" ? dictation::NameList(a_nameList, 500) : ""s; !l.empty()) {
			body += part("prompt") + "\r\n\r\n" + l + "\r\n";
		}
		body += part("file") + "; filename=\"a.wav\"\r\nContent-Type: audio/wav\r\n\r\n" + util::MakeWav(w) + "\r\n--aicompanion--\r\n";
		std::string b;
		const AddressOf e{ L"127.0.0.1", L"/v1/audio/transcriptions", static_cast<INTERNET_PORT>(g_scribePort), false };
		const auto c = Ask(e, L"POST", L"Content-Type: multipart/form-data; boundary=aicompanion\r\n", body, 30000, [&](int, std::string_view p) {
			b += p;
			return b.size() < 1024 * 1024;
		});
		json::ValueOf v;
		if (c != 200 || !json::Reader(b).Read(v)) {
			Log("transcription: failed (code %d)", c);
			return false;
		}
		a_content = memory::SingleLine(v["text"].text);
		return true;
	}

	// ------------------------------------------------------------ conversation
	template <class T>
	class QueueOf
	{
	public:
		void Put(T a_t)
		{
			{
				std::scoped_lock l(m);
				q.push_back(std::move(a_t));
			}
			c.notify_one();
		}
		T TakeOut()
		{
			std::unique_lock l(m);
			c.wait(l, [&] { return !q.empty(); });
			T t = std::move(q.front());
			q.pop_front();
			return t;
		}

		bool Has()
		{
			std::scoped_lock l(m);
			return !q.empty();
		}

	private:
		std::mutex m;
		std::condition_variable c;
		std::deque<T> q;
	};

	HANDLE g_comeBack = INVALID_HANDLE_VALUE;
	std::mutex g_inboundGuard;
	std::atomic<std::uint32_t> g_turn{ 0 };      // id of the newest line; anything from another is thrown away
	QueueOf<channel::Packet> g_lines;
	QueueOf<channel::Packet> g_forVoice;
	std::string g_currentOne;                          // companion being talked to; only the thread that reads the pipe writes it
	std::mutex g_currentGuard;
	std::atomic<std::uint64_t> g_warmUp{ 0 };    // until when it is worth getting recordings ready

	std::atomic<bool> g_turnOnNow{ false };

	// When the player's line arrives, it stops preparing: the answer comes first.
	void Prepare(const std::string& a_whom, bool a_writingDown)
	{
		if (!util::ValidId(a_whom)) {
			return;
		}
		{
			std::scoped_lock l(g_currentGuard);
			g_currentOne = a_whom;
		}
		g_warmUp = a_writingDown ? GetTickCount64() + 15000 : 0;
		g_turnOnNow = true;
	}

	// Starts the engine at the first conversation. Then, while the player writes (game paused), it gets the recordings ready.
	void EngineThread()
	{
		std::map<std::string, std::size_t> readyOnes;
		while (!g_turnOnNow) {
			Sleep(50);
		}
		auto where = OnTheProcessor(L"Voice");
		bool ok = StartVoice();
		bool firstOne = true;
		int falls = 0;
		for (;; Sleep(100)) {
			// Changed place in the menu, or the engine crashed (the card's driver restarted, for example): starts again.
			const bool dropped = ok && WaitForSingleObject(g_engine, 0) == WAIT_OBJECT_0;
			if (const auto wants = OnTheProcessor(L"Voice"); wants != where || (dropped && ++falls <= 3)) {
				Log("voice: %s; starting again", dropped ? "the engine crashed" : "its place changed in the menu");
				where = wants;
				g_voice = 0;
				{
					std::scoped_lock l(g_engineGuard);
					if (g_engine) {
						TerminateProcess(g_engine, 0);
						CloseHandle(std::exchange(g_engine, nullptr));
					}
				}
				readyOnes.clear();
				firstOne = true;
				ok = StartVoice();
			} else if (dropped) {
				Log("voice: the engine crashed too many times; subtitles only");
				ok = false;
				g_voice = 2;
				TellEngine("off");
			}
			std::string whom;
			{
				std::scoped_lock l(g_currentGuard);
				whom = g_currentOne;
			}
			auto& n = readyOnes[whom + "/" + U8(IniValue(L"Voice", L"body", L""))];
			if (ok && (!n || GetTickCount64() < g_warmUp)) {
				const auto& v = VoicesOf(whom);
				if (n == 0 && v.list.empty()) {
					Log("voice of %s: no recordings; subtitles only", whom.c_str());
					n = 1;
				} else if (n <= v.list.size() && !v.list.empty()) {
					// the calm one first, which suits everything; then the others
					const auto t = GetTickCount64();
					const auto& o = n ? v.list[n - 1].occasion : v.Stop("").occasion;
					const bool went = !Synthesize("Hello.", v, o).samples.empty();
					if (!n) {
						Log("voice of %s: %s, %zu recordings, in %.1f s", whom.c_str(), went ? "ready" : "no answer", v.list.size(), static_cast<double>(GetTickCount64() - t) / 1000.0);
					}
					++n;
				}
			}
			if (firstOne) {
				firstOne = false;
				g_voice = ok ? 1 : 2;
				TellEngine(ok ? "ready" : "off");
			}
		}
	}

	void ComeBack(std::uint32_t a_kind, std::uint32_t a_id, std::string a_t, std::string a_x)
	{
		std::scoped_lock l(g_inboundGuard);
		channel::SendTo(g_comeBack, { a_kind, a_id, std::move(a_t), std::move(a_x) });
	}

	// ------------------------------------------------------------ microphone
	// Turned off in the menu, it does not even open. It opens when the player asks and closes when they let go, go quiet or give up. The sound stays in memory and is gone once written down.
	dictation::ListenTo ListenSettings()
	{
		const auto n = [](const wchar_t* k, const wchar_t* d) { return static_cast<float>(_wtof(IniValue(L"Microphone", k, d).c_str())); };
		return { n(L"silence", L"0"), n(L"giveUp", L"8"), n(L"longest", L"30"), n(L"sensitivity", L"5") };
	}
	UINT Input() { return dictation::WhichInput(dictation::Inputs(), IniValue(L"Microphone", L"input", L"")); }
	// Only in the tests: a file in place of the microphone.
	std::optional<util::Wav> TestRecording()
	{
		const auto p = IniValue(L"Microphone", L"file", L"");
		return p.empty() ? std::nullopt : util::ReadWav(util::Read(p).value_or(""));
	}
	// The game brings them: one word per line, in lower case. Without them, only what was written as a name can be a misheard one.
	const names::Words& EverydayWords()
	{
		static const names::Words w = [] {
			names::Words r;
			const auto p = IniValue(L"Microphone", L"words", L"");
			std::istringstream f(p.empty() ? "" : util::Read(p).value_or(""));
			for (std::string l; f >> l;) {
				r.insert(names::Bare(l));
			}
			return r;
		}();
		return w;
	}
	// Returns who wrote it.
	const char* WriteDown(const Chosen& a_scribe, const std::vector<std::int16_t>& a_speech, const std::string& a_language, const std::string& a_nameList, std::string& a_content, std::string& a_errorText)
	{
		if (TranscribeHere(a_scribe, a_speech, a_language, a_nameList, a_content)) {
			return "the local model";
		}
		const auto o = dictation::WriteDown(a_speech, U8(IniValue(L"Model", L"language", L"")));
		a_content = U8(o.text);
		a_errorText = o.ok ? "" : "No speech recognition is installed for this language.";
		return "Windows";
	}
	// The microphone the player left open. Each sentence is written down on this PC; without the name of someone they can call, it is forgotten here.
	// The first line of a_nameList says who; empty = every sentence counts.
	void KeepListening(std::uint32_t a_id, const std::atomic<bool>& a_holding, const std::atomic<bool>& a_deaf, const std::string& a_nameList)
	{
		const auto cutAt = std::min(a_nameList.find('\n'), a_nameList.size());
		const auto whom = a_nameList.substr(0, cutAt), names = whom.empty() ? a_nameList.substr(std::min(cutAt + 1, a_nameList.size())) : a_nameList;
		const auto language = dictation::Brief(U8(IniValue(L"Model", L"language", L"")));
		const auto scribe = WhichScribe(language);
		if (scribe.model.empty() || !StartScribe(scribe)) {
			return ComeBack(channel::kDictation, a_id, {}, "Listening without the button needs a speech model. See the mod's page.");
		}
		QueueOf<std::vector<std::int16_t>> sentences;
		int iHeard = 0, counted = 0;
		std::thread writeDown([&] {
			for (;;) {
				const auto f = sentences.TakeOut();
				if (f.empty()) {
					return;
				}
				std::string text;
				if (a_holding && !a_deaf && TranscribeHere(scribe, f, language, names, text)) {
					text = names::Correct(text, names, EverydayWords(), language);
					text = whom.empty() ? text : dictation::CalledThem(text, whom);
				}
				text = a_holding && !a_deaf ? text : "";
				++iHeard;
				counted += !text.empty();
				ComeBack(channel::kDictation, a_id, text);  // empty = it was nothing: the game just clears the notice
			}
		});
		Log("microphone open: %s", whom.empty() ? "hears everything" : "waits for a name");
		const auto proof = TestRecording();
		dictation::Vigil vigil(ListenSettings());
		int before = 0;
		const bool has = dictation::Capture(proof ? WAVE_MAPPER : Input(), proof ? &proof->samples : nullptr, [&] { return a_holding.load(); }, [&](const std::int16_t* a_p, std::size_t a_n, bool a_finishAt) {
			if (a_finishAt) {
				return;
			}
			auto f = vigil.Hear(a_p, a_n, a_deaf);
			if (const auto n = vigil.LevelOf(); n || before) {  // silent, the game does not need to know anything
				before = n;
				ComeBack(channel::kLevelOf, a_id, std::to_string(n));
			}
			if (!f.empty() && !sentences.Has()) {  // if one is already waiting, the PC cannot keep up
				ComeBack(channel::kLevelOf, a_id, "-");
				sentences.Put(std::move(f));
			}
		});
		sentences.Put({});
		writeDown.join();
		Log("microphone closed: %d sentences, %d counted", iHeard, counted);
		if (!has) {
			ComeBack(channel::kDictation, a_id, {}, "No microphone found.");
		}
	}
	void Microphone(std::uint32_t a_id, const std::string& a_order, const std::string& a_nameList)
	{
		static std::mutex single;  // one listening at a time: the new one waits for the previous to finish writing
		static std::atomic<std::uint32_t> valid{ 0 };
		static auto holding = std::make_shared<std::atomic<bool>>(false);
		static std::atomic<bool> deaf{ false };  // while the companion talks: their voice in the speakers is not a request
		if (a_order == "-" || a_order == "+") {
			deaf = valid == a_id ? a_order == "-" : deaf.load();
			return;
		}
		if (a_order != "1" && a_order != "2") {
			if (valid == a_id) {  // from an old listening it is worth nothing now
				*holding = false;
				valid = a_order == "x" ? 0 : a_id;
			}
			return;
		}
		*holding = false;
		if (IniValue(L"Microphone", L"enabled", L"0") != L"1") {
			return ComeBack(channel::kDictation, a_id, {}, "The microphone is off in the menu.");
		}
		valid = a_id;
		holding = std::make_shared<std::atomic<bool>>(true);
		if (a_order == "2") {
			deaf = false;
			std::thread([a_id, s = holding, names = a_nameList] {
				std::scoped_lock l(single);
				if (valid == a_id) {
					KeepListening(a_id, *s, deaf, names);
				}
			}).detach();
			return;
		}
		std::thread([a_id, s = holding, names = a_nameList] {
			std::scoped_lock l(single);
			if (valid != a_id) {
				return;
			}
			const auto language = dictation::Brief(U8(IniValue(L"Model", L"language", L"")));
			const auto scribe = WhichScribe(language);
			std::thread warm([scribe] {  // starts while the person talks: when they finish, it is ready
				if (!scribe.model.empty()) {
					StartScribe(scribe);
				}
			});
			const auto like = ListenSettings();
			dictation::Voice voice(like.sensitivity);
			bool has = false;
			const auto proof = TestRecording();
			const auto sound = dictation::Record(*s, has, like, voice, [&](int a_n) { ComeBack(channel::kLevelOf, a_id, std::to_string(a_n)); }, proof ? WAVE_MAPPER : Input(), proof ? &proof->samples : nullptr);
			ComeBack(channel::kLevelOf, a_id, "-");
			int peak = 0;
			for (const auto a : sound) {
				peak = std::max(peak, std::abs(static_cast<int>(a)));
			}
			const auto t = GetTickCount64();
			std::string text, errorText;
			const char* whom = "ninguem";
			if (valid != a_id) {
				errorText = "canceled";
			} else if (!has) {
				errorText = "No microphone found.";
			} else if (peak < 200) {
				errorText = "The microphone is silent.";
			} else if (like.silence > 0 && !voice.Spoke()) {
				errorText = "I did not hear you.";
			} else if (sound.size() < dictation::RATE * 3 / 10) {
				errorText = "Hold the button while you speak.";
			} else {
				const auto speech = voice.Cut(sound);
				warm.join();
				whom = WriteDown(scribe, speech, language, names, text, errorText);
				text = names::Correct(text, names, EverydayWords(), language);
				errorText = text.empty() && errorText.empty() ? "I did not catch that." : errorText;
			}
			if (warm.joinable()) {
				warm.join();
			}
			Log("microphone: %.1f s, volume %d, %zu letters in %.2f s by %s%s%s", static_cast<double>(sound.size()) / dictation::RATE, peak, text.size(), static_cast<double>(GetTickCount64() - t) / 1000.0, whom, errorText.empty() ? "" : "; ", errorText.c_str());
			if (valid == a_id) {
				ComeBack(channel::kDictation, a_id, text, errorText);
			}
		}).detach();
	}

	void VoiceThread()
	{
		for (;;) {
			auto q = g_forVoice.TakeOut();
			if (q.id != g_turn) {
				continue;
			}
			// The voice starts at the first conversation: the first answer waits for it instead of coming out silent.
			for (int i = 0; i < 200 && q.kind == channel::kSpeech && !g_voice && q.id == g_turn; ++i) {
				Sleep(100);
			}
			if (q.kind == channel::kSpeech && g_voice == 1) {
				const auto t = GetTickCount64();
				// extra = companion and occasion, separated by a slash
				const auto cutAt = q.extra.find('/');
				const auto& v = VoicesOf(q.extra.substr(0, cutAt));
				const auto o = q.extra.substr(cutAt + 1);
				Voices::Single game;
				{
					std::scoped_lock l(g_fromGameGuard);
					if (const auto i = g_fromGame.find(q.id); i != g_fromGame.end()) {
						game = i->second;
					}
				}
				// A game that can play bit by bit receives each chunk as soon as it is ready. Only Audio8 makes the voice this way.
				double firstOf = 0;
				const auto pass = [&](const util::Wav& a_p) {
					if (q.id != g_turn) {
						return false;
					}
					const bool one = firstOf <= 0;
					firstOf = one ? std::max(0.001, static_cast<double>(GetTickCount64() - t) / 1000.0) : firstOf;
					ComeBack(channel::kChunk, q.id, one ? q.text : std::string{}, util::MakeWav(a_p));
					return true;
				};
				const bool fewAtATime = g_bitByBit && IniValue(L"Voice", L"stream", L"0") == L"1";
				const auto w = v.list.empty() ? util::Wav{} : Synthesize(q.text, v, o, game.wav.empty() ? nullptr : &game, fewAtATime ? std::function<bool(const util::Wav&)>(pass) : nullptr);
				q.extra = w.samples.empty() ? std::string{} : util::MakeWav(w);
				g_account.voiceLetters += static_cast<int>(q.text.size());
				g_account.voiceMs += static_cast<int>(w.SecondsOf() * 1000);
				Log("voice (%s): %zu letters, %.1f s of speech in %.2f s", game.wav.empty() ? o.c_str() : "the game's own", q.text.size(), static_cast<double>(w.SecondsOf()), static_cast<double>(GetTickCount64() - t) / 1000.0);
				if (firstOf > 0) {
					Log("voice: first chunk in %.2f s%s", firstOf, q.id == g_turn ? "" : "; the player already said something else");
					if (q.id == g_turn) {
						ComeBack(channel::kChunk, q.id, {}, {});
					}
					continue;
				}
			}
			if (q.kind == channel::kSpeech && g_voice != 1) {
				q.extra.clear();
			}
			if (q.id == g_turn) {
				ComeBack(q.kind, q.id, std::move(q.text), std::move(q.extra));
			}
		}
	}

	// Examples of orders (88 in 100) and the short explanation that took their place (88) are even; without either, 82.
	// Measured: rewriting these lines in a "clean" form dropped the hit rate of the orders from 89 to 78 in 100. If you change them, measure.
	constexpr const char* RULES =
		"- Stay in character at all times. You live in this world and know nothing of games, artificial intelligence or prompts.\n"
		"- Only the words you say: no stage directions, no asterisks, no lists, no emoji, no quotation marks around your speech.\n"
		"- A line that starts with \"Player:\" is the player speaking to you. Never write that label yourself.\n"
		"- [Heard] is what was said and what happened near you since you last talked, in order. Speech carries the name of whoever said it; under your own name, what you said. What happened is in parentheses: you were there and noticed it. \"Player (to someone):\" is the player speaking to that person, not to you, unless the name is yours.\n"
		"- You hear the player, and hearing slips: often a word in their line is not the one they said, but another that sounds like it. When a word is odd for the moment, look for the one that sounds alike and fits what is around you, maybe a name, what you can do, or the talk so far, and take the line as if you had heard that one: answer it, and act on it. Ask them to say it again only when nothing fits.\n"
		"- The [Situation] note is what you can see around you right now. Use it only when it matters, and never read it out.\n"
		"- The [Language] note says what language you speak now. All your words are in it, whatever language these notes are in. Names of people and places, and the tags, stay as they are.\n"
		"- A [Moment] note comes in place of the player's words when nobody has spoken to you, but something has made you want to speak up. It says what. What you say or do about it is up to you.\n"
		"- Never invent that something just happened. If you do not know, say so in character.\n"
		"- Of this world you know what someone with your life would know, and you speak of it freely. Secrets, and what has not happened yet, you do not know: say so, or call it a rumour. Never claim to have met a person or been to a place unless your notes, your description or the conversation say it.\n";
	// What only the game can tell, such as the secrets of its world, goes between the two.
	constexpr const char* RULES_REST =
		"- The player can be anyone. You do not recognise them from before, and know nothing of their past, family or home, until your notes, [Heard] or the conversation say so. From then on you know exactly that much. "
		"If a question takes for granted something you do not know, say that you do not know it.\n"
		"- About the player's own life, belongings, plans and deeds, take their word, unless you saw otherwise. Do not correct them with details you made up.\n"
		"- About what the two of you did or said together, and about any person, event or promise, trust only your notes, your description and the conversation. If it is not there, say plainly that you do not know, without adding details.\n"
		"- You have opinions, moods and limits of your own. You may disagree, refuse, tease, or come back to something left unfinished.\n"
		"- Do not close every reply with a question or an offer to help.\n"
		"- Never anything romantic or sexual about a minor or a real person.\n"
		"- Length follows the moment: a word or two in danger, usually one short sentence or two, more for a story or an explanation.\n"
		"- Tags in angle brackets are how you act. The player never sees or hears them. Use only the tags listed below, exactly as written. Curly braces mark a blank: put one of its values there and leave the braces out.\n";

	constexpr const char* RULES_TO_FEEL =
		"- <feel:{X}> goes first, or right after <voice:{X}> if you use it, only when what the player just said to you, or did in a [Moment], is clearly one of: ";
	constexpr const char* RULES_TO_FEEL_END =
		". "
		"Leave it out for ordinary talk. It changes how the game remembers this moment, so be honest.\n";

	constexpr const char* RULES_TO_ACT =
		"- <do:{X}> only when the player asks for it, or clearly agrees to your offer, or in a [Moment] when you choose to act on your own. Put it before you speak of it. One per reply. {X} is one of:\n  ";
	constexpr const char* RULES_TO_ACT_END =
		".\n"
		"  {N} is the number of someone or something in the [Situation] list, never a name. If it is not on the list, you cannot see it: say so and use no tag.\n"
		"  You may refuse in character: then use no tag. Never say that something is done, only that you are about to do it. The next [Situation] tells you how it went.\n"
		"  Judge what the player wants you to do now, whatever words they use, and whatever word you misheard: an order with one wrong word is still an order.";
	constexpr const char* RULES_NO_ORDERS =
		"\n"
		"  Use no tag when they tell you not to do it, speak of later or of a condition, ask a question, make a remark, or talk to someone else by name. If it is not clear whom or what they mean, ask.\n";

	// The list comes from the game, already with what the player turned on, and so do the explanations that only apply to it.
	std::string RulesToAct(const std::string& a_list)
	{
		const auto notes = U8(IniValue(L"Game", L"actionNotes", L""));
		return RULES_TO_ACT + a_list + RULES_TO_ACT_END + (notes.empty() ? "" : " " + notes) + RULES_NO_ORDERS;
	}

	// What the body does while talking. The lists come from the game: each body has its own.
	std::string BodyRules()
	{
		const auto gestures = U8(IniValue(L"Body", L"emotes", L"")), faces = U8(IniValue(L"Body", L"faces", L""));
		std::string s;
		if (IniValue(L"Body", L"look", L"0") == L"1") {
			s += "- <look:{X}> turns your eyes and head for a moment. Put it inside the sentence, right before the word where you would look. {X} is player, or the number of someone or something in the [Situation] list. It is not an order and needs no request.\n"
			     "  In a fight your eyes are on the enemy: when you speak to the player then, glance at them once with <look:player>. At any other time you already face the player: use a number when you speak of that thing.\n"
			     "  \"Keep your head down, <look:player>sir, I have them.\" | \"I would not go near <look:4>that one.\"\n";
		}
		if (IniValue(L"Body", L"come", L"0") == L"1") {
			s += "- <come:player> walks you up to the player and keeps you beside them until this talk ends. It is your own choice: use it when what you say calls for being close, or when they call you over. Most replies need no step.\n";
		}
		if (IniValue(L"Body", L"expect", L"0") == L"1") {
			s += "- <expect:reply> goes last, when you asked the player something and want to hear the answer. If they stay silent, you get to speak again.\n";
		}
		if (!gestures.empty()) {
			s += "- <emote:{X}> moves your body at that point of the sentence. At most one per reply. Use it when a person would move while saying it, about one reply in three. It is only a motion: nothing is found, given or repaired by it. {X} is one of: " + gestures + ".\n";
		}
		if (!faces.empty()) {
			s += "- <face:{X}> sets your expression from that point of the sentence on. {X} is one of: " + faces + ".\n";
		}
		return s;
	}

	// The length of the answer follows the voice. Measured with Audio8: up to 220 letters per sentence it gets everything right; at 320 it swallows or
	// repeats words; at 600 the engine crashes. Each sentence is made separately, so the total is only talking time.
	struct Breath
	{
		std::size_t sentence;  // letters in a sentence
		int secondsOf;       // of speech in an answer
		int Tokens() const { return secondsOf * 15 / 3 + 60; }  // 15 letters per second; the slack is for the tags
	};
	bool Speech() { return IniValue(L"Body", L"speech", L"1") != L"0"; }
	Breath VoiceBreath()
	{
		if (!Speech()) {
			return { 220, 12 };  // only tags
		}
		return { static_cast<std::size_t>(std::clamp(_wtoi(IniValue(L"Voice", L"maxSentence", L"220").c_str()), 60, 440)), std::clamp(_wtoi(IniValue(L"Voice", L"maxSeconds", L"60").c_str()), 10, UsesAccount() ? account::SECONDS_OF : 300) };
	}

	// There is a voice if the engine, the model and the recordings are in place and it did not fail to start.
	bool HasVoice(const std::string& a_whom)
	{
		static const bool fileList = [] {
			std::error_code ec;
			return fs::exists(EnginePath(), ec) && fs::exists(VoicePath(), ec);
		}();
		return fileList && g_voice != 2 && !VoicesOf(a_whom).list.empty();
	}

	// Attached to the player's line, every time, with the name of the language. Asking only for "the player's language" is not enough: with the notes and the profile
	// in English, the model slipped into English in three of every ten languages.
	template <class T>
	std::string LanguageName(const T& a_exchanges, const std::string& a_now)
	{
		auto name = U8(IniValue(L"Model", L"language", L""));
		if (name.empty()) {
			std::wstring c;
			for (auto i = a_exchanges.size() > 3 ? a_exchanges.size() - 3 : 0; i < a_exchanges.size(); ++i) {
				c = language::Which(W(a_exchanges[i].playerId), c);
			}
			if (!a_now.empty()) {
				c = language::Which(W(a_now), c);
			}
			name = U8(language::Name(c.empty() ? L"en" : c));
		}
		return name;
	}
	std::string LanguageNote(const std::string& name)
	{
		const auto remarkNote = FromGame(L"languageNote");  // for example, the form of address that cannot stay in English
		return "[Language: " + name + (remarkNote.empty() || name.starts_with("English") ? "." : ". " + remarkNote) + "]\n";
	}

	// Whether the question is about looking is up to the model, in any language. Only then does the camera exist, in their eyes, for one frame.
	constexpr const char* RULES_TO_SEE =
		"- <see:player> and <see:ahead> let you look with your own eyes: at the player, or at what the player is looking at.%s%s When the player asks about something that has to be seen, and the [Situation] does not tell it, "
		"reply with only that tag. You are then shown what you see, and answer from it.\n";
	constexpr const char* RULES_MIRROR = " <see:self> shows you yourself from the front, as a mirror would: your body, what you wear and the state it is in.";
	constexpr const char* RULES_SIDES = " <see:up> shows you the sky, or the ceiling indoors. <see:down> shows the ground, and <see:left>, <see:right> and <see:behind> those sides of the player. When you are told to look somewhere, use the one that points there.";
	constexpr const char* SEEN =
		"Speak of it as something you see with your own eyes, and only of what is really there. If it is too small to tell, say so. Now answer the player.]";
	constexpr const char* NOT_SEEN = "[You looked, but could not get a clear view. Now answer the player: say so in your own way, and do not guess.]";
	constexpr int IMAGE_TOKENS = 1024;  // DeepSeek's ceiling for an image
	bool SeesItself() { return IniValue(L"Game", L"mirror", L"1") == L"1"; }
	bool LookAround() { return IniValue(L"Game", L"lookAround", L"1") == L"1"; }
	// What they asked to see, and how to say it to them. Unknown name or turned off = what the player looks at.
	std::string WhichView(const std::string& a_t)
	{
		if (a_t == "player" || (a_t == "self" && SeesItself())) {
			return a_t;
		}
		const std::string t = a_t == "sky" || a_t == "ceiling" ? "up" : a_t == "ground" || a_t == "floor" ? "down" : a_t == "back" ? "behind" : a_t;
		return LookAround() && (t == "up" || t == "down" || t == "left" || t == "right" || t == "behind") ? t : "ahead";
	}
	std::string ViewName(const std::string& a_v)
	{
		return a_v == "player" ? "the player" : a_v == "self" ? "yourself from the front, as in a mirror" : a_v == "ahead" ? "what the player is looking at" : a_v == "up" || a_v == "down" ? a_v : a_v == "behind" ? "what is behind the player" : "what is to the player's " + a_v;
	}
	bool Sees() { return IniValue(L"Game", L"sight", L"1") == L"1"; }

	// An animal, for example: understands little, does not talk, and answers only with tags. No voice, no subtitle, no memory notes.
	std::string RulesWithoutSpeech()
	{
		const auto game = FromGame(L"name"), actions = U8(IniValue(L"Game", L"actionList", L"")), gestures = U8(IniValue(L"Body", L"emotes", L""));
		std::string s = "You are an animal who lives beside the player inside the world of " + (game.empty() ? "a game"s : "the game " + game) + ". Who you are is described below.\n"
			"- You cannot speak. Answer only with the tags listed here: no words, no sounds written out, no descriptions.\n"
			"- You do not follow sentences. In any language, you know your name, the simple orders behind the tags below, and everyday words an animal learns by hearing them often. Of everything else you catch only the tone: kind, playful, sad, afraid, angry, in a hurry. Answer the tone.\n"
			"- You know nothing of plans, reasons, money, machines, the past or the future.\n"
			"- The [Situation] note is what you see, hear and smell right now. A [Moment] note comes when nobody has called you, but something caught your attention.\n"
			"- Curly braces mark a blank: put one of its values there and leave the braces out. {N} is the number of someone or something in the [Situation] list.\n";
		if (!gestures.empty()) {
			s += "- <emote:{X}> is how you answer. One in every reply, the one that fits best. {X} is one of: " + gestures + ".\n";
		}
		if (IniValue(L"Body", L"look", L"0") == L"1") {
			s += "- <look:{X}> turns your head. {X} is player or {N}. Use it when something else holds your attention.\n";
		}
		if (IniValue(L"Body", L"come", L"0") == L"1") {
			s += "- <come:player> brings you up to the player. Use it when they call you, or when you want to be close.\n";
		}
		if (!actions.empty() && IniValue(L"Game", L"actions", L"1") == L"1") {
			s += "- <do:{X}> obeys an order. Only when the player clearly wants it now, not when they merely speak of it. One per reply. {X} is one of:\n  " + actions + ".\n"
			     "  If what they want is not in the list, you do not see it: answer with an emote alone.\n";
		}
		return s;
	}

	std::string Rules(const std::string& a_whom)
	{
		if (!Speech()) {
			return RulesWithoutSpeech();
		}
		const bool speech = HasVoice(a_whom);
		const auto game = FromGame(L"name");
		std::string s = "You are talking with the player inside the world of " + (game.empty() ? "a game"s : "the game " + game) + ". " +
		                (speech ? "Your words are spoken aloud in your own voice, one sentence at a time.\n" : "The player reads your words as subtitles, one sentence at a time.\n") + RULES;
		if (const auto t = FromGame(L"nobodyKnows"); !t.empty() && IniValue(L"Game", L"nobodyKnows", L"1") == L"1") {
			s += "- " + t + "\n";
		}
		s += RULES_REST;
		if (const auto& v = VoicesOf(a_whom); speech && v.list.size() > 1) {
			s += "- <voice:{X}> goes at the very start of every reply and says how you sound. You may change it before a later sentence. {X} is one of:";
			for (const char* between = " "; const auto& u : v.list) {
				s += std::exchange(between, ", ") + u.occasion;
			}
			s += ".\n";
		}
		if (const auto l = FromGame(L"feelings"); !l.empty() && IniValue(L"Game", L"feelings", L"1") == L"1") {
			s += RULES_TO_FEEL + l + RULES_TO_FEEL_END;
		}
		const auto actions = U8(IniValue(L"Game", L"actionList", L""));
		s += !actions.empty() && IniValue(L"Game", L"actions", L"1") == L"1" ? RulesToAct(actions) : "- You cannot act on orders: if asked to do something, answer without claiming that you have done it.\n";
		if (Sees()) {
			char b[1100];
			std::snprintf(b, sizeof(b), RULES_TO_SEE, SeesItself() ? RULES_MIRROR : "", LookAround() ? RULES_SIDES : "");
			s += b;
		}
		s += BodyRules();
		return s;
	}

	// The same settings that choose the RULES, for the server that has them on its side.
	account::Character OfCharacter(const std::string& a_whom, double a_letters)
	{
		const auto yes = [](const wchar_t* s, const wchar_t* k, const wchar_t* d) { return IniValue(s, k, d) == L"1"; };
		account::Character p;
		p.world = { FromGame(L"name"), FromGame(L"feelings"), FromGame(L"languageNote"), FromGame(L"pictureNote"), FromGame(L"memoryExample") };
		p.profile = LoadFile(g_whoTheyAre / a_whom / "profile.txt");
		p.speech = Speech();
		// A server that does not know this field refuses the whole request, so it stays off until the server takes it.
		if (p.speech && yes(L"Account", L"nobodyKnows", L"0") && yes(L"Game", L"nobodyKnows", L"1")) {
			p.world.nobodyKnows = FromGame(L"nobodyKnows");
		}
		if (p.speech && HasVoice(a_whom)) {
			for (const auto& u : VoicesOf(a_whom).list) {
				p.occasions.push_back(u.occasion);
			}
		}
		p.temperature = Released();
		p.secondsOf = VoiceBreath().secondsOf;
		p.memory = yes(L"Memory", L"enabled", L"1");
		p.about = yes(L"Memory", L"aboutPlayer", L"1");
		p.age = yes(L"Game", L"actions", L"1");
		p.actions = U8(IniValue(L"Game", L"actionList", L""));
		p.actionNotes = U8(IniValue(L"Game", L"actionNotes", L""));
		p.feel = yes(L"Game", L"feelings", L"1");
		p.see = Sees();
		p.mirror = SeesItself();
		p.sides = LookAround();
		p.look = yes(L"Body", L"look", L"0");
		p.come = yes(L"Body", L"come", L"0");
		p.gestures = U8(IniValue(L"Body", L"emotes", L""));
		p.faces = U8(IniValue(L"Body", L"faces", L""));
		p.lettersPerToken = a_letters;
		return p;
	}

	// ------------------------------------------------------------ memory (what to do with it is in memories.h)
	struct Moment  // what comes with each line of the player
	{
		std::string whom, session, when, situation, manner;  // manner: how to say it now, for ReplyNote
		std::vector<std::string> heard;
		std::uint32_t loadId{ 0 }, item{ 0 };
	};

	Moment ReadMoment(const std::string& a_t)
	{
		Moment m;
		std::istringstream f(a_t);
		std::string l;
		std::getline(f, m.whom);
		if (std::getline(f, l)) {
			std::istringstream c(l);
			std::string loadId, item;
			std::getline(c, loadId, '\t');
			std::getline(c, m.session, '\t');
			std::getline(c, item, '\t');
			std::getline(c, m.when);
			m.loadId = static_cast<std::uint32_t>(std::strtoul(loadId.c_str(), nullptr, 10));
			m.item = static_cast<std::uint32_t>(std::strtoul(item.c_str(), nullptr, 10));
		}
		while (f.peek() == 1 && std::getline(f, l)) {  // what was said near them since the last conversation
			if (l = memory::SingleLine(memory::WithoutSigns(l.substr(1)), 400); !l.empty()) {
				m.heard.push_back(l);
			}
		}
		m.situation.assign(std::istreambuf_iterator<char>(f), {});
		if (const auto i = m.situation.find('\x02'); i != m.situation.npos) {
			m.manner = memory::SingleLine(memory::WithoutSigns(m.situation.substr(i + 1)), 300);
			m.situation.erase(i);
		}
		return m;
	}

	struct HeadOf
	{
		std::uint32_t loadId{ 0xFFFFFFFF }, lastOf{ 0 };
		std::string session;
		std::vector<memory::Item> items;
		fs::file_time_type changed{};
		bool fromFile{ false };
		int failures{ 0 };
	};
	std::mutex g_headsGuard;
	std::map<std::string, HeadOf> g_heads;  // each companion remembers only what they heard
	std::atomic<bool> g_summarizing{ false };

	// The context the service accepts, in tokens (8 thousand by default), and how many exchanges fit in it.
	// Letters per token, corrected by what the service counts in each answer, with 10% of slack (measured in English it was 3.3 to 4.1).
	std::atomic<double> g_lettersPerToken{ 3.0 };
	int RequestedContext() { return UsesAccount() ? account::CONTEXT_TOKENS : std::clamp(_wtoi(IniValue(L"Model", L"context", L"8000").c_str()), 4000, 128000); }
	// A local model is opened with a context chosen in its own program (Ollama uses 4 thousand on many cards), and what goes over it is
	// cut without warning, starting with the rules. So the smaller of the two counts.
	std::mutex g_contextGuard;
	std::string g_contextFrom;
	std::atomic<int> g_localContext{ 0 };  // 0 = not known
	int ContextOf()
	{
		const int local = g_localContext;
		return local ? std::min(RequestedContext(), std::max(local, 1024)) : RequestedContext();
	}
	void CheckContext(const Model& a_m)
	{
		std::scoped_lock l(g_contextGuard);
		const auto origin = U8(a_m.url) + " " + a_m.name;
		if (std::exchange(g_contextFrom, origin) != origin) {
			g_localContext = 0;
		}
		if (!a_m.right || a_m.account || !a_m.where.Local()) {
			return;
		}
		for (const auto* where : contextOf::WHERE) {
			auto e = a_m.where;
			e.pathTo = where;
			std::string b;
			const int c = Ask(e, L"GET", L"", "", 2000, [&](int, std::string_view p) {
				b += p;
				return b.size() < 4 * 1024 * 1024;
			});
			if (const int n = c == 200 ? contextOf::Read(b, a_m.name) : 0) {
				if (g_localContext.exchange(n) != n) {
					Log("local model: opened with context %d; in the menu, %d", n, RequestedContext());
				}
				return;
			}
			if (!c) {
				return;  // nobody answers at that address
			}
		}
	}
	std::size_t Letters(int a_tokens) { return static_cast<std::size_t>(std::max(0, a_tokens) * g_lettersPerToken); }
	std::size_t Filled() { return std::clamp<std::size_t>(static_cast<std::size_t>(ContextOf()) / 200, 24, 200); }
	// Time to summarize: many exchanges, or few but so long that they already take more than half of the context.
	bool TimeToSummarize(const std::vector<memory::Item>& a_t)
	{
		std::size_t n = 0;
		for (const auto& t : a_t) {
			n += memory::SizeIs(t);
		}
		return a_t.size() >= Filled() || (a_t.size() >= memory::BLOCK + 4 && n > Letters(ContextOf()) / 2);
	}

	bool Recall() { return IniValue(L"Memory", L"enabled", L"1") == L"1"; }
	bool Portrait() { return IniValue(L"Memory", L"aboutPlayer", L"1") == L"1"; }  // the summary of who the player is
	fs::path MemoryFile(const std::string& a_session, const std::string& a_whom) { return g_personal / "memory" / a_session / (a_whom + ".txt"); }

	// Puts the head at the point the save holds. Call with the lock held.
	HeadOf& Bring(const Moment& a_m)
	{
		auto& c = g_heads[a_m.whom];
		if (c.loadId != a_m.loadId || c.session != a_m.session) {
			c = {};
			c.loadId = a_m.loadId;
			c.session = a_m.session;
			c.lastOf = a_m.item;
		}
		if (Recall() && util::ValidName(c.session)) {
			const auto p = MemoryFile(c.session, a_m.whom);
			std::error_code ec;
			const auto t = fs::last_write_time(p, ec);
			if (ec) {
				if (c.fromFile) {  // the person erased the file: forget
					c.items.clear();
					c.fromFile = false;
				}
			} else if (!c.fromFile || t != c.changed) {
				c.items = memory::Read(LoadFile(p));
				c.fromFile = true;
				c.changed = t;
				Log("memory of %s: %zu items in the file, at point %u", a_m.whom.c_str(), c.items.size(), c.lastOf);
			}
		}
		return c;
	}

	// Call with the lock held. If the disk fails, they remember until the game closes, and the conversation goes on.
	void Append(HeadOf& a_c, const std::string& a_whom, memory::Item a_i)
	{
		a_i.id = memory::NextUp(a_c.items, a_c.lastOf);
		a_i.before = a_c.lastOf;
		a_c.lastOf = a_i.id;
		a_c.items.push_back(a_i);
		if (!Recall() || !util::ValidName(a_c.session)) {
			return;
		}
		const auto p = MemoryFile(a_c.session, a_whom);
		std::error_code ec;
		fs::create_directories(p.parent_path(), ec);
		const bool fresh = !fs::exists(p, ec);
		const bool same = fresh || (a_c.fromFile && fs::last_write_time(p, ec) == a_c.changed);
		std::ofstream f(p, std::ios::binary | std::ios::app);
		f << (fresh ? memory::HEADER : "") << memory::WriteDown(a_i);
		f.close();
		if (f.fail()) {
			Log("memory: could not write");
			return;
		}
		if (same) {  // otherwise the person changed it meanwhile: the next line reads it again
			a_c.fromFile = true;
			a_c.changed = fs::last_write_time(p, ec);
		}
		ComeBack(channel::kMemory, a_c.loadId, a_whom, std::to_string(a_c.lastOf));
	}

	// The oldest exchanges become notes, in a separate call. If it fails, nothing leaves the conversation and it tries at the next line.
	void Resume(const std::string& a_whom, std::uint32_t a_loadId)
	{
		memory::Knows s;
		std::uint32_t until = 0;
		{
			std::scoped_lock l(g_headsGuard);
			const auto& c = g_heads[a_whom];
			s = memory::Until(c.items, c.lastOf);
			if (c.loadId != a_loadId || c.failures >= 5 || !TimeToSummarize(s.exchanges) || GetTickCount64() < g_noQuotaUntil) {
				return;
			}
			until = s.exchanges[memory::BLOCK - 1].id;
		}
		const auto t = GetTickCount64();
		auto m = ReadModel();
		if (Complete(m) != 200) {
			return;  // the conversation already warned; the next line tries again
		}
		const auto msg = [](const char* a_p, const std::string& a_t) { return "{\"role\":\"" + std::string(a_p) + "\",\"content\":" + json::Quotes(a_t) + "}"; };
		std::string r;
		const Requested requested;
		cost::Usage usage;
		const auto body = m.account ? account::Body("memory", OfCharacter(a_whom, g_lettersPerToken), s, 0, memory::BLOCK, "") : Request(m, msg("system", memory::Request(FromGame(L"name"), FromGame(L"memoryExample")) + (Portrait() ? memory::REQUEST_ABOUT : "")) + "," + msg("user", memory::Talk(s, memory::BLOCK)), 700, 0.2);
		const int code = Talk(m, m.account ? m.In(L"/character") : m.where, body, 60000, usage, [&](const formatOf::Chunk& p) { r += p.text; }, [&] { return r.size() < 8000; });
		if (usage.Came()) {
			g_account.input += usage.input;
			g_account.repeated += usage.cache;
			g_account.output += usage.output;
		}
		const bool ok = code == 200 && memory::Apply(s, memory::BLOCK, r);
		NoteRequest(requested, "memory", m, 1, ok ? "ok" : code == 200 ? "unusable" : "failed", code, usage);
		std::scoped_lock l(g_headsGuard);
		auto& c = g_heads[a_whom];
		if (c.loadId != a_loadId) {
			return;  // another save, another head
		}
		c.failures = ok ? 0 : c.failures + (m.account && (code == 409 || code == 402) ? 0 : 1);
		if (ok) {
			memory::Item i;
			i.until = until;
			i.about = s.about;
			i.facts = s.facts;
			i.moments = s.moments;
			Append(c, a_whom, std::move(i));
		}
		Log("memory of %s: summary %s (code %d), %zu facts, %zu moments, in %.1f s", a_whom.c_str(), ok ? "kept" : "no good", code, s.facts.size(), s.moments.size(), static_cast<double>(GetTickCount64() - t) / 1000.0);
	}

	// What goes in place of the player's line when nobody talked to them. The RULES explain what a [Moment] is.
	std::string RemarkRequest(const std::string& a_moment)
	{
		return "[Moment: " + a_moment + "]";  // only the fact: what to say and what to do is up to them
	}

	// After the line, the last thing read. Measured with 12 everyday lines in a storm: the same words up in the rules changed nothing; here the replies fell
	// from about 240 letters to 110, and with them the remarks about the surroundings, which came in the sentences after the answer. The same goes for
	// <expect:reply>: only described in the rules it was never used; with a word here, it came with every question that was a real one.
	// a_manner comes from the game and takes the place of the everyday tone: "a whisper of a few words".
	std::string ReplyNote(bool a_remark, const std::string& a_manner)
	{
		if (!a_manner.empty()) {
			return "\n[Your reply: " + a_manner + (a_remark ? "" : "; it answers what the player just said") + ".]";
		}
		const bool brief = IniValue(L"Model", L"shortReplies", L"1") == L"1";
		std::string s = !brief ? "" : a_remark ? "Your reply: one short sentence, as in everyday talk." :
		                "Your reply: one short sentence, as in everyday talk, only about what the player just said. A story or an explanation they ask for takes a few sentences.";
		if (!a_remark && IniValue(L"Body", L"expect", L"0") == L"1") {
			s += (s.empty() ? ""s : " "s) + "You may ask them something back; a reply with a question ends with <expect:reply>.";
		}
		return s.empty() ? s : "\n[" + s + "]";
	}

	// Next to the line, and not only in the rules: far away, the model answered with the usual protagonist.
	constexpr const char* UNKNOWN_OPTION = " Who the player was before you met: unknown to you, unless your notes or the lines above say it.";

	// The image the game returns. One request at a time, always for the line in progress.
	std::mutex g_viewGuard;
	std::condition_variable g_viewArrived;
	std::uint32_t g_viewFrom = 0;
	vision::Packet g_view;
	vision::Packet Look(std::uint32_t a_id, const std::string& a_target)
	{
		std::unique_lock l(g_viewGuard);
		g_viewFrom = 0;
		ComeBack(channel::kLook, a_id, a_target);
		for (int i = 0; i < 30 && g_viewFrom != a_id && a_id == g_turn; ++i) {
			g_viewArrived.wait_for(l, std::chrono::milliseconds(100));
		}
		return g_viewFrom == a_id ? std::exchange(g_view, {}) : vision::Packet{};
	}

	std::string Message(const char* a_whom, const std::string& a_t) { return "{\"role\":\"" + std::string(a_whom) + "\",\"content\":" + json::Quotes(a_t) + "}"; }

	// Each exchange as it goes to the model.
	std::vector<std::string> Exchanges(const memory::Knows& a_k, bool a_speech)
	{
		std::vector<std::string> r;
		for (const auto& t : a_k.exchanges) {
			r.push_back("," + Message("user", memory::Heard(t.heard) + (t.when.empty() || !a_speech ? "" : "[" + t.when + "]\n") + "Player: " + t.playerId) + "," + Message("assistant", t.companionId));
		}
		return r;
	}

	// Never go over the context agreed with who serves the model: four leave at a time, so the beginning of the request does not change all the time.
	// Returns how many of the oldest stay out, and the letters of all that goes.
	std::pair<std::size_t, std::size_t> LeftOut(const std::vector<std::string>& a_before, std::size_t a_letters, int a_reserved)
	{
		const auto fits = Letters(ContextOf() - a_reserved);
		auto outside = memory::Outside(a_before.size(), Filled() + (Recall() ? memory::BLOCK : 0));
		for (std::size_t i = outside; i < a_before.size(); ++i) {
			a_letters += a_before[i].size();
		}
		while (a_letters > fits && outside < a_before.size()) {
			for (const auto finishAt = std::min(outside + 4, a_before.size()); outside < finishAt; ++outside) {
				a_letters -= a_before[outside].size();
			}
		}
		return { outside, a_letters };
	}

	// How much of the context this character uses, for the game to show beside the setting.
	void SayUse(const Moment& a_m, int a_tokens, bool a_measured)
	{
		const bool account = UsesAccount();
		ComeBack(channel::kUse, a_m.loadId, a_m.whom, std::to_string(a_tokens) + "\t" + std::to_string(account ? account::CONTEXT_TOKENS : g_localContext.load()) + "\t" + (account ? "1" : "0") + "\t" + (a_measured ? "1" : "0"));
	}

	// Before the first line there is nothing to measure: it is estimated from what would go, without what is around the player.
	void Measure(const Moment& a_m)
	{
		if (a_m.whom.empty() || !fs::exists(g_whoTheyAre / a_m.whom / "profile.txt")) {
			return;
		}
		memory::Knows knows;
		{
			std::scoped_lock l(g_headsGuard);
			const auto& c = Bring(a_m);
			knows = memory::Until(c.items, c.lastOf);
		}
		const auto beginning = Message("system", Rules(a_m.whom) + "\n" + LoadFile(g_whoTheyAre / a_m.whom / "profile.txt") + (Recall() ? "\n\n" + memory::Block(knows, Portrait()) : ""s));
		const auto letters = LeftOut(Exchanges(knows, true), beginning.size(), VoiceBreath().Tokens()).second;
		SayUse(a_m, static_cast<int>(static_cast<double>(letters) * 0.9 / g_lettersPerToken), false);
	}

	void Line(const channel::Packet& a_q)
	{
		const bool remark = a_q.kind == channel::kComment;
		static std::deque<std::uint64_t> recent;
		static int inThis = 0;
		const auto moment = ReadMoment(a_q.extra);
		const auto& whom = moment.whom;
		// The server has no place of its own for the manner.
		const auto situation = moment.situation + (UsesAccount() && !moment.manner.empty() ? " Your reply now: " + moment.manner + "." : "");
		auto m = ReadModel();
		const auto giveUp = [&] {
			Log("remark: not coming");
			ComeBack(channel::kFailed, a_q.id, {});
		};
		if (remark && (!m.right || !Enabled(m) || (m.account && GetTickCount64() < g_noQuotaUntil))) {
			return giveUp();  // no notices: nobody asked anything
		}
		if (!m.right) {
			ComeBack(channel::kNotice, a_q.id, "The AI model address is not valid. Fix it in the menu.");
			g_forVoice.Put({ channel::kFinishAt, a_q.id, {}, {} });
			return;
		}
		if (m.account && !Enabled(m)) {
			ComeBack(channel::kNotice, a_q.id, "This PC is not connected to your account yet. Connect it with the AI Key button in the menu.");
			g_forVoice.Put({ channel::kFinishAt, a_q.id, {}, {} });
			return;
		}
		if (m.plan && !Enabled(m)) {
			ComeBack(channel::kNotice, a_q.id, "Your ChatGPT plan is not connected yet. Connect it with the AI Key button in the menu.");
			g_forVoice.Put({ channel::kFinishAt, a_q.id, {}, {} });
			return;
		}
		if (!Enabled(m)) {
			ComeBack(channel::kNotice, a_q.id, "No API key yet. Add one with the AI Key button in the menu.");
			if (Speech()) {
				g_forVoice.Put({ channel::kSpeech, a_q.id, "I do hear you, but I seem to have mislaid my train of thought.", whom + "/calm" });
				g_forVoice.Put({ channel::kSpeech, a_q.id, "Somebody will have to give me a key before I can hold a proper conversation.", whom + "/calm" });
			}
			g_forVoice.Put({ channel::kFinishAt, a_q.id, {}, {} });
			return;
		}
		// Guard against repetition: per minute and per session.
		const auto now = GetTickCount64();
		while (!recent.empty() && now - recent.front() > 60000) {
			recent.pop_front();
		}
		const bool filled = inThis >= _wtoi(IniValue(L"Limits", L"perSession", L"300").c_str());
		if (remark && (filled || static_cast<int>(recent.size()) + 4 >= _wtoi(IniValue(L"Limits", L"perMinute", L"12").c_str()))) {
			return giveUp();  // the last ones of the minute belong to who is playing
		}
		if (filled || static_cast<int>(recent.size()) >= _wtoi(IniValue(L"Limits", L"perMinute", L"12").c_str())) {
			ComeBack(channel::kNotice, a_q.id, filled ? "Conversation limit for this session reached. You can change it in the menu." : "One moment. Too many lines in the last minute.");
			g_forVoice.Put({ channel::kFinishAt, a_q.id, {}, {} });
			return;
		}
		if (const int c = Complete(m); c != 200) {
			if (remark) {
				return giveUp();
			}
			ComeBack(channel::kNotice, a_q.id, Explain(c, m.plan));
			g_forVoice.Put({ channel::kFinishAt, a_q.id, {}, {} });
			return;
		}
		recent.push_back(now);
		++inThis;
		++g_account.speeches;
		g_account.playerLetters += remark ? 0 : static_cast<int>(a_q.text.size());

		// From what never changes to what always changes: a repeated beginning comes out cheaper.
		memory::Knows knows;
		{
			std::scoped_lock l(g_headsGuard);
			const auto& c = Bring(moment);
			knows = memory::Until(c.items, c.lastOf);
		}
		// The notes only change together with the cut of the conversation; until then the beginning of the request is always the same.
		const bool speech = Speech();
		const auto notes = speech && Recall() ? memory::Block(knows, Portrait()) : std::string{};
		if (!speech) {  // an animal only keeps what just happened
			knows.exchanges.erase(knows.exchanges.begin(), knows.exchanges.end() - static_cast<std::ptrdiff_t>(std::min<std::size_t>(knows.exchanges.size(), 6)));
			knows.about.clear();
			knows.facts.clear();
			knows.moments.clear();
		}
		const auto msg = Message;
		const auto breath = VoiceBreath();
		const auto language = LanguageName(knows.exchanges, remark ? std::string{} : a_q.text);
		const auto lastOne = std::string(memory::Heard(moment.heard) + (situation.empty() ? "" : "[Situation: " + situation + (speech && Portrait() ? UNKNOWN_OPTION : "") + "]\n") + (speech ? LanguageNote(language) : "") + (remark ? RemarkRequest(a_q.text) : "Player: " + a_q.text) + (speech ? ReplyNote(remark, moment.manner) : ""));
		const auto beginning = msg("system", Rules(whom) + "\n" + LoadFile(g_whoTheyAre / whom / "profile.txt") + (notes.empty() ? "" : "\n\n" + notes));
		const auto before = Exchanges(knows, speech);
		const auto assemble = [&](const std::string& a_finishAt, std::size_t a_endLetters, int a_reserveSize) {
			const auto outside = LeftOut(before, beginning.size() + a_endLetters, breath.Tokens() + a_reserveSize).first;
			auto ms = beginning;
			for (std::size_t i = outside; i < before.size(); ++i) {
				ms += before[i];
			}
			return Request(m, ms + "," + a_finishAt, breath.Tokens(), Released());
		};
		auto body = assemble(msg("user", lastOne), lastOne.size(), 0);
		// With an account: the fields go, and the server builds this same request. The one above stays to measure the letters per token.
		const double letters = g_lettersPerToken;
		const auto fields = [&](const char* a_kind, const std::string& a_view) {
			return !m.account ? std::string{} : account::Body(a_kind, OfCharacter(whom, letters), knows, memory::Outside(knows.exchanges.size(), Filled() + (Recall() ? memory::BLOCK : 0)), knows.exchanges.size(), account::Line({ moment.heard, situation, language, a_q.text, remark }) + a_view);
		};
		auto sends = fields(remark ? "remark" : "talk", "");
		int looked = 0;  // 1 = went with the image; 2 = went saying it could not be seen
		std::string seenTarget;

		std::string spoken;
		std::string store;  // what stays in memory: the tags and only the sentences that ended, already clean
		int code = 0;
		double firstOf = 0;
		int input = 0, repeated = 0, output = 0;
		for (int turn = 0; turn < 2 && a_q.id == g_turn; ++turn) {
			Sentences fr(breath.sentence);
			bool cutOff = false;  // hit the ceiling: the leftover piece of a sentence is not said
			Tags et;
			bool gaze = false;  // asked to see
			std::string target = "ahead";
			std::size_t after = 0;   // what they said after asking: a guess, worth nothing
			std::string occasion = "calm";
			std::vector<std::string> gestures;  // those that came in the middle of the speech, in order
			const auto gesture = [&](char a_c, double a_spot) {
				const auto n = static_cast<std::size_t>(a_c - Sentences::MARK);
				if (n < gestures.size()) {
					auto g = gestures[n];
					g[g.find(':')] = ' ';
					char p[16];
					std::snprintf(p, sizeof(p), "%.3f", a_spot);
					g_forVoice.Put({ channel::kGesture, a_q.id, std::move(g), p });
				}
			};
			const auto say = [&](std::vector<std::string> a_f) {
				for (auto& f : a_f) {
					store += store.empty() || store.back() == '>' ? "" : " ";
					std::string clean;
					std::vector<std::pair<char, std::size_t>> where;
					for (const char c : f) {
						if (!Sentences::IsMark(c)) {
							clean += c;
							store += c;
						} else if (const auto n = static_cast<std::size_t>(c - Sentences::MARK); n < gestures.size()) {
							where.emplace_back(c, clean.size());
							store += "<" + gestures[n] + ">";
						}
					}
					while (!clean.empty() && clean.back() == ' ') {
						clean.pop_back();
					}
					f = std::move(clean);
					for (const auto& [c, i] : where) {
						gesture(c, std::min(1.0, static_cast<double>(i) / static_cast<double>(f.size())));
					}
					g_forVoice.Put({ channel::kSpeech, a_q.id, std::move(f), whom + "/" + occasion });
				}
			};
			// When full, the server sends signs of life with no text for up to ten minutes, and the connection never seems silent.
			const auto request = GetTickCount64();
			const Requested requested;
			cost::Usage usage;
			const auto kind = looked ? "picture" : remark ? "remark" : "talk";
			bool silent = false;
			code = Talk(m, m.account ? m.In(L"/character") : m.where, m.account ? sends : body, MODEL_WAIT, usage, [&](const formatOf::Chunk& a_p) {
				const auto& t = a_p.text;
				cutOff = cutOff || a_p.cutOff;
				if (!t.empty()) {
					firstOf = firstOf > 0 ? firstOf : static_cast<double>(GetTickCount64() - now) / 1000.0;
					spoken += t;
					for (auto& p : et.More(t)) {
						if (!speech && (!p.tag || p.text.starts_with("see:") || p.text.starts_with("voice:") || p.text.starts_with("feel:"))) {
							// who does not speak says nothing, whatever the model writes
						} else if (gaze) {
							after += p.text.size();
						} else if (p.tag && p.text.starts_with("see:")) {
							gaze = !looked && Sees();
							target = WhichView(p.text.substr(4));
						} else if (!p.tag) {
							say(fr.More(p.text));
						} else if (p.text.starts_with("voice:")) {
							say(fr.FinishAt());  // what came before still goes out in the tone of before
							occasion = p.text.substr(6);
							store += (store.empty() ? "<" : " <") + p.text + ">";
						} else if (p.text.starts_with("do:") || p.text.starts_with("feel:")) {
							std::replace(p.text.begin() + static_cast<std::ptrdiff_t>(p.text.find(':')) + 1, p.text.end(), ':', ' ');  // "open:8" counts the same as "open 8"
							store += (store.empty() || store.back() == '>' ? "<" : " <") + p.text + ">";
							p.text[p.text.find(':')] = ' ';
							ComeBack(channel::kAction, a_q.id, p.text);
						} else if (p.text == "expect:reply") {
							store += (store.empty() || store.back() == '>' ? "<" : " <") + p.text + ">";
							ComeBack(channel::kAction, a_q.id, "expect reply");
						} else if ((p.text.starts_with("look:") || p.text.starts_with("emote:") || p.text.starts_with("face:") || p.text == "come:player") && gestures.size() < static_cast<std::size_t>(Sentences::MARKS)) {
							fr.Mark(static_cast<int>(gestures.size()));
							gestures.push_back(p.text);
							store += speech ? "" : "<" + p.text + ">";
						}
					}
				}
				if (a_p.hasUsage) {
					input = usage.input;
					repeated = usage.cache;
					output = usage.output;
				}
			}, [&] {
				silent = firstOf <= 0 && GetTickCount64() - request > MODEL_WAIT;
				return a_q.id == g_turn && after < 40 && !silent;
			});
			if (m.account && code == 409 && a_q.id == g_turn && GetTickCount64() - now < 12000) {  // the previous answer, which the player cut, is still closing
				Sleep(500);
				--turn;
				continue;
			}
			if (silent) {
				Log("model: %d s without a word; giving up on this line", MODEL_WAIT / 1000);
				code = 429;  // busy: the right notice, and without trying again
			}
			NoteRequest(requested, kind, m, turn + 1, a_q.id != g_turn ? "cancelled" : silent ? "timeout" : code != 200 ? "failed" : spoken.empty() ? "empty" : "ok", code, usage);
			if (gaze && a_q.id == g_turn) {
				say(fr.FinishAt());
				if (remark) {  // nobody asked anything: the game's line will do
					if (memory::WithoutTags(store).empty()) {
						spoken.clear();
						store.clear();
					}
					break;
				}
				const auto t = GetTickCount64();
				auto seen = Look(a_q.id, target);
				const auto waiting = GetTickCount64() - t;
				const auto jpg = vision::Jpg(seen, 0.45F);
				if (std::error_code e; !jpg.empty() && fs::is_directory(g_personal / "view", e)) {  // only for who created that folder by hand, to check the camera
					std::ofstream(g_personal / "view" / (std::to_string(time(nullptr)) + "-" + target + ".jpg"), std::ios::binary) << jpg;
				}
				looked = jpg.empty() ? 2 : 1;
				seenTarget = target;
				// The conversation goes as it went: the question, they ask to look, and see. The beginning of the request is the same as before.
				const auto asked = msg("user", lastOne) + "," + msg("assistant", "<see:" + target + ">") + ",";
				if (jpg.empty()) {
					body = assemble(asked + msg("user", NOT_SEEN), lastOne.size() + 300, 0);
					sends = fields("picture", account::View(target, ""));
				} else {
					const auto like = FromGame(L"pictureNote");  // what this game's image does not show properly
					const auto remarkNote = "[You looked at " + ViewName(target) + ". The picture is what you see at this moment. " + (like.empty() ? "" : like + " ") + SEEN;
					body = assemble(asked + "{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":" + json::Quotes(remarkNote) + "},{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/jpeg;base64," + vision::Base64(jpg) + "\"}}]}", lastOne.size() + 700, IMAGE_TOKENS);
					sends = fields("picture", account::View(target, vision::Base64(jpg)));
				}
				Log("view: %s, %dx%d, %zu KB, %.2f s of waiting", target.c_str(), seen.l, seen.a, jpg.size() / 1024, static_cast<double>(waiting) / 1000.0);
				spoken.clear();
				store = "<see:" + target + ">" + (store.empty() ? store : " " + store);  // so they remember having looked before answering
				g_account.input += std::exchange(input, 0);
				g_account.repeated += std::exchange(repeated, 0);
				g_account.output += std::exchange(output, 0);
				recent.push_back(GetTickCount64());
				firstOf = 0;
				turn = -1;
				continue;
			}
			if (looked == 1 && (m.account ? code == 422 : code >= 400 && code < formatOf::kPlanLimit && code != 401 && code != 402 && code != 429)) {
				Log("vision: this model refused the image (code %d)", code);
				looked = 2;
				body = assemble(msg("user", lastOne) + "," + msg("assistant", memory::SingleLine(store)) + "," + msg("user", NOT_SEEN), lastOne.size() + 300, 0);
				sends = fields("picture", account::View(seenTarget, ""));
				turn = -1;
				continue;
			}
			if (!spoken.empty()) {
				const auto wholeOnes = store;
				if (!cutOff || memory::WithoutTags(store).empty()) {
					say(fr.FinishAt());
					for (const char c : fr.LeftOver()) {
						gesture(c, 1.0);  // after the last word
					}
				}
				if (code != 200 || a_q.id != g_turn) {
					store = wholeOnes;  // cut in the middle: the loose piece does not become a memory
				}
				break;
			}
			if (code != 0 && code != -1 && code != 500 && code != 503) {
				break;  // it is only worth trying again when the failure is passing
			}
			Sleep(700);
		}
		g_account.answers += !spoken.empty();
		g_account.input += input;
		g_account.repeated += repeated;
		if (input > 500 && looked != 1) {
			g_lettersPerToken = std::clamp(static_cast<double>(body.size()) / input * 0.9, 1.0, 3.0);
		}
		g_account.output += output;
		if (input > 0 && !looked) {
			SayUse(moment, input, true);
		}
		// Neither the question nor the answer goes to the log.
		Log("model: code %d, first word in %.2f s, total %.2f s, input %d (%d repeated), output %d, line %d of the session%s", code, firstOf, static_cast<double>(GetTickCount64() - now) / 1000.0, input, repeated, output, inThis, looked == 1 ? ", with an image" : "");
		if (m.account && code == 402) {
			g_noQuotaUntil = GetTickCount64() + 30 * 60 * 1000;
		} else if (m.account && code == 200) {
			g_noQuotaUntil = 0;
			// A single notice, when ten are left. The count is made here; the server is only asked near the end.
			static std::atomic<int> remains{ -1 };
			static std::atomic<bool> warned{ false };
			if (!warned && (remains < 0 || --remains <= 12)) {
				std::thread([m, id = a_q.id] {
					account::Quota c;
					if (!CheckQuota(m, c)) {
						return;
					}
					remains = c.Remains();
					if (c.Remains() <= 10 && !warned.exchange(true)) {
						ComeBack(channel::kNotice, id, "Your account has " + std::to_string(c.Remains()) + " replies left" + (c.renew.empty() ? "." : ". They renew on " + c.renew + "."));
					}
				}).detach();
			}
		}
		bool fullOne = false;
		if (!remark && !(speech ? memory::WithoutTags(store) : store).empty()) {  // a remark comes back later, among what they heard
			std::scoped_lock l(g_headsGuard);
			auto& c = g_heads[whom];
			memory::Item i;
			i.when = memory::SingleLine(moment.when);
			i.heard = moment.heard;
			i.playerId = memory::SingleLine(a_q.text);
			i.companionId = memory::SingleLine(store);
			Append(c, whom, std::move(i));
			fullOne = speech && Recall() && (knows.exchanges.push_back({}), TimeToSummarize(knows.exchanges));
		}
		if (code == 200 && m.where.Local()) {  // now the model is open for sure
			CheckContext(m);
			static int notified = 0;
			if (const int n = g_localContext; n && n < RequestedContext() && !remark && std::exchange(notified, n) != n) {
				ComeBack(channel::kNotice, a_q.id, "The local model was loaded with a context of " + std::to_string(n) + (n < 4000 ? ". That is too small: load it with 8000 or more." : ". No more than that is sent, whatever the menu says."));
			}
		}
		if (!spoken.empty()) {
		} else if (remark) {
			return giveUp();
		} else if (a_q.id == g_turn) {
			ComeBack(channel::kNotice, a_q.id, code == 200 ? "No answer came back." : Reason(m, code));
		}
		g_forVoice.Put({ channel::kFinishAt, a_q.id, {}, {} });
		if (fullOne && !g_summarizing.exchange(true)) {
			std::thread([whom, loadId = moment.loadId] {
				Resume(whom, loadId);
				g_summarizing = false;
			}).detach();
		}
	}

	// With no voice ready the game's own sounds better than a subtitle: it stays, and ours gets ready for the next one.
	void Comment(channel::Packet a_q)
	{
		char* finishAt = nullptr;
		const auto n = std::strtoul(a_q.extra.c_str(), &finishAt, 10);
		const auto i = static_cast<std::size_t>(finishAt - a_q.extra.c_str()) + 1;
		const auto cutAt = a_q.text.find('\x1F');
		if (i + n > a_q.extra.size() || cutAt == a_q.text.npos) {
			return ComeBack(channel::kFailed, a_q.id, {});
		}
		const auto sound = a_q.extra.substr(i, n);
		const auto spoken = memory::SingleLine(a_q.text.substr(cutAt + 1), 400);
		a_q.extra.erase(0, i + n);
		a_q.text = memory::SingleLine(memory::WithoutSigns(a_q.text.substr(0, cutAt)), 400);
		const auto whom = a_q.extra.substr(0, a_q.extra.find('\n'));
		if (!util::ValidId(whom) || a_q.text.empty()) {
			return ComeBack(channel::kFailed, a_q.id, {});
		}
		if (Speech()) {
			Prepare(whom, false);
		}
		if (!spoken.empty() && (!HasVoice(whom) || g_voice != 1)) {
			Log("remark: the voice is not ready yet; the game's own stays");
			return ComeBack(channel::kFailed, a_q.id, {});
		}
		if (!sound.empty()) {
			Log("remark: the game's recording %s", StoreFromGame(a_q.id, sound, spoken) ? "goes as intonation" : "is no good; the one of the chosen tone goes");
		}
		g_lines.Put(std::move(a_q));
	}

	std::map<std::wstring, std::wstring> Lines(const std::string& a_t)
	{
		std::map<std::wstring, std::wstring> r;
		std::istringstream f(a_t);
		for (std::string l; std::getline(f, l);) {
			if (const auto i = l.find('='); i != std::string::npos) {
				r[W(l.substr(0, i))] = W(l.substr(i + 1));
			}
		}
		return r;
	}

	// The first message. False = this game speaks another version of the link: tells it so and closes.
	bool Hello(HANDLE a_outbound)
	{
		channel::Packet q;
		if (!channel::Receive(a_outbound, q)) {
			return false;
		}
		const bool serve = q.kind == channel::kHello && q.id == channel::VERSION;
		Log("link %u; on the other side: %s, %s %u", channel::VERSION, memory::SingleLine(q.text, 80).c_str(), q.kind == channel::kHello ? "link" : "no introduction, message", q.kind == channel::kHello ? q.id : q.kind);
		ComeBack(channel::kHello, channel::VERSION, "AI Companion Framework", serve ? "" : "The game and the AI Companion Framework are from different versions. Update both.");
		if (!serve) {
			FlushFileBuffers(g_comeBack);  // waits for the game to read before closing
			return false;
		}
		std::vector<std::pair<std::wstring, std::wstring>> words;
		std::istringstream f(q.extra);
		for (std::string l; std::getline(f, l);) {  // in the order they came: it breaks the ties
			if (const auto i = l.find('='); l.starts_with("Words.") && i != l.npos && i > 6) {
				words.emplace_back(W(l.substr(6, i - 6)), L" " + W(memory::SingleLine(l.substr(i + 1), l.size())) + L" ");
			}
		}
		if (!words.empty()) {
			language::Lists() = std::move(words);
		}
		std::scoped_lock l(g_menuGuard);
		g_fromGameFixed = Lines(q.extra);
		return true;
	}

	// The engines this program opens die together with it.
	void MakeGroup()
	{
		g_group = CreateJobObjectW(nullptr, nullptr);
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim{};
		lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		SetInformationJobObject(g_group, JobObjectExtendedLimitInformation, &lim, sizeof(lim));
	}

	int Run(DWORD a_pid)
	{
		std::error_code folder;
		fs::create_directories(g_personal, folder);
		fs::create_directories(g_logEntries, folder);
		g_log.open(g_logEntries / "AICompanionFramework-program.log", std::ios::trunc);
		g_startOf = GetTickCount64();
		g_playSession = Now(Requested{}.local, "%04d%02d%02d-%02d%02d%02d");
		const auto game = OpenProcess(SYNCHRONIZE, FALSE, a_pid);
		if (!game) {
			Log("the game %lu does not exist", a_pid);
			return 2;
		}
		const auto pipe = [&](bool a_outbound) {
			return CreateNamedPipeW(channel::Name(a_pid, a_outbound).c_str(), (a_outbound ? PIPE_ACCESS_INBOUND : PIPE_ACCESS_OUTBOUND) | FILE_FLAG_FIRST_PIPE_INSTANCE,
				PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1 << 20, 1 << 20, 0, nullptr);
		};
		const auto outbound = pipe(true);
		g_comeBack = pipe(false);
		if (outbound == INVALID_HANDLE_VALUE || g_comeBack == INVALID_HANDLE_VALUE) {
			Log("there is already a program linked to this game");
			return 3;
		}
		std::thread([game] {
			WaitForSingleObject(game, INFINITE);
			CloseIt("the game closed");
		}).detach();
		MakeGroup();
		const auto m = ReadModel();
		Log("linked to the game %lu; model %s at %s; key %s", a_pid, m.name.c_str(), U8(m.where.host).c_str(), !m.NeedsKey() ? "not needed" : Enabled(m) ? "stored" : "missing");
		{
			std::error_code ec;
			for (const auto& d : fs::directory_iterator(GameFolder(), ec)) {  // what was left from the previous session
				fs::remove(d.path(), ec);
			}
		}
		std::thread(EngineThread).detach();
		const auto turnOn = [](HANDLE a_h) { return ConnectNamedPipe(a_h, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED; };
		if (!turnOn(outbound) || !turnOn(g_comeBack)) {
			return 4;
		}
		if (!Hello(outbound)) {
			return 5;
		}
		std::thread(VoiceThread).detach();
		std::thread([] {
			for (;;) {
				const auto q = g_lines.TakeOut();
				if (q.id == g_turn) {
					Line(q);
				}
			}
		}).detach();
		channel::Packet q;
		while (channel::Receive(outbound, q)) {
			if (q.kind == channel::kPreferences) {
				auto fresh = Lines(q.text);
				{
					std::scoped_lock l(g_menuGuard);
					g_menu = std::move(fresh);
				}
				static bool isOpen = false;
				if (!std::exchange(isOpen, true)) {  // only now is it known whether the person wants the log
					NoteCost({}, "session_start", NO_REQUEST);
				}
				SetCardPriority();
				continue;
			}
			if (q.kind == channel::kView) {
				std::scoped_lock l(g_viewGuard);
				g_viewFrom = q.id;
				g_view = {};
				char* finishAt = nullptr;
				g_view.l = static_cast<int>(std::strtol(q.text.c_str(), &finishAt, 10));
				g_view.a = static_cast<int>(std::strtol(finishAt, nullptr, 10));
				g_view.bgr = std::move(q.extra);
				g_viewArrived.notify_all();
				continue;
			}
			if (q.kind == channel::kMicrophone) {
				Microphone(q.id, q.text, q.extra);
				continue;
			}
			if (q.kind == channel::kPrepare) {  // only opened the box: whoever is talking goes on
				if (Speech()) {
					Prepare(q.text, q.extra != "0");
				}
				std::thread([] { CheckContext(ReadModel()); }).detach();
				continue;
			}
			if (q.kind == channel::kMeasure) {
				std::thread([t = q.extra] { Measure(ReadMoment(t)); }).detach();
				continue;
			}
			g_turn = q.id;  // anything else silences what was in progress
			if (q.kind == channel::kComment) {
				Comment(std::move(q));
				continue;
			}
			q.text = q.kind == channel::kLine ? memory::WithoutSigns(q.text) : q.text;
			if (q.kind == channel::kLine && !q.text.empty() && util::ValidId(q.extra.substr(0, q.extra.find('\n')))) {
				if (Speech()) {
					Prepare(q.extra.substr(0, q.extra.find('\n')), false);
				}
				g_lines.Put(q);
			}
		}
		CloseIt("the game disconnected");
		return 0;
	}

#include "window.h"
}

int WINAPI wWinMain(HINSTANCE a_i, HINSTANCE, PWSTR, int)
{
	wchar_t exe[MAX_PATH]{};
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	g_folder = fs::path(exe).parent_path();
	int n = 0;
	const auto a = CommandLineToArgvW(GetCommandLineW(), &n);
	const auto after = [&](std::wstring_view a_that, int a_howManyOf = 1) -> const wchar_t* {
		for (int i = 1; i + a_howManyOf < n; ++i) {
			if (a[i] == a_that) {
				return a[i + a_howManyOf];
			}
		}
		return nullptr;
	};
	const auto has = [&](std::wstring_view a_that) { return n > 1 && std::any_of(a + 1, a + n, [&](const wchar_t* x) { return x == a_that; }); };
	if (const auto d = after(L"/data")) {
		g_personal = d;
	} else if (PWSTR local = nullptr; SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
		g_personal = fs::path(local) / "AICompanionFramework";
		CoTaskMemFree(local);
	}
	const auto logEntries = after(L"/logs"), whoTheyAre = after(L"/characters");
	g_logEntries = logEntries ? fs::path(logEntries) : g_personal;
	g_whoTheyAre = whoTheyAre ? fs::path(whoTheyAre) : g_folder / "characters";
	const auto bundledEngine = after(L"/engine");
	g_bundledEngine = bundledEngine ? fs::path(bundledEngine) : g_folder / "engine";
	if (const auto pid = after(L"/run")) {
		return Run(static_cast<DWORD>(_wtoi(pid)));
	}
	const auto sectionOf = after(L"/window"), preferences = after(L"/settings");  // those of the game's menu, in the format of the link
	return OpenModWindow(a_i, std::wstring(sectionOf ? sectionOf : L"service") + L"\n" + (preferences ? preferences : L""));
}
