// Escolher o microfone e testar: o volume ao vivo, o texto entendido e o som de volta. Entra dentro do espaco de main.cpp.
// O microfone so abre no botao Test, e fecha sozinho. O som fica na memoria ate fechar a janela ou testar de novo.
	constexpr UINT WM_NIVEL = WM_APP + 3, WM_OUVIU = WM_APP + 4;
	HWND g_lista, g_barra, g_ouvi;
	std::vector<ditado::Entrada> g_entradas;
	std::shared_ptr<std::atomic<bool>> g_testando;  // nulo = parado
	std::atomic<int> g_teste{ 0 };                  // o que chega de um teste antigo nao conta
	std::string g_somDoTeste;                       // WAV, para tocar de volta
	struct Resultado
	{
		int teste;
		std::string som;
		std::wstring estado, texto;
	};

	void TestaMicrofone(HWND a_w, int a_esta, std::shared_ptr<std::atomic<bool>> a_segura, UINT a_entrada)
	{
		const auto r = new Resultado{ a_esta, {}, {}, {} };
		const auto lingua = ditado::Curto(U8(Ini(L"Model", L"language", L"")));
		const auto escriba = QualEscriba(lingua);
		std::thread aquece([escriba] {
			if (!escriba.modelo.empty()) {
				LigaEscriba(escriba);
			}
		});
		auto como = ComoOuvir();
		como.silencio = como.silencio > 0 ? como.silencio : 1.5F;  // aqui nao ha botao para segurar
		ditado::Voz voz(como.sensivel);
		bool tem = false;
		const auto prova = ArquivoDeProva();
		const auto som = ditado::Grava(*a_segura, tem, como, voz, [&](int a_n) { PostMessageW(a_w, WM_NIVEL, a_esta, a_n); }, a_entrada, prova ? &prova->amostras : nullptr);
		PostMessageW(a_w, WM_NIVEL, a_esta, -1);
		int pico = 0;
		std::size_t cortadas = 0;
		for (const auto a : som) {
			const int f = std::abs(static_cast<int>(a));
			pico = std::max(pico, f);
			cortadas += f >= 32700;
		}
		if (!tem) {
			r->estado = L"This microphone did not open. Windows may be blocking it: see Settings, Privacy, Microphone.";
		} else {
			r->estado = ditado::Volume(pico, cortadas);
			if (pico >= 200 && !voz.Falou()) {
				r->estado = L"I heard sound but no voice. Speak louder, or raise the sensitivity in the menu.";
			} else if (pico >= 200) {
				const auto fala = voz.Corta(som);
				util::Wav w;
				w.taxa = ditado::TAXA;
				w.amostras = fala;
				r->som = util::FazWav(w);
				aquece.join();
				std::string texto, erro;
				Escreve(escriba, fala, lingua, texto, erro);
				r->texto = !texto.empty() ? L"\u201C" + W(texto) + L"\u201D" : W(erro.empty() ? "No words were understood." : erro);
			}
		}
		if (aquece.joinable()) {
			aquece.join();
		}
		if (!PostMessageW(a_w, WM_OUVIU, 0, reinterpret_cast<LPARAM>(r))) {
			delete r;
		}
	}

	void ParaTeste(bool a_esquece)
	{
		if (g_testando) {
			*g_testando = false;
		}
		if (a_esquece) {
			++g_teste;
			g_testando.reset();
			SendMessageW(g_barra, PBM_SETPOS, 0, 0);
			SetWindowTextW(g_salvar, L"Test");
			EnableWindow(g_salvar, TRUE);
		}
	}

	LRESULT CALLBACK JanelaMic(HWND a_w, UINT a_m, WPARAM a_wp, LPARAM a_lp)
	{
		switch (a_m) {
		case WM_COMMAND:
			if (LOWORD(a_wp) == 10 && HIWORD(a_wp) == CBN_SELCHANGE) {
				ParaTeste(true);
				const auto i = SendMessageW(g_lista, CB_GETCURSEL, 0, 0);
				const auto id = i > 0 && static_cast<std::size_t>(i) <= g_entradas.size() ? g_entradas[static_cast<std::size_t>(i) - 1].id : L""s;
				const bool ok = WritePrivateProfileStringW(L"Microphone", L"input", id.empty() ? nullptr : id.c_str(), (g_pessoal / "settings.ini").c_str());
				SetWindowTextW(g_estado, ok ? L"Saved. The game uses it from now on. Press Test to try it." : L"I could not save this choice.");
				SetWindowTextW(g_ouvi, L"");
			} else if (LOWORD(a_wp) == 1) {
				if (g_testando) {  // ja falei
					ParaTeste(false);
					EnableWindow(g_salvar, FALSE);
					return 0;
				}
				PlaySoundW(nullptr, nullptr, 0);
				const auto i = SendMessageW(g_lista, CB_GETCURSEL, 0, 0);
				const auto qual = i > 0 && static_cast<std::size_t>(i) <= g_entradas.size() ? g_entradas[static_cast<std::size_t>(i) - 1].numero : WAVE_MAPPER;
				g_testando = std::make_shared<std::atomic<bool>>(true);
				SetWindowTextW(g_salvar, L"Stop");
				EnableWindow(g_testar, FALSE);
				SetWindowTextW(g_ouvi, L"");
				SetWindowTextW(g_estado, L"Listening. Say a sentence, then stay quiet.");
				std::thread(TestaMicrofone, a_w, ++g_teste, g_testando, qual).detach();
			} else if (LOWORD(a_wp) == 2 && !g_somDoTeste.empty()) {
				PlaySoundA(g_somDoTeste.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
			} else if (LOWORD(a_wp) == 3) {
				ShellExecuteW(nullptr, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL);
			} else if (LOWORD(a_wp) == IDCANCEL) {
				DestroyWindow(a_w);
			}
			return 0;
		case WM_NIVEL:
			if (static_cast<int>(a_wp) == g_teste) {
				const int n = static_cast<int>(a_lp);
				SendMessageW(g_barra, PBM_SETPOS, static_cast<WPARAM>(std::max(n, 0)), 0);
				if (n < 0) {
					EnableWindow(g_salvar, FALSE);
					SetWindowTextW(g_estado, L"Writing down what you said...");
				}
			}
			return 0;
		case WM_OUVIU:
			{
				const std::unique_ptr<Resultado> r(reinterpret_cast<Resultado*>(a_lp));
				if (r->teste != g_teste) {
					return 0;
				}
				ParaTeste(true);
				PlaySoundW(nullptr, nullptr, 0);  // nunca troca o som enquanto ele toca
				g_somDoTeste = std::move(r->som);
				EnableWindow(g_testar, !g_somDoTeste.empty());
				SetWindowTextW(g_estado, r->estado.c_str());
				SetWindowTextW(g_ouvi, r->texto.c_str());
				return 0;
			}
		case WM_CTLCOLORSTATIC:
			SetBkMode(reinterpret_cast<HDC>(a_wp), OPAQUE);  // o texto muda no lugar: o fundo tem de apagar o anterior
			SetBkColor(reinterpret_cast<HDC>(a_wp), GetSysColor(COLOR_WINDOW));
			return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
		case WM_DESTROY:
			ParaTeste(true);
			PlaySoundW(nullptr, nullptr, 0);
			PostQuitMessage(0);
			return 0;
		default:
			return DefWindowProcW(a_w, a_m, a_wp, a_lp);
		}
	}

	int JanelaDoMicrofone(HINSTANCE a_i)
	{
		WSADATA d;
		WSAStartup(MAKEWORD(2, 2), &d);
		CriaGrupo();
		const INITCOMMONCONTROLSEX cc{ sizeof(cc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
		InitCommonControlsEx(&cc);
		SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
		const int dpi = static_cast<int>(GetDpiForSystem());
		const auto p = [dpi](int v) { return MulDiv(v, dpi, 96); };
		WNDCLASSW c{};
		c.lpfnWndProc = JanelaMic;
		c.hInstance = a_i;
		c.lpszClassName = L"AICompanionFrameworkMicrophone";
		c.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
		c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
		c.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
		RegisterClassW(&c);
		RECT r{ 0, 0, p(460), p(320) };
		constexpr DWORD ESTILO = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
		AdjustWindowRectExForDpi(&r, ESTILO, FALSE, 0, static_cast<UINT>(dpi));
		const int lw = r.right - r.left, lh = r.bottom - r.top;
		const auto w = CreateWindowW(c.lpszClassName, L"AI Companion", ESTILO, (GetSystemMetrics(SM_CXSCREEN) - lw) / 2, (GetSystemMetrics(SM_CYSCREEN) - lh) / 2, lw, lh, nullptr, nullptr, a_i, nullptr);
		const auto fonte = CreateFontW(-p(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
		const auto forte = CreateFontW(-p(18), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
		const auto cria = [&](const wchar_t* a_c, const wchar_t* a_t, DWORD a_e, int x, int y, int l, int a, int a_id, HFONT a_f) {
			const auto h = CreateWindowExW(0, a_c, a_t, WS_CHILD | WS_VISIBLE | a_e, p(x), p(y), p(l), p(a), w, reinterpret_cast<HMENU>(static_cast<INT_PTR>(a_id)), a_i, nullptr);
			SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(a_f), TRUE);
			return h;
		};
		cria(L"STATIC", L"Microphone", 0, 20, 16, 420, 26, 0, forte);
		cria(L"STATIC", L"Your voice stays in this PC and is never saved to a file.", 0, 20, 46, 420, 20, 0, fonte);
		g_lista = cria(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 20, 76, 420, 300, 10, fonte);
		g_barra = cria(PROGRESS_CLASSW, L"", PBS_SMOOTH, 20, 116, 420, 14, 0, fonte);
		SendMessageW(g_barra, PBM_SETRANGE32, 0, 100);
		g_salvar = cria(L"BUTTON", L"Test", WS_TABSTOP | BS_DEFPUSHBUTTON, 20, 144, 130, 32, 1, fonte);
		g_testar = cria(L"BUTTON", L"Play it back", WS_TABSTOP | WS_DISABLED, 160, 144, 130, 32, 2, fonte);
		cria(L"BUTTON", L"Windows sound", WS_TABSTOP, 300, 144, 140, 32, 3, fonte);
		g_estado = cria(L"STATIC", L"Press Test and say a sentence.", SS_NOPREFIX, 20, 190, 420, 40, 0, fonte);
		g_ouvi = cria(L"STATIC", L"", SS_NOPREFIX, 20, 234, 420, 78, 0, fonte);

		g_entradas = ditado::Entradas();
		SendMessageW(g_lista, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Windows default"));
		int esta = 0;
		const auto salvo = Ini(L"Microphone", L"input", L"");
		for (std::size_t i = 0; i < g_entradas.size(); ++i) {
			SendMessageW(g_lista, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(g_entradas[i].nome.c_str()));
			esta = !salvo.empty() && g_entradas[i].id == salvo ? static_cast<int>(i) + 1 : esta;
		}
		SendMessageW(g_lista, CB_SETCURSEL, static_cast<WPARAM>(esta), 0);
		if (g_entradas.empty()) {
			SetWindowTextW(g_estado, L"Windows found no microphone. Connect one and open this window again.");
			EnableWindow(g_salvar, FALSE);
		} else if (!salvo.empty() && !esta) {
			SetWindowTextW(g_estado, L"The microphone you chose is not connected, so the game uses the Windows default.");
		}
		SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);  // por cima do jogo
		SetForegroundWindow(w);
		SetFocus(g_salvar);
		MSG g;
		while (GetMessageW(&g, nullptr, 0, 0) > 0) {
			if (!IsDialogMessageW(w, &g)) {
				TranslateMessage(&g);
				DispatchMessageW(&g);
			}
		}
		return 0;
	}
