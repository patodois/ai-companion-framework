// A unica janela do programa: chave, plano do ChatGPT, conta e microfone sao secoes dela. Entra dentro do espaco de main.cpp.
// O jogo pede uma secao (/window). Se a janela ja estiver aberta, ela so muda de secao: nunca ha duas.
#include <dwmapi.h>
#include <uxtheme.h>
#pragma comment(lib, "dwmapi")
#pragma comment(lib, "uxtheme")

	enum Secao { kChave, kPlano, kConta, kMicrofone, kSecoes };
	constexpr const wchar_t* NOMES[kSecoes]{ L"API key", L"ChatGPT plan", L"Account", L"Microphone" };
	// Os botoes de cada secao tem o numero dela na centena. MENU + secao = os da esquerda.
	constexpr int UM = 1, DOIS = 2, TRES = 3, ENTENDI = 4, CAMPO = 10, MENU = 900;
	constexpr UINT WM_TESTADO = WM_APP + 1, WM_NOTICIA = WM_APP + 2, WM_NIVEL = WM_APP + 3, WM_OUVIU = WM_APP + 4;
	constexpr ULONG_PTR PEDIDO = 0x43414946;
	COLORREF FUNDO = RGB(30, 32, 36), LADO = RGB(22, 24, 27), CAIXA = RGB(44, 47, 53), BORDA = RGB(74, 79, 88), TEXTO = RGB(236, 238, 240), FRACO = RGB(172, 178, 186), COR = RGB(92, 184, 176), NACOR = RGB(12, 30, 29), APAGADO = RGB(118, 124, 133);
	bool g_terminal = false;  // Window.look: tela de terminal, de uma cor so, com as secoes em cima

	struct Parte
	{
		HWND explica{}, campo{}, codigo{}, um{}, dois{}, tres{}, estado{};
		std::vector<HWND> todos;
	} g_parte[kSecoes];
	std::vector<HWND> g_boasVindas;  // no lugar da secao do plano, uma vez, depois do primeiro login
	HWND g_barra, g_ouvi, g_menuDaJanela[kSecoes];
	Secao g_secao = kChave;
	bool g_aberta[kSecoes]{};  // ja perguntou como esta a ligacao
	HFONT g_fonte, g_forte;
	HBRUSH g_fundo, g_ladoPincel, g_caixa;
	int g_dpi = 96;
	int P(int a_v) { return MulDiv(a_v, g_dpi, 96); }

	// O jogo escolhe o visual: Window.look=terminal e Window.color=r,g,b. As outras cores saem dessa.
	void Veste()
	{
		g_terminal = Ini(L"Window", L"look", L"") == L"terminal";
		int r = 0, g = 0, b = 0;
		const bool tem = swscanf_s(Ini(L"Window", L"color", L"").c_str(), L"%d,%d,%d", &r, &g, &b) == 3;
		r = std::clamp(tem ? r : g_terminal ? 210 : GetRValue(COR), 0, 255);
		g = std::clamp(tem ? g : g_terminal ? 220 : GetGValue(COR), 0, 255);
		b = std::clamp(tem ? b : g_terminal ? 210 : GetBValue(COR), 0, 255);
		COR = RGB(r, g, b);
		if (g_terminal) {
			const auto parte = [&](int a_p) { return RGB(r * a_p / 100, g * a_p / 100, b * a_p / 100); };
			FUNDO = parte(5);
			LADO = parte(16);
			CAIXA = parte(13);
			BORDA = parte(45);
			TEXTO = parte(92);
			FRACO = parte(66);
			APAGADO = parte(40);
			NACOR = parte(4);
		}
	}
	// O fundo: liso, ou com as linhas de uma tela antiga.
	HBRUSH Fundo()
	{
		if (!g_terminal) {
			return CreateSolidBrush(FUNDO);
		}
		const int passo = P(3);
		std::vector<std::uint32_t> p(static_cast<std::size_t>(8 * passo));
		const auto cor = [](COLORREF a_c, int a_mais) { return (static_cast<std::uint32_t>(GetRValue(a_c) * a_mais / 10) << 16) | (static_cast<std::uint32_t>(GetGValue(a_c) * a_mais / 10) << 8) | static_cast<std::uint32_t>(GetBValue(a_c) * a_mais / 10); };
		for (std::size_t i = 0; i < p.size(); ++i) {
			p[i] = cor(FUNDO, i < 8 ? 20 : 10);
		}
		BITMAPINFO bi{};
		bi.bmiHeader = { sizeof(BITMAPINFOHEADER), 8, -passo, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
		const auto tela = GetDC(nullptr);
		const auto m = CreateCompatibleBitmap(tela, 8, passo);
		SetDIBits(tela, m, 0, static_cast<UINT>(passo), p.data(), &bi, DIB_RGB_COLORS);
		ReleaseDC(nullptr, tela);
		const auto h = CreatePatternBrush(m);
		DeleteObject(m);
		return h;
	}
	void Encaixa(HDC a_dc, HWND a_filho)  // as linhas de um texto continuam as da janela
	{
		POINT p{};
		MapWindowPoints(a_filho, GetParent(a_filho), &p, 1);
		SetBrushOrgEx(a_dc, -p.x, -p.y, nullptr);
	}
	void Moldura(HDC a_dc, const RECT& a_r, COLORREF a_cor, int a_grossa = 1)
	{
		const auto b = CreateSolidBrush(a_cor);
		auto r = a_r;
		for (int i = 0; i < a_grossa; ++i) {
			FrameRect(a_dc, &r, b);
			InflateRect(&r, -1, -1);
		}
		DeleteObject(b);
	}
	const wchar_t* g_dica = L"";  // no campo da chave, enquanto esta vazio
	LRESULT CALLBACK Campo(HWND a_w, UINT a_m, WPARAM a_wp, LPARAM a_lp, UINT_PTR, DWORD_PTR)
	{
		const auto r = DefSubclassProc(a_w, a_m, a_wp, a_lp);
		if (a_m == WM_PAINT && !GetWindowTextLengthW(a_w)) {
			const auto dc = GetDC(a_w);
			RECT q;
			GetClientRect(a_w, &q);
			q.left += P(2);
			const auto antes = SelectObject(dc, g_fonte);
			SetBkMode(dc, TRANSPARENT);
			SetTextColor(dc, FRACO);
			DrawTextW(dc, g_dica, -1, &q, DT_SINGLELINE | DT_NOPREFIX);
			SelectObject(dc, antes);
			ReleaseDC(a_w, dc);
		}
		return r;
	}
	// A caixa de escolha do Windows nao aceita cor: a parte fechada e pintada aqui.
	LRESULT CALLBACK Escolha(HWND a_w, UINT a_m, WPARAM a_wp, LPARAM a_lp, UINT_PTR, DWORD_PTR)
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
		FillRect(dc, &r, g_caixa);
		const bool foco = GetFocus() == a_w;
		Moldura(dc, r, foco ? TEXTO : BORDA, foco ? P(2) : 1);
		wchar_t t[200]{};
		GetWindowTextW(a_w, t, 200);
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, TEXTO);
		const auto antes = SelectObject(dc, g_fonte);
		RECT l{ r.left + P(10), r.top, r.right - P(32), r.bottom };
		DrawTextW(dc, t, -1, &l, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
		SelectObject(dc, antes);
		const int x = r.right - P(18), y = (r.top + r.bottom) / 2, d = P(4);
		const POINT s[]{ { x - d, y - d / 2 }, { x + d, y - d / 2 }, { x, y + d / 2 + 1 } };
		const auto b = CreateSolidBrush(TEXTO);
		const auto b0 = SelectObject(dc, b), c0 = SelectObject(dc, GetStockObject(NULL_PEN));
		Polygon(dc, s, 3);
		SelectObject(dc, b0);
		SelectObject(dc, c0);
		DeleteObject(b);
		EndPaint(a_w, &q);
		return 0;
	}

	enum Passo { kCodigo, kLigada, kErro, kEspera, kPrimeira };
	struct Noticia  // do fio da rede para a janela
	{
		Secao secao;
		int tentativa;
		std::wstring codigo, texto;
	};
	std::atomic<int> g_tentativa[kSecoes];
	std::string g_pagina;

	// Cada secao fala do seu servico, seja qual for o escolhido no jogo.
	bool Escolhido(const wchar_t* a_tipo) { return Ini(L"Model", L"kind", L"chat") == a_tipo; }
	bool UsaChave() { return !Escolhido(L"account") && !Escolhido(L"chatgpt"); }
	Modelo DoPlano() { return Escolhido(L"chatgpt") ? LeModelo() : FazModelo(false, true, chatgpt::API, "auto"); }
	Modelo DaConta() { return FazModelo(true, false, Ini(L"Account", L"url", L""), ""); }
	bool TemSecao(Secao a_s) { return a_s != kConta || (conta::LIGADA && !Ini(L"Account", L"url", L"").empty()); }

	void Escreve(HWND a_h, const std::wstring& a_t)
	{
		SetWindowTextW(a_h, a_t.c_str());
		InvalidateRect(a_h, nullptr, TRUE);
	}
	void Diz(Secao a_s, const std::wstring& a_t) { Escreve(g_parte[a_s].estado, a_t); }
	void Liga(HWND a_h, bool a_sim)
	{
		if (!a_sim && GetFocus() == a_h) {  // o teclado nao pode ficar num botao apagado
			SetFocus(g_menuDaJanela[g_secao]);
		}
		EnableWindow(a_h, a_sim);
		InvalidateRect(a_h, nullptr, TRUE);
	}

	// ------------------------------------------------------------ a chave
	void ChaveAgora(const std::wstring& a_t)
	{
		const auto& p = g_parte[kChave];
		const auto m = LeModelo();
		const bool usa = UsaChave() && m.certo && m.PrecisaChave(), tem = usa && !LeChave(m).empty();
		Escreve(p.explica, usa ? (L"Key for " + m.onde.host + L", the service chosen in the game's menu. It stays in this PC's Windows Credential Manager and is sent only to that address.").c_str() : L"A key from your own account at an AI service. It stays in this PC's Windows Credential Manager and is sent only to that service.");
		Liga(p.campo, usa);
		Liga(p.um, usa);
		Liga(p.dois, tem);
		Liga(p.tres, tem);
		g_dica = !usa ? L"" : tem ? L"A key is saved. Paste a new one to replace it." : L"Paste your API key here";
		InvalidateRect(p.campo, nullptr, TRUE);
		Diz(kChave, !a_t.empty() ? a_t : usa ? L"" : !UsaChave() ? L"The service chosen in the game's menu does not use a key. Choose one that does, then come back." : !m.certo ? L"The address of the service is not valid. Fix it in the game's menu." : L"The model chosen in the game's menu runs on your PC and needs no key.");
	}
	void SalvaChave()
	{
		wchar_t b[512]{};
		GetWindowTextW(g_parte[kChave].campo, b, 512);
		std::wstring k;
		for (const wchar_t c : std::wstring_view(b)) {
			if (c > L' ' && c < 0x7F) {
				k += c;  // sem espacos nem quebras coladas junto
			}
		}
		SecureZeroMemory(b, sizeof(b));
		if (k.size() < 8) {
			ChaveAgora(L"That does not look like an API key.");
		} else {
			const bool ok = GuardaChave(LeModelo(), k);
			SetWindowTextW(g_parte[kChave].campo, L"");
			ChaveAgora(ok ? L"Saved in the Windows Credential Manager. Press Test to check it." : L"Windows could not save the key.");
		}
		SecureZeroMemory(k.data(), k.size() * sizeof(wchar_t));
	}
	void TestaChave(HWND a_w)
	{
		Liga(g_parte[kChave].dois, false);
		Diz(kChave, L"Testing...");
		std::thread([a_w, esta = ++g_tentativa[kChave]] {
			const auto m = LeModelo();
			custo::Uso uso;
			const auto c = Conversa(m, m.onde, Pedido(m, R"({"role":"user","content":"Say OK."})", 16), 20000, uso, [](const formato::Pedaco&) {}, [] { return true; });
			PostMessageW(a_w, WM_TESTADO, static_cast<WPARAM>(esta), c);
		}).detach();
	}

	// ------------------------------------------------------------ a conta: mostra um codigo, abre a pagina onde o jogador o confirma, e espera
	void ContaAgora(const std::wstring& a_t)
	{
		const auto& p = g_parte[kConta];
		const auto m = DaConta();
		const bool tem = m.certo && Ligado(m);
		Escreve(p.explica, (L"You confirm a code on " + m.onde.host + L", with your own account. This PC keeps only a connection you can cancel there at any time.").c_str());
		SetWindowTextW(p.um, tem ? L"Connect again" : L"Connect");
		Liga(p.um, m.certo);
		Liga(p.dois, !g_pagina.empty());
		Liga(p.tres, tem);
		Diz(kConta, a_t);
	}
	bool AbreNavegador() { return Ini(L"Key", L"openPage", L"1") == L"1"; }
	void AbrePagina()
	{
		if (!g_pagina.empty() && AbreNavegador()) {
			ShellExecuteW(nullptr, L"open", W(g_pagina).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		}
	}
	std::wstring Saldo(const Modelo& a_m, int& a_codigo)
	{
		conta::Cota c;
		if (!VeCota(a_m, c, &a_codigo)) {
			return {};
		}
		return L"Connected. " + std::to_wstring(c.Resta()) + L" of " + std::to_wstring(c.total) + L" replies left" + (c.renova.empty() ? L"." : L". They renew on " + W(c.renova) + L".");
	}
	void LigaConta(HWND a_w, int a_esta)
	{
		const auto diz = [&](Passo p, std::wstring c, std::wstring t) {
			const auto n = new Noticia{ kConta, a_esta, std::move(c), std::move(t) };
			if (!PostMessageW(a_w, WM_NOTICIA, p, reinterpret_cast<LPARAM>(n))) {
				delete n;
			}
		};
		const auto m = DaConta();
		const auto onde = U8(m.onde.host);
		const auto manda = [&](const wchar_t* a_c, const std::string& a_b, std::string& a_r) {
			a_r.clear();
			return Pede(m.Em(a_c), L"POST", L"Content-Type: application/json\r\n", a_b, 15000, [&](int, std::string_view p) {
				a_r += p;
				return a_r.size() < 20000;
			});
		};
		std::string r;
		int c = manda(L"/connect", "{\"device\":" + json::Aspas(conta::Ate(U8(Ini(L"Account", L"device", L"AI Companion Framework")), 60)) + "}", r);
		conta::Pedida p;
		if (c != 200 || !conta::LePedida(r, m.Origem(), p)) {
			return diz(kErro, {}, W(conta::Explica(c == 200 ? 500 : c, onde)));
		}
		diz(kCodigo, W(p.codigo), W(p.pagina));
		for (const auto fim = GetTickCount64() + static_cast<std::uint64_t>(p.dura) * 1000; GetTickCount64() < fim;) {
			Sleep(static_cast<DWORD>(p.espera) * 1000);
			if (a_esta != g_tentativa[kConta]) {
				return;
			}
			c = manda(L"/connect/key", "{\"deviceCode\":" + json::Aspas(p.segredo) + "}", r);
			json::Valor v;
			if (c == 200 && json::Leitor(r).Le(v) && v["state"].texto == "connected") {
				auto k = W(v["key"].texto);
				const bool ok = conta::ChaveCerta(v["key"].texto) && GuardaChave(m, k);
				SecureZeroMemory(k.data(), k.size() * sizeof(wchar_t));
				SecureZeroMemory(r.data(), r.size());
				if (!ok) {
					return diz(kErro, {}, L"Windows could not save the connection.");
				}
				auto s = Saldo(m, c);
				return diz(kLigada, {}, s.empty() ? W(conta::Explica(c, onde)) : s + L" You can close this window and play.");
			}
			if (c == 410 || c == 400) {
				break;
			}
			// sem rede por um instante, ou cheio: o codigo ainda vale
		}
		diz(kErro, {}, W(conta::Explica(410, onde)));
	}

	// ------------------------------------------------------------ o plano do ChatGPT: a pessoa entra na pagina da OpenAI, no navegador dela, e a resposta volta para este PC
	void PlanoTela(const std::wstring& a_t)
	{
		const auto& p = g_parte[kPlano];
		const auto m = DoPlano();
		Liga(p.um, m.certo);
		Liga(p.dois, true);
		Liga(p.tres, Ligado(m));
		Diz(kPlano, a_t);
	}
	struct Escuta  // so daqui de dentro, e so enquanto se espera a volta do navegador
	{
		SOCKET s{ INVALID_SOCKET };
		int porta{ 0 };
		bool Abre(int a_p)
		{
			s = socket(AF_INET, SOCK_STREAM, 0);
			const BOOL so = TRUE;
			setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&so), sizeof(so));
			sockaddr_in a{};
			a.sin_family = AF_INET;
			a.sin_port = htons(static_cast<u_short>(a_p));
			a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			int n = sizeof(a);
			if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) || listen(s, 4) || getsockname(s, reinterpret_cast<sockaddr*>(&a), &n)) {
				Larga();
				return false;
			}
			porta = ntohs(a.sin_port);
			return true;
		}
		void Larga()
		{
			if (s != INVALID_SOCKET) {
				closesocket(std::exchange(s, INVALID_SOCKET));
			}
		}
		// Espera um pedido. Devolve o que vem depois de /auth/callback?, se for ele; os outros levam um 404.
		bool Um(std::string& a_busca, const std::function<const char*(const std::string&)>& a_responde)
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
			const DWORD espera = 3000;
			setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&espera), sizeof(espera));
			std::string r;
			char b[4096];
			while (r.size() < 32000 && r.find("\r\n\r\n") == r.npos) {
				const int n = recv(c, b, sizeof(b), 0);
				if (n <= 0) {
					break;
				}
				r.append(b, static_cast<std::size_t>(n));
			}
			constexpr std::string_view MEU = "GET /auth/callback?";
			const bool meu = r.starts_with(MEU);
			const char* dito = nullptr;
			if (meu) {
				a_busca = r.substr(MEU.size(), r.find_first_of(" \r\n", MEU.size()) - MEU.size());
				dito = a_responde(a_busca);
			}
			const auto pagina = "<!doctype html><meta charset=utf-8><title>AI Companion</title><p style=\"font:18px Segoe UI,sans-serif;margin:3em\">" + std::string(dito ? dito : "Nothing here.");
			const auto tudo = std::string(dito ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found") + "\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\nContent-Length: " + std::to_string(pagina.size()) + "\r\n\r\n" + pagina;
			send(c, tudo.data(), static_cast<int>(tudo.size()), 0);
			shutdown(c, SD_SEND);
			while (recv(c, b, sizeof(b), 0) > 0) {
			}
			closesocket(c);
			return dito != nullptr;
		}
		~Escuta() { Larga(); }
	};

	std::wstring PlanoAgora(int& a_codigo)
	{
		auto m = DoPlano();
		a_codigo = Completa(m);
		return a_codigo != 200 ? W(Explica(a_codigo, true)) : L"Using ChatGPT plan. Model: " + W(m.nome) + L"." + (Escolhido(L"chatgpt") ? L"" : L" To talk through it, also choose ChatGPT plan as the service in the game's menu.");
	}

	void LigaPlano(HWND a_w, int a_esta)
	{
		const auto diz = [&](Passo p, const std::wstring& t) {
			const auto n = new Noticia{ kPlano, a_esta, {}, t };
			if (!PostMessageW(a_w, WM_NOTICIA, p, reinterpret_cast<LPARAM>(n))) {
				delete n;
			}
		};
		WSADATA d;
		Escuta e;
		chatgpt::Tentativa v;
		auto c = chatgpt::Abre(CofreDoPlano());
		if (c.pc.empty()) {  // guardado antes do primeiro login, para ser sempre o mesmo
			c.pc = chatgpt::NovoPc();
			if (c.pc.empty() || !chatgpt::Guarda(CofreDoPlano(), c)) {
				return diz(kErro, L"Windows could not save the connection.");
			}
		}
		if (WSAStartup(MAKEWORD(2, 2), &d) || (!e.Abre(1455) && !e.Abre(0)) || !chatgpt::Comeca(v, e.porta)) {
			return diz(kErro, L"This PC could not wait for the answer of the browser. Try again.");
		}
		const auto emissor = Emissor();
		const auto url = chatgpt::Login(emissor, c, v);
		diz(kEspera, L"Sign in on the OpenAI page that opened in your browser. Waiting...");
		if (emissor == chatgpt::EMISSOR) {
			ShellExecuteW(nullptr, L"open", W(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		} else {  // nas provas nao ha navegador
			std::string r;
			PedeForma(url, {}, r);
		}
		std::string busca;
		bool veio = false;
		for (const auto fim = GetTickCount64() + 10 * 60 * 1000; !veio && GetTickCount64() < fim;) {
			if (a_esta != g_tentativa[kPlano]) {
				return;
			}
			veio = e.Um(busca, [&](const std::string& q) -> const char* {
				return chatgpt::DaBusca(q, "state") != v.estado ? nullptr : chatgpt::DaBusca(q, "error").empty() ? "Thank you. You can close this page and go back to the AI Companion window." : "Nothing was connected. You can close this page.";
			});
		}
		e.Larga();
		if (!veio) {
			return diz(kErro, L"No answer came from the browser. Try again.");
		}
		if (!chatgpt::DaBusca(busca, "error").empty()) {
			return diz(kErro, L"You did not allow it, so nothing was connected.");
		}
		const auto cliente = chatgpt::DaBusca(busca, "client_id");
		const auto codigo = chatgpt::DaBusca(busca, "code");
		const bool outro = !c.cliente.empty() && !cliente.empty() && cliente != c.cliente;
		if (codigo.empty() || outro || cliente == chatgpt::NOVO || (cliente.empty() && c.cliente.empty())) {
			return diz(kErro, L"The answer of the OpenAI page was not complete. Try again.");
		}
		auto novo = c;
		novo.Sai();
		novo.cliente = cliente.empty() ? c.cliente : cliente;
		std::string r, chaves;
		bool pode = false;
		const auto agora = static_cast<long long>(time(nullptr));
		int k = PedeForma(emissor + "/api/accounts/oauth/token", "grant_type=authorization_code&client_id=" + chatgpt::Url(novo.cliente) + "&code=" + chatgpt::Url(codigo) + "&code_verifier=" + v.prova + "&redirect_uri=" + chatgpt::Url(v.volta) + "&resource=" + chatgpt::Url(chatgpt::RECURSO), r);
		const bool trocou = k == 200 && chatgpt::LeTroca(r, agora, novo, pode) && !novo.renova.empty();
		SecureZeroMemory(r.data(), r.size());
		if (!trocou) {
			return diz(kErro, k == 0 || k == -1 ? L"Could not reach OpenAI. Check your connection." : L"OpenAI did not finish the login. Try again.");
		}
		k = PedeForma(emissor + "/.well-known/jwks.json", {}, chaves);
		const auto quem = chatgpt::Confere(novo.id, chaves, emissor, novo.cliente, v.unico, agora);
		if (quem.empty()) {
			return diz(kErro, L"The login could not be checked, so nothing was connected. Try again.");
		}
		const SoUm um;
		if (!c.quem.empty() && c.quem != quem) {  // outra conta pede outro registro
			chatgpt::Conta limpo;
			limpo.pc = c.pc;
			chatgpt::Guarda(CofreDoPlano(), limpo);
			return diz(kErro, L"That is a different ChatGPT account. Press Continue with ChatGPT once more to use it.");
		}
		const bool primeira = c.quem.empty();
		novo.quem = quem;
		if (!pode) {
			novo.Sai();
			novo.quem.clear();  // o primeiro login de verdade ainda esta por vir
		}
		if (!chatgpt::Guarda(CofreDoPlano(), novo)) {
			return diz(kErro, L"Windows could not save the connection.");
		}
		if (!pode) {
			return diz(kErro, L"You signed in, but did not allow the use of your plan. Try again and allow it, or choose a service with an API key.");
		}
		{
			std::scoped_lock l(g_doPlanoTrava);
			g_doPlano.clear();
		}
		diz(primeira ? kPrimeira : kLigada, PlanoAgora(k) + (k == 200 ? L" You can close this window and play." : L""));
	}

	void DesligaPlano(HWND a_w, int a_esta)
	{
		const SoUm um;
		auto c = chatgpt::Abre(CofreDoPlano());
		int k = 200;
		for (int i = 0; i < 3 && c.Ligada(); ++i) {
			std::string r;
			k = PedeForma(Emissor() + "/api/accounts/oauth/revoke", "token=" + chatgpt::Url(c.renova) + "&token_type_hint=refresh_token&client_id=" + chatgpt::Url(c.cliente), r);
			if (k == 200 || (k >= 400 && k < 500)) {
				break;
			}
			Sleep(500U << i);
		}
		c.Sai();
		chatgpt::Guarda(CofreDoPlano(), c);
		const auto n = new Noticia{ kPlano, a_esta, {}, k == 200 ? L"Disconnected." : L"Disconnected on this PC, but OpenAI did not confirm it. To be sure, disconnect this app in your ChatGPT settings." };
		if (!PostMessageW(a_w, WM_NOTICIA, kLigada, reinterpret_cast<LPARAM>(n))) {
			delete n;
		}
	}

#include "janela_microfone.h"

	// ------------------------------------------------------------ a janela
	void Mostra(HWND a_w, Secao a_s)
	{
		if (g_secao == kMicrofone && a_s != kMicrofone) {
			ParaTeste(true);  // o microfone nunca fica aberto fora da vista
		}
		g_secao = TemSecao(a_s) ? a_s : kChave;
		for (const auto h : g_boasVindas) {
			ShowWindow(h, SW_HIDE);
		}
		for (int i = 0; i < kSecoes; ++i) {
			for (const auto h : g_parte[i].todos) {
				ShowWindow(h, i == g_secao ? SW_SHOW : SW_HIDE);
			}
			ShowWindow(g_menuDaJanela[i], TemSecao(static_cast<Secao>(i)) ? SW_SHOW : SW_HIDE);
			InvalidateRect(g_menuDaJanela[i], nullptr, TRUE);
		}
		InvalidateRect(a_w, nullptr, TRUE);
		if (std::exchange(g_aberta[g_secao], true)) {
			return;
		}
		if (g_secao == kChave) {
			ChaveAgora({});
		} else if (g_secao == kMicrofone) {
			MicrofoneAgora();
		} else {
			const auto s = g_secao;
			const auto m = s == kPlano ? DoPlano() : DaConta();
			const bool tem = m.certo && Ligado(m);
			(s == kPlano ? PlanoTela : ContaAgora)(!m.certo ? L"The address of the service is not valid." : tem ? L"Checking..." : L"Not connected yet.");
			if (tem) {
				std::thread([a_w, s, m, esta = ++g_tentativa[s]] {
					int k = 0;
					auto t = s == kPlano ? PlanoAgora(k) : Saldo(m, k);
					const auto n = new Noticia{ s, esta, {}, t.empty() ? W(conta::Explica(k, U8(m.onde.host))) : t };
					if (!PostMessageW(a_w, WM_NOTICIA, kLigada, reinterpret_cast<LPARAM>(n))) {
						delete n;
					}
				}).detach();
			}
		}
	}

	// "key", "plan", "account", "microphone"; "service" = a do servico escolhido no jogo.
	Secao Qual(std::wstring_view a_n)
	{
		return a_n == L"microphone" ? kMicrofone : a_n == L"plan" || (a_n == L"service" && Escolhido(L"chatgpt")) ? kPlano : a_n == L"account" || (a_n == L"service" && Escolhido(L"account")) ? kConta : kChave;
	}

	// O pedido do jogo: a secao na primeira linha, os ajustes de agora nas outras.
	void Atende(HWND a_w, const std::wstring& a_t)
	{
		const auto i = a_t.find(L'\n');
		std::map<std::wstring, std::wstring> novo;
		for (auto& [k, v] : Linhas(U8(i == a_t.npos ? L"" : a_t.substr(i + 1)))) {
			novo[k] = std::move(v);
		}
		bool mudou = false;
		{
			std::scoped_lock l(g_menuTrava);
			mudou = novo != g_menu;
			g_menu = std::move(novo);
		}
		if (mudou) {
			std::fill(std::begin(g_aberta), std::end(g_aberta), false);
		}
		SetWindowTextW(a_w, Ini(L"Window", L"title", L"AI Companion Framework").c_str());
		InvalidateRect(a_w, nullptr, TRUE);
		Mostra(a_w, Qual(std::wstring_view(a_t).substr(0, i)));
	}

	void Aperta(HWND a_w, Secao a_s, int a_n, int a_aviso)
	{
		if (a_n == ENTENDI) {
			return Mostra(a_w, kPlano);
		}
		if (a_s == kMicrofone) {
			return ApertaMicrofone(a_w, a_n, a_aviso);
		}
		if (a_n == CAMPO && a_aviso == EN_CHANGE) {
			InvalidateRect(g_parte[a_s].campo, nullptr, TRUE);
		}
		if (a_n > TRES) {
			return;
		}
		if (a_s == kChave) {
			if (a_n == UM) {
				SalvaChave();
			} else if (a_n == DOIS) {
				TestaChave(a_w);
			} else {
				CredDeleteW(LeModelo().Cofre().c_str(), CRED_TYPE_GENERIC, 0);
				ChaveAgora(L"Key removed from this PC.");
			}
		} else if (a_s == kPlano) {
			if (a_n == UM) {
				PlanoTela(L"Opening your browser...");
				std::thread(LigaPlano, a_w, ++g_tentativa[kPlano]).detach();
			} else if (a_n == TRES) {
				Liga(g_parte[kPlano].tres, false);
				Diz(kPlano, L"Disconnecting...");
				std::thread(DesligaPlano, a_w, ++g_tentativa[kPlano]).detach();
			} else if (AbreNavegador()) {
				ShellExecuteW(nullptr, L"open", chatgpt::GASTO, nullptr, nullptr, SW_SHOWNORMAL);
			}
		} else if (a_n == DOIS) {
			AbrePagina();
		} else {
			const int esta = ++g_tentativa[kConta];
			g_pagina.clear();
			Escreve(g_parte[kConta].codigo, L"");
			if (a_n == UM) {
				ContaAgora(L"Asking for a code...");
				std::thread(LigaConta, a_w, esta).detach();
			} else {
				CredDeleteW(DaConta().Cofre().c_str(), CRED_TYPE_GENERIC, 0);
				ContaAgora(L"Disconnected on this PC. To cancel it on your account too, open " + DaConta().onde.host + L"/games.");
			}
		}
	}

	void PintaTerminal(const DRAWITEMSTRUCT& a_d, bool a_menu, bool a_aqui, bool a_forte)
	{
		const auto dc = a_d.hDC;
		auto r = a_d.rcItem;
		const bool apagado = a_d.itemState & ODS_DISABLED, fundo = a_d.itemState & ODS_SELECTED, foco = (a_d.itemState & ODS_FOCUS) && !(a_d.itemState & ODS_NOFOCUSRECT);
		Encaixa(dc, a_d.hwndItem);
		FillRect(dc, &r, g_fundo);
		wchar_t t[80]{};
		GetWindowTextW(a_d.hwndItem, t, 80);
		CharUpperW(t);
		SetBkMode(dc, TRANSPARENT);
		const auto antes = SelectObject(dc, a_menu ? g_forte : g_fonte);
		if (a_menu) {  // a linha de baixo abre em volta da secao aberta
			const auto b = CreateSolidBrush(TEXTO);
			const int g = P(2), base = r.bottom - g, topo = r.top + P(10);
			const auto traco = [&](int x0, int y0, int x1, int y1) { const RECT l{ x0, y0, x1, y1 }; FillRect(dc, &l, b); };
			if (a_aqui) {
				traco(r.left, topo, r.left + g, r.bottom);
				traco(r.right - g, topo, r.right, r.bottom);
				traco(r.left, topo, r.left + P(9), topo + g);
				traco(r.right - P(9), topo, r.right, topo + g);
			} else {
				traco(r.left, base, r.right, r.bottom);
			}
			DeleteObject(b);
			SetTextColor(dc, a_aqui || foco ? TEXTO : FRACO);
			r.bottom -= P(4);
			DrawTextW(dc, t, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
			if (foco) {
				RECT m{ r.left + P(8), r.top + P(5), r.right - P(8), r.bottom - P(4) };
				DrawTextW(dc, t, -1, &m, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
				const int l = m.right - m.left, x = (r.left + r.right - l) / 2, y = (r.top + r.bottom + m.bottom - m.top) / 2;
				const auto c = CreateSolidBrush(TEXTO);
				const RECT s{ x, y, x + l, y + P(1) };
				FillRect(dc, &s, c);
				DeleteObject(c);
			}
		} else {
			const auto b = CreateSolidBrush(a_forte ? (fundo ? TEXTO : COR) : fundo ? BORDA : CAIXA);
			if (!apagado) {
				FillRect(dc, &r, b);
			}
			DeleteObject(b);
			Moldura(dc, r, apagado ? APAGADO : a_forte ? COR : BORDA);
			if (foco) {
				RECT m = r;
				InflateRect(&m, -P(3), -P(3));
				Moldura(dc, m, a_forte ? NACOR : TEXTO);
			}
			SetTextColor(dc, apagado ? APAGADO : a_forte ? NACOR : TEXTO);
			DrawTextW(dc, t, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
		}
		SelectObject(dc, antes);
	}

	void Pinta(const DRAWITEMSTRUCT& a_d)
	{
		const int id = static_cast<int>(a_d.CtlID);
		const bool menu = id >= MENU, aqui = menu && id - MENU == g_secao, apagado = a_d.itemState & ODS_DISABLED, fundo = a_d.itemState & ODS_SELECTED;
		const bool forte = !menu && (id % 100 == UM || id % 100 == ENTENDI) && !apagado;
		auto r = a_d.rcItem;
		if (a_d.CtlType == ODT_COMBOBOX) {  // um nome da lista aberta
			if (a_d.itemID != static_cast<UINT>(-1)) {
				const bool este = a_d.itemState & ODS_SELECTED;
				const auto b = CreateSolidBrush(este ? COR : CAIXA);
				FillRect(a_d.hDC, &r, b);
				DeleteObject(b);
				std::wstring t(static_cast<std::size_t>(SendMessageW(a_d.hwndItem, CB_GETLBTEXTLEN, a_d.itemID, 0)) + 1, L'\0');
				SendMessageW(a_d.hwndItem, CB_GETLBTEXT, a_d.itemID, reinterpret_cast<LPARAM>(t.data()));
				SetBkMode(a_d.hDC, TRANSPARENT);
				SetTextColor(a_d.hDC, este ? NACOR : TEXTO);
				r.left += P(10);
				DrawTextW(a_d.hDC, t.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
			}
			return;
		}
		if (g_terminal) {
			return PintaTerminal(a_d, menu, aqui, forte);
		}
		FillRect(a_d.hDC, &r, menu ? g_ladoPincel : g_fundo);
		const auto cor = menu ? (aqui ? CAIXA : LADO) : forte ? COR : fundo ? BORDA : CAIXA;
		const auto b = CreateSolidBrush(cor);
		const bool foco = (a_d.itemState & ODS_FOCUS) && !(a_d.itemState & ODS_NOFOCUSRECT);
		const auto c = CreatePen(PS_SOLID, foco ? P(2) : 1, foco ? TEXTO : menu || forte ? cor : apagado ? CAIXA : BORDA);
		const auto b0 = SelectObject(a_d.hDC, b), c0 = SelectObject(a_d.hDC, c), f0 = SelectObject(a_d.hDC, g_fonte);
		RoundRect(a_d.hDC, r.left + (foco ? 1 : 0), r.top + (foco ? 1 : 0), r.right, r.bottom, P(8), P(8));
		if (aqui) {
			RECT t{ r.left + P(4), r.top + P(9), r.left + P(7), r.bottom - P(9) };
			const auto x = CreateSolidBrush(COR);
			FillRect(a_d.hDC, &t, x);
			DeleteObject(x);
		}
		wchar_t t[80]{};
		GetWindowTextW(a_d.hwndItem, t, 80);
		SetBkMode(a_d.hDC, TRANSPARENT);
		SetTextColor(a_d.hDC, apagado ? APAGADO : forte ? NACOR : menu && !aqui ? FRACO : TEXTO);
		r.left += menu ? P(18) : 0;
		DrawTextW(a_d.hDC, t, -1, &r, DT_SINGLELINE | DT_VCENTER | (menu ? DT_LEFT : DT_CENTER) | DT_NOPREFIX);
		SelectObject(a_d.hDC, b0);
		SelectObject(a_d.hDC, c0);
		SelectObject(a_d.hDC, f0);
		DeleteObject(b);
		DeleteObject(c);
	}

	// Um balao de fala, desenhado aqui: sem isto o Windows mostra o icone de um programa qualquer.
	HICON Icone(int a_l)
	{
		const auto tela = GetDC(nullptr);
		BITMAPINFO bi{};
		bi.bmiHeader = { sizeof(BITMAPINFOHEADER), a_l, -a_l, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
		std::uint32_t* p = nullptr;
		const auto cor = CreateDIBSection(tela, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&p), nullptr, 0);
		const auto mascara = CreateBitmap(a_l, a_l, 1, 1, nullptr);
		ReleaseDC(nullptr, tela);
		HICON h = nullptr;
		if (cor && mascara && p) {
			for (int y = 0; y < a_l; ++y) {
				for (int x = 0; x < a_l; ++x) {
					int dentro = 0, ponto = 0;
					for (int k = 0; k < 16; ++k) {  // 16 amostras por ponto, para a borda sair lisa
						const double u = (x + (k % 4 + 0.5) / 4) / a_l, v = (y + (k / 4 + 0.5) / 4) / a_l;
						const double dx = std::max({ 0.24 - u, u - 0.76, 0.0 }), dy = std::max({ 0.28 - v, v - 0.56, 0.0 });
						const bool rabo = v >= 0.7 && v <= 0.95 && u >= 0.26 && u <= 0.26 + (0.95 - v);
						dentro += dx * dx + dy * dy <= 0.19 * 0.19 || rabo;
						for (const double c : { 0.29, 0.5, 0.71 }) {
							ponto += (u - c) * (u - c) + (v - 0.42) * (v - 0.42) <= 0.065 * 0.065;
						}
					}
					const auto canal = [&](int a_a, int a_b) { return static_cast<std::uint32_t>((a_a * (dentro - ponto) + a_b * ponto) / 16); };
					p[y * a_l + x] = dentro ? (static_cast<std::uint32_t>(dentro * 255 / 16) << 24) | (canal(GetRValue(COR), 22) << 16) | (canal(GetGValue(COR), 24) << 8) | canal(GetBValue(COR), 27) : 0;
				}
			}
			ICONINFO i{ TRUE, 0, 0, mascara, cor };
			h = CreateIconIndirect(&i);
		}
		DeleteObject(cor);
		DeleteObject(mascara);
		return h;
	}

	LRESULT CALLBACK Janela(HWND a_w, UINT a_m, WPARAM a_wp, LPARAM a_lp)
	{
		switch (a_m) {
		case WM_COMMAND:
			{
				const int id = LOWORD(a_wp);
				if (id == IDCANCEL) {
					DestroyWindow(a_w);
				} else if (id == IDOK) {  // Enter: o botao em que o teclado esta, ou o principal da secao
					const auto f = GetFocus();
					const int n = f ? GetDlgCtrlID(f) : 0;
					const bool botao = f && (GetWindowLongPtrW(f, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW && n % 100 != CAMPO;
					const auto alvo = botao ? f : g_parte[g_secao].um;
					if (IsWindowEnabled(alvo) && IsWindowVisible(alvo)) {
						SendMessageW(a_w, WM_COMMAND, static_cast<WPARAM>(GetDlgCtrlID(alvo)), reinterpret_cast<LPARAM>(alvo));
					}
				} else if (id >= MENU && id < MENU + kSecoes) {
					Mostra(a_w, static_cast<Secao>(id - MENU));
				} else if (id >= 100 && id / 100 <= kSecoes) {
					Aperta(a_w, static_cast<Secao>(id / 100 - 1), id % 100, HIWORD(a_wp));
				}
				return 0;
			}
		case WM_TESTADO:
			if (static_cast<int>(a_wp) == g_tentativa[kChave]) {
				ChaveAgora(a_lp == 200 ? L"It works. You can close this window and play." : W(Explica(static_cast<int>(a_lp))));
			}
			return 0;
		case WM_NOTICIA:
			{
				const std::unique_ptr<Noticia> n(reinterpret_cast<Noticia*>(a_lp));
				if (n->tentativa != g_tentativa[n->secao]) {
					return 0;
				}
				if (n->secao == kPlano) {
					PlanoTela(n->texto);
					if (a_wp == kPrimeira) {
						Mostra(a_w, kPlano);
						for (const auto h : g_parte[kPlano].todos) {
							ShowWindow(h, SW_HIDE);
						}
						for (const auto h : g_boasVindas) {
							ShowWindow(h, SW_SHOW);
						}
						SetFocus(g_boasVindas.back());
					}
				} else {
					g_pagina = a_wp == kCodigo ? U8(n->texto) : std::string{};
					Escreve(g_parte[kConta].codigo, n->codigo.c_str());
					ContaAgora(a_wp == kCodigo ? L"Check that the page shows this same code, then confirm it there. Waiting..." : n->texto);
					if (a_wp == kCodigo) {
						AbrePagina();
					}
				}
				if (a_wp != kCodigo && a_wp != kEspera && GetForegroundWindow() != a_w) {
					FlashWindow(a_w, TRUE);  // a pessoa ainda esta no navegador
				}
				return 0;
			}
		case WM_NIVEL:
			NivelDoMicrofone(static_cast<int>(a_wp), static_cast<int>(a_lp));
			return 0;
		case WM_OUVIU:
			Ouviu(std::unique_ptr<Resultado>(reinterpret_cast<Resultado*>(a_lp)));
			return 0;
		case WM_COPYDATA:  // o jogo pediu outra secao, e a janela ja estava aberta
			{
				const auto& d = *reinterpret_cast<const COPYDATASTRUCT*>(a_lp);
				if (d.dwData != PEDIDO || d.cbData > 32000 || d.cbData % sizeof(wchar_t)) {
					return FALSE;
				}
				ReplyMessage(TRUE);
				Atende(a_w, std::wstring(static_cast<const wchar_t*>(d.lpData), d.cbData / sizeof(wchar_t)));
				ShowWindow(a_w, SW_RESTORE);
				SetForegroundWindow(a_w);
				return TRUE;
			}
		case WM_DRAWITEM:
			Pinta(*reinterpret_cast<const DRAWITEMSTRUCT*>(a_lp));
			return TRUE;
		case WM_PAINT:
			{
				PAINTSTRUCT q;
				const auto dc = BeginPaint(a_w, &q);
				RECT r;
				GetClientRect(a_w, &r);
				FillRect(dc, &r, g_fundo);
				if (const auto c = g_parte[kChave].campo; IsWindowVisible(c)) {
					RECT m;
					GetWindowRect(c, &m);
					MapWindowPoints(nullptr, a_w, reinterpret_cast<POINT*>(&m), 2);
					InflateRect(&m, P(8), P(6));
					FillRect(dc, &m, g_caixa);
					Moldura(dc, m, IsWindowEnabled(c) ? BORDA : APAGADO);
				}
				if (g_terminal) {
					const auto linha = CreateSolidBrush(TEXTO);
					const int y = P(18) + P(38);
					const RECT a{ 0, y - P(2), P(32), y }, b{ P(32 + 472), y - P(2), r.right, y };
					FillRect(dc, &a, linha);
					FillRect(dc, &b, linha);
					DeleteObject(linha);
					RECT t{ P(12), r.bottom - P(38), r.right - P(12), r.bottom - P(10) };
					FillRect(dc, &t, g_ladoPincel);
					InflateRect(&t, -P(12), 0);
					auto nome = Ini(L"Window", L"title", L"AI Companion Framework");
					CharUpperW(nome.data());
					SetBkMode(dc, TRANSPARENT);
					SetTextColor(dc, TEXTO);
					const auto antes = SelectObject(dc, g_fonte);
					DrawTextW(dc, nome.c_str(), -1, &t, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
					SetTextColor(dc, FRACO);
					DrawTextW(dc, L"OPENED FROM THE GAME'S MENU", -1, &t, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
					SelectObject(dc, antes);
					EndPaint(a_w, &q);
					return 0;
				}
				r.right = P(196);
				FillRect(dc, &r, g_ladoPincel);
				SetBkMode(dc, TRANSPARENT);
				SetTextColor(dc, TEXTO);
				const auto antes = SelectObject(dc, g_forte);
				RECT t{ P(18), P(18), P(184), P(74) };
				DrawTextW(dc, Ini(L"Window", L"title", L"AI Companion Framework").c_str(), -1, &t, DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
				SelectObject(dc, g_fonte);
				SetTextColor(dc, FRACO);
				t = { P(18), r.bottom - P(56), P(184), r.bottom - P(12) };
				DrawTextW(dc, L"Part of the mod. Opened from the game's menu.", -1, &t, DT_WORDBREAK | DT_NOPREFIX);
				SelectObject(dc, antes);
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
				const bool caixa = a_m != WM_CTLCOLORSTATIC || h == g_parte[kChave].campo;  // um campo apagado pede a cor como se fosse texto
				const bool fraco = std::any_of(std::begin(g_parte), std::end(g_parte), [&](const Parte& p) { return p.explica == h; });
				SetTextColor(dc, fraco ? FRACO : TEXTO);
				if (g_terminal && !caixa) {
					SetBkMode(dc, TRANSPARENT);
					Encaixa(dc, h);
					return reinterpret_cast<LRESULT>(g_fundo);
				}
				SetBkColor(dc, caixa ? CAIXA : FUNDO);  // o texto muda no lugar: o fundo tem de apagar o anterior
				return reinterpret_cast<LRESULT>(caixa ? g_caixa : g_fundo);
			}
		case WM_DESTROY:
			ParaTeste(true);
			PlaySoundW(nullptr, nullptr, 0);
			PostQuitMessage(0);
			return 0;
		default:
			return DefWindowProcW(a_w, a_m, a_wp, a_lp);
		}
	}

	int AbreJanela(HINSTANCE a_i, const std::wstring& a_pedido)
	{
		SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
		// Uma por pasta de dados: a de outro jogo e outra janela.
		const auto classe = L"AICompanionFramework-" + std::to_wstring(std::hash<std::wstring>{}(g_pessoal.wstring()));
		const auto uma = CreateMutexW(nullptr, FALSE, (L"Local\\" + classe).c_str());
		WaitForSingleObject(uma, 5000);  // dois pedidos juntos: o segundo espera a janela do primeiro
		if (const auto ja = FindWindowW(classe.c_str(), nullptr)) {
			DWORD quem = 0;
			GetWindowThreadProcessId(ja, &quem);
			AllowSetForegroundWindow(quem);
			COPYDATASTRUCT d{ PEDIDO, static_cast<DWORD>(a_pedido.size() * sizeof(wchar_t)), const_cast<wchar_t*>(a_pedido.data()) };
			DWORD_PTR ok = 0;
			if (SendMessageTimeoutW(ja, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&d), SMTO_ABORTIFHUNG, 5000, &ok) && ok) {
				ReleaseMutex(uma);
				return 0;
			}
		}
		WSADATA d;
		WSAStartup(MAKEWORD(2, 2), &d);
		CriaGrupo();
		const INITCOMMONCONTROLSEX cc{ sizeof(cc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
		InitCommonControlsEx(&cc);
		g_dpi = static_cast<int>(GetDpiForSystem());
		{  // o visual vem no pedido, e fica o mesmo ate fechar
			std::scoped_lock l(g_menuTrava);
			const auto i = a_pedido.find(L'\n');
			g_menu.clear();
			for (auto& [k, v] : Linhas(U8(i == a_pedido.npos ? L"" : a_pedido.substr(i + 1)))) {
				g_menu[k] = std::move(v);
			}
		}
		Veste();
		g_fundo = Fundo();
		g_ladoPincel = CreateSolidBrush(LADO);
		g_caixa = CreateSolidBrush(CAIXA);
		const auto letra = [](int a_t, int a_peso, const wchar_t* a_f) { return CreateFontW(-P(a_t), 0, 0, 0, a_peso, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, a_f); };
		const auto* tipo = g_terminal ? L"Bahnschrift SemiCondensed" : L"Segoe UI";
		g_fonte = letra(g_terminal ? 16 : 14, FW_NORMAL, tipo);
		g_forte = letra(g_terminal ? 19 : 16, FW_SEMIBOLD, tipo);
		const auto titulo = letra(22, FW_SEMIBOLD, tipo), codigo = letra(28, FW_SEMIBOLD, L"Consolas");
		WNDCLASSW c{};
		c.lpfnWndProc = Janela;
		c.hInstance = a_i;
		c.lpszClassName = classe.c_str();
		c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
		c.hIcon = Icone(GetSystemMetrics(SM_CXICON));
		RegisterClassW(&c);
		RECT r{ 0, 0, P(g_terminal ? 536 : 716), P(g_terminal ? 440 : 400) };
		constexpr DWORD ESTILO = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
		AdjustWindowRectExForDpi(&r, ESTILO, FALSE, 0, static_cast<UINT>(g_dpi));
		const int lw = r.right - r.left, lh = r.bottom - r.top;
		const auto w = CreateWindowW(classe.c_str(), L"", ESTILO, (GetSystemMetrics(SM_CXSCREEN) - lw) / 2, (GetSystemMetrics(SM_CYSCREEN) - lh) / 2, lw, lh, nullptr, nullptr, a_i, nullptr);
		SendMessageW(w, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(Icone(GetSystemMetrics(SM_CXSMICON))));
		const BOOL escura = TRUE;
		DwmSetWindowAttribute(w, 20, &escura, sizeof(escura));  // DWMWA_USE_IMMERSIVE_DARK_MODE
		if (g_terminal) {  // Windows 11: a borda, a barra de cima e o nome nela
			DwmSetWindowAttribute(w, 34, &BORDA, sizeof(BORDA));
			DwmSetWindowAttribute(w, 35, &FUNDO, sizeof(FUNDO));
			DwmSetWindowAttribute(w, 36, &TEXTO, sizeof(TEXTO));
		}
		const auto cria = [&](std::vector<HWND>& a_onde, const wchar_t* a_c, const wchar_t* a_t, DWORD a_e, int x, int y, int l, int a, int a_id, HFONT a_f) {
			const auto h = CreateWindowExW(0, a_c, a_t, WS_CHILD | a_e, P(x), P(y), P(l), P(a), w, reinterpret_cast<HMENU>(static_cast<INT_PTR>(a_id)), a_i, nullptr);
			SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(a_f), TRUE);
			a_onde.push_back(h);
			return h;
		};
		const int X = g_terminal ? 32 : 220, Y = g_terminal ? 16 : 0;  // no terminal, as secoes ficam em cima
		constexpr int L = 472;
		constexpr DWORD BOTAO = WS_TABSTOP | BS_OWNERDRAW;
		for (int i = 0; i < kSecoes; ++i) {
			std::vector<HWND> x;
			g_menuDaJanela[i] = cria(x, L"BUTTON", NOMES[i], BOTAO, 8, 92 + (i - (i > kConta && !TemSecao(kConta))) * 42, 180, 36, MENU + i, g_fonte);
		}
		if (g_terminal) {  // cada aba com o tamanho do seu nome, e a sobra dividida, sem fresta entre elas
			const auto dc = GetDC(w);
			const auto antes = SelectObject(dc, g_forte);
			int l[kSecoes]{}, sobra = P(X + L) - P(X), quantas = 0;
			for (int i = 0; i < kSecoes; ++i) {
				if (TemSecao(static_cast<Secao>(i))) {
					std::wstring t = NOMES[i];
					CharUpperW(t.data());
					SIZE q{};
					GetTextExtentPoint32W(dc, t.c_str(), static_cast<int>(t.size()), &q);
					sobra -= l[i] = q.cx;
					++quantas;
				}
			}
			SelectObject(dc, antes);
			ReleaseDC(w, dc);
			for (int i = 0, x = P(X); i < kSecoes; ++i) {
				if (l[i]) {
					const int este = sobra / quantas--;
					sobra -= este;
					SetWindowPos(g_menuDaJanela[i], nullptr, x, P(18), l[i] + este, P(38), SWP_NOZORDER);
					x += l[i] + este;
				}
			}
		}
		const auto secao = [&](Secao a_s, const wchar_t* a_explica, int a_y, const wchar_t* a_um, const wchar_t* a_dois, const wchar_t* a_tres, int a_l) {
			auto& p = g_parte[a_s];
			const int n = (a_s + 1) * 100;
			if (!g_terminal) {
				cria(p.todos, L"STATIC", NOMES[a_s], 0, X, 20, L, 32, 0, titulo);
			}
			a_y += Y;
			p.explica = cria(p.todos, L"STATIC", a_explica, SS_NOPREFIX, X, 58 + Y, L, a_s == kMicrofone ? 24 : a_s == kConta ? 56 : 62, 0, g_fonte);
			p.um = cria(p.todos, L"BUTTON", a_um, BOTAO, X, a_y, a_l, 36, n + UM, g_fonte);
			p.dois = cria(p.todos, L"BUTTON", a_dois, BOTAO, X + a_l + 10, a_y, 130, 36, n + DOIS, g_fonte);
			p.tres = cria(p.todos, L"BUTTON", a_tres, BOTAO, X + a_l + 150, a_y, 130, 36, n + TRES, g_fonte);
			p.estado = cria(p.todos, L"STATIC", L"", SS_NOPREFIX, X, a_y + 52, L, a_s == kMicrofone ? 54 : 62, 0, g_fonte);
		};
		auto& chave = g_parte[kChave];
		chave.campo = cria(chave.todos, L"EDIT", L"", WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL, X + 8, 128 + Y, L - 16, 20, 100 + CAMPO, g_fonte);
		SetWindowSubclass(chave.campo, Campo, 1, 0);
		secao(kChave, L"", 170, L"Save", L"Test", L"Remove", 130);
		secao(kPlano, L"Use the ChatGPT plan you already have, instead of a key. You sign in on OpenAI's own page, in your browser. This PC keeps only the connection, locked to your Windows user.", 134, L"Continue with ChatGPT", L"Manage Usage", L"Disconnect", 180);
		g_parte[kConta].codigo = cria(g_parte[kConta].todos, L"STATIC", L"", SS_NOPREFIX, X, 116 + Y, L, 40, 0, codigo);
		secao(kConta, L"", 170, L"Connect", L"Open the page", L"Disconnect", 130);
		auto& mic = g_parte[kMicrofone];
		mic.campo = cria(mic.todos, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS, X, 90 + Y, L, 300, 400 + CAMPO, g_fonte);
		SendMessageW(mic.campo, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), P(24));
		SendMessageW(mic.campo, CB_SETITEMHEIGHT, 0, P(28));
		SetWindowSubclass(mic.campo, Escolha, 1, 0);
		g_barra = cria(mic.todos, PROGRESS_CLASSW, L"", PBS_SMOOTH, X, 134 + Y, L, 12, 0, g_fonte);
		SetWindowTheme(g_barra, L"", L"");
		SetWindowLongPtrW(g_barra, GWL_EXSTYLE, 0);
		SendMessageW(g_barra, PBM_SETRANGE32, 0, 100);
		SendMessageW(g_barra, PBM_SETBARCOLOR, 0, COR);
		SendMessageW(g_barra, PBM_SETBKCOLOR, 0, CAIXA);
		secao(kMicrofone, L"Your voice stays in this PC and is never saved to a file.", 164, L"Test", L"Play it back", L"Windows sound", 130);
		g_ouvi = cria(mic.todos, L"STATIC", L"", SS_NOPREFIX, X, 272 + Y, L, g_terminal ? 98 : 110, 0, g_fonte);
		cria(g_boasVindas, L"STATIC", L"You're using your ChatGPT plan", 0, X, 20 + Y * 3, L, 32, 0, titulo);
		cria(g_boasVindas, L"STATIC", L"What your characters say now uses your ChatGPT plan. This app charges nothing on top of it. You can manage usage in ChatGPT settings, or with the Manage Usage button here.", SS_NOPREFIX, X, 62 + Y * 3, L, 84, 0, g_fonte);
		cria(g_boasVindas, L"BUTTON", L"Got it", BOTAO, X, 154 + Y * 3, 130, 36, 200 + ENTENDI, g_fonte);

		Atende(w, a_pedido);
		// Aberta pelo botao do menu: por cima do jogo, senao ficaria escondida atras dele.
		SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
		SetForegroundWindow(w);
		SetFocus(g_secao == kChave && IsWindowEnabled(chave.campo) ? chave.campo : IsWindowEnabled(g_parte[g_secao].um) ? g_parte[g_secao].um : g_menuDaJanela[g_secao]);
		ReleaseMutex(uma);
		MSG g;
		while (GetMessageW(&g, nullptr, 0, 0) > 0) {
			if (!IsDialogMessageW(w, &g)) {
				TranslateMessage(&g);
				DispatchMessageW(&g);
			}
		}
		return 0;
	}
