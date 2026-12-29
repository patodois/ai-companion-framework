// The only window of the program. Two tabs: the AI service (key, ChatGPT plan and account, one below the other) and the microphone. Included inside the namespace of main.cpp.
// The game asks for a section (/window). If the window is already open, it only changes section: there are never two.
#include <dwmapi.h>
#include <uxtheme.h>
#pragma comment(lib, "dwmapi")
#pragma comment(lib, "uxtheme")

	enum SectionOf { kKey, kPlan, kAccount, kMicrophone, kSections };
	constexpr const wchar_t* NAMES[kSections]{ L"API key", L"ChatGPT plan", L"Account", L"Microphone" };
	// A tab carries the number of the first section in it.
	constexpr SectionOf TabOf(int a_s) { return a_s == kMicrophone ? kMicrophone : kKey; }
	constexpr bool IsTab(int a_s) { return TabOf(a_s) == a_s; }
	constexpr const wchar_t* TabName(int a_s) { return a_s == kKey ? L"AI service" : NAMES[a_s]; }
	// The buttons of each section carry its number in the hundreds. MENU + section = those on the left.
	constexpr int ONE = 1, TWO = 2, THREE = 3, UNDERSTOOD = 4, FIELD = 10, MENU = 900;
	constexpr UINT WM_TESTED = WM_APP + 1, WM_NEWS = WM_APP + 2, WM_MIC_LEVEL = WM_APP + 3, WM_HEARD = WM_APP + 4;
	constexpr ULONG_PTR REQUEST = 0x43414946;
	COLORREF BACKGROUND = RGB(30, 32, 36), SIDE = RGB(22, 24, 27), BOX = RGB(44, 47, 53), EDGE = RGB(74, 79, 88), TEXTS = RGB(236, 238, 240), WEAK = RGB(172, 178, 186), ACCENT = RGB(92, 184, 176), IN_TONE = RGB(12, 30, 29), DIM = RGB(118, 124, 133);
	COLORREF READING = TEXTS, READING_WEAK = WEAK;  // what is read as a sentence; on the terminal it is white, and only titles and controls take the color of the game
	bool g_terminal = false;  // Window.look: a terminal screen, in a single color, with the sections on top

	struct Part
	{
		HWND name{}, explain{}, field{}, code{}, one{}, two{}, three{}, stateOf{};
		std::vector<HWND> everyone;
	} g_part[kSections];
	std::vector<HWND> g_welcomed;  // in place of the AI service, once, after the first sign-in
	HWND g_barLevel, g_iHeard, g_windowMenu[kSections];
	SectionOf g_sectionOf = kKey;
	std::vector<int> g_between;  // where a line separates two services
	bool g_opened[kSections]{};  // already asked how the connection is
	HFONT g_font, g_strong;
	HBRUSH g_background, g_brushSide, g_box;
	int g_dpi = 96;
	int P(int a_v) { return MulDiv(a_v, g_dpi, 96); }

	// The game chooses the look: Window.look=terminal and Window.color=r,g,b. The other colors come from that one.
	void Dress()
	{
		g_terminal = IniValue(L"Window", L"look", L"") == L"terminal";
		int r = 0, g = 0, b = 0;
		const bool has = swscanf_s(IniValue(L"Window", L"color", L"").c_str(), L"%d,%d,%d", &r, &g, &b) == 3;
		r = std::clamp(has ? r : g_terminal ? 210 : GetRValue(ACCENT), 0, 255);
		g = std::clamp(has ? g : g_terminal ? 220 : GetGValue(ACCENT), 0, 255);
		b = std::clamp(has ? b : g_terminal ? 210 : GetBValue(ACCENT), 0, 255);
		ACCENT = RGB(r, g, b);
		if (g_terminal) {
			const auto part = [&](int a_p) { return RGB(r * a_p / 100, g * a_p / 100, b * a_p / 100); };
			BACKGROUND = part(1);
			SIDE = part(10);
			BOX = part(7);
			EDGE = part(45);
			TEXTS = part(92);
			WEAK = part(74);
			DIM = part(40);
			READING = RGB(240, 244, 240);
			READING_WEAK = RGB(200, 206, 200);
			IN_TONE = part(4);
		}
	}
	// The background: plain, or with the lines of an old screen.
	HBRUSH Background()
	{
		if (!g_terminal) {
			return CreateSolidBrush(BACKGROUND);
		}
		const int step = P(3);
		std::vector<std::uint32_t> p(static_cast<std::size_t>(8 * step));
		const auto colorOf = [](COLORREF a_c, int a_more) { return (static_cast<std::uint32_t>(GetRValue(a_c) * a_more / 10) << 16) | (static_cast<std::uint32_t>(GetGValue(a_c) * a_more / 10) << 8) | static_cast<std::uint32_t>(GetBValue(a_c) * a_more / 10); };
		for (std::size_t i = 0; i < p.size(); ++i) {
			p[i] = i < 8 ? colorOf(SIDE, 4) : colorOf(BACKGROUND, 10);
		}
		BITMAPINFO bi{};
		bi.bmiHeader = { sizeof(BITMAPINFOHEADER), 8, -step, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
		const auto screen = GetDC(nullptr);
		const auto m = CreateCompatibleBitmap(screen, 8, step);
		SetDIBits(screen, m, 0, static_cast<UINT>(step), p.data(), &bi, DIB_RGB_COLORS);
		ReleaseDC(nullptr, screen);
		const auto h = CreatePatternBrush(m);
		DeleteObject(m);
		return h;
	}
	void Fit(HDC a_dc, HWND a_child)  // the lines of a text continue those of the window
	{
		POINT p{};
		MapWindowPoints(a_child, GetParent(a_child), &p, 1);
		SetBrushOrgEx(a_dc, -p.x, -p.y, nullptr);
	}
	void Frame(HDC a_dc, const RECT& a_r, COLORREF a_colorOf, int a_thick = 1)
	{
		const auto b = CreateSolidBrush(a_colorOf);
		auto r = a_r;
		for (int i = 0; i < a_thick; ++i) {
			FrameRect(a_dc, &r, b);
			InflateRect(&r, -1, -1);
		}
		DeleteObject(b);
	}
	const wchar_t* g_hint = L"";  // in the key field, while it is empty
	LRESULT CALLBACK Field(HWND a_w, UINT a_m, WPARAM a_wp, LPARAM a_lp, UINT_PTR, DWORD_PTR)
	{
		const auto r = DefSubclassProc(a_w, a_m, a_wp, a_lp);
		if (a_m == WM_PAINT && !GetWindowTextLengthW(a_w)) {
			const auto dc = GetDC(a_w);
			RECT q;
			GetClientRect(a_w, &q);
			q.left += P(2);
			const auto before = SelectObject(dc, g_font);
			SetBkMode(dc, TRANSPARENT);
			SetTextColor(dc, READING_WEAK);
			DrawTextW(dc, g_hint, -1, &q, DT_SINGLELINE | DT_NOPREFIX);
			SelectObject(dc, before);
			ReleaseDC(a_w, dc);
		}
		return r;
	}
	// The choice box of Windows takes no color: the closed part is painted here.
	LRESULT CALLBACK Choice(HWND a_w, UINT a_m, WPARAM a_wp, LPARAM a_lp, UINT_PTR, DWORD_PTR)
	{
		if (a_m != WM_PAINT) {
			const auto r = DefSubclassProc(a_w, a_m, a_wp, a_lp);
			if (a_m == WM_SETFOCUS || a_m == WM_KILLFOCUS || a_m == CB_SETCURSEL || a_m == WM_ENABLE) {
				InvalidateRect(a_w, nullptr, FALSE);
			}
			return r;
		}
		PAINTSTRUCT q;
		const auto dc = BeginPaint(a_w, &q);
		RECT r;
		GetClientRect(a_w, &r);
		FillRect(dc, &r, g_box);
		const bool focus = GetFocus() == a_w;
		Frame(dc, r, focus ? TEXTS : EDGE, focus ? P(2) : 1);
		wchar_t t[200]{};
		GetWindowTextW(a_w, t, 200);
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, READING);
		const auto before = SelectObject(dc, g_font);
		RECT l{ r.left + P(10), r.top, r.right - P(32), r.bottom };
		DrawTextW(dc, t, -1, &l, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
		SelectObject(dc, before);
		const int x = r.right - P(18), y = (r.top + r.bottom) / 2, d = P(4);
		const POINT s[]{ { x - d, y - d / 2 }, { x + d, y - d / 2 }, { x, y + d / 2 + 1 } };
		const auto b = CreateSolidBrush(TEXTS);
		const auto b0 = SelectObject(dc, b), c0 = SelectObject(dc, GetStockObject(NULL_PEN));
		Polygon(dc, s, 3);
		SelectObject(dc, b0);
		SelectObject(dc, c0);
		DeleteObject(b);
		EndPaint(a_w, &q);
		return 0;
	}

	enum Step { kCode, kPoweredOn, kErrorText, kWaiting, kFirstOne };
	struct News  // from the network thread to the window
	{
		SectionOf sectionOf;
		int attempt;
		std::wstring code, text;
	};
	std::atomic<int> g_attempt[kSections];
	std::string g_page;

	// Each section talks about its own service, whichever is chosen in the game.
	bool Chosen(const wchar_t* a_kind) { return IniValue(L"Model", L"kind", L"chat") == a_kind; }
	bool UsesKey() { return !Chosen(L"account") && !Chosen(L"chatgpt"); }
	Model OfPlan() { return Chosen(L"chatgpt") ? ReadModel() : BuildModel(false, true, chatgpt::API, "auto"); }
	Model OfAccount() { return BuildModel(true, false, IniValue(L"Account", L"url", L""), ""); }
	bool HasSection(SectionOf a_s) { return a_s != kAccount || (account::POWERED_ON && !IniValue(L"Account", L"url", L"").empty()); }

	void WriteDown(HWND a_h, const std::wstring& a_t)
	{
		SetWindowTextW(a_h, a_t.c_str());
		InvalidateRect(a_h, nullptr, TRUE);
	}
	void Say(SectionOf a_s, const std::wstring& a_t) { WriteDown(g_part[a_s].stateOf, a_t); }
	void TurnOn(HWND a_h, bool a_yes)
	{
		if (!a_yes && GetFocus() == a_h) {  // the keyboard cannot stay on a dimmed button
			SetFocus(g_windowMenu[TabOf(g_sectionOf)]);
		}
		EnableWindow(a_h, a_yes);
		InvalidateRect(a_h, nullptr, TRUE);
	}

	// ------------------------------------------------------------ the key
	void KeyNow(const std::wstring& a_t)
	{
		const auto& p = g_part[kKey];
		const auto m = ReadModel();
		const bool uses = UsesKey() && m.right && m.NeedsKey(), has = uses && !ReadKey(m).empty();
		WriteDown(p.explain, uses ? (L"For " + m.where.host + L", the service chosen in the game's menu. Kept in the Windows Credential Manager and sent only to that address.").c_str() : L"A key from your own account at an AI service. It stays in this PC's Windows Credential Manager and is sent only to that service.");
		TurnOn(p.field, uses);
		TurnOn(p.one, uses);
		TurnOn(p.two, has);
		TurnOn(p.three, has);
		g_hint = !uses ? L"" : has ? L"A key is saved. Paste a new one to replace it." : L"Paste your API key here";
		InvalidateRect(p.field, nullptr, TRUE);
		Say(kKey, !a_t.empty() ? a_t : uses ? L"" : !UsesKey() ? L"The service chosen in the game's menu does not use a key. Choose one that does, then come back." : !m.right ? L"The address of the service is not valid. Fix it in the game's menu." : L"The model chosen in the game's menu runs on your PC and needs no key.");
	}
	void SaveKey()
	{
		wchar_t b[512]{};
		GetWindowTextW(g_part[kKey].field, b, 512);
		std::wstring k;
		for (const wchar_t c : std::wstring_view(b)) {
			if (c > L' ' && c < 0x7F) {
				k += c;  // without spaces or line breaks pasted along
			}
		}
		SecureZeroMemory(b, sizeof(b));
		if (k.size() < 8) {
			KeyNow(L"That does not look like an API key.");
		} else {
			const bool ok = StoreKey(ReadModel(), k);
			SetWindowTextW(g_part[kKey].field, L"");
			KeyNow(ok ? L"Saved in the Windows Credential Manager. Press Test to check it." : L"Windows could not save the key.");
		}
		SecureZeroMemory(k.data(), k.size() * sizeof(wchar_t));
	}
	void TryKey(HWND a_w)
	{
		TurnOn(g_part[kKey].two, false);
		Say(kKey, L"Testing...");
		std::thread([a_w, isThere = ++g_attempt[kKey]] {
			const auto m = ReadModel();
			cost::Usage usage;
			const auto c = Talk(m, m.where, Request(m, R"({"role":"user","content":"Say OK."})", 16), 20000, usage, [](const formatOf::Chunk&) {}, [] { return true; });
			PostMessageW(a_w, WM_TESTED, static_cast<WPARAM>(isThere), c);
		}).detach();
	}

	// ------------------------------------------------------------ the account: shows a code, opens the page where the player confirms it, and waits
	void AccountNow(const std::wstring& a_t)
	{
		const auto& p = g_part[kAccount];
		const auto m = OfAccount();
		const bool has = m.right && Enabled(m);
		WriteDown(p.explain, IniValue(L"Account", L"about", (L"You confirm a code on " + m.where.host + L", with your own account. This PC keeps only a connection you can cancel there at any time.").c_str()));
		SetWindowTextW(p.one, has ? L"Connect again" : L"Connect");
		TurnOn(p.one, m.right);
		TurnOn(p.two, !g_page.empty());
		TurnOn(p.three, has);
		Say(kAccount, a_t);
	}
	bool OpenBrowser() { return IniValue(L"Key", L"openPage", L"1") == L"1"; }
	void OpenWebPage()
	{
		if (!g_page.empty() && OpenBrowser()) {
			ShellExecuteW(nullptr, L"open", W(g_page).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		}
	}
	std::wstring Balance(const Model& a_m, int& a_code)
	{
		account::Quota c;
		if (!CheckQuota(a_m, c, &a_code)) {
			return {};
		}
		return L"Connected. " + std::to_wstring(c.Remains()) + L" of " + std::to_wstring(c.total) + L" replies left" + (c.renew.empty() ? L"." : L". They renew on " + W(c.renew) + L".");
	}
	void ConnectAccount(HWND a_w, int a_isThere)
	{
		const auto say = [&](Step p, std::wstring c, std::wstring t) {
			const auto n = new News{ kAccount, a_isThere, std::move(c), std::move(t) };
			if (!PostMessageW(a_w, WM_NEWS, p, reinterpret_cast<LPARAM>(n))) {
				delete n;
			}
		};
		const auto m = OfAccount();
		const auto where = U8(m.where.host);
		const auto sendTo = [&](const wchar_t* a_c, const std::string& a_b, std::string& a_r) {
			a_r.clear();
			return Ask(m.In(a_c), L"POST", L"Content-Type: application/json\r\n", a_b, 15000, [&](int, std::string_view p) {
				a_r += p;
				return a_r.size() < 20000;
			});
		};
		std::string r;
		int c = sendTo(L"/connect", "{\"device\":" + json::Quotes(account::Until(U8(IniValue(L"Account", L"device", L"AI Companion Framework")), 60)) + "}", r);
		account::Requested p;
		if (c != 200 || !account::ReadRequested(r, m.Source(), p)) {
			return say(kErrorText, {}, W(account::Explain(c == 200 ? 500 : c, where)));
		}
		say(kCode, W(p.code), W(p.page));
		for (const auto finishAt = GetTickCount64() + static_cast<std::uint64_t>(p.lasts) * 1000; GetTickCount64() < finishAt;) {
			Sleep(static_cast<DWORD>(p.waiting) * 1000);
			if (a_isThere != g_attempt[kAccount]) {
				return;
			}
			c = sendTo(L"/connect/key", "{\"deviceCode\":" + json::Quotes(p.secret) + "}", r);
			json::ValueOf v;
			if (c == 200 && json::Reader(r).Read(v) && v["state"].text == "connected") {
				auto k = W(v["key"].text);
				const bool ok = account::ValidKey(v["key"].text) && StoreKey(m, k);
				SecureZeroMemory(k.data(), k.size() * sizeof(wchar_t));
				SecureZeroMemory(r.data(), r.size());
				if (!ok) {
					return say(kErrorText, {}, L"Windows could not save the connection.");
				}
				auto s = Balance(m, c);
				return say(kPoweredOn, {}, s.empty() ? W(account::Explain(c, where)) : s + L" You can close this window and play.");
			}
			if (c == 410 || c == 400) {
				break;
			}
			// no network for a moment, or full: the code is still valid
		}
		say(kErrorText, {}, W(account::Explain(410, where)));
	}

	void DisconnectAccount(HWND a_w, int a_isThere)
	{
		const auto m = OfAccount();
		std::wstring h;
		int c = 0;
		Headers(m, h, c);
		c = Ask(m.In(L"/disconnect"), L"POST", h, "", 10000, [](int, std::string_view) { return true; });
		CredDeleteW(m.Safe().c_str(), CRED_TYPE_GENERIC, 0);  // whatever the answer, this PC forgets it
		const bool over = c == 204 || c == 200 || c == 401;
		const auto n = new News{ kAccount, a_isThere, {}, over ? L"Disconnected." : L"Disconnected on this PC, but " + m.where.host + L" did not confirm it. To be sure, cancel it at " + m.where.host + L"/games." };
		if (!PostMessageW(a_w, WM_NEWS, kPoweredOn, reinterpret_cast<LPARAM>(n))) {
			delete n;
		}
	}

	// ------------------------------------------------------------ the ChatGPT plan: the person signs in on OpenAI's page, in their browser, and the answer comes back to this PC
	void PlanScreen(const std::wstring& a_t)
	{
		const auto& p = g_part[kPlan];
		const auto m = OfPlan();
		TurnOn(p.one, m.right);
		TurnOn(p.two, true);
		TurnOn(p.three, Enabled(m));
		Say(kPlan, a_t);
	}
	struct ListenTo  // only from in here, and only while waiting for the browser to come back
	{
		SOCKET s{ INVALID_SOCKET };
		int port{ 0 };
		bool Open(int a_p)
		{
			s = socket(AF_INET, SOCK_STREAM, 0);
			const BOOL bare = TRUE;
			setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&bare), sizeof(bare));
			sockaddr_in a{};
			a.sin_family = AF_INET;
			a.sin_port = htons(static_cast<u_short>(a_p));
			a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			int n = sizeof(a);
			if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) || listen(s, 4) || getsockname(s, reinterpret_cast<sockaddr*>(&a), &n)) {
				LetGo();
				return false;
			}
			port = ntohs(a.sin_port);
			return true;
		}
		void LetGo()
		{
			if (s != INVALID_SOCKET) {
				closesocket(std::exchange(s, INVALID_SOCKET));
			}
		}
		// Waits for a request. Returns what comes after /auth/callback?, if it is that one; the others get a 404.
		bool One(std::string& a_search, const std::function<const char*(const std::string&)>& a_reply)
		{
			fd_set f;
			FD_ZERO(&f);
			FD_SET(s, &f);
			timeval t{ 0, 300000 };
			if (select(0, &f, nullptr, nullptr, &t) <= 0) {
				return false;
			}
			const auto c = accept(s, nullptr, nullptr);
			if (c == INVALID_SOCKET) {
				return false;
			}
			const DWORD waiting = 3000;
			setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&waiting), sizeof(waiting));
			std::string r;
			char b[4096];
			while (r.size() < 32000 && r.find("\r\n\r\n") == r.npos) {
				const int n = recv(c, b, sizeof(b), 0);
				if (n <= 0) {
					break;
				}
				r.append(b, static_cast<std::size_t>(n));
			}
			constexpr std::string_view MINE = "GET /auth/callback?";
			const bool mine = r.starts_with(MINE);
			const char* spoken = nullptr;
			if (mine) {
				a_search = r.substr(MINE.size(), r.find_first_of(" \r\n", MINE.size()) - MINE.size());
				spoken = a_reply(a_search);
			}
			const auto page = "<!doctype html><meta charset=utf-8><title>AI Companion</title><p style=\"font:18px Segoe UI,sans-serif;margin:3em\">" + std::string(spoken ? spoken : "Nothing here.");
			const auto everything = std::string(spoken ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found") + "\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\nContent-Length: " + std::to_string(page.size()) + "\r\n\r\n" + page;
			send(c, everything.data(), static_cast<int>(everything.size()), 0);
			shutdown(c, SD_SEND);
			while (recv(c, b, sizeof(b), 0) > 0) {
			}
			closesocket(c);
			return spoken != nullptr;
		}
		~ListenTo() { LetGo(); }
	};

	std::wstring PlanNow(int& a_code)
	{
		auto m = OfPlan();
		a_code = Complete(m);
		return a_code != 200 ? W(Explain(a_code, true)) : L"Using ChatGPT plan. Model: " + W(m.name) + L"." + (Chosen(L"chatgpt") ? L"" : L" To talk through it, also choose ChatGPT plan as the service in the game's menu.");
	}

	void ConnectPlan(HWND a_w, int a_isThere)
	{
		const auto say = [&](Step p, const std::wstring& t) {
			const auto n = new News{ kPlan, a_isThere, {}, t };
			if (!PostMessageW(a_w, WM_NEWS, p, reinterpret_cast<LPARAM>(n))) {
				delete n;
			}
		};
		WSADATA d;
		ListenTo e;
		chatgpt::Attempt v;
		auto c = chatgpt::Open(PlanSafe());
		if (c.pc.empty()) {  // saved before the first sign-in, so it is always the same
			c.pc = chatgpt::NewPc();
			if (c.pc.empty() || !chatgpt::Store(PlanSafe(), c)) {
				return say(kErrorText, L"Windows could not save the connection.");
			}
		}
		if (WSAStartup(MAKEWORD(2, 2), &d) || (!e.Open(1455) && !e.Open(0)) || !chatgpt::Begin(v, e.port)) {
			return say(kErrorText, L"This PC could not wait for the answer of the browser. Try again.");
		}
		const auto emitter = Emitter();
		const auto url = chatgpt::Login(emitter, c, v);
		say(kWaiting, L"Sign in on the OpenAI page that opened in your browser. Waiting...");
		if (emitter == chatgpt::EMITTER) {
			ShellExecuteW(nullptr, L"open", W(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		} else {  // in the tests there is no browser
			std::string r;
			RequestForm(url, {}, r);
		}
		std::string search;
		bool came = false;
		for (const auto finishAt = GetTickCount64() + 10 * 60 * 1000; !came && GetTickCount64() < finishAt;) {
			if (a_isThere != g_attempt[kPlan]) {
				return;
			}
			came = e.One(search, [&](const std::string& q) -> const char* {
				return chatgpt::FromSearch(q, "state") != v.stateOf ? nullptr : chatgpt::FromSearch(q, "error").empty() ? "Thank you. You can close this page and go back to the AI Companion window." : "Nothing was connected. You can close this page.";
			});
		}
		e.LetGo();
		if (!came) {
			return say(kErrorText, L"No answer came from the browser. Try again.");
		}
		if (!chatgpt::FromSearch(search, "error").empty()) {
			return say(kErrorText, L"You did not allow it, so nothing was connected.");
		}
		const auto clientId = chatgpt::FromSearch(search, "client_id");
		const auto code = chatgpt::FromSearch(search, "code");
		const bool other = !c.clientId.empty() && !clientId.empty() && clientId != c.clientId;
		if (code.empty() || other || clientId == chatgpt::FRESH || (clientId.empty() && c.clientId.empty())) {
			return say(kErrorText, L"The answer of the OpenAI page was not complete. Try again.");
		}
		auto fresh = c;
		fresh.ExitNow();
		fresh.clientId = clientId.empty() ? c.clientId : clientId;
		std::string r, keys;
		bool can = false;
		const auto now = static_cast<long long>(time(nullptr));
		int k = RequestForm(emitter + "/api/accounts/oauth/token", "grant_type=authorization_code&client_id=" + chatgpt::Url(fresh.clientId) + "&code=" + chatgpt::Url(code) + "&code_verifier=" + v.proof + "&redirect_uri=" + chatgpt::Url(v.comeBack) + "&resource=" + chatgpt::Url(chatgpt::RESOURCE), r);
		const bool exchanged = k == 200 && chatgpt::ReadExchange(r, now, fresh, can) && !fresh.renew.empty();
		SecureZeroMemory(r.data(), r.size());
		if (!exchanged) {
			return say(kErrorText, k == 0 || k == -1 ? L"Could not reach OpenAI. Check your connection." : L"OpenAI did not finish the login. Try again.");
		}
		k = RequestForm(emitter + "/.well-known/jwks.json", {}, keys);
		const auto whom = chatgpt::Check(fresh.id, keys, emitter, fresh.clientId, v.only, now);
		if (whom.empty()) {
			return say(kErrorText, L"The login could not be checked, so nothing was connected. Try again.");
		}
		const OnlyOne one;
		if (!c.whom.empty() && c.whom != whom) {  // another account asks for another registration
			chatgpt::Account cleaned;
			cleaned.pc = c.pc;
			chatgpt::Store(PlanSafe(), cleaned);
			return say(kErrorText, L"That is a different ChatGPT account. Press Continue with ChatGPT once more to use it.");
		}
		const bool firstOne = c.whom.empty();
		fresh.whom = whom;
		if (!can) {
			fresh.ExitNow();
			fresh.whom.clear();  // the first real sign-in is still to come
		}
		if (!chatgpt::Store(PlanSafe(), fresh)) {
			return say(kErrorText, L"Windows could not save the connection.");
		}
		if (!can) {
			return say(kErrorText, L"You signed in, but did not allow the use of your plan. Try again and allow it, or choose a service with an API key.");
		}
		{
			std::scoped_lock l(g_ofPlanGuard);
			g_ofPlan.clear();
		}
		say(firstOne ? kFirstOne : kPoweredOn, PlanNow(k) + (k == 200 ? L" You can close this window and play." : L""));
	}

	void DisconnectPlan(HWND a_w, int a_isThere)
	{
		const OnlyOne one;
		auto c = chatgpt::Open(PlanSafe());
		int k = 200;
		for (int i = 0; i < 3 && c.PoweredOn(); ++i) {
			std::string r;
			k = RequestForm(Emitter() + "/api/accounts/oauth/revoke", "token=" + chatgpt::Url(c.renew) + "&token_type_hint=refresh_token&client_id=" + chatgpt::Url(c.clientId), r);
			if (k == 200 || (k >= 400 && k < 500)) {
				break;
			}
			Sleep(500U << i);
		}
		c.ExitNow();
		chatgpt::Store(PlanSafe(), c);
		const auto n = new News{ kPlan, a_isThere, {}, k == 200 ? L"Disconnected." : L"Disconnected on this PC, but OpenAI did not confirm it. To be sure, disconnect this app in your ChatGPT settings." };
		if (!PostMessageW(a_w, WM_NEWS, kPoweredOn, reinterpret_cast<LPARAM>(n))) {
			delete n;
		}
	}

#include "microphone_window.h"

	// ------------------------------------------------------------ the window
	bool InUse(SectionOf a_s) { return a_s == kPlan ? Chosen(L"chatgpt") : a_s == kAccount ? Chosen(L"account") : a_s == kKey && UsesKey() && ReadModel().NeedsKey(); }

	void Refresh(HWND a_w, SectionOf a_s)  // how this one is now
	{
		if (a_s == kMicrophone) {
			return MicrophoneNow();
		}
		std::wstring name = a_s == kAccount ? IniValue(L"Account", L"name", NAMES[kAccount]) : NAMES[a_s];
		name += InUse(a_s) ? L" - in use" : L"";
		if (g_terminal) {
			CharUpperW(name.data());
		}
		WriteDown(g_part[a_s].name, name);
		if (a_s == kKey) {
			return KeyNow({});
		}
		const auto m = a_s == kPlan ? OfPlan() : OfAccount();
		const bool has = m.right && Enabled(m);
		(a_s == kPlan ? PlanScreen : AccountNow)(!m.right ? L"The address of the service is not valid." : has ? L"Checking..." : L"Not connected yet.");
		if (has) {
			std::thread([a_w, a_s, m, isThere = ++g_attempt[a_s]] {
				int k = 0;
				auto t = a_s == kPlan ? PlanNow(k) : Balance(m, k);
				const auto n = new News{ a_s, isThere, {}, t.empty() ? W(account::Explain(k, U8(m.where.host))) : t };
				if (!PostMessageW(a_w, WM_NEWS, kPoweredOn, reinterpret_cast<LPARAM>(n))) {
					delete n;
				}
			}).detach();
		}
	}

	void Display(HWND a_w, SectionOf a_s)
	{
		if (g_sectionOf == kMicrophone && a_s != kMicrophone) {
			ForTesting(true);  // the microphone never stays open out of sight
		}
		g_sectionOf = HasSection(a_s) ? a_s : kKey;
		for (const auto h : g_welcomed) {
			ShowWindow(h, SW_HIDE);
		}
		const auto tab = TabOf(g_sectionOf);
		for (int i = 0; i < kSections; ++i) {
			const bool has = HasSection(static_cast<SectionOf>(i));
			for (const auto h : g_part[i].everyone) {
				ShowWindow(h, has && TabOf(i) == tab ? SW_SHOW : SW_HIDE);
			}
			ShowWindow(g_windowMenu[i], IsTab(i) ? SW_SHOW : SW_HIDE);
			InvalidateRect(g_windowMenu[i], nullptr, TRUE);
		}
		InvalidateRect(a_w, nullptr, TRUE);
		for (int i = 0; i < kSections; ++i) {
			if (const auto s = static_cast<SectionOf>(i); TabOf(i) == tab && HasSection(s) && !std::exchange(g_opened[i], true)) {
				Refresh(a_w, s);
			}
		}
	}

	// "key", "plan", "account", "microphone"; "service" = the one of the service chosen in the game.
	SectionOf Which(std::wstring_view a_n)
	{
		return a_n == L"microphone" ? kMicrophone : a_n == L"plan" || (a_n == L"service" && Chosen(L"chatgpt")) ? kPlan : a_n == L"account" || (a_n == L"service" && Chosen(L"account")) ? kAccount : kKey;
	}

	// The game's request: the section on the first line, the current settings on the others.
	void Serve(HWND a_w, const std::wstring& a_t)
	{
		const auto i = a_t.find(L'\n');
		std::map<std::wstring, std::wstring> fresh;
		for (auto& [k, v] : Lines(U8(i == a_t.npos ? L"" : a_t.substr(i + 1)))) {
			fresh[k] = std::move(v);
		}
		bool changed = false;
		{
			std::scoped_lock l(g_menuGuard);
			changed = fresh != g_menu;
			g_menu = std::move(fresh);
		}
		if (changed) {
			std::fill(std::begin(g_opened), std::end(g_opened), false);
		}
		SetWindowTextW(a_w, IniValue(L"Window", L"title", L"AI Companion Framework").c_str());
		InvalidateRect(a_w, nullptr, TRUE);
		Display(a_w, Which(std::wstring_view(a_t).substr(0, i)));
	}

	void Press(HWND a_w, SectionOf a_s, int a_n, int a_notice)
	{
		if (a_n == UNDERSTOOD) {
			return Display(a_w, kPlan);
		}
		if (a_s == kMicrophone) {
			return PressMicrophone(a_w, a_n, a_notice);
		}
		if (a_n == FIELD && a_notice == EN_CHANGE) {
			InvalidateRect(g_part[a_s].field, nullptr, TRUE);
		}
		if (a_n > THREE) {
			return;
		}
		if (a_s == kKey) {
			if (a_n == ONE) {
				SaveKey();
			} else if (a_n == TWO) {
				TryKey(a_w);
			} else {
				CredDeleteW(ReadModel().Safe().c_str(), CRED_TYPE_GENERIC, 0);
				KeyNow(L"Key removed from this PC.");
			}
		} else if (a_s == kPlan) {
			if (a_n == ONE) {
				PlanScreen(L"Opening your browser...");
				std::thread(ConnectPlan, a_w, ++g_attempt[kPlan]).detach();
			} else if (a_n == THREE) {
				TurnOn(g_part[kPlan].three, false);
				Say(kPlan, L"Disconnecting...");
				std::thread(DisconnectPlan, a_w, ++g_attempt[kPlan]).detach();
			} else if (OpenBrowser()) {
				ShellExecuteW(nullptr, L"open", chatgpt::SPENDING, nullptr, nullptr, SW_SHOWNORMAL);
			}
		} else if (a_n == TWO) {
			OpenWebPage();
		} else {
			const int isThere = ++g_attempt[kAccount];
			g_page.clear();
			WriteDown(g_part[kAccount].code, L"");
			if (a_n == ONE) {
				AccountNow(L"Asking for a code...");
				std::thread(ConnectAccount, a_w, isThere).detach();
			} else {
				AccountNow(L"Disconnecting...");
				TurnOn(g_part[kAccount].three, false);
				std::thread(DisconnectAccount, a_w, isThere).detach();
			}
		}
	}

	void PaintTerminal(const DRAWITEMSTRUCT& a_d, bool a_menu, bool a_here, bool a_strong)
	{
		const auto dc = a_d.hDC;
		auto r = a_d.rcItem;
		const bool dim = a_d.itemState & ODS_DISABLED, background = a_d.itemState & ODS_SELECTED, focus = (a_d.itemState & ODS_FOCUS) && !(a_d.itemState & ODS_NOFOCUSRECT);
		Fit(dc, a_d.hwndItem);
		FillRect(dc, &r, g_background);
		wchar_t t[80]{};
		GetWindowTextW(a_d.hwndItem, t, 80);
		CharUpperW(t);
		SetBkMode(dc, TRANSPARENT);
		const auto before = SelectObject(dc, a_menu ? g_strong : g_font);
		if (a_menu) {  // the line below opens around the open section
			const auto b = CreateSolidBrush(TEXTS);
			const int g = P(2), base = r.bottom - g, topOf = r.top + P(10);
			const auto pen = [&](int x0, int y0, int x1, int y1) { const RECT l{ x0, y0, x1, y1 }; FillRect(dc, &l, b); };
			if (a_here) {
				pen(r.left, topOf, r.left + g, r.bottom);
				pen(r.right - g, topOf, r.right, r.bottom);
				pen(r.left, topOf, r.left + P(9), topOf + g);
				pen(r.right - P(9), topOf, r.right, topOf + g);
			} else {
				pen(r.left, base, r.right, r.bottom);
			}
			DeleteObject(b);
			SetTextColor(dc, a_here || focus ? TEXTS : WEAK);
			r.bottom -= P(4);
			DrawTextW(dc, t, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
			if (focus) {
				RECT m{ r.left + P(8), r.top + P(5), r.right - P(8), r.bottom - P(4) };
				DrawTextW(dc, t, -1, &m, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
				const int l = m.right - m.left, x = (r.left + r.right - l) / 2, y = (r.top + r.bottom + m.bottom - m.top) / 2;
				const auto c = CreateSolidBrush(TEXTS);
				const RECT s{ x, y, x + l, y + P(1) };
				FillRect(dc, &s, c);
				DeleteObject(c);
			}
		} else {
			const auto b = CreateSolidBrush(a_strong ? (background ? TEXTS : ACCENT) : background ? EDGE : BOX);
			if (!dim) {
				FillRect(dc, &r, b);
			}
			DeleteObject(b);
			Frame(dc, r, dim ? DIM : a_strong ? ACCENT : EDGE);
			if (focus) {
				RECT m = r;
				InflateRect(&m, -P(3), -P(3));
				Frame(dc, m, a_strong ? IN_TONE : TEXTS);
			}
			SetTextColor(dc, dim ? DIM : a_strong ? IN_TONE : TEXTS);
			DrawTextW(dc, t, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
		}
		SelectObject(dc, before);
	}

	void Paint(const DRAWITEMSTRUCT& a_d)
	{
		const int id = static_cast<int>(a_d.CtlID);
		const bool menu = id >= MENU, here = menu && id - MENU == TabOf(g_sectionOf), dim = a_d.itemState & ODS_DISABLED, background = a_d.itemState & ODS_SELECTED;
		const bool one = id % 100 == ONE && (id >= (kMicrophone + 1) * 100 || InUse(static_cast<SectionOf>(id / 100 - 1)));  // of the three services, only the one in use stands out
		const bool strong = !menu && (one || id % 100 == UNDERSTOOD) && !dim;
		auto r = a_d.rcItem;
		if (a_d.CtlType == ODT_COMBOBOX) {  // a name of the open list
			if (a_d.itemID != static_cast<UINT>(-1)) {
				const bool thisOne = a_d.itemState & ODS_SELECTED;
				const auto b = CreateSolidBrush(thisOne ? ACCENT : BOX);
				FillRect(a_d.hDC, &r, b);
				DeleteObject(b);
				std::wstring t(static_cast<std::size_t>(SendMessageW(a_d.hwndItem, CB_GETLBTEXTLEN, a_d.itemID, 0)) + 1, L'\0');
				SendMessageW(a_d.hwndItem, CB_GETLBTEXT, a_d.itemID, reinterpret_cast<LPARAM>(t.data()));
				SetBkMode(a_d.hDC, TRANSPARENT);
				SetTextColor(a_d.hDC, thisOne ? IN_TONE : TEXTS);
				r.left += P(10);
				DrawTextW(a_d.hDC, t.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
			}
			return;
		}
		if (g_terminal) {
			return PaintTerminal(a_d, menu, here, strong);
		}
		FillRect(a_d.hDC, &r, menu ? g_brushSide : g_background);
		const auto colorOf = menu ? (here ? BOX : SIDE) : strong ? ACCENT : background ? EDGE : BOX;
		const auto b = CreateSolidBrush(colorOf);
		const bool focus = (a_d.itemState & ODS_FOCUS) && !(a_d.itemState & ODS_NOFOCUSRECT);
		const auto c = CreatePen(PS_SOLID, focus ? P(2) : 1, focus ? TEXTS : menu || strong ? colorOf : dim ? BOX : EDGE);
		const auto b0 = SelectObject(a_d.hDC, b), c0 = SelectObject(a_d.hDC, c), f0 = SelectObject(a_d.hDC, g_font);
		RoundRect(a_d.hDC, r.left + (focus ? 1 : 0), r.top + (focus ? 1 : 0), r.right, r.bottom, P(8), P(8));
		if (here) {
			RECT t{ r.left + P(4), r.top + P(9), r.left + P(7), r.bottom - P(9) };
			const auto x = CreateSolidBrush(ACCENT);
			FillRect(a_d.hDC, &t, x);
			DeleteObject(x);
		}
		wchar_t t[80]{};
		GetWindowTextW(a_d.hwndItem, t, 80);
		SetBkMode(a_d.hDC, TRANSPARENT);
		SetTextColor(a_d.hDC, dim ? DIM : strong ? IN_TONE : menu && !here ? WEAK : TEXTS);
		r.left += menu ? P(18) : 0;
		DrawTextW(a_d.hDC, t, -1, &r, DT_SINGLELINE | DT_VCENTER | (menu ? DT_LEFT : DT_CENTER) | DT_NOPREFIX);
		SelectObject(a_d.hDC, b0);
		SelectObject(a_d.hDC, c0);
		SelectObject(a_d.hDC, f0);
		DeleteObject(b);
		DeleteObject(c);
	}

	// A speech balloon, drawn here: without this Windows shows the icon of any program.
	HICON IconOf(int a_l)
	{
		const auto screen = GetDC(nullptr);
		BITMAPINFO bi{};
		bi.bmiHeader = { sizeof(BITMAPINFOHEADER), a_l, -a_l, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
		std::uint32_t* p = nullptr;
		const auto colorOf = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&p), nullptr, 0);
		const auto mask = CreateBitmap(a_l, a_l, 1, 1, nullptr);
		ReleaseDC(nullptr, screen);
		HICON h = nullptr;
		if (colorOf && mask && p) {
			for (int y = 0; y < a_l; ++y) {
				for (int x = 0; x < a_l; ++x) {
					int inside = 0, period = 0;
					for (int k = 0; k < 16; ++k) {  // 16 samples per pixel, so the edge comes out smooth
						const double u = (x + (k % 4 + 0.5) / 4) / a_l, v = (y + (k / 4 + 0.5) / 4) / a_l;
						const double dx = std::max({ 0.24 - u, u - 0.76, 0.0 }), dy = std::max({ 0.28 - v, v - 0.56, 0.0 });
						const bool tailEnd = v >= 0.7 && v <= 0.95 && u >= 0.26 && u <= 0.26 + (0.95 - v);
						inside += dx * dx + dy * dy <= 0.19 * 0.19 || tailEnd;
						for (const double c : { 0.29, 0.5, 0.71 }) {
							period += (u - c) * (u - c) + (v - 0.42) * (v - 0.42) <= 0.065 * 0.065;
						}
					}
					const auto channel = [&](int a_it, int a_b) { return static_cast<std::uint32_t>((a_it * (inside - period) + a_b * period) / 16); };
					p[y * a_l + x] = inside ? (static_cast<std::uint32_t>(inside * 255 / 16) << 24) | (channel(GetRValue(ACCENT), 22) << 16) | (channel(GetGValue(ACCENT), 24) << 8) | channel(GetBValue(ACCENT), 27) : 0;
				}
			}
			ICONINFO i{ TRUE, 0, 0, mask, colorOf };
			h = CreateIconIndirect(&i);
		}
		DeleteObject(colorOf);
		DeleteObject(mask);
		return h;
	}

	LRESULT CALLBACK Window(HWND a_w, UINT a_m, WPARAM a_wp, LPARAM a_lp)
	{
		switch (a_m) {
		case WM_COMMAND:
			{
				const int id = LOWORD(a_wp);
				if (id == IDCANCEL) {
					DestroyWindow(a_w);
				} else if (id == IDOK) {  // Enter: the button the keyboard is on, or the main one of the section
					const auto f = GetFocus();
					const int n = f ? GetDlgCtrlID(f) : 0;
					const bool button = f && (GetWindowLongPtrW(f, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW && n % 100 != FIELD;
					const auto target = button ? f : g_part[f && f == g_part[kKey].field ? kKey : g_sectionOf].one;
					if (IsWindowEnabled(target) && IsWindowVisible(target)) {
						SendMessageW(a_w, WM_COMMAND, static_cast<WPARAM>(GetDlgCtrlID(target)), reinterpret_cast<LPARAM>(target));
					}
				} else if (id >= MENU && id < MENU + kSections) {
					Display(a_w, static_cast<SectionOf>(id - MENU));
				} else if (id >= 100 && id / 100 <= kSections) {
					Press(a_w, static_cast<SectionOf>(id / 100 - 1), id % 100, HIWORD(a_wp));
				}
				return 0;
			}
		case WM_TESTED:
			if (static_cast<int>(a_wp) == g_attempt[kKey]) {
				KeyNow(a_lp == 200 ? L"It works. You can close this window and play." : W(Explain(static_cast<int>(a_lp))));
			}
			return 0;
		case WM_NEWS:
			{
				const std::unique_ptr<News> n(reinterpret_cast<News*>(a_lp));
				if (n->attempt != g_attempt[n->sectionOf]) {
					return 0;
				}
				if (n->sectionOf == kPlan) {
					PlanScreen(n->text);
					if (a_wp == kFirstOne) {
						Display(a_w, kPlan);
						for (const auto& p : g_part) {
							for (const auto h : p.everyone) {
								ShowWindow(h, SW_HIDE);
							}
						}
						InvalidateRect(a_w, nullptr, TRUE);
						for (const auto h : g_welcomed) {
							ShowWindow(h, SW_SHOW);
						}
						SetFocus(g_welcomed.back());
					}
				} else {
					g_page = a_wp == kCode ? U8(n->text) : std::string{};
					WriteDown(g_part[kAccount].code, n->code.c_str());
					AccountNow(a_wp == kCode ? L"Check that the page shows this same code, then confirm it there. Waiting..." : n->text);
					if (a_wp == kCode) {
						OpenWebPage();
					}
				}
				if (a_wp != kCode && a_wp != kWaiting && GetForegroundWindow() != a_w) {
					FlashWindow(a_w, TRUE);  // the person is still in the browser
				}
				return 0;
			}
		case WM_MIC_LEVEL:
			MicrophoneLevel(static_cast<int>(a_wp), static_cast<int>(a_lp));
			return 0;
		case WM_HEARD:
			HeardThis(std::unique_ptr<Result>(reinterpret_cast<Result*>(a_lp)));
			return 0;
		case WM_COPYDATA:  // the game asked for another section, and the window was already open
			{
				const auto& d = *reinterpret_cast<const COPYDATASTRUCT*>(a_lp);
				if (d.dwData != REQUEST || d.cbData > 32000 || d.cbData % sizeof(wchar_t)) {
					return FALSE;
				}
				ReplyMessage(TRUE);
				Serve(a_w, std::wstring(static_cast<const wchar_t*>(d.lpData), d.cbData / sizeof(wchar_t)));
				ShowWindow(a_w, SW_RESTORE);
				SetForegroundWindow(a_w);
				return TRUE;
			}
		case WM_DRAWITEM:
			Paint(*reinterpret_cast<const DRAWITEMSTRUCT*>(a_lp));
			return TRUE;
		case WM_PAINT:
			{
				PAINTSTRUCT q;
				const auto dc = BeginPaint(a_w, &q);
				RECT r;
				GetClientRect(a_w, &r);
				FillRect(dc, &r, g_background);
				if (const auto c = g_part[kKey].field; IsWindowVisible(c)) {
					RECT m;
					GetWindowRect(c, &m);
					MapWindowPoints(nullptr, a_w, reinterpret_cast<POINT*>(&m), 2);
					InflateRect(&m, P(8), P(6));
					FillRect(dc, &m, g_box);
					Frame(dc, m, IsWindowEnabled(c) ? EDGE : DIM);
					const auto line = CreateSolidBrush(g_terminal ? DIM : EDGE);
					for (const int y : g_between) {
						const RECT l{ m.left, y, m.right, y + 1 };
						FillRect(dc, &l, line);
					}
					DeleteObject(line);
				}
				if (g_terminal) {
					const auto line = CreateSolidBrush(TEXTS);
					const int y = P(18) + P(38);
					const RECT a{ 0, y - P(2), P(32), y }, b{ P(32 + 472), y - P(2), r.right, y };
					FillRect(dc, &a, line);
					FillRect(dc, &b, line);
					DeleteObject(line);
					RECT t{ P(12), r.bottom - P(38), r.right - P(12), r.bottom - P(10) };
					FillRect(dc, &t, g_brushSide);
					InflateRect(&t, -P(12), 0);
					auto name = IniValue(L"Window", L"title", L"AI Companion Framework");
					CharUpperW(name.data());
					SetBkMode(dc, TRANSPARENT);
					SetTextColor(dc, TEXTS);
					const auto before = SelectObject(dc, g_font);
					DrawTextW(dc, name.c_str(), -1, &t, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
					SetTextColor(dc, WEAK);
					DrawTextW(dc, L"OPENED FROM THE GAME'S MENU", -1, &t, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
					SelectObject(dc, before);
					EndPaint(a_w, &q);
					return 0;
				}
				r.right = P(196);
				FillRect(dc, &r, g_brushSide);
				SetBkMode(dc, TRANSPARENT);
				SetTextColor(dc, TEXTS);
				const auto before = SelectObject(dc, g_strong);
				RECT t{ P(18), P(18), P(184), P(74) };
				DrawTextW(dc, IniValue(L"Window", L"title", L"AI Companion Framework").c_str(), -1, &t, DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
				SelectObject(dc, g_font);
				SetTextColor(dc, WEAK);
				t = { P(18), r.bottom - P(56), P(184), r.bottom - P(12) };
				DrawTextW(dc, L"Part of the mod. Opened from the game's menu.", -1, &t, DT_WORDBREAK | DT_NOPREFIX);
				SelectObject(dc, before);
				EndPaint(a_w, &q);
				return 0;
			}
		case WM_ERASEBKGND:
			return 1;
		case WM_CTLCOLORSTATIC:
		case WM_CTLCOLOREDIT:
		case WM_CTLCOLORLISTBOX:
			{
				const auto dc = reinterpret_cast<HDC>(a_wp);
				const auto h = reinterpret_cast<HWND>(a_lp);
				const bool box = a_m != WM_CTLCOLORSTATIC || h == g_part[kKey].field;  // a dimmed field asks for its color as if it were text
				const bool weak = std::any_of(std::begin(g_part), std::end(g_part), [&](const Part& p) { return p.explain == h; });
				const bool sentence = reinterpret_cast<HFONT>(SendMessageW(h, WM_GETFONT, 0, 0)) == g_font;
				SetTextColor(dc, weak ? READING_WEAK : sentence ? READING : TEXTS);
				if (g_terminal && !box) {
					SetBkMode(dc, TRANSPARENT);
					Fit(dc, h);
					return reinterpret_cast<LRESULT>(g_background);
				}
				SetBkColor(dc, box ? BOX : BACKGROUND);  // the text changes in place: the background has to erase the previous one
				return reinterpret_cast<LRESULT>(box ? g_box : g_background);
			}
		case WM_DESTROY:
			ForTesting(true);
			PlaySoundW(nullptr, nullptr, 0);
			PostQuitMessage(0);
			return 0;
		default:
			return DefWindowProcW(a_w, a_m, a_wp, a_lp);
		}
	}

	int OpenModWindow(HINSTANCE a_i, const std::wstring& a_request)
	{
		SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
		// One per data folder: another game's is another window.
		const auto category = L"AICompanionFramework-" + std::to_wstring(std::hash<std::wstring>{}(g_personal.wstring()));
		const auto single = CreateMutexW(nullptr, FALSE, (L"Local\\" + category).c_str());
		WaitForSingleObject(single, 5000);  // two requests together: the second waits for the window of the first
		if (const auto already = FindWindowW(category.c_str(), nullptr)) {
			DWORD whom = 0;
			GetWindowThreadProcessId(already, &whom);
			AllowSetForegroundWindow(whom);
			COPYDATASTRUCT d{ REQUEST, static_cast<DWORD>(a_request.size() * sizeof(wchar_t)), const_cast<wchar_t*>(a_request.data()) };
			DWORD_PTR ok = 0;
			if (SendMessageTimeoutW(already, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&d), SMTO_ABORTIFHUNG, 5000, &ok) && ok) {
				ReleaseMutex(single);
				return 0;
			}
		}
		WSADATA d;
		WSAStartup(MAKEWORD(2, 2), &d);
		MakeGroup();
		const INITCOMMONCONTROLSEX cc{ sizeof(cc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
		InitCommonControlsEx(&cc);
		{  // the look comes in the request, and stays the same until it closes
			std::scoped_lock l(g_menuGuard);
			const auto i = a_request.find(L'\n');
			g_menu.clear();
			for (auto& [k, v] : Lines(U8(i == a_request.npos ? L"" : a_request.substr(i + 1)))) {
				g_menu[k] = std::move(v);
			}
		}
		Dress();
		// Three services one below the other: on a small screen everything shrinks a little, so the window always fits.
		const int height = (g_terminal ? 126 : 82) + 254 + 206 + (HasSection(kAccount) ? 206 : 0);
		RECT screen{};
		SystemParametersInfoW(SPI_GETWORKAREA, 0, &screen, 0);
		g_dpi = std::clamp(MulDiv(static_cast<int>(screen.bottom - screen.top), 96, height + 40), 72, static_cast<int>(GetDpiForSystem()));
		g_background = Background();
		g_brushSide = CreateSolidBrush(SIDE);
		g_box = CreateSolidBrush(BOX);
		const auto letter = [](int a_t, int a_weight, const wchar_t* a_f) { return CreateFontW(-P(a_t), 0, 0, 0, a_weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, a_f); };
		const auto* kind = g_terminal ? L"Bahnschrift SemiCondensed" : L"Segoe UI";  // the titles; what is read as a sentence is always the plain one
		g_font = letter(14, FW_NORMAL, L"Segoe UI");
		g_strong = letter(g_terminal ? 19 : 16, FW_SEMIBOLD, kind);
		const auto title = letter(22, FW_SEMIBOLD, kind), code = letter(28, FW_SEMIBOLD, L"Consolas");
		WNDCLASSW c{};
		c.lpfnWndProc = Window;
		c.hInstance = a_i;
		c.lpszClassName = category.c_str();
		c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
		c.hIcon = IconOf(GetSystemMetrics(SM_CXICON));
		RegisterClassW(&c);
		RECT r{ 0, 0, P(g_terminal ? 536 : 716), P(height) };
		constexpr DWORD STYLE = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
		AdjustWindowRectExForDpi(&r, STYLE, FALSE, 0, static_cast<UINT>(g_dpi));
		const int lw = r.right - r.left, lh = r.bottom - r.top;
		const auto w = CreateWindowW(category.c_str(), L"", STYLE, (GetSystemMetrics(SM_CXSCREEN) - lw) / 2, (GetSystemMetrics(SM_CYSCREEN) - lh) / 2, lw, lh, nullptr, nullptr, a_i, nullptr);
		SendMessageW(w, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(IconOf(GetSystemMetrics(SM_CXSMICON))));
		const BOOL darkOne = TRUE;
		DwmSetWindowAttribute(w, 20, &darkOne, sizeof(darkOne));  // DWMWA_USE_IMMERSIVE_DARK_MODE
		if (g_terminal) {  // Windows 11: the edge, the top bar and the name on it
			DwmSetWindowAttribute(w, 34, &EDGE, sizeof(EDGE));
			DwmSetWindowAttribute(w, 35, &BACKGROUND, sizeof(BACKGROUND));
			DwmSetWindowAttribute(w, 36, &TEXTS, sizeof(TEXTS));
		}
		const auto make = [&](std::vector<HWND>& a_spot, const wchar_t* a_c, const wchar_t* a_t, DWORD a_e, int x, int y, int l, int a, int a_id, HFONT a_f) {
			const auto h = CreateWindowExW(0, a_c, a_t, WS_CHILD | a_e, P(x), P(y), P(l), P(a), w, reinterpret_cast<HMENU>(static_cast<INT_PTR>(a_id)), a_i, nullptr);
			SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(a_f), TRUE);
			a_spot.push_back(h);
			return h;
		};
		const int X = g_terminal ? 32 : 220, Y = g_terminal ? 16 : 0;  // on the terminal, the sections stay on top
		constexpr int L = 472;
		constexpr DWORD BUTTON = WS_TABSTOP | BS_OWNERDRAW;
		for (int i = 0; i < kSections; ++i) {
			std::vector<HWND> x;
			g_windowMenu[i] = make(x, L"BUTTON", TabName(i), BUTTON, 8, 92 + (i == kMicrophone) * 42, 180, 36, MENU + i, g_font);
		}
		if (g_terminal) {  // each tab as wide as its name, and what is left shared out, with no gap between them
			const auto dc = GetDC(w);
			const auto before = SelectObject(dc, g_strong);
			int l[kSections]{}, leftOver = P(X + L) - P(X), howMany = 0;
			for (int i = 0; i < kSections; ++i) {
				if (IsTab(i)) {
					std::wstring t = TabName(i);
					CharUpperW(t.data());
					SIZE q{};
					GetTextExtentPoint32W(dc, t.c_str(), static_cast<int>(t.size()), &q);
					leftOver -= l[i] = q.cx;
					++howMany;
				}
			}
			SelectObject(dc, before);
			ReleaseDC(w, dc);
			for (int i = 0, x = P(X); i < kSections; ++i) {
				if (l[i]) {
					const int thisOne = leftOver / howMany--;
					leftOver -= thisOne;
					SetWindowPos(g_windowMenu[i], nullptr, x, P(18), l[i] + thisOne, P(38), SWP_NOZORDER);
					x += l[i] + thisOne;
				}
			}
		}
		const auto buttons = [&](SectionOf a_s, int a_y, const wchar_t* a_one, const wchar_t* a_two, const wchar_t* a_three, int a_l, int a_state) {
			auto& p = g_part[a_s];
			const int n = (a_s + 1) * 100;
			p.one = make(p.everyone, L"BUTTON", a_one, BUTTON, X, a_y, a_l, 36, n + ONE, g_font);
			p.two = make(p.everyone, L"BUTTON", a_two, BUTTON, X + a_l + 10, a_y, 130, 36, n + TWO, g_font);
			p.three = make(p.everyone, L"BUTTON", a_three, BUTTON, X + a_l + 150, a_y, a_s == kMicrophone ? 150 : 130, 36, n + THREE, g_font);
			p.stateOf = make(p.everyone, L"STATIC", L"", SS_NOPREFIX, X, a_y + a_state, L, a_s == kMicrophone ? 54 : 40, 0, g_font);
		};
		if (!g_terminal) {
			make(g_part[kKey].everyone, L"STATIC", TabName(kKey), 0, X, 20, L, 32, 0, title);
			make(g_part[kMicrophone].everyone, L"STATIC", TabName(kMicrophone), 0, X, 20, L, 32, 0, title);
		}
		// One service below the other: name, explanation, what it needs, how it is.
		int y = 60 + Y;
		const auto service = [&](SectionOf a_s, const wchar_t* a_explain, const wchar_t* a_one, const wchar_t* a_two, const wchar_t* a_three, int a_l) {
			auto& p = g_part[a_s];
			if (a_s != kKey && HasSection(a_s)) {
				g_between.push_back(P(y - 16));
			}
			p.name = make(p.everyone, L"STATIC", NAMES[a_s], SS_NOPREFIX, X, y, a_s == kAccount ? 250 : L, 24, 0, g_strong);
			p.explain = make(p.everyone, L"STATIC", a_explain, SS_NOPREFIX, X, y + 34, L, 42, 0, g_font);
			if (a_s == kKey) {
				p.field = make(p.everyone, L"EDIT", L"", WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL, X + 8, y + 94, L - 16, 20, 100 + FIELD, g_font);
				SetWindowSubclass(p.field, Field, 1, 0);
				y += 48;
			}
			if (a_s == kAccount) {
				p.code = make(p.everyone, L"STATIC", L"", SS_NOPREFIX | SS_RIGHT, X + 250, y - 6, L - 250, 32, 0, code);
			}
			buttons(a_s, y + 86, a_one, a_two, a_three, a_l, 48);
			y += 206;
		};
		service(kKey, L"", L"Save", L"Test", L"Remove", 130);
		service(kPlan, L"The ChatGPT plan you already have, instead of a key. You sign in on OpenAI's own page, and this PC keeps only the connection.", L"Continue with ChatGPT", L"Manage Usage", L"Disconnect", 192);
		service(kAccount, L"", L"Connect", L"Open the page", L"Disconnect", 130);
		auto& mic = g_part[kMicrophone];
		mic.field = make(mic.everyone, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS, X, 102 + Y, L, 300, 400 + FIELD, g_font);
		SendMessageW(mic.field, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), P(24));
		SendMessageW(mic.field, CB_SETITEMHEIGHT, 0, P(28));
		SetWindowSubclass(mic.field, Choice, 1, 0);
		g_barLevel = make(mic.everyone, PROGRESS_CLASSW, L"", PBS_SMOOTH, X, 156 + Y, L, 12, 0, g_font);
		SetWindowTheme(g_barLevel, L"", L"");
		SetWindowLongPtrW(g_barLevel, GWL_EXSTYLE, 0);
		SendMessageW(g_barLevel, PBM_SETRANGE32, 0, 100);
		SendMessageW(g_barLevel, PBM_SETBARCOLOR, 0, ACCENT);
		SendMessageW(g_barLevel, PBM_SETBKCOLOR, 0, BOX);
		mic.explain = make(mic.everyone, L"STATIC", L"Your voice stays in this PC and is never saved to a file.", SS_NOPREFIX, X, 62 + Y, L, 24, 0, g_font);
		buttons(kMicrophone, 192 + Y, L"Test", L"Play it back", L"Windows sound", 130, 52);
		g_iHeard = make(mic.everyone, L"STATIC", L"", SS_NOPREFIX, X, 314 + Y, L, 110, 0, g_font);
		make(g_welcomed, L"STATIC", L"You're using your ChatGPT plan", 0, X, 20 + Y * 3, L, 32, 0, title);
		make(g_welcomed, L"STATIC", L"What your characters say now uses your ChatGPT plan. This app charges nothing on top of it. You can manage usage in ChatGPT settings, or with the Manage Usage button here.", SS_NOPREFIX, X, 62 + Y * 3, L, 84, 0, g_font);
		make(g_welcomed, L"BUTTON", L"Got it", BUTTON, X, 154 + Y * 3, 130, 36, 200 + UNDERSTOOD, g_font);

		Serve(w, a_request);
		// Opened by the button of the menu: on top of the game, or it would be hidden behind it.
		SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
		SetForegroundWindow(w);
		SetFocus(g_sectionOf == kKey && IsWindowEnabled(g_part[kKey].field) ? g_part[kKey].field : IsWindowEnabled(g_part[g_sectionOf].one) ? g_part[g_sectionOf].one : g_windowMenu[TabOf(g_sectionOf)]);
		ReleaseMutex(single);
		MSG g;
		while (GetMessageW(&g, nullptr, 0, 0) > 0) {
			if (!IsDialogMessageW(w, &g)) {
				TranslateMessage(&g);
				DispatchMessageW(&g);
			}
		}
		return 0;
	}
