#pragma once
// Fala do jogador em texto: o microfone, a hora de parar e o reconhecimento que vem no Windows (o modelo local e do main.cpp).
// Tudo neste PC: o som fica so na memoria, nunca vai para arquivo nem para a rede. O microfone so abre quando o jogador pede, e fecha sozinho.
#include "../comum/pecas.h"

#include <mmsystem.h>
#pragma warning(push)
#pragma warning(disable : 4996)
#include <sapi.h>
#pragma warning(pop)

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numeric>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#pragma comment(lib, "winmm")
#pragma comment(lib, "sapi")
#pragma comment(lib, "ole32")

namespace ditado
{
	constexpr int TAXA = 16000;
	constexpr std::size_t PASSO = TAXA / 50;  // 20 ms

	struct Escuta
	{
		float silencio{ 0 };       // segundos calado para parar sozinho; 0 = so para quando mandarem
		float desiste{ 8 };        // segundos sem ninguem falar
		float maximo{ 30 };        // da gravacao toda
		float sensivel{ 5 };       // 1 (so voz alta e perto) a 10 (ate sussurro)
	};

	// Quando a pessoa comecou a falar e ha quanto tempo se calou. Compara cada 20 ms com o barulho de fundo dos ultimos segundos,
	// entao ventilador e musica baixa nao contam como voz.
	class Voz
	{
	public:
		explicit Voz(float a_sensivel) :
			vezes(5.5F - 0.4F * std::clamp(a_sensivel, 1.0F, 10.0F)), minimo(260.0F - 22.0F * std::clamp(a_sensivel, 1.0F, 10.0F))
		{}
		// Um passo de 20 ms.
		void Ouve(const std::int16_t* a_p, std::size_t a_n)
		{
			double q = 0, m = 0;
			for (std::size_t i = 0; i < a_n; ++i) {
				m += a_p[i];
			}
			m /= static_cast<double>(std::max<std::size_t>(a_n, 1));  // alguns microfones tem o zero fora do lugar
			for (std::size_t i = 0; i < a_n; ++i) {
				q += (a_p[i] - m) * (a_p[i] - m);
			}
			const auto e = static_cast<float>(std::sqrt(q / static_cast<double>(std::max<std::size_t>(a_n, 1))));
			forca[n % FUNDO] = e;
			++n;
			// O fundo e o que ha de mais baixo nos ultimos 3 s, sem o proprio minimo, que pode ser um buraco.
			auto v = forca;
			const auto quantos = std::min(n, FUNDO);
			const auto k = quantos / 10;
			std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.begin() + static_cast<std::ptrdiff_t>(quantos));
			// Depois que a pessoa comeca, o fundo so sobe devagar: uma vogal longa nao pode virar fundo. Nos primeiros 3 s, quem ja abre falando tambem nao.
			fundo = std::min({ v[k], n < FUNDO ? 150.0F : 1200.0F, falou ? std::max(fundo, 10.0F) * 1.005F : 1200.0F });
			const auto limite = std::max(minimo, fundo * vezes);
			const bool voz = e > (falou ? limite * 0.7F : limite);
			seguidos = voz ? seguidos + 1 : std::max(0, seguidos - 2);
			if (!falou && seguidos >= 5) {  // 100 ms: um clique do controle e mais curto
				falou = true;
				comeco = n - 5;
			}
			if (falou && voz) {
				fim = n;
			}
			nivel = std::clamp(static_cast<int>(std::lround(20.0F * std::log2(1.0F + std::max(0.0F, e - fundo) / 220.0F))), 0, 100);
		}
		bool Falou() const { return falou; }
		float Calado() const { return static_cast<float>(n - (falou ? fim : 0)) * 0.02F; }  // segundos
		int Nivel() const { return nivel; }
		// So a parte com voz, com um respiro dos dois lados.
		std::vector<std::int16_t> Corta(const std::vector<std::int16_t>& a_s) const
		{
			if (!falou) {
				return a_s;
			}
			const auto de = std::min((comeco > 75 ? comeco - 15 : 0) * PASSO, a_s.size()), ate = std::min((fim + 20) * PASSO, a_s.size());
			return { a_s.begin() + static_cast<std::ptrdiff_t>(de), a_s.begin() + static_cast<std::ptrdiff_t>(std::max(de, ate)) };
		}

	private:
		static constexpr std::size_t FUNDO = 150;
		std::array<float, FUNDO> forca{};
		std::size_t n{ 0 }, comeco{ 0 }, fim{ 0 };
		float vezes, minimo, fundo{ 0 };
		int seguidos{ 0 }, nivel{ 0 };
		bool falou{ false };
	};

	// Ja chega? A parte da espera que nao depende do microfone, para poder ser provada.
	inline bool Chega(const Voz& a_v, const Escuta& a_e)
	{
		return a_e.silencio > 0 && a_v.Calado() >= (a_v.Falou() ? a_e.silencio : a_e.desiste);
	}

	inline std::string Ponto(const std::string& a_p) { return !a_p.empty() && std::string_view(".,!?;:").find(a_p.back()) != std::string_view::npos ? std::string(1, a_p.back()) : std::string{}; }

	// O reconhecedor nao conhece os nomes do jogo: "Hawthorne" sai "Hall thorn". Troca uma ou duas palavras seguidas que, juntas,
	// ficam a poucas letras de um nome. a_nomes: um por linha; so os de uma palavra com seis letras ou mais.
	inline std::string Nomes(const std::string& a_t, const std::string& a_nomes)
	{
		const auto so = [](std::string_view a_s) {
			std::string r;
			for (const char c : a_s) {
				if (const char m = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); m >= 'a' && m <= 'z') {
					r += m;
				}
			}
			return r;
		};
		const auto longe = [](const std::string& a, const std::string& b) {
			std::vector<std::size_t> v(b.size() + 1);
			std::iota(v.begin(), v.end(), std::size_t{ 0 });
			for (std::size_t i = 0; i < a.size(); ++i) {
				auto canto = v[0]++;
				for (std::size_t k = 0; k < b.size(); ++k) {
					const auto troca = canto + (a[i] != b[k]);
					canto = v[k + 1];
					v[k + 1] = std::min({ canto + 1, v[k] + 1, troca });
				}
			}
			return v.back();
		};
		std::vector<std::string> p, nomes;
		std::istringstream f(a_t), n(a_nomes);
		for (std::string x; f >> x;) {
			p.push_back(x);
		}
		for (std::string x; std::getline(n, x);) {
			if (x.size() >= 6 && so(x).size() == x.size()) {
				nomes.push_back(x);
			}
		}
		std::string r;
		for (std::size_t i = 0; i < p.size();) {
			std::size_t usa = 1;
			std::string e = p[i];
			const auto acha = [&](const std::string& a_s) {
				const auto s = so(a_s);
				return std::find_if(nomes.begin(), nomes.end(), [&](const std::string& x) { return s.size() >= 5 && longe(s, so(x)) <= x.size() / 4; });
			};
			// Junta duas so se nenhuma delas ja e um nome sozinha: "me Hawthorne" nao perde o "me".
			if (const auto um = acha(p[i]); um != nomes.end()) {
				e = *um + Ponto(p[i]);
			} else if (i + 1 < p.size() && acha(p[i + 1]) == nomes.end()) {
				if (const auto dois = acha(p[i] + p[i + 1]); dois != nomes.end()) {
					e = *dois + Ponto(p[i + 1]);
					usa = 2;
				}
			}
			r += (r.empty() ? "" : " ") + e;
			i += usa;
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

	// As linguas do menu, com o numero que o Windows da a cada uma.
	inline std::vector<std::wstring> Codigos(std::string_view a_lingua)
	{
		constexpr std::pair<std::string_view, const wchar_t*> todas[]{ { "English", L"409" }, { "Brazilian Portuguese", L"416" }, { "Spanish", L"C0A" }, { "French", L"40C" }, { "German", L"407" }, { "Italian", L"410" }, { "Polish", L"415" }, { "Russian", L"419" }, { "Simplified Chinese", L"804" }, { "Japanese", L"411" }, { "Korean", L"412" } };
		for (const auto& [nome, c] : todas) {
			if (nome == a_lingua) {
				return { c };
			}
		}
		wchar_t b[8]{};  // a mesma do jogador: a do Windows dele, e se ela nao tiver, ingles
		std::swprintf(b, std::size(b), L"%X", static_cast<unsigned>(LANGIDFROMLCID(GetUserDefaultLCID())));
		return { b, L"409" };
	}

	// O codigo curto da lingua do menu; vazio = a do jogador, que o modelo descobre sozinho.
	inline std::string Curto(std::string_view a_lingua)
	{
		constexpr std::pair<std::string_view, const char*> todas[]{ { "English", "en" }, { "Brazilian Portuguese", "pt" }, { "Spanish", "es" }, { "French", "fr" }, { "German", "de" }, { "Italian", "it" }, { "Polish", "pl" }, { "Russian", "ru" }, { "Simplified Chinese", "zh" }, { "Japanese", "ja" }, { "Korean", "ko" } };
		for (const auto& [nome, c] : todas) {
			if (nome == a_lingua) {
				return c;
			}
		}
		return {};
	}

	// O reconhecedor instalado para a lingua. Falso = nao ha.
	inline bool Reconhecedor(ISpObjectToken** a_t, std::string_view a_lingua, const wchar_t* a_categoria = SPCAT_RECOGNIZERS)
	{
		for (const auto& c : Codigos(a_lingua)) {
			Com<ISpObjectTokenCategory> k;
			Com<IEnumSpObjectTokens> e;
			if (SUCCEEDED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, __uuidof(ISpObjectTokenCategory), k.V())) &&
				SUCCEEDED(k->SetId(a_categoria, FALSE)) && SUCCEEDED(k->EnumTokens((L"Language=" + c).c_str(), nullptr, &e.p)) && e->Next(1, a_t, nullptr) == S_OK) {
				return true;
			}
		}
		return false;
	}

	struct Ouvido
	{
		bool ok{ false };      // o reconhecedor trabalhou (mesmo sem achar palavras)
		std::wstring texto;
	};

	// Um canal, 16 bits, 16 kHz. Leva menos tempo que a fala.
	inline Ouvido Escreve(const std::vector<std::int16_t>& a_som, std::string_view a_lingua = "English", const wchar_t* a_categoria = SPCAT_RECOGNIZERS)
	{
		Ouvido r;
		const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
		[&] {
			Com<ISpObjectToken> t;
			Com<ISpRecognizer> q;
			Com<ISpRecoContext> c;
			Com<ISpRecoGrammar> g;
			Com<ISpStream> s;
			Com<IStream> m;
			if (!Reconhecedor(&t.p, a_lingua, a_categoria) || FAILED(CoCreateInstance(CLSID_SpInprocRecognizer, nullptr, CLSCTX_ALL, __uuidof(ISpRecognizer), q.V())) ||
				FAILED(q->SetRecognizer(t.p)) || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &m.p))) {
				return;
			}
			auto som = a_som;
			som.insert(som.begin(), TAXA / 4, 0);  // um respiro antes e depois: sem ele a primeira palavra se perde
			som.insert(som.end(), TAXA / 2, 0);
			WAVEFORMATEX f{ WAVE_FORMAT_PCM, 1, TAXA, TAXA * 2, 2, 16, 0 };
			if (FAILED(m->Write(som.data(), static_cast<ULONG>(som.size() * 2), nullptr)) || FAILED(m->Seek({}, STREAM_SEEK_SET, nullptr)) ||
				FAILED(CoCreateInstance(CLSID_SpStream, nullptr, CLSCTX_ALL, __uuidof(ISpStream), s.V())) || FAILED(s->SetBaseStream(m.p, SPDFID_WaveFormatEx, &f)) ||
				FAILED(q->SetInput(s.p, TRUE)) || FAILED(q->CreateRecoContext(&c.p)) || FAILED(c->SetNotifyWin32Event()) ||
				FAILED(c->SetInterest(SPFEI(SPEI_RECOGNITION) | SPFEI(SPEI_END_SR_STREAM), SPFEI(SPEI_RECOGNITION) | SPFEI(SPEI_END_SR_STREAM))) ||
				FAILED(c->CreateGrammar(1, &g.p)) || FAILED(g->LoadDictation(nullptr, SPLO_STATIC)) || FAILED(g->SetDictationState(SPRS_ACTIVE))) {
				return;
			}
			const auto fim = GetTickCount64() + 20000;
			for (bool acabou = false; !acabou && GetTickCount64() < fim;) {
				c->WaitForNotifyEvent(200);
				SPEVENT e{};
				ULONG n = 0;
				while (c->GetEvents(1, &e, &n) == S_OK && n) {
					if (e.eEventId == SPEI_END_SR_STREAM) {
						acabou = r.ok = true;
					} else if (e.eEventId == SPEI_RECOGNITION && e.lParam) {
						const auto o = reinterpret_cast<ISpRecoResult*>(e.lParam);
						wchar_t* p = nullptr;
						if (SUCCEEDED(o->GetText(static_cast<ULONG>(SP_GETWHOLEPHRASE), static_cast<ULONG>(SP_GETWHOLEPHRASE), TRUE, &p, nullptr)) && p) {
							r.texto += (r.texto.empty() ? L"" : L" ") + std::wstring(p);
							CoTaskMemFree(p);
						}
						o->Release();
					}
					n = 0;
				}
			}
			g->SetDictationState(SPRS_INACTIVE);
		}();
		if (com) {
			CoUninitialize();
		}
		while (!r.texto.empty() && r.texto.back() == L' ') {
			r.texto.pop_back();
		}
		return r;
	}

	// Grava do microfone padrao enquanto a_segura for verdade, ou ate a pessoa se calar. a_tem falso = nao ha microfone, ou o Windows negou.
	// a_nivel: dez vezes por segundo, o volume da voz.
	template <class F>
	std::vector<std::int16_t> Grava(const std::atomic<bool>& a_segura, bool& a_tem, const Escuta& a_e, Voz& a_voz, F&& a_nivel, const std::vector<std::int16_t>* a_prova = nullptr)
	{
		std::vector<std::int16_t> r;
		const auto maximo = static_cast<std::size_t>(std::clamp(a_e.maximo, 3.0F, 60.0F) * TAXA);
		std::size_t ouvi = 0;
		const auto mede = [&] {
			int alto = 0;
			for (; ouvi + PASSO <= r.size(); ouvi += PASSO) {
				a_voz.Ouve(r.data() + ouvi, PASSO);
				alto = std::max(alto, a_voz.Nivel());
			}
			a_nivel(alto);
		};
		a_tem = a_prova != nullptr;
		while (a_prova && a_segura && r.size() < maximo && !Chega(a_voz, a_e)) {
			Sleep(100);
			for (int i = 0; i < TAXA / 10; ++i) {
				r.push_back(r.size() < a_prova->size() ? (*a_prova)[r.size()] : static_cast<std::int16_t>(0));
			}
			mede();
		}
		if (a_prova) {
			return r;
		}
		const auto ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		WAVEFORMATEX f{ WAVE_FORMAT_PCM, 1, TAXA, TAXA * 2, 2, 16, 0 };
		HWAVEIN h = nullptr;
		if (waveInOpen(&h, WAVE_MAPPER, &f, reinterpret_cast<DWORD_PTR>(ev), 0, CALLBACK_EVENT) == MMSYSERR_NOERROR) {
			std::vector<std::int16_t> b[4];
			WAVEHDR c[4]{};
			for (int i = 0; i < 4; ++i) {
				b[i].resize(TAXA / 10);
				c[i].lpData = reinterpret_cast<LPSTR>(b[i].data());
				c[i].dwBufferLength = static_cast<DWORD>(b[i].size() * 2);
				waveInPrepareHeader(h, &c[i], sizeof(WAVEHDR));
				waveInAddBuffer(h, &c[i], sizeof(WAVEHDR));
			}
			a_tem = waveInStart(h) == MMSYSERR_NOERROR;
			const auto pega = [&](int i, bool a_volta) {
				r.insert(r.end(), b[i].begin(), b[i].begin() + c[i].dwBytesRecorded / 2);
				if (a_volta) {
					c[i].dwBytesRecorded = 0;
					waveInAddBuffer(h, &c[i], sizeof(WAVEHDR));
				}
			};
			int vez = 0;
			while (a_tem && a_segura && r.size() < maximo && !Chega(a_voz, a_e)) {
				WaitForSingleObject(ev, 100);
				bool veio = false;
				for (; c[vez].dwFlags & WHDR_DONE; vez = (vez + 1) % 4) {
					pega(vez, true);
					veio = true;
				}
				if (veio) {
					mede();
				}
			}
			waveInReset(h);  // devolve o que ja estava gravado pela metade
			for (int k = 0; a_tem && k < 4; ++k, vez = (vez + 1) % 4) {
				pega(vez, false);
			}
			for (auto& x : c) {
				waveInUnprepareHeader(h, &x, sizeof(x));
			}
			waveInClose(h);
		}
		CloseHandle(ev);
		return r;
	}
}
