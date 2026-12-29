// A secao do microfone: escolher, testar, ver o volume ao vivo, ler o texto entendido e ouvir o som de volta. Entra dentro de janela.h.
// O microfone so abre no botao Test, e fecha sozinho. O som fica na memoria ate fechar a janela ou testar de novo.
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
				Escreve(escriba, fala, lingua, {}, texto, erro);
				if (!escriba.modelo.empty() && !LigaEscriba(escriba)) {
					r->estado += L" Your speech model did not start, so Windows wrote this down.";
				}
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
			SetWindowTextW(g_parte[kMicrofone].um, L"Test");
			Liga(g_parte[kMicrofone].um, true);
		}
	}

	void MicrofoneAgora()
	{
		const auto& p = g_parte[kMicrofone];
		g_entradas = ditado::Entradas();
		SendMessageW(p.campo, CB_RESETCONTENT, 0, 0);
		SendMessageW(p.campo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Windows default"));
		int esta = 0;
		const auto salvo = Ini(L"Microphone", L"input", L"");
		for (std::size_t i = 0; i < g_entradas.size(); ++i) {
			SendMessageW(p.campo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(g_entradas[i].nome.c_str()));
			esta = !salvo.empty() && g_entradas[i].id == salvo ? static_cast<int>(i) + 1 : esta;
		}
		SendMessageW(p.campo, CB_SETCURSEL, static_cast<WPARAM>(esta), 0);
		Escreve(g_ouvi, L"");
		Liga(p.um, !g_entradas.empty());
		Liga(p.dois, !g_somDoTeste.empty());
		Diz(kMicrofone, g_entradas.empty() ? L"Windows found no microphone. Connect one and open this window again." : !salvo.empty() && !esta ? L"The microphone you chose is not connected, so the game uses the Windows default." : L"Press Test and say a sentence.");
	}

	void ApertaMicrofone(HWND a_w, int a_n, int a_aviso)
	{
		const auto& p = g_parte[kMicrofone];
		const auto i = SendMessageW(p.campo, CB_GETCURSEL, 0, 0);
		const auto* qual = i > 0 && static_cast<std::size_t>(i) <= g_entradas.size() ? &g_entradas[static_cast<std::size_t>(i) - 1] : nullptr;
		if (a_n == CAMPO && a_aviso == CBN_SELCHANGE) {
			ParaTeste(true);
			const bool ok = WritePrivateProfileStringW(L"Microphone", L"input", qual ? qual->id.c_str() : nullptr, (g_pessoal / "settings.ini").c_str());
			Diz(kMicrofone, ok ? L"Saved. The game uses it from now on. Press Test to try it." : L"I could not save this choice.");
			Escreve(g_ouvi, L"");
		} else if (a_n == UM) {
			if (g_testando) {  // ja falei
				ParaTeste(false);
				Liga(p.um, false);
				return;
			}
			PlaySoundW(nullptr, nullptr, 0);
			g_testando = std::make_shared<std::atomic<bool>>(true);
			SetWindowTextW(p.um, L"Stop");
			Liga(p.dois, false);
			Escreve(g_ouvi, L"");
			Diz(kMicrofone, L"Listening. Say a sentence, then stay quiet.");
			std::thread(TestaMicrofone, a_w, ++g_teste, g_testando, qual ? qual->numero : WAVE_MAPPER).detach();
		} else if (a_n == DOIS && !g_somDoTeste.empty()) {
			PlaySoundA(g_somDoTeste.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
		} else if (a_n == TRES) {
			ShellExecuteW(nullptr, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL);
		}
	}

	void NivelDoMicrofone(int a_teste, int a_n)
	{
		if (a_teste != g_teste) {
			return;
		}
		SendMessageW(g_barra, PBM_SETPOS, static_cast<WPARAM>(std::max(a_n, 0)), 0);
		if (a_n < 0) {
			Liga(g_parte[kMicrofone].um, false);
			Diz(kMicrofone, L"Writing down what you said...");
		}
	}

	void Ouviu(std::unique_ptr<Resultado> a_r)
	{
		if (a_r->teste != g_teste) {
			return;
		}
		ParaTeste(true);
		PlaySoundW(nullptr, nullptr, 0);  // nunca troca o som enquanto ele toca
		g_somDoTeste = std::move(a_r->som);
		Liga(g_parte[kMicrofone].dois, !g_somDoTeste.empty());
		Diz(kMicrofone, a_r->estado);
		Escreve(g_ouvi, a_r->texto.c_str());
	}
