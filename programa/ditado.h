#pragma once
// Fala do jogador em texto: o microfone, a hora de parar e o reconhecimento que vem no Windows (o modelo local e do main.cpp).
// Tudo neste PC: o som fica so na memoria, nunca vai para arquivo nem para a rede. O microfone so abre quando o jogador pede, e fecha sozinho.
#include "../comum/pecas.h"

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
#include <numeric>
#include <set>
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
		// Em passos de 20 ms, desde que este objeto existe.
		std::size_t Comeco() const { return comeco; }
		std::size_t Fim() const { return fim; }
		void Recomeca()  // a proxima frase; o barulho de fundo ja aprendido fica
		{
			falou = false;
			seguidos = 0;
		}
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
	// "Nome = palavra, duas palavras": o que soa parecido e nunca vira esse nome ("Hawthorne = how torn").
	inline std::string SoNome(const std::string& a_linha)
	{
		const auto s = a_linha.substr(0, a_linha.find('='));
		const auto a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
		return a == s.npos ? std::string{} : s.substr(a, b - a + 1);
	}
	// Para o modelo que aceita uma lista antes de ouvir. O separador e a virgula.
	inline std::string ListaDeNomes(const std::string& a_nomes, std::size_t a_max)
	{
		std::vector<std::string> v;
		std::istringstream f(a_nomes);
		for (std::string l; v.size() < a_max && std::getline(f, l);) {
			if (auto x = SoNome(l); x.size() >= 3 && x.find_first_of(",;\"\\[]") == x.npos && std::find(v.begin(), v.end(), x) == v.end()) {
				v.push_back(std::move(x));
			}
		}
		std::string r;
		for (const auto& x : v) {
			r += (r.empty() ? "" : ", ") + x;
		}
		return r;
	}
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
		std::set<std::pair<std::string, std::string>> nunca;  // nome, palavra
		std::istringstream f(a_t), n(a_nomes);
		for (std::string x; f >> x;) {
			p.push_back(x);
		}
		for (std::string l; std::getline(n, l);) {
			const auto x = SoNome(l);
			if (x.size() < 6 || so(x).size() != x.size()) {
				continue;
			}
			if (std::find(nomes.begin(), nomes.end(), x) == nomes.end()) {
				nomes.push_back(x);
			}
			if (const auto i = l.find('='); i != l.npos) {
				std::istringstream f2(l.substr(i + 1));
				for (std::string q; std::getline(f2, q, ',');) {
					nunca.emplace(x, so(q));
				}
			}
		}
		std::string r;
		for (std::size_t i = 0; i < p.size();) {
			std::size_t usa = 1;
			std::string e = p[i];
			// O nome como fica na frase, com o plural ou o 's que ja tinha. Vazio = nao e nome.
			const auto acha = [&](const std::string& a_s) {
				const auto s = so(a_s);
				std::string melhor;
				std::size_t menor = 99;
				for (const auto& x : nomes) {  // o mais parecido; empate, o que veio antes
					const auto n2 = so(x);
					const bool fim = s.size() > 5 && s.back() == 's' && n2.back() != 's';
					const auto raiz = fim ? s.substr(0, s.size() - 1) : s;
					if (s.size() < 5 || nunca.contains({ x, s }) || nunca.contains({ x, raiz })) {
						continue;
					}
					const auto a = longe(s, n2), b = fim ? longe(raiz, n2) : 99;
					if (const auto d = std::min(a, b); d <= x.size() / 4 && d < menor) {
						menor = d;
						melhor = x + (b < a ? a_s.find("'s") != a_s.npos ? "'s" : "s" : "");
					}
				}
				return melhor;
			};
			// Junta duas so se nenhuma delas ja e um nome sozinha: "me Hawthorne" nao perde o "me".
			if (const auto um = acha(p[i]); !um.empty()) {
				e = um + Ponto(p[i]);
			} else if (i + 1 < p.size() && acha(p[i + 1]).empty()) {
				if (const auto dois = acha(p[i] + p[i + 1]); !dois.empty()) {
					e = dois + Ponto(p[i + 1]);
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

	// ---- os microfones deste PC
	struct Entrada
	{
		std::wstring id, nome;  // o id e o do Windows: continua o mesmo quando se liga outro aparelho
		UINT numero{ WAVE_MAPPER };
	};
	inline std::vector<Entrada> Entradas()
	{
		std::vector<Entrada> r;
		const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
		{
			Com<IMMDeviceEnumerator> todos;
			CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), todos.V());
			for (UINT i = 0, n = waveInGetNumDevs(); i < n; ++i) {
				WAVEINCAPSW c{};
				if (waveInGetDevCapsW(i, &c, sizeof(c)) != MMSYSERR_NOERROR) {
					continue;
				}
				Entrada e{ {}, c.szPname, i };  // este nome vem cortado em 31 letras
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
				constexpr PROPERTYKEY NOME{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };  // PKEY_Device_FriendlyName
				PROPVARIANT v{};
				if (todos.p && !e.id.empty() && SUCCEEDED(todos->GetDevice(e.id.c_str(), &d.p)) && SUCCEEDED(d->OpenPropertyStore(STGM_READ, &p.p)) && SUCCEEDED(p->GetValue(NOME, &v))) {
					if (v.vt == VT_LPWSTR && v.pwszVal && *v.pwszVal) {
						e.nome = v.pwszVal;
					}
					PropVariantClear(&v);
				}
				r.push_back(std::move(e));
			}
		}
		if (com) {
			CoUninitialize();
		}
		return r;
	}
	// O escolhido, se ainda esta ligado; se nao, o padrao do Windows.
	inline UINT QualEntrada(const std::vector<Entrada>& a_e, std::wstring_view a_id)
	{
		const auto i = std::find_if(a_e.begin(), a_e.end(), [&](const Entrada& e) { return !a_id.empty() && e.id == a_id; });
		return i == a_e.end() ? WAVE_MAPPER : i->numero;
	}

	// O que o teste diz do volume. a_pico: 0 a 32767.
	inline const wchar_t* Volume(int a_pico, std::size_t a_cortadas)
	{
		return a_pico < 200 ? L"No sound came in. Check that it is not muted." :
		       a_cortadas > 40 ? L"Too loud: the sound is breaking up. Lower the microphone volume in Windows." :
		       a_pico < 2500  ? L"Too quiet. Raise the microphone volume in Windows, or speak closer." :
		                        L"Good volume.";
	}

	// Abre o microfone a_entrada e entrega o som de 100 em 100 ms enquanto a_segue disser que sim. O resto, menor, vem no fim.
	// Falso = nao ha microfone, ou o Windows negou. a_prova: um arquivo no lugar dele, seguido de silencio.
	template <class S, class R>
	bool Capta(UINT a_entrada, const std::vector<std::int16_t>* a_prova, S&& a_segue, R&& a_recebe)
	{
		if (a_prova) {
			std::vector<std::int16_t> b(TAXA / 10);
			for (std::size_t k = 0; a_segue();) {
				Sleep(100);
				for (auto& x : b) {
					x = k < a_prova->size() ? (*a_prova)[k++] : static_cast<std::int16_t>(0);
				}
				a_recebe(b.data(), b.size(), false);
			}
			return true;
		}
		bool tem = false;
		const auto ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		WAVEFORMATEX f{ WAVE_FORMAT_PCM, 1, TAXA, TAXA * 2, 2, 16, 0 };
		HWAVEIN h = nullptr;
		if (waveInOpen(&h, a_entrada, &f, reinterpret_cast<DWORD_PTR>(ev), 0, CALLBACK_EVENT | (a_entrada == WAVE_MAPPER ? 0 : WAVE_MAPPED)) == MMSYSERR_NOERROR) {
			std::vector<std::int16_t> b[4];
			WAVEHDR c[4]{};
			for (int i = 0; i < 4; ++i) {
				b[i].resize(TAXA / 10);
				c[i].lpData = reinterpret_cast<LPSTR>(b[i].data());
				c[i].dwBufferLength = static_cast<DWORD>(b[i].size() * 2);
				waveInPrepareHeader(h, &c[i], sizeof(WAVEHDR));
				waveInAddBuffer(h, &c[i], sizeof(WAVEHDR));
			}
			tem = waveInStart(h) == MMSYSERR_NOERROR;
			int vez = 0;
			while (tem && a_segue()) {
				WaitForSingleObject(ev, 100);
				for (; c[vez].dwFlags & WHDR_DONE; vez = (vez + 1) % 4) {
					a_recebe(b[vez].data(), static_cast<std::size_t>(c[vez].dwBytesRecorded / 2), false);
					c[vez].dwBytesRecorded = 0;
					waveInAddBuffer(h, &c[vez], sizeof(WAVEHDR));
				}
			}
			waveInReset(h);  // devolve o que ja estava gravado pela metade
			for (int k = 0; tem && k < 4; ++k, vez = (vez + 1) % 4) {
				a_recebe(b[vez].data(), static_cast<std::size_t>(c[vez].dwBytesRecorded / 2), true);
			}
			for (auto& x : c) {
				waveInUnprepareHeader(h, &x, sizeof(x));
			}
			waveInClose(h);
		}
		CloseHandle(ev);
		return tem;
	}

	// Uma fala: grava enquanto a_segura for verdade, ou ate a pessoa se calar. a_tem falso = sem microfone.
	// a_nivel: dez vezes por segundo, o volume da voz.
	template <class F>
	std::vector<std::int16_t> Grava(const std::atomic<bool>& a_segura, bool& a_tem, const Escuta& a_e, Voz& a_voz, F&& a_nivel, UINT a_entrada, const std::vector<std::int16_t>* a_prova = nullptr)
	{
		std::vector<std::int16_t> r;
		const auto maximo = static_cast<std::size_t>(std::clamp(a_e.maximo, 3.0F, 60.0F) * TAXA);
		std::size_t ouvi = 0;
		a_tem = Capta(a_entrada, a_prova, [&] { return a_segura && r.size() < maximo && !Chega(a_voz, a_e); }, [&](const std::int16_t* a_p, std::size_t a_n, bool a_fim) {
			r.insert(r.end(), a_p, a_p + a_n);
			if (a_fim) {
				return;
			}
			int alto = 0;
			for (; ouvi + PASSO <= r.size(); ouvi += PASSO) {
				a_voz.Ouve(r.data() + ouvi, PASSO);
				alto = std::max(alto, a_voz.Nivel());
			}
			a_nivel(alto);
		});
		return r;
	}

	// O microfone que fica aberto: corta o som em frases e entrega cada uma. O que nao passa do volume de uma voz se perde aqui mesmo.
	class Vela
	{
	public:
		Vela(const Escuta& a_e) :
			voz(a_e.sensivel), silencio(a_e.silencio > 0 ? std::clamp(a_e.silencio, 0.4F, 5.0F) : 1.0F), maximo(std::clamp(a_e.maximo, 3.0F, 20.0F))
		{}
		// O som que chegou. Devolve a frase que acabou de terminar, ou nada.
		std::vector<std::int16_t> Ouve(const std::int16_t* a_p, std::size_t a_n, bool a_surdo)
		{
			std::vector<std::int16_t> frase;
			som.insert(som.end(), a_p, a_p + a_n);
			nivel = 0;
			for (; ouvi + PASSO <= som.size(); ouvi += PASSO) {
				voz.Ouve(som.data() + ouvi, PASSO);
				++n;
				if (a_surdo) {
					voz.Recomeca();
				}
				nivel = voz.Falou() ? std::max(nivel, std::max(voz.Nivel(), 1)) : nivel;
				if (voz.Falou() && (voz.Calado() >= silencio || static_cast<float>(n - voz.Comeco()) * 0.02F >= maximo)) {
					if (voz.Fim() - voz.Comeco() >= 12) {  // um quarto de segundo: menos que isso nao e palavra
						const auto de = std::max(voz.Comeco(), tirei + 15) - 15 - tirei, ate = voz.Fim() + 20 - tirei;
						frase.assign(som.begin() + static_cast<std::ptrdiff_t>(de * PASSO), som.begin() + static_cast<std::ptrdiff_t>(std::min(ate * PASSO, ouvi + PASSO)));
					}
					voz.Recomeca();
					nivel = 0;
				}
			}
			// Fora de uma frase, so o ultimo meio segundo fica na memoria.
			if (constexpr std::size_t GUARDA = 25; !voz.Falou() && ouvi / PASSO > GUARDA) {
				const auto k = ouvi / PASSO - GUARDA;
				som.erase(som.begin(), som.begin() + static_cast<std::ptrdiff_t>(k * PASSO));
				ouvi -= k * PASSO;
				tirei += k;
			}
			return frase;
		}
		int Nivel() const { return nivel; }  // 0 = ninguem esta falando
		std::size_t Guardado() const { return som.size(); }

	private:
		Voz voz;
		std::vector<std::int16_t> som;
		std::size_t ouvi{ 0 }, tirei{ 0 }, n{ 0 };  // em som; passos ja jogados fora; passos ao todo
		float silencio, maximo;
		int nivel{ 0 };
	};

	// Chamaram algum deles? a_quem: "Hawthorne, Tessa/Tesser": depois da barra, como o reconhecedor costuma ouvir o nome.
	// Devolve a frase, com o nome escrito certo; vazio = nao era com eles.
	inline std::string Chamou(const std::string& a_t, const std::string& a_quem)
	{
		const auto so = [](std::string_view a_s) {
			std::string r;
			for (const char c : a_s) {
				if (const auto u = static_cast<unsigned char>(c); u >= 0x80 || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9')) {
					r += c;
				} else if (u >= 'A' && u <= 'Z') {
					r += static_cast<char>(c + 32);
				}
			}
			return r;
		};
		const auto corta = [](const std::string& a_s, char a_c) {
			std::vector<std::string> v;
			std::istringstream f(a_s);
			for (std::string x; a_c == ' ' ? static_cast<bool>(f >> x) : static_cast<bool>(std::getline(f, x, a_c));) {
				v.push_back(x);
			}
			return v;
		};
		auto p = corta(a_t, ' ');
		bool chamou = false;
		for (const auto& um : corta(a_quem, ',')) {
			const auto formas = corta(um, '/');
			for (std::size_t f = 0; f < formas.size(); ++f) {
				std::vector<std::string> alvo;
				for (const auto& x : corta(formas[f], ' ')) {
					if (auto s = so(x); !s.empty()) {
						alvo.push_back(std::move(s));
					}
				}
				for (std::size_t i = 0; !alvo.empty() && i + alvo.size() <= p.size(); ++i) {
					bool igual = true;
					std::string fim;
					for (std::size_t k = 0; igual && k < alvo.size(); ++k) {
						const auto s = so(p[i + k]);
						igual = s == alvo[k];
						if (!igual && k + 1 == alvo.size() && s == alvo[k] + "s") {
							igual = true;
							fim = p[i + k].find('\'') != std::string::npos ? "'s" : "s";
						}
					}
					if (!igual) {
						continue;
					}
					chamou = true;
					if (f) {
						const auto ponto = Ponto(p[i + alvo.size() - 1]);
						p[i] = SoNome(formas[0]) + fim + ponto;
						p.erase(p.begin() + static_cast<std::ptrdiff_t>(i) + 1, p.begin() + static_cast<std::ptrdiff_t>(i + alvo.size()));
					}
				}
			}
		}
		std::string r;
		for (const auto& x : p) {
			r += (r.empty() ? "" : " ") + x;
		}
		return chamou ? r : std::string{};
	}
}
