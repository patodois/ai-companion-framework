// AI Companion Framework: o programa que roda ao lado de um jogo. Nao sabe nada de nenhum jogo: tudo chega pela ligacao (comum/protocolo.h).
//   /window <secao>  a janela do programa: service (a do servico escolhido), key, plan, account ou microphone; com /settings "<x=y, um por linha>", os ajustes do jogo.
//                    Sem argumentos, a do servico. Se ja estiver aberta, so muda de secao.
//   /run <pid do jogo>  liga a voz, espera as frases do jogo, chama o modelo e devolve as falas
//   Os dois aceitam /data <pasta>: memoria, vozes e settings.ini. /run aceita ainda /logs <pasta> e /characters <pasta dos perfis>.
// A chave so existe no cofre do Windows e no cabecalho enviado ao endereco do modelo. Nunca vai para log.
#define NOMINMAX
#include <winsock2.h>
#include <Windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincred.h>
#include <winhttp.h>
#include <ws2tcpip.h>

#include "../comum/pecas.h"
#include "../comum/protocolo.h"
#include "chatgpt.h"
#include "conta.h"
#include "contexto.h"
#include "custo.h"
#include "ditado.h"
#include "formato.h"
#include "lingua.h"
#include "memoria.h"
#include "texto.h"
#include "timbre.h"
#include "visao.h"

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
	// ------------------------------------------------------------ utilidades
	fs::path g_pasta;    // a do programa
	fs::path g_pessoal;  // /data: o que e so deste PC
	fs::path g_quemSao;  // /characters: uma pasta por personagem, com profile.txt
	fs::path g_motorJunto;  // o motor e a voz que o jogo trouxe
	std::mutex g_logTrava;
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
	void Log(const char* a_f, A... a_a)
	{
		char b[600];
		std::snprintf(b, sizeof(b), a_f, a_a...);
		SYSTEMTIME t;
		GetLocalTime(&t);
		char h[32];
		std::snprintf(h, sizeof(h), "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
		std::scoped_lock l(g_logTrava);
		if (g_log) {
			g_log << h << b << std::endl;
		}
	}

	std::string LeArquivo(const fs::path& a_p)
	{
		std::ifstream f(a_p, std::ios::binary);
		std::string s(std::istreambuf_iterator<char>(f), {});
		while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') {
			s.pop_back();
		}
		return s;
	}

	// O que veio do jogo, como "Secao.nome": o que o jogador escolheu, e o que nao muda ate o jogo fechar. A chave nunca passa por aqui.
	std::mutex g_menuTrava;
	std::map<std::wstring, std::wstring> g_menu, g_doJogoFixo;

	std::wstring Ini(const wchar_t* a_secao, const wchar_t* a_k, const wchar_t* a_d)
	{
		{
			std::scoped_lock l(g_menuTrava);
			for (const auto* m : { &g_menu, &g_doJogoFixo }) {
				if (const auto i = m->find(std::wstring(a_secao) + L"." + a_k); i != m->end() && !i->second.empty()) {
					return i->second;
				}
			}
		}
		// O que a pessoa escreveu no arquivo dela vale mais que o padrao, e atualizar nao apaga.
		wchar_t b[1024]{};
		GetPrivateProfileStringW(a_secao, a_k, L"", b, 1024, (g_pessoal / "settings.ini").c_str());
		if (!b[0]) {
			GetPrivateProfileStringW(a_secao, a_k, a_d, b, 1024, (g_pasta / "AICompanionFramework.ini").c_str());
		}
		return b;
	}

	// Os trechos que so o jogo sabe: o nome dele, as acoes que aceita... Vazio = sem aquele trecho.
	std::string DoJogo(const wchar_t* a_k) { return U8(Ini(L"World", a_k, L"")); }

	// Placa ou processador, pelo menu.
	bool NoProcessador(const wchar_t* a_secao) { return Ini(a_secao, L"device", L"") == L"cpu" || Ini(a_secao, L"backend", L"") == L"cpu"; }

	// ------------------------------------------------------------ contagem da partida (so numeros, nunca o que foi dito)
	struct Contagem
	{
		std::atomic<int> falas{ 0 }, letrasJogador{ 0 }, respostas{ 0 }, letrasVoz{ 0 }, msVoz{ 0 }, entrada{ 0 }, repetida{ 0 }, saida{ 0 };
	} g_conta;
	std::uint64_t g_inicio = 0;
	fs::path g_registros;
	std::string g_sessao;  // quando este jogo abriu

	std::string Agora(const SYSTEMTIME& a_t, const char* a_f = "%04d-%02d-%02d %02d:%02d:%02d")
	{
		char b[64];
		std::snprintf(b, sizeof(b), a_f, a_t.wYear, a_t.wMonth, a_t.wDay, a_t.wHour, a_t.wMinute, a_t.wSecond);
		return b;
	}

	// Uma linha no registro de custo. Nunca abre com o que foi dito, e nunca apaga o que ja estava la.
	struct Pedida
	{
		SYSTEMTIME utc{}, local{};
		std::uint64_t tique{ GetTickCount64() };
		Pedida()
		{
			GetSystemTime(&utc);
			GetLocalTime(&local);
		}
	};
	void AnotaCusto(const Pedida& a_p, const char* a_tipo, const std::string& a_resto)
	{
		static std::mutex trava;
		if (Ini(L"Model", L"costLog", L"1") == L"0") {
			return;
		}
		std::scoped_lock l(trava);
		const auto p = g_registros / "AICompanionFramework-calls.csv";
		std::error_code ec;
		const bool novo = !fs::exists(p, ec);
		std::ofstream f(p, std::ios::app | std::ios::binary);
		char min[32];
		std::snprintf(min, sizeof(min), "%.2f", static_cast<double>(a_p.tique - g_inicio) / 60000.0);
		f << (novo ? custo::CABECALHO : "") << Agora(a_p.utc) << ',' << Agora(a_p.local) << ',' << g_sessao << ',' << min << ',' << a_tipo << ',' << a_resto << '\n';
	}
	constexpr const char* SEM_PEDIDO = ",,,,,,,,,";

	void Fecha(const char* a_motivo)
	{
		static std::once_flag uma;
		std::call_once(uma, [&] {
			const double min = static_cast<double>(GetTickCount64() - g_inicio) / 60000.0;
			Log("%s; %.1f min, %d falas, %d letras de voz", a_motivo, min, g_conta.falas.load(), g_conta.letrasVoz.load());
			AnotaCusto({}, "session_end", SEM_PEDIDO);
			if (!g_conta.falas) {
				return;
			}
			const auto p = g_registros / "AICompanionFramework-usage.csv";
			std::error_code ec;
			const bool novo = !fs::exists(p, ec);
			std::ofstream f(p, std::ios::app);
			if (novo) {
				f << "date,minutes,player_lines,player_chars,replies,voice_chars,voice_seconds,tokens_in,tokens_in_cached,tokens_out\n";
			}
			SYSTEMTIME d;
			GetLocalTime(&d);
			char b[256];
			std::snprintf(b, sizeof(b), "%04d-%02d-%02d %02d:%02d,%.1f,%d,%d,%d,%d,%.1f,%d,%d,%d\n", d.wYear, d.wMonth, d.wDay, d.wHour, d.wMinute, min, g_conta.falas.load(), g_conta.letrasJogador.load(), g_conta.respostas.load(), g_conta.letrasVoz.load(), g_conta.msVoz.load() / 1000.0, g_conta.entrada.load(), g_conta.repetida.load(), g_conta.saida.load());
			f << b;
		});
		ExitProcess(0);
	}

	// ------------------------------------------------------------ rede
	struct Endereco
	{
		std::wstring host, caminho;
		INTERNET_PORT porta{ 0 };
		bool https{ false };
		bool Local() const { return host == L"127.0.0.1" || host == L"localhost" || host == L"[::1]"; }
	};

	bool Abre(const std::wstring& a_url, Endereco& a_e)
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

	constexpr int ESPERA_MODELO = 30000;  // ate a primeira palavra da resposta

	// Devolve o codigo HTTP, ou 0 se nem chegou la. a_recebe devolve false para desistir no meio.
	int Pede(const Endereco& a_e, const wchar_t* a_verbo, const std::wstring& a_cabecalhos, const std::string& a_corpo, int a_espera, const std::function<bool(int, std::string_view)>& a_recebe)
	{
		// Proxy so para fora: o servidor de voz e deste computador.
		const auto s = WinHttpOpen(L"AICompanionFramework/0.2", a_e.Local() ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
		if (!s) {
			return 0;
		}
		WinHttpSetTimeouts(s, 8000, 8000, 15000, a_espera);
		int codigo = 0;
		const auto c = WinHttpConnect(s, a_e.host.c_str(), a_e.porta, 0);
		const auto r = c ? WinHttpOpenRequest(c, a_verbo, a_e.caminho.c_str(), nullptr, nullptr, nullptr, a_e.https ? WINHTTP_FLAG_SECURE : 0) : nullptr;
		if (r) {
			// Sem seguir desvios: a chave nao pode ir parar em outro endereco.
			DWORD nunca = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
			WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &nunca, sizeof(nunca));
			const auto n = static_cast<DWORD>(a_corpo.size());
			if (WinHttpSendRequest(r, a_cabecalhos.c_str(), static_cast<DWORD>(-1), n ? const_cast<char*>(a_corpo.data()) : nullptr, n, n, 0) && WinHttpReceiveResponse(r, nullptr)) {
				DWORD v = 0, t = sizeof(v);
				WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &v, &t, nullptr);
				codigo = static_cast<int>(v);
				char b[16384];
				for (;;) {
					// Pergunta quanto ja chegou: um ReadData direto esperaria encher a memoria toda.
					DWORD ha = 0, l = 0;
					if (!WinHttpQueryDataAvailable(r, &ha) || (ha && !WinHttpReadData(r, b, std::min<DWORD>(ha, sizeof(b)), &l))) {
						codigo = codigo == 200 ? -1 : codigo;  // caiu no meio
						break;
					}
					if (!l || !a_recebe(codigo, std::string_view(b, l))) {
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
		return codigo;
	}

	// ------------------------------------------------------------ modelo e chave
	struct Modelo
	{
		std::wstring url;
		Endereco onde;
		std::string nome;
		bool certo{ false };
		bool conta{ false };  // a conta do jogador em um servico que monta o pedido (conta.h); url = o comeco dos enderecos dele
		bool plano{ false };  // o plano do ChatGPT de quem joga (chatgpt.h), em vez de uma chave
		formato::Qual formato{ formato::kComum };
		bool PrecisaChave() const { return conta || plano || !onde.Local(); }
		Endereco Em(const wchar_t* a_fim) const
		{
			auto e = onde;
			e.caminho += a_fim;
			return e;
		}
		std::string Origem() const
		{
			const bool comum = onde.porta == (onde.https ? 443 : 80);
			return (onde.https ? "https://" : "http://") + U8(onde.host) + (comum ? "" : ":" + std::to_string(onde.porta));
		}
		std::wstring Cofre() const { return Ini(L"Key", L"entry", L"AICompanionFramework") + L":" + onde.host; }  // o nome da chave no Gerenciador de Credenciais
	};

	bool PorConta() { return Ini(L"Model", L"kind", L"") == L"account"; }

	bool PeloPlano() { return Ini(L"Model", L"kind", L"") == L"chatgpt"; }

	Modelo FazModelo(bool a_conta, bool a_plano, const std::wstring& a_url, const std::string& a_nome)
	{
		Modelo m;
		m.conta = a_conta;
		m.plano = a_plano;
		m.url = a_url;
		m.certo = Abre(m.url, m.onde) && (m.onde.https || m.onde.Local()) && (!m.conta || conta::LIGADA);  // chave nunca sai sem criptografia
		m.certo = m.certo && (!m.plano || m.onde.Local() || m.url == chatgpt::API);  // o login do ChatGPT so vai para a OpenAI
		m.formato = m.plano ? formato::kRespostas : m.conta ? formato::kComum : formato::De(m.onde.caminho);
		m.nome = m.conta ? "account" : a_nome;
		return m;
	}
	Modelo LeModelo()
	{
		const bool plano = PeloPlano();
		return FazModelo(PorConta(), plano, Ini(L"Model", L"url", plano ? chatgpt::API : L"https://api.deepseek.com/chat/completions"), U8(Ini(L"Model", L"model", plano ? L"auto" : L"deepseek-flash")));
	}

	void AnotaPedido(const Pedida& a_p, const char* a_tipo, const Modelo& a_m, int a_vez, const char* a_fim, int a_codigo, const custo::Uso& a_u)
	{
		const auto rota = U8(a_m.onde.host);
		const bool pico = custo::TemPreco(rota, a_m.nome) && custo::Pico(a_p.utc.wDayOfWeek, a_p.utc.wHour);
		const auto n = [&](int a_n) { return a_u.Veio() ? std::to_string(a_n) : std::string{}; };
		AnotaCusto(a_p, a_tipo, custo::Campo(a_m.nome) + "," + custo::Campo(rota) + "," + std::to_string(a_vez) + "," + a_fim + "," + std::to_string(a_codigo) + "," + n(a_u.entrada) + "," + n(a_u.cache) + "," + n(a_u.saida) + "," + (pico ? "1" : "0") + "," + custo::Preco(rota, a_m.nome, a_m.onde.Local(), a_u, pico));
	}

	std::wstring LeChave(const Modelo& a_m)
	{
		PCREDENTIALW c = nullptr;
		std::wstring k;
		if (CredReadW(a_m.Cofre().c_str(), CRED_TYPE_GENERIC, 0, &c)) {
			k.assign(reinterpret_cast<const wchar_t*>(c->CredentialBlob), c->CredentialBlobSize / sizeof(wchar_t));
			SecureZeroMemory(c->CredentialBlob, c->CredentialBlobSize);
			CredFree(c);
		}
		return k;
	}

	bool GuardaChave(const Modelo& a_m, std::wstring& a_k)
	{
		CREDENTIALW c{};
		const auto alvo = a_m.Cofre();
		c.Type = CRED_TYPE_GENERIC;
		c.TargetName = const_cast<wchar_t*>(alvo.c_str());
		c.UserName = const_cast<wchar_t*>(L"api-key");
		c.CredentialBlob = reinterpret_cast<BYTE*>(a_k.data());
		c.CredentialBlobSize = static_cast<DWORD>(a_k.size() * sizeof(wchar_t));
		c.Persist = CRED_PERSIST_LOCAL_MACHINE;
		return CredWriteW(&c, 0) != 0;
	}

	// ------------------------------------------------------------ o plano do ChatGPT
	struct SoUm  // o jogo e a janela podem estar abertos juntos, e o que renova o login so vale uma vez
	{
		HANDLE h{ CreateMutexW(nullptr, FALSE, L"Local\\AICompanionFramework-ChatGPT") };
		SoUm() { WaitForSingleObject(h, 40000); }
		~SoUm()
		{
			ReleaseMutex(h);
			CloseHandle(h);
		}
	};
	fs::path CofreDoPlano() { return g_pessoal / "chatgpt.bin"; }
	std::string Emissor()  // outro endereco so deste PC, para as provas
	{
		const auto u = Ini(L"ChatGPT", L"auth", L"");
		Endereco e;
		return !u.empty() && Abre(u, e) && e.Local() ? U8(u) : chatgpt::EMISSOR;
	}
	int PedeForma(const std::string& a_url, const std::string& a_corpo, std::string& a_r)
	{
		Endereco e;
		a_r.clear();
		return !Abre(W(a_url), e) ? 0 : Pede(e, a_corpo.empty() ? L"GET" : L"POST", L"Content-Type: application/x-www-form-urlencoded\r\nAccept: application/json\r\n", a_corpo, 15000, [&](int, std::string_view p) {
			a_r += p;
			return a_r.size() < 200000;
		});
	}

	// O acesso de agora, renovado se estiver no fim. Vazio = a_codigo diz por que.
	std::wstring Acesso(int& a_codigo)
	{
		const SoUm um;
		auto c = chatgpt::Abre(CofreDoPlano());
		if (!c.Ligada()) {
			a_codigo = 401;
			return {};
		}
		const auto agora = static_cast<long long>(time(nullptr));
		if (c.ate - agora < 120 || c.ate - agora > 24 * 3600) {  // o segundo caso: mexeram no relogio
			std::string r;
			bool pode = false;
			const int k = PedeForma(Emissor() + "/api/accounts/oauth/token", "grant_type=refresh_token&client_id=" + chatgpt::Url(c.cliente) + "&refresh_token=" + chatgpt::Url(c.renova) + "&resource=" + chatgpt::Url(chatgpt::RECURSO), r);
			if (k == 200 && chatgpt::LeTroca(r, agora, c, pode)) {
				if (!chatgpt::Guarda(CofreDoPlano(), c)) {
					Log("plano do ChatGPT: nao consegui guardar o login renovado");
				}
			} else if (k >= 400 && k < 500 && chatgpt::Acabou(r)) {
				Log("plano do ChatGPT: o login acabou (%d)", k);
				c.Sai();
				chatgpt::Guarda(CofreDoPlano(), c);
				a_codigo = 401;
				return {};
			} else if (c.ate <= agora) {
				Log("plano do ChatGPT: nao renovou agora (%d)", k);
				a_codigo = k > 0 ? 503 : 0;
				return {};
			}
			SecureZeroMemory(r.data(), r.size());
		}
		return W(c.acesso);
	}

	// Ha com o que se apresentar?
	bool Ligado(const Modelo& a_m) { return !a_m.PrecisaChave() || (a_m.plano ? chatgpt::Abre(CofreDoPlano()).Ligada() : !LeChave(a_m).empty()); }

	// Falso = nem adianta mandar, e a_codigo diz por que.
	bool Cabecalhos(const Modelo& a_m, std::wstring& a_h, int& a_codigo)
	{
		a_h = L"Content-Type: application/json\r\nAccept: text/event-stream\r\n";
		if (a_m.formato == formato::kAnthropic) {
			a_h += L"anthropic-version: 2026-10-21\r\n";
			a_h += formato::TemReserva(a_m.nome) ? L"anthropic-beta: server-side-fallback-2026-07-01\r\n" : L"";
		}
		if (a_m.PrecisaChave()) {
			auto k = a_m.plano ? Acesso(a_codigo) : LeChave(a_m);
			if (a_m.plano && k.empty()) {
				return false;
			}
			a_h += (a_m.formato == formato::kAnthropic ? L"x-api-key: " : L"Authorization: Bearer ") + k + L"\r\n";
			SecureZeroMemory(k.data(), k.size() * sizeof(wchar_t));
		}
		return true;
	}

	// O plano nao diz de antemao que modelos a conta tem. Sem um escolhido no menu, pergunta uma vez. Devolve 200, ou por que nao deu.
	std::mutex g_doPlanoTrava;
	std::string g_doPlano;
	int Completa(Modelo& a_m)
	{
		if (!a_m.plano || (!a_m.nome.empty() && a_m.nome != "auto")) {
			return 200;
		}
		std::scoped_lock l(g_doPlanoTrava);
		if (g_doPlano.empty()) {
			std::wstring h;
			int c = 0;
			if (!Cabecalhos(a_m, h, c)) {
				return c;
			}
			auto e = a_m.onde;
			e.caminho = e.caminho.substr(0, e.caminho.rfind(L'/')) + L"/models";
			std::string b;
			c = Pede(e, L"GET", h, "", 10000, [&](int, std::string_view p) {
				b += p;
				return b.size() < 2000000;
			});
			json::Valor v;
			const bool leu = json::Leitor(b).Le(v);
			if (c != 200) {
				const int r = leu ? formato::Razao(v) : 0;
				return r ? r : c;
			}
			g_doPlano = leu ? formato::Escolhe(v) : "";
			if (g_doPlano.empty()) {
				return formato::kPlanoNaoVale;
			}
			Log("plano do ChatGPT: modelo %s", g_doPlano.c_str());
		}
		a_m.nome = g_doPlano;
		return 200;
	}

	// Modelos que nao conhecem os ajustes de resposta rapida: descoberto na primeira recusa, vale ate o programa fechar.
	std::mutex g_semAjustesTrava;
	std::set<std::string> g_semAjustes;

	std::string Pedido(const Modelo& a_m, const std::string& a_mensagens, int a_maximo, double a_temperatura = 1.0)
	{
		if (a_m.formato != formato::kComum) {  // nenhum dos dois aceita temperatura nos modelos de hoje
			auto b = formato::Corpo(a_m.formato, a_m.nome, a_mensagens, a_maximo, a_m.plano);
			std::scoped_lock l(g_semAjustesTrava);
			const auto menos = g_semAjustes.contains(a_m.nome) ? formato::SemAjustes(a_m.formato, a_m.nome, b) : std::string{};
			return menos.empty() ? b : menos;
		}
		char t[16]{};
		std::snprintf(t, sizeof(t), "%.1f", a_temperatura);
		const bool openai = a_m.onde.host == L"api.openai.com";  // os modelos novos de la trocaram o nome do teto e recusam temperatura
		std::string b = "{\"model\":" + json::Aspas(a_m.nome) + ",\"stream\":true,\"stream_options\":{\"include_usage\":true},\"" + (openai ? "max_completion_tokens" : "max_tokens") + "\":" + std::to_string(a_maximo) + (openai ? ""s : ",\"temperature\":"s + t);
		if (a_m.onde.host == L"api.deepseek.com") {
			b += ",\"thinking\":{\"type\":\"disabled\"}";  // conversa rapida: sem pensar antes
		}
		return b + ",\"messages\":[" + a_mensagens + "]}";
	}

	// Manda e vai entregando o que chega, igual para qualquer servico. a_segue e perguntado a cada pedaco da rede: falso = desistir.
	// Devolve o codigo HTTP, um dos motivos de formato.h, 0 se nem chegou la, ou -1 se parou no meio.
	int Conversa(const Modelo& a_m, const Endereco& a_onde, std::string a_corpo, int a_espera, custo::Uso& a_uso, const std::function<void(const formato::Pedaco&)>& a_pedaco, const std::function<bool()>& a_segue)
	{
		for (;;) {
			std::wstring h;
			int codigo = 0;
			if (!Cabecalhos(a_m, h, codigo)) {
				return codigo;
			}
			Eventos ev;
			std::string mal;  // o que o servico escreveu ao recusar
			bool fim = false, parei = false;
			int erro = 0;
			codigo = Pede(a_onde, L"POST", h, a_corpo, a_espera, [&](int k, std::string_view p) {
				if (k == 200) {
					ev.Mais(p, [&](std::string_view l) {
						json::Valor v;
						if (l == "[DONE]" || !json::Leitor(l).Le(v)) {
							return;
						}
						const auto d = formato::Le(a_m.formato, v, a_uso);
						erro = erro ? erro : d.erro;
						fim = fim || d.fim;
						a_pedaco(d);
					});
				} else if (mal.size() < 8000) {
					mal += p;
				}
				parei = !a_segue();
				return !parei;
			});
			SecureZeroMemory(h.data(), h.size() * sizeof(wchar_t));
			if (codigo == 200) {
				// So o formato comum pode acabar sem dizer que acabou.
				return erro ? erro : a_m.formato != formato::kComum && !fim && !parei ? -1 : 200;
			}
			if (codigo < 400 || a_m.conta) {
				return codigo;
			}
			const int razao = formato::Razao(mal);
			if (codigo == 400 && !razao && (formato::Tem(mal, "reasoning") || formato::Tem(mal, "thinking") || formato::Tem(mal, "effort") || formato::Tem(mal, "output_config"))) {
				auto menos = formato::SemAjustes(a_m.formato, a_m.nome, a_corpo);
				if (!menos.empty()) {
					Log("modelo: %s nao aceita os ajustes de resposta rapida; vai sem eles", a_m.nome.c_str());
					std::scoped_lock l(g_semAjustesTrava);
					g_semAjustes.insert(a_m.nome);
					a_corpo = std::move(menos);
					continue;
				}
			}
			if (a_m.plano && (codigo == 400 || codigo == 404)) {  // a conta pode ter perdido o modelo: pergunta de novo na proxima
				std::scoped_lock l(g_doPlanoTrava);
				g_doPlano.clear();
			}
			return razao ? razao : codigo == 529 ? 503 : a_m.plano && codigo == 403 ? formato::kPlanoNaoVale : codigo;
		}
	}

	// So para o que ele diz. O resumo da memoria fica sempre na mesma, para nao inventar.
	double Solto()
	{
		const auto v = Ini(L"Model", L"temperature", L"1.0");
		wchar_t* fim = nullptr;
		const double t = std::wcstod(v.c_str(), &fim);
		return fim == v.c_str() ? 1.0 : std::clamp(t, 0.0, 2.0);
	}

	const char* Explica(int a_codigo, bool a_plano = false)
	{
		if (a_plano && a_codigo == 401) {
			return "Your ChatGPT login has ended. Connect it again with the AI Key button in the menu.";
		}
		switch (a_codigo) {
		case formato::kLimiteDoPlano: return "Your ChatGPT plan has reached its usage limit. Press Manage Usage in the AI Key window to see it.";
		case formato::kPlanoNaoVale: return "This ChatGPT account cannot use its plan here. Choose a service with an API key instead.";
		case formato::kRecusou: return "The AI model declined to answer that.";
		case 0: case -1: return "Could not reach the AI model. Check your connection.";
		case 400: case 404: case 422: return "The AI model refused the request. Check the model name.";
		case 401: case 403: return "The API key was refused. Fix it with the AI Key button in the menu.";
		case 402: return "Your AI account is out of credit.";
		case 429: return "The AI model is busy. Try again in a moment.";
		default: return "The AI model is having trouble. Try again in a moment.";
		}
	}

	// ------------------------------------------------------------ a conta do jogador
	// Quanto ainda cabe na conta. Falso = nao deu para saber.
	bool VeCota(const Modelo& a_m, conta::Cota& a_c, int* a_codigo = nullptr)
	{
		std::string b;
		std::wstring h;
		int c = 0;
		Cabecalhos(a_m, h, c);
		c = Pede(a_m.Em(L"/account"), L"GET", h, "", 10000, [&](int, std::string_view p) {
			b += p;
			return b.size() < 20000;
		});
		if (a_codigo) {
			*a_codigo = c;
		}
		return c == 200 && conta::LeCota(b, a_c);
	}

	std::string Motivo(const Modelo& a_m, int a_codigo)
	{
		if (!a_m.conta) {
			return Explica(a_codigo, a_m.plano);
		}
		conta::Cota c;
		if (a_codigo == 402) {
			VeCota(a_m, c);
		}
		return conta::Explica(a_codigo, U8(a_m.onde.host), c);
	}

	// Sem cota, os comentarios nem tentam por meia hora: so quem esta jogando recebe a explicacao.
	std::atomic<std::uint64_t> g_semCotaAte{ 0 };

	// ------------------------------------------------------------ voz (servidor local)
	std::atomic<int> g_portaVoz{ 0 };
	std::atomic<int> g_voz{ 0 };  // 0 = ligando, 1 = pronta, 2 = sem voz

	int PortaLivre()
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

	// As gravacoes de um companion: uma por ocasiao (calm.wav, worried.wav...), cada uma com um .txt que diz o mesmo.
	// Ate mais duas do mesmo tom (calm.2.wav, calm.3.wav) deixam a voz mais parecida; com cinco o motor fica sem memoria.
	// Quem escolhe a ocasiao e o modelo; o motor guarda cada gravacao ja preparada, entao trocar nao custa.
	std::atomic<bool> g_variasGravacoes{ false };  // so o Audio8 clona de varias
	std::atomic<bool> g_aosPoucos{ false };        // o motor manda o som em pedacos

	struct Vozes
	{
		struct Uma
		{
			std::string ocasiao, wav, dito;
			std::vector<std::pair<std::string, std::string>> mais;  // calm.2.wav, calm.3.wav: outras do mesmo tom
		};
		std::vector<Uma> lista;
		std::string tom;  // tone.txt; vazio = o som como o modelo fez
		const Uma& Para(const std::string& a_o) const
		{
			const Uma* calma = &lista.front();
			for (const auto& v : lista) {
				if (v.ocasiao == a_o) {
					return v;
				}
				calma = v.ocasiao == "calm" ? &v : calma;
			}
			return *calma;
		}
	};

	Vozes LeVozes(const std::string& a_quem)
	{
		Vozes r;
		std::error_code ec;
		const auto pasta = g_pessoal / "voices" / a_quem;
		for (const auto& d : fs::directory_iterator(pasta, ec)) {
			const auto o = U8(d.path().stem().wstring());
			auto dito = LeArquivo(fs::path(d.path()).replace_extension(".txt"));
			if (d.path().extension() == L".wav" && util::IdCerto(o) && !dito.empty()) {
				Vozes::Uma u{ o, U8(d.path().wstring()), std::move(dito), {} };
				for (const wchar_t* n : { L".2", L".3" }) {
					const auto outra = pasta / (d.path().stem().wstring() + n + L".wav");
					auto t = LeArquivo(fs::path(outra).replace_extension(".txt"));
					if (std::error_code e; fs::exists(outra, e) && !t.empty()) {
						u.mais.emplace_back(U8(outra.wstring()), std::move(t));
					}
				}
				r.lista.push_back(std::move(u));
			}
		}
		std::sort(r.lista.begin(), r.lista.end(), [](const auto& a, const auto& b) { return a.ocasiao < b.ocasiao; });
		r.tom = LeArquivo(pasta / "tone.txt");
		return r;
	}

	// A gravacao que o jogo ia tocar em cada comentario. Fica nesta pasta do proprio PC enquanto o jogo esta aberto, e some depois.
	std::mutex g_doJogoTrava;
	std::map<std::uint32_t, Vozes::Uma> g_doJogo;
	fs::path PastaDoJogo() { return g_pessoal / "voices-temp"; }

	bool GuardaDoJogo(std::uint32_t a_id, const std::string& a_som, const std::string& a_dito)
	{
		const auto w = util::LeWav(a_som).value_or(util::Wav{});
		if (w.Segundos() < 0.8F || w.Segundos() > 14 || a_dito.empty()) {
			return false;  // curta demais nao ensina nada; longa demais pesa no motor
		}
		std::error_code ec;
		fs::create_directories(PastaDoJogo(), ec);
		char nome[24]{};
		std::snprintf(nome, sizeof(nome), "%016zx", std::hash<std::string>{}(a_som));
		const auto p = PastaDoJogo() / (std::string(nome) + ".wav");
		if (!fs::exists(p, ec) && !util::GravaWav(p, w)) {
			return false;
		}
		std::scoped_lock l(g_doJogoTrava);
		while (g_doJogo.size() > 8) {
			g_doJogo.erase(g_doJogo.begin());
		}
		g_doJogo[a_id] = { "game", U8(p.wstring()), a_dito, {} };
		return true;
	}

	const Vozes& VozesDe(const std::string& a_quem)
	{
		static std::mutex m;
		static std::map<std::string, Vozes> todas;
		static std::map<std::string, std::uint64_t> vazias;  // as gravacoes podem chegar com o jogo ja aberto: olha de novo de vez em quando
		static const Vozes NADA;
		std::scoped_lock l(m);
		const auto de = [&](const std::string& a_p) -> const Vozes& {
			if (const auto i = todas.find(a_p); i != todas.end()) {
				return i->second;
			}
			auto& olhei = vazias[a_p];
			if (olhei && GetTickCount64() - olhei < 2000) {
				return NADA;
			}
			olhei = GetTickCount64();
			auto v = LeVozes(a_p);
			return v.lista.empty() ? NADA : todas.emplace(a_p, std::move(v)).first->second;
		};
		// Uma pasta com o nome da voz do jogo dentro da pasta dele vale para aquele corpo: voices/ana/robot.
		if (const auto corpo = U8(Ini(L"Voice", L"body", L"")); util::IdCerto(corpo)) {
			if (const auto& v = de(a_quem + "/" + corpo); !v.lista.empty()) {
				return v;
			}
		}
		return de(a_quem);
	}

	// A frase inteira, na taxa do proprio modelo. Vazio = nao deu.
	// a_jogo: a gravacao que o jogo ia tocar agora, para seguir a entonacao dela.
	// a_sai: recebe a voz em pedacos, ja acertada, enquanto o motor faz o resto; falso = pare.
	util::Wav Sintetiza(const std::string& a_t, const Vozes& a_v, const std::string& a_ocasiao, const Vozes::Uma* a_jogo = nullptr, const std::function<bool(const util::Wav&)>& a_sai = {})
	{
		std::string b;
		Vozes::Uma com;
		if (a_jogo) {
			const auto& calma = a_v.Para("calm");
			com = *a_jogo;
			com.mais = { { calma.wav, calma.dito } };
		}
		const auto& u = a_jogo ? com : a_v.Para(a_ocasiao);
		auto amostra = "\"voice_ref\":" + json::Aspas(u.wav) + ",\"reference_text\":" + json::Aspas(u.dito);
		if (g_variasGravacoes && !u.mais.empty()) {
			// A principal por ultimo: e a que o modelo segue mais de perto.
			std::string l = "[";
			for (const auto& [wav, dito] : u.mais) {
				l += "{\"audio\":" + json::Aspas(wav) + ",\"text\":" + json::Aspas(dito) + "},";
			}
			l += "{\"audio\":" + json::Aspas(u.wav) + ",\"text\":" + json::Aspas(u.dito) + "}]";
			amostra = "\"options\":{\"multi_reference_cond\":" + json::Aspas(l) + "}";
		}
		if (g_variasGravacoes) {
			// O motor corta pelo top_p antes de aplicar a temperatura: com o padrao dele (0,8) ela quase nao faz efeito.
			const double t = _wtof(Ini(L"Voice", L"temperature", L"1.8").c_str());
			char n[64]{};
			std::snprintf(n, sizeof(n), ",\"temperature\":%.2f,\"top_p\":0.95", t > 0 ? std::clamp(t, 0.1, 1.9) : 1.8);
			amostra += n;
		}
		const Endereco e{ L"127.0.0.1", L"/v1/audio/speech", static_cast<INTERNET_PORT>(g_portaVoz.load()), false };
		// Aos poucos, o motor transforma a fala em som em pedacos de meio segundo, e a placa de video nunca fica presa numa frase inteira.
		const bool poucos = g_aosPoucos;
		const auto corpo = "{\"model\":\"voz\",\"input\":" + json::Aspas(a_t) + (poucos ? ",\"response_format\":\"pcm\",\"stream_format\":\"audio\"" : ",\"response_format\":\"wav\"") + ",\"seed\":7," + amostra + "}";
		// Mais de 40 s de som para uma frase so quer dizer que a voz se perdeu.
		constexpr std::size_t TETO = 40 * 48000 * 2;
		if (poucos && a_sai) {
			constexpr std::uint32_t TAXA = 44100;
			static std::map<std::string, float> niveis;  // o volume da ultima fala de cada voz; so o fio da voz passa aqui
			auto& nivel = niveis[u.wav];
			timbre::Corrente acerta(TAXA, a_v.tom.empty() ? timbre::Filtro{} : timbre::Faz(a_v.tom, TAXA), nivel);
			// Ja saiu voz quando se descobre que ela se perdeu: o limite acompanha o tamanho da frase.
			const auto teto = std::min(TETO, (a_t.size() / 5 + 5) * TAXA * 2);
			util::Wav todo{ TAXA, {} }, junta{ TAXA, {} };
			std::size_t usado = 0;
			bool segue = true;
			const auto anda = [&](bool a_fim) {
				const auto n = (b.size() - usado) / 2;
				std::vector<std::int16_t> x(n);
				std::memcpy(x.data(), b.data() + usado, n * 2);
				usado += n * 2;
				const auto y = acerta.Mais(x.data(), n, a_fim);
				junta.amostras.insert(junta.amostras.end(), y.begin(), y.end());
				if (segue && !junta.amostras.empty() && (a_fim || junta.amostras.size() >= TAXA / 10)) {
					segue = a_sai(junta);
					todo.amostras.insert(todo.amostras.end(), junta.amostras.begin(), junta.amostras.end());
					junta.amostras.clear();
				}
			};
			const auto k = Pede(e, L"POST", L"Content-Type: application/json\r\n", corpo, 30000, [&](int a_k, std::string_view p) {
				if (a_k == 200) {
					b.append(p);
					anda(false);
				}
				return segue && b.size() < teto;
			});
			if (segue && !b.empty()) {
				anda(true);
			}
			if (acerta.Nivel() > 0) {
				nivel = acerta.Nivel();
			}
			if (segue && (k != 200 || b.size() >= teto)) {
				Log("voz: aos poucos, parou antes do fim (codigo %d, %zu bytes)", k, b.size());
			}
			return todo;
		}
		const auto c = Pede(e, L"POST", L"Content-Type: application/json\r\n", corpo, 30000, [&](int k, std::string_view p) {
			if (k == 200) {
				b.append(p);
			}
			return b.size() < TETO;
		});
		util::Wav w;
		if (poucos) {
			w.taxa = 44100;  // o Audio8 fala sempre nesta taxa; aos poucos nao vem cabecalho
			w.amostras.resize(b.size() / 2);
			std::memcpy(w.amostras.data(), b.data(), w.amostras.size() * 2);
		} else {
			w = util::LeWav(b).value_or(util::Wav{});
		}
		if (c != 200 || w.amostras.empty() || w.Segundos() >= 40) {
			Log("voz: falhou (codigo %d, %zu bytes)", c, b.size());
			return {};
		}
		timbre::Acerta(w.amostras, w.taxa, a_v.tom.empty() ? timbre::Filtro{} : timbre::Faz(a_v.tom, w.taxa));
		return w;
	}

	// Quem passa primeiro na placa de video quando o jogo e a voz pedem ao mesmo tempo. A voz nunca fica na frente do jogo.
	HANDLE g_motor = nullptr;
	std::mutex g_motorTrava;
	void PrioridadeNaPlaca()
	{
		using poe_t = LONG(WINAPI*)(HANDLE, int);
		using le_t = LONG(WINAPI*)(HANDLE, int*);
		static const auto gdi = GetModuleHandleW(L"gdi32.dll");
		static const auto poe = reinterpret_cast<poe_t>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTSetProcessSchedulingPriorityClass")));
		static const auto le = reinterpret_cast<le_t>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTGetProcessSchedulingPriorityClass")));
		static int antes = -1;
		static HANDLE de = nullptr;
		std::scoped_lock l(g_motorTrava);
		if (std::exchange(de, g_motor) != g_motor) {
			antes = -1;  // outro processo
		}
		const auto s = Ini(L"Voice", L"gpu", L"0");
		const int quer = s == L"1" ? 1 : s == L"2" ? 2 : 0;  // 0 = so quando sobra, 1 = abaixo do jogo, 2 = igual ao jogo
		if (!g_motor || !poe || quer == antes || NoProcessador(L"Voice")) {
			return;
		}
		int agora = -1;
		const auto r = poe(g_motor, quer);
		if (le) {
			le(g_motor, &agora);
		}
		Log("voz: prioridade na placa %d pedida, %d em vigor (codigo %08lX)", quer, agora, static_cast<unsigned long>(r));
		if (r == 0) {
			antes = quer;
		}
	}

	// Abre um motor e espera ele responder. Nulo = fechou sozinho (a_fechou) ou demorou demais.
	HANDLE g_grupo = nullptr;
	HANDLE AbreMotor(const std::wstring& a_motor, std::wstring a_linha, int a_porta, bool& a_fechou)
	{
		STARTUPINFOW si{};
		si.cb = sizeof(si);
		PROCESS_INFORMATION pi{};
		a_fechou = false;
		if (!CreateProcessW(a_motor.c_str(), a_linha.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr, fs::path(a_motor).parent_path().c_str(), &si, &pi)) {
			Log("nao consegui abrir o motor (erro %lu)", GetLastError());
			return nullptr;
		}
		AssignProcessToJobObject(g_grupo, pi.hProcess);  // morre junto com este programa
		ResumeThread(pi.hThread);
		CloseHandle(pi.hThread);
		const auto inicio = GetTickCount64();
		const Endereco saude{ L"127.0.0.1", L"/health", static_cast<INTERNET_PORT>(a_porta), false };
		while (GetTickCount64() - inicio < 120000 && WaitForSingleObject(pi.hProcess, 80) == WAIT_TIMEOUT) {
			if (Pede(saude, L"GET", L"", "", 2000, [](int, std::string_view) { return true; }) == 200) {
				return pi.hProcess;
			}
		}
		a_fechou = WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0;
		TerminateProcess(pi.hProcess, 0);
		CloseHandle(pi.hProcess);
		return nullptr;
	}

	// A pasta do jogador vale mais; na falta dela, o que veio junto com o programa. Cada arquivo e procurado sozinho.
	std::wstring NoMotor(const wchar_t* a_arquivo)
	{
		std::error_code ec;
		const auto meu = g_pessoal / "engine" / a_arquivo, junto = g_motorJunto / a_arquivo;
		return (!fs::exists(meu, ec) && fs::exists(junto, ec) ? junto : meu).wstring();
	}
	std::wstring OndeMotor() { return Ini(L"Voice", L"engine", NoMotor(L"audiocpp_server.exe").c_str()); }
	std::wstring OndeVoz() { return Ini(L"Voice", L"model", NoMotor(L"voice.gguf").c_str()); }

	bool LigaVoz(bool a_poucos = true)
	{
		auto motor = OndeMotor();
		auto modelo = OndeVoz();
		std::error_code ec;
		if (!fs::exists(motor, ec) || !fs::exists(modelo, ec)) {
			Log("voz: falta %s; so legenda", !fs::exists(motor, ec) ? "o motor" : "o modelo");
			return false;
		}
		// O Audio8 e o modelo padrao; outro so se settings.ini mandar. Ele guarda cada gravacao ja preparada.
		const auto familia = Ini(L"Voice", L"family", fs::path(modelo).filename().wstring().starts_with(L"longcat") ? L"longcat_audiodit2" : L"audio8_tts");
		g_variasGravacoes = familia == L"audio8_tts";
		g_aosPoucos = a_poucos && g_variasGravacoes && Ini(L"Voice", L"pieces", L"1") != L"0";
		g_portaVoz = PortaLivre();
		auto linha = L"\"" + motor + L"\" --no-ui --host 127.0.0.1 --port " + std::to_wstring(g_portaVoz.load()) + L" --backend " + (NoProcessador(L"Voice") ? L"cpu"s : Ini(L"Voice", L"backend", L"vulkan")) +
		             (NoProcessador(L"Voice") ? L" --threads 6" : L" --threads 4") + L" --model \"" + modelo + L"\" --model-id voz --task clon --mode " + (g_aosPoucos ? L"streaming" : L"offline") + L" --family " + familia + (familia == L"audio8_tts" ? L" --session-option audio8_tts.reference_cache_slots=32" : L"") +
		             (g_aosPoucos ? L" --session-option audio8_tts.incremental_streaming=true" : L"");
		const auto t = GetTickCount64();
		bool fechou = false;
		if (const auto p = AbreMotor(motor, linha, g_portaVoz, fechou)) {
			Log("voz: motor ligado em %.1f s, %s%s", static_cast<double>(GetTickCount64() - t) / 1000.0, NoProcessador(L"Voice") ? "no processador" : "na placa", g_aosPoucos ? ", som aos poucos" : "");
			{
				std::scoped_lock l(g_motorTrava);
				g_motor = p;
			}
			PrioridadeNaPlaca();  // o Windows recusa antes de o motor abrir a placa
			return true;
		}
		if (g_aosPoucos && fechou) {
			Log("voz: o motor nao aceitou som aos poucos; volto para a frase inteira");
			return LigaVoz(false);
		}
		Log("voz: o motor fechou ou demorou demais");
		return false;
	}

	// ------------------------------------------------------------ transcricao (o mesmo motor, outro processo)
	// Os modelos que o programa conhece, do melhor para o mais leve. Medidos em 40 falas do protagonista, no processador:
	// erros de palavra 3,3%, 4,2% e 5,1%, em 0,27, 0,34 e 0,18 s por fala. O do Windows errou 54%.
	struct Escriba
	{
		const wchar_t *arquivo, *familia;
		const char* linguas;
	};
	constexpr Escriba ESCRIBAS[]{
		{ L"cohere-transcribe-2", L"cohere_asr2", "en pt es fr de it pl zh ja ko" },
		{ L"parakeet-tdt", L"parakeet_tdt", "en pt es fr de it pl ru" },
		{ L"moonshine-streaming", L"moonshine_asr", "en" },
	};

	struct Escolhido
	{
		std::wstring motor, modelo, familia;
	};
	// O pedido no menu, se esta instalado e sabe a lingua; se nao, o primeiro que serve. Vazio = fica com o do Windows.
	Escolhido QualEscriba(const std::string& a_lingua)
	{
		const auto quer = Ini(L"Microphone", L"engine", L"best");
		const fs::path pasta = Ini(L"Microphone", L"models", (g_pessoal / "engine" / "speech").c_str());
		std::error_code ec;
		// Um motor so para a transcricao, se houver um na pasta dos modelos dela; se nao, o mesmo da voz.
		const auto dele = Ini(L"Microphone", L"runtime", (pasta / L"audiocpp_server.exe").c_str());
		const auto motor = fs::exists(dele, ec) ? dele : OndeMotor();
		if (quer == L"windows" || !fs::exists(motor, ec)) {
			return {};
		}
		// Outro modelo do audio.cpp, escolhido a mao em settings.ini, passa na frente de todos.
		if (const auto meu = Ini(L"Microphone", L"model", L""), familia = Ini(L"Microphone", L"family", L""); !familia.empty() && familia.find_first_of(L"\" ") == familia.npos && meu.find(L'"') == meu.npos && fs::is_regular_file(meu, ec)) {
			return { motor, meu, familia };
		}
		Escolhido r;
		for (const auto& d : fs::directory_iterator(pasta, ec)) {
			const auto nome = d.path().filename().wstring();
			for (std::size_t i = std::size(ESCRIBAS); i--;) {
				const auto& e = ESCRIBAS[i];
				if (nome.starts_with(e.arquivo) && nome.ends_with(L".gguf") && (a_lingua.empty() || std::string_view(e.linguas).find(a_lingua) != std::string_view::npos)) {
					const auto lugar = [&](const std::wstring& f) {  // menor = melhor
						for (std::size_t k = 0; k < std::size(ESCRIBAS); ++k) {
							if (f == ESCRIBAS[k].familia) {
								return f == quer ? 0 : static_cast<int>(k) + 1;
							}
						}
						return 99;
					};
					if (lugar(e.familia) < lugar(r.familia)) {
						r = { motor, d.path().wstring(), e.familia };
					}
				}
			}
		}
		return r;
	}

	std::mutex g_escribaTrava;
	int g_portaEscriba = 0;
	bool LigaEscriba(const Escolhido& a_e)
	{
		static HANDLE processo = nullptr;
		static std::wstring qual;
		static int falhas = 0;
		std::scoped_lock l(g_escribaTrava);
		const bool cpu = Ini(L"Microphone", L"device", L"cpu") != L"gpu";
		const auto quer = a_e.modelo + (cpu ? L"|cpu" : L"|gpu");
		if (processo && WaitForSingleObject(processo, 0) == WAIT_TIMEOUT) {
			if (qual == quer) {
				return true;
			}
			TerminateProcess(processo, 0);
		}
		if (processo) {
			CloseHandle(std::exchange(processo, nullptr));
		}
		if (falhas >= 3 && qual == quer) {
			return false;  // cai sempre: fica com o do Windows
		}
		falhas = qual == quer ? falhas : 0;
		qual = quer;
		g_portaEscriba = PortaLivre();
		auto linha = L"\"" + a_e.motor + L"\" --no-ui --host 127.0.0.1 --port " + std::to_wstring(g_portaEscriba) + L" --backend " + (cpu ? L"cpu"s : Ini(L"Voice", L"backend", L"vulkan")) +
		             L" --threads " + std::to_wstring(std::clamp(_wtoi(Ini(L"Microphone", L"threads", L"4").c_str()), 1, 16)) + L" --model \"" + a_e.modelo + L"\" --model-id escriba --task asr --mode offline --family " + a_e.familia + L" --idle-unload-ms 600000";  // dez minutos sem uso: devolve a memoria
		const auto t = GetTickCount64();
		bool fechou = false;
		processo = AbreMotor(a_e.motor, linha, g_portaEscriba, fechou);
		falhas += processo ? 0 : 1;
		Log("transcricao: %s %s em %.1f s, %s", U8(fs::path(a_e.modelo).stem().wstring()).c_str(), processo ? "pronta" : "nao ligou", static_cast<double>(GetTickCount64() - t) / 1000.0, cpu ? "no processador" : "na placa");
		return processo != nullptr;
	}

	// Falso = o modelo nao trabalhou. O som vai so para este PC, e nunca para um arquivo.
	bool EscreveLocal(const Escolhido& a_e, const std::vector<std::int16_t>& a_som, const std::string& a_lingua, const std::string& a_nomes, std::string& a_texto)
	{
		if (a_e.modelo.empty() || !LigaEscriba(a_e)) {
			return false;
		}
		util::Wav w;
		w.taxa = ditado::TAXA;
		w.amostras = a_som;
		const auto parte = [](const char* a_n) { return "--aicompanion\r\nContent-Disposition: form-data; name=\""s + a_n + "\""; };
		auto corpo = parte("model") + "\r\n\r\nescriba\r\n";
		if (!a_lingua.empty() && a_e.familia == L"cohere_asr2") {
			corpo += parte("language") + "\r\n\r\n" + a_lingua + "\r\n";
		}
		// Os nomes do jogo, antes de ouvir. O motor que ainda nao usa a lista a ignora.
		if (const auto l = a_e.familia == L"cohere_asr2" ? ditado::ListaDeNomes(a_nomes, 500) : ""s; !l.empty()) {
			corpo += parte("prompt") + "\r\n\r\n" + l + "\r\n";
		}
		corpo += parte("file") + "; filename=\"a.wav\"\r\nContent-Type: audio/wav\r\n\r\n" + util::FazWav(w) + "\r\n--aicompanion--\r\n";
		std::string b;
		const Endereco e{ L"127.0.0.1", L"/v1/audio/transcriptions", static_cast<INTERNET_PORT>(g_portaEscriba), false };
		const auto c = Pede(e, L"POST", L"Content-Type: multipart/form-data; boundary=aicompanion\r\n", corpo, 30000, [&](int, std::string_view p) {
			b += p;
			return b.size() < 1024 * 1024;
		});
		json::Valor v;
		if (c != 200 || !json::Leitor(b).Le(v)) {
			Log("transcricao: falhou (codigo %d)", c);
			return false;
		}
		a_texto = memoria::UmaLinha(v["text"].texto);
		return true;
	}

	// ------------------------------------------------------------ conversa
	template <class T>
	class Fila
	{
	public:
		void Poe(T a_t)
		{
			{
				std::scoped_lock l(m);
				q.push_back(std::move(a_t));
			}
			c.notify_one();
		}
		T Tira()
		{
			std::unique_lock l(m);
			c.wait(l, [&] { return !q.empty(); });
			T t = std::move(q.front());
			q.pop_front();
			return t;
		}

		bool Tem()
		{
			std::scoped_lock l(m);
			return !q.empty();
		}

	private:
		std::mutex m;
		std::condition_variable c;
		std::deque<T> q;
	};

	HANDLE g_volta = INVALID_HANDLE_VALUE;
	std::mutex g_voltaTrava;
	std::atomic<std::uint32_t> g_vez{ 0 };      // id da linha mais nova; o que for de outra e jogado fora
	Fila<canal::Quadro> g_linhas;
	Fila<canal::Quadro> g_paraVoz;
	std::string g_atual;                          // companion com quem se fala; so o fio que le o cano escreve
	std::mutex g_atualTrava;
	std::atomic<std::uint64_t> g_aquecer{ 0 };    // ate quando vale a pena deixar gravacoes prontas

	std::atomic<bool> g_ligar{ false };

	// Quando a fala do jogador chega, para de preparar: a resposta vem primeiro.
	void Prepara(const std::string& a_quem, bool a_escrevendo)
	{
		if (!util::IdCerto(a_quem)) {
			return;
		}
		{
			std::scoped_lock l(g_atualTrava);
			g_atual = a_quem;
		}
		g_aquecer = a_escrevendo ? GetTickCount64() + 15000 : 0;
		g_ligar = true;
	}

	// Liga o motor na primeira conversa. Depois, enquanto o jogador escreve (partida pausada), deixa as gravacoes prontas.
	void FioDoMotor()
	{
		std::map<std::string, std::size_t> prontas;
		while (!g_ligar) {
			Sleep(50);
		}
		auto onde = NoProcessador(L"Voice");
		bool ok = LigaVoz();
		bool primeira = true;
		int quedas = 0;
		for (;; Sleep(100)) {
			// Trocou de lugar no menu, ou o motor caiu (o driver da placa reiniciou, por exemplo): liga outra vez.
			const bool caiu = ok && WaitForSingleObject(g_motor, 0) == WAIT_OBJECT_0;
			if (const auto quer = NoProcessador(L"Voice"); quer != onde || (caiu && ++quedas <= 3)) {
				Log("voz: %s; ligo de novo", caiu ? "o motor caiu" : "mudou de lugar no menu");
				onde = quer;
				g_voz = 0;
				{
					std::scoped_lock l(g_motorTrava);
					if (g_motor) {
						TerminateProcess(g_motor, 0);
						CloseHandle(std::exchange(g_motor, nullptr));
					}
				}
				prontas.clear();
				primeira = true;
				ok = LigaVoz();
			} else if (caiu) {
				Log("voz: o motor caiu vezes demais; so legenda");
				ok = false;
				g_voz = 2;
			}
			std::string quem;
			{
				std::scoped_lock l(g_atualTrava);
				quem = g_atual;
			}
			auto& n = prontas[quem + "/" + U8(Ini(L"Voice", L"body", L""))];
			if (ok && (!n || GetTickCount64() < g_aquecer)) {
				const auto& v = VozesDe(quem);
				if (n == 0 && v.lista.empty()) {
					Log("voz de %s: sem gravacoes; so legenda", quem.c_str());
					n = 1;
				} else if (n <= v.lista.size() && !v.lista.empty()) {
					// primeiro a calma, que serve para tudo; depois as outras
					const auto t = GetTickCount64();
					const auto& o = n ? v.lista[n - 1].ocasiao : v.Para("").ocasiao;
					const bool foi = !Sintetiza("Hello.", v, o).amostras.empty();
					if (!n) {
						Log("voz de %s: %s, %zu gravacoes, em %.1f s", quem.c_str(), foi ? "pronta" : "nao respondeu", v.lista.size(), static_cast<double>(GetTickCount64() - t) / 1000.0);
					}
					++n;
				}
			}
			if (primeira) {
				primeira = false;
				g_voz = ok ? 1 : 2;
			}
		}
	}

	void Volta(std::uint32_t a_tipo, std::uint32_t a_id, std::string a_t, std::string a_x = {})
	{
		std::scoped_lock l(g_voltaTrava);
		canal::Manda(g_volta, { a_tipo, a_id, std::move(a_t), std::move(a_x) });
	}

	// ------------------------------------------------------------ microfone
	// Desligado no menu, nem abre. Abre quando o jogador pede e fecha quando ele solta, se cala ou desiste. O som fica na memoria e some depois de escrito.
	ditado::Escuta ComoOuvir()
	{
		const auto n = [](const wchar_t* k, const wchar_t* d) { return static_cast<float>(_wtof(Ini(L"Microphone", k, d).c_str())); };
		return { n(L"silence", L"0"), n(L"giveUp", L"8"), n(L"longest", L"30"), n(L"sensitivity", L"5") };
	}
	UINT Entrada() { return ditado::QualEntrada(ditado::Entradas(), Ini(L"Microphone", L"input", L"")); }
	// So nas provas (prova-microfone.py): um arquivo no lugar do microfone.
	std::optional<util::Wav> ArquivoDeProva()
	{
		const auto p = Ini(L"Microphone", L"file", L"");
		return p.empty() ? std::nullopt : util::LeWav(util::Le(p).value_or(""));
	}
	// Volta quem escreveu.
	const char* Escreve(const Escolhido& a_escriba, const std::vector<std::int16_t>& a_fala, const std::string& a_lingua, const std::string& a_nomes, std::string& a_texto, std::string& a_erro)
	{
		if (EscreveLocal(a_escriba, a_fala, a_lingua, a_nomes, a_texto)) {
			return "o modelo local";
		}
		const auto o = ditado::Escreve(a_fala, U8(Ini(L"Model", L"language", L"")));
		a_texto = U8(o.texto);
		a_erro = o.ok ? "" : "No speech recognition is installed for this language.";
		return "o Windows";
	}
	// O microfone que o jogador deixou aberto. Cada frase e escrita neste PC; sem o nome de quem ele pode chamar, e esquecida aqui.
	// A primeira linha de a_nomes diz quem e; vazia = toda frase vale.
	void FicaOuvindo(std::uint32_t a_id, const std::atomic<bool>& a_segura, const std::atomic<bool>& a_surdo, const std::string& a_nomes)
	{
		const auto corte = std::min(a_nomes.find('\n'), a_nomes.size());
		const auto quem = a_nomes.substr(0, corte), nomes = a_nomes.substr(std::min(corte + 1, a_nomes.size()));
		const auto lingua = ditado::Curto(U8(Ini(L"Model", L"language", L"")));
		const auto escriba = QualEscriba(lingua);
		if (escriba.modelo.empty() || !LigaEscriba(escriba)) {
			return Volta(canal::kDitado, a_id, {}, "Listening without the button needs a speech model. See the mod's page.");
		}
		Fila<std::vector<std::int16_t>> frases;
		int ouvi = 0, valeram = 0;
		std::thread escreve([&] {
			for (;;) {
				const auto f = frases.Tira();
				if (f.empty()) {
					return;
				}
				std::string texto;
				if (a_segura && !a_surdo && EscreveLocal(escriba, f, lingua, nomes, texto)) {
					texto = ditado::Nomes(texto, nomes);
					texto = quem.empty() ? texto : ditado::Chamou(texto, quem);
				}
				texto = a_segura && !a_surdo ? texto : "";
				++ouvi;
				valeram += !texto.empty();
				Volta(canal::kDitado, a_id, texto);  // vazio = nao era nada: o jogo so apaga o aviso
			}
		});
		Log("microfone aberto: %s", quem.empty() ? "ouve tudo" : "espera o nome");
		const auto prova = ArquivoDeProva();
		ditado::Vela vela(ComoOuvir());
		int antes = 0;
		const bool tem = ditado::Capta(prova ? WAVE_MAPPER : Entrada(), prova ? &prova->amostras : nullptr, [&] { return a_segura.load(); }, [&](const std::int16_t* a_p, std::size_t a_n, bool a_fim) {
			if (a_fim) {
				return;
			}
			auto f = vela.Ouve(a_p, a_n, a_surdo);
			if (const auto n = vela.Nivel(); n || antes) {  // calado, o jogo nao precisa saber de nada
				antes = n;
				Volta(canal::kNivel, a_id, std::to_string(n));
			}
			if (!f.empty() && !frases.Tem()) {  // se ja ha uma na espera, o PC nao esta dando conta
				Volta(canal::kNivel, a_id, "-");
				frases.Poe(std::move(f));
			}
		});
		frases.Poe({});
		escreve.join();
		Log("microfone fechado: %d frases, %d valeram", ouvi, valeram);
		if (!tem) {
			Volta(canal::kDitado, a_id, {}, "No microphone found.");
		}
	}
	void Microfone(std::uint32_t a_id, const std::string& a_ordem, const std::string& a_nomes)
	{
		static std::mutex uma;  // uma escuta de cada vez: a nova espera a anterior terminar de escrever
		static std::atomic<std::uint32_t> vale{ 0 };
		static auto segura = std::make_shared<std::atomic<bool>>(false);
		static std::atomic<bool> surdo{ false };  // enquanto o companion fala: a voz dele nas caixas de som nao e um pedido
		if (a_ordem == "-" || a_ordem == "+") {
			surdo = vale == a_id ? a_ordem == "-" : surdo.load();
			return;
		}
		if (a_ordem != "1" && a_ordem != "2") {
			if (vale == a_id) {  // de uma escuta antiga ja nao vale nada
				*segura = false;
				vale = a_ordem == "x" ? 0 : a_id;
			}
			return;
		}
		*segura = false;
		if (Ini(L"Microphone", L"enabled", L"0") != L"1") {
			return Volta(canal::kDitado, a_id, {}, "The microphone is off in the menu.");
		}
		vale = a_id;
		segura = std::make_shared<std::atomic<bool>>(true);
		if (a_ordem == "2") {
			surdo = false;
			std::thread([a_id, s = segura, nomes = a_nomes] {
				std::scoped_lock l(uma);
				if (vale == a_id) {
					FicaOuvindo(a_id, *s, surdo, nomes);
				}
			}).detach();
			return;
		}
		std::thread([a_id, s = segura, nomes = a_nomes] {
			std::scoped_lock l(uma);
			if (vale != a_id) {
				return;
			}
			const auto lingua = ditado::Curto(U8(Ini(L"Model", L"language", L"")));
			const auto escriba = QualEscriba(lingua);
			std::thread aquece([escriba] {  // liga enquanto a pessoa fala: quando ela terminar, ja esta pronto
				if (!escriba.modelo.empty()) {
					LigaEscriba(escriba);
				}
			});
			const auto como = ComoOuvir();
			ditado::Voz voz(como.sensivel);
			bool tem = false;
			const auto prova = ArquivoDeProva();
			const auto som = ditado::Grava(*s, tem, como, voz, [&](int a_n) { Volta(canal::kNivel, a_id, std::to_string(a_n)); }, prova ? WAVE_MAPPER : Entrada(), prova ? &prova->amostras : nullptr);
			Volta(canal::kNivel, a_id, "-");
			int pico = 0;
			for (const auto a : som) {
				pico = std::max(pico, std::abs(static_cast<int>(a)));
			}
			const auto t = GetTickCount64();
			std::string texto, erro;
			const char* quem = "ninguem";
			if (vale != a_id) {
				erro = "canceled";
			} else if (!tem) {
				erro = "No microphone found.";
			} else if (pico < 200) {
				erro = "The microphone is silent.";
			} else if (como.silencio > 0 && !voz.Falou()) {
				erro = "I did not hear you.";
			} else if (som.size() < ditado::TAXA * 3 / 10) {
				erro = "Hold the button while you speak.";
			} else {
				const auto fala = voz.Corta(som);
				aquece.join();
				quem = Escreve(escriba, fala, lingua, nomes, texto, erro);
				texto = ditado::Nomes(texto, nomes);
				erro = texto.empty() && erro.empty() ? "I did not catch that." : erro;
			}
			if (aquece.joinable()) {
				aquece.join();
			}
			Log("microfone: %.1f s, volume %d, %zu letras em %.2f s por %s%s%s", static_cast<double>(som.size()) / ditado::TAXA, pico, texto.size(), static_cast<double>(GetTickCount64() - t) / 1000.0, quem, erro.empty() ? "" : "; ", erro.c_str());
			if (vale == a_id) {
				Volta(canal::kDitado, a_id, texto, erro);
			}
		}).detach();
	}

	void FioDaVoz()
	{
		for (;;) {
			auto q = g_paraVoz.Tira();
			if (q.id != g_vez) {
				continue;
			}
			// A voz liga na primeira conversa: a primeira resposta espera por ela em vez de sair muda.
			for (int i = 0; i < 200 && q.tipo == canal::kFala && !g_voz && q.id == g_vez; ++i) {
				Sleep(100);
			}
			if (q.tipo == canal::kFala && g_voz == 1) {
				const auto t = GetTickCount64();
				// extra = companion e ocasiao, separados por barra
				const auto corte = q.extra.find('/');
				const auto& v = VozesDe(q.extra.substr(0, corte));
				const auto o = q.extra.substr(corte + 1);
				Vozes::Uma jogo;
				{
					std::scoped_lock l(g_doJogoTrava);
					if (const auto i = g_doJogo.find(q.id); i != g_doJogo.end()) {
						jogo = i->second;
					}
				}
				// O jogo que sabe tocar aos poucos recebe cada pedaco assim que fica pronto. So o Audio8 faz a voz desse jeito.
				double primeiro = 0;
				const auto passa = [&](const util::Wav& a_p) {
					if (q.id != g_vez) {
						return false;
					}
					const bool um = primeiro <= 0;
					primeiro = um ? std::max(0.001, static_cast<double>(GetTickCount64() - t) / 1000.0) : primeiro;
					Volta(canal::kPedaco, q.id, um ? q.texto : std::string{}, util::FazWav(a_p));
					return true;
				};
				const bool poucos = g_aosPoucos && Ini(L"Voice", L"stream", L"0") == L"1";
				const auto w = v.lista.empty() ? util::Wav{} : Sintetiza(q.texto, v, o, jogo.wav.empty() ? nullptr : &jogo, poucos ? std::function<bool(const util::Wav&)>(passa) : nullptr);
				q.extra = w.amostras.empty() ? std::string{} : util::FazWav(w);
				g_conta.letrasVoz += static_cast<int>(q.texto.size());
				g_conta.msVoz += static_cast<int>(w.Segundos() * 1000);
				Log("voz (%s): %zu letras, %.1f s de fala em %.2f s", jogo.wav.empty() ? o.c_str() : "a do jogo", q.texto.size(), static_cast<double>(w.Segundos()), static_cast<double>(GetTickCount64() - t) / 1000.0);
				if (primeiro > 0) {
					Log("voz: primeiro pedaco em %.2f s%s", primeiro, q.id == g_vez ? "" : "; o jogador ja disse outra coisa");
					if (q.id == g_vez) {
						Volta(canal::kPedaco, q.id, {}, {});
					}
					continue;
				}
			}
			if (q.tipo == canal::kFala && g_voz != 1) {
				q.extra.clear();
			}
			if (q.id == g_vez) {
				Volta(q.tipo, q.id, std::move(q.texto), std::move(q.extra));
			}
		}
	}

	// Exemplos de ordens (88 em 100) e a explicacao curta que ficou no lugar (88) empatam; sem nenhum dos dois, 82.
	// Medido com prova-ordens.py: reescrever estas linhas de forma "limpa" derrubou o acerto das ordens de 89 para 78 em 100. Mudou, meca.
	constexpr const char* REGRAS =
		"- Stay in character at all times. You live in this world and know nothing of games, artificial intelligence or prompts.\n"
		"- Only the words you say: no stage directions, no asterisks, no lists, no emoji, no quotation marks around your speech.\n"
		"- A line that starts with \"Player:\" is the player speaking to you. Never write that label yourself.\n"
		"- [Heard] is what was said and what happened near you since you last talked, in order. Speech carries the name of whoever said it; under your own name, what you said. What happened is in parentheses: you were there and noticed it. \"Player (to someone):\" is the player speaking to that person, not to you, unless the name is yours.\n"
		"- The [Situation] note is what you can see around you right now. Use it only when it matters, and never read it out.\n"
		"- The [Language] note says what language you speak now. All your words are in it, whatever language these notes are in. Names of people and places, and the tags, stay as they are.\n"
		"- A [Moment] note comes in place of the player's words when nobody has spoken to you, but something has made you want to speak up. It says what. What you say or do about it is up to you.\n"
		"- Never invent that something just happened. If you do not know, say so in character.\n"
		"- The player can be anyone. You do not recognise them from before, and know nothing of their past, family or home, until your notes, [Heard] or the conversation say so. From then on you know exactly that much. "
		"If a question takes for granted something you do not know, say that you do not know it.\n"
		"- About the player's own life, belongings, plans and deeds, take their word, unless you saw otherwise. Do not correct them with details you made up.\n"
		"- About what the two of you did or said together, and about any person, event or promise, trust only your notes, your description and the conversation. If it is not there, say plainly that you do not know, without adding details.\n"
		"- You have opinions, moods and limits of your own. You may disagree, refuse, tease, or come back to something left unfinished.\n"
		"- Do not close every reply with a question or an offer to help.\n"
		"- Never anything romantic or sexual about a minor or a real person.\n"
		"- Length follows the moment: a word or two in danger, usually one to three sentences, more for a story or an explanation.\n"
		"- Tags in angle brackets are how you act. The player never sees or hears them. Use only the tags listed below, exactly as written. Curly braces mark a blank: put one of its values there and leave the braces out.\n";

	constexpr const char* REGRAS_SENTIR =
		"- <feel:{X}> goes first, or right after <voice:{X}> if you use it, only when what the player just said to you, or did in a [Moment], is clearly one of: ";
	constexpr const char* REGRAS_SENTIR_FIM =
		". "
		"Leave it out for ordinary talk. It changes how the game remembers this moment, so be honest.\n";

	constexpr const char* REGRAS_AGIR =
		"- <do:{X}> only when the player asks for it, or clearly agrees to your offer, or in a [Moment] when you choose to act on your own. Put it before you speak of it. One per reply. {X} is one of:\n  ";
	constexpr const char* REGRAS_AGIR_FIM =
		".\n"
		"  {N} is the number of someone or something in the [Situation] list, never a name. If it is not on the list, you cannot see it: say so and use no tag.\n"
		"  You may refuse in character: then use no tag. Never say that something is done, only that you are about to do it. The next [Situation] tells you how it went.\n"
		"  Judge what the player wants you to do now, whatever words they use.";
	constexpr const char* REGRAS_SEM_ORDEM =
		"\n"
		"  Use no tag when they tell you not to do it, speak of later or of a condition, ask a question, make a remark, or talk to someone else by name. If it is not clear whom or what they mean, ask.\n";

	// A lista vem do jogo, ja com o que o jogador ligou, e as explicacoes que so valem para ela.
	std::string RegrasDeAgir(const std::string& a_lista)
	{
		const auto notas = U8(Ini(L"Game", L"actionNotes", L""));
		return REGRAS_AGIR + a_lista + REGRAS_AGIR_FIM + (notas.empty() ? "" : " " + notas) + REGRAS_SEM_ORDEM;
	}

	// O que o corpo faz enquanto fala. As listas vem do jogo: cada corpo tem a sua.
	std::string RegrasDoCorpo()
	{
		const auto gestos = U8(Ini(L"Body", L"emotes", L"")), rostos = U8(Ini(L"Body", L"faces", L""));
		std::string s;
		if (Ini(L"Body", L"look", L"0") == L"1") {
			s += "- <look:{X}> turns your eyes and head for a moment. Put it inside the sentence, right before the word where you would look. {X} is player, or the number of someone or something in the [Situation] list. It is not an order and needs no request.\n"
			     "  In a fight your eyes are on the enemy: when you speak to the player then, glance at them once with <look:player>. At any other time you already face the player: use a number when you speak of that thing.\n"
			     "  \"Keep your head down, <look:player>sir, I have them.\" | \"I would not go near <look:4>that one.\"\n";
		}
		if (Ini(L"Body", L"come", L"0") == L"1") {
			s += "- <come:player> walks you up to the player and keeps you beside them until this talk ends. It is your own choice: use it when what you say calls for being close, or when they call you over. Most replies need no step.\n";
		}
		if (!gestos.empty()) {
			s += "- <emote:{X}> moves your body at that point of the sentence. At most one per reply. Use it when a person would move while saying it, about one reply in three. It is only a motion: nothing is found, given or repaired by it. {X} is one of: " + gestos + ".\n";
		}
		if (!rostos.empty()) {
			s += "- <face:{X}> sets your expression from that point of the sentence on. {X} is one of: " + rostos + ".\n";
		}
		return s;
	}

	// O tamanho da resposta segue a voz. Medido no Audio8: ate 220 letras por frase ele acerta tudo; com 320 engole ou
	// repete palavras; com 600 o motor cai. Cada frase e feita em separado, entao o total e so o tempo de fala.
	struct Folego
	{
		std::size_t frase;  // letras em uma frase
		int segundos;       // de fala em uma resposta
		int Tokens() const { return segundos * 15 / 3 + 60; }  // 15 letras por segundo; a folga e das etiquetas
	};
	bool Fala() { return Ini(L"Body", L"speech", L"1") != L"0"; }
	Folego FolegoDaVoz()
	{
		if (!Fala()) {
			return { 220, 12 };  // so etiquetas
		}
		return { static_cast<std::size_t>(std::clamp(_wtoi(Ini(L"Voice", L"maxSentence", L"220").c_str()), 60, 440)), std::clamp(_wtoi(Ini(L"Voice", L"maxSeconds", L"60").c_str()), 10, PorConta() ? conta::SEGUNDOS : 300) };
	}

	// Ha voz se o motor, o modelo e as gravacoes estao no lugar e ele nao falhou ao ligar.
	bool TemVoz(const std::string& a_quem)
	{
		static const bool arquivos = [] {
			std::error_code ec;
			return fs::exists(OndeMotor(), ec) && fs::exists(OndeVoz(), ec);
		}();
		return arquivos && g_voz != 2 && !VozesDe(a_quem).lista.empty();
	}

	// Colada na fala do jogador, a cada linha, com o nome da lingua. So pedir "a lingua do jogador" nao basta: com as notas e o perfil
	// em ingles, o modelo escorregava para o ingles em tres de cada dez linguas (prova-linguas.py).
	template <class T>
	std::string NomeDaLingua(const T& a_trocas, const std::string& a_agora)
	{
		auto nome = U8(Ini(L"Model", L"language", L""));
		if (nome.empty()) {
			std::wstring c;
			for (auto i = a_trocas.size() > 3 ? a_trocas.size() - 3 : 0; i < a_trocas.size(); ++i) {
				c = lingua::Qual(W(a_trocas[i].jogador), c);
			}
			if (!a_agora.empty()) {
				c = lingua::Qual(W(a_agora), c);
			}
			nome = U8(lingua::Nome(c.empty() ? L"en" : c));
		}
		return nome;
	}
	std::string NotaDaLingua(const std::string& nome)
	{
		const auto nota = DoJogo(L"languageNote");  // por exemplo, o tratamento que nao pode ficar em ingles
		return "[Language: " + nome + (nota.empty() || nome.starts_with("English") ? "." : ". " + nota) + "]\n";
	}

	// Quem decide se a pergunta e de olhar e o modelo, em qualquer lingua. So entao a camera existe, nos olhos dele, por um quadro.
	constexpr const char* REGRAS_VER =
		"- <see:player> and <see:ahead> let you look with your own eyes: at the player, or at what the player is looking at.%s%s When the player asks about something that has to be seen, and the [Situation] does not tell it, "
		"reply with only that tag. You are then shown what you see, and answer from it.\n";
	constexpr const char* REGRAS_ESPELHO = " <see:self> shows you yourself from the front, as a mirror would: your body, what you wear and the state it is in.";
	constexpr const char* REGRAS_LADOS = " <see:up> shows you the sky, or the ceiling indoors. <see:down> shows the ground, and <see:left>, <see:right> and <see:behind> those sides of the player. When you are told to look somewhere, use the one that points there.";
	constexpr const char* VISTO =
		"Speak of it as something you see with your own eyes, and only of what is really there. If it is too small to tell, say so. Now answer the player.]";
	constexpr const char* NAO_VISTO = "[You looked, but could not get a clear view. Now answer the player: say so in your own way, and do not guess.]";
	constexpr int TOKENS_DA_IMAGEM = 1024;  // o teto do DeepSeek para uma imagem
	bool SeVe() { return Ini(L"Game", L"mirror", L"1") == L"1"; }
	bool OlhaOsLados() { return Ini(L"Game", L"lookAround", L"1") == L"1"; }
	// O que ele pediu para ver, e como se diz isso a ele. Nome desconhecido ou desligado = o que o jogador olha.
	std::string QualVista(const std::string& a_t)
	{
		if (a_t == "player" || (a_t == "self" && SeVe())) {
			return a_t;
		}
		const std::string t = a_t == "sky" || a_t == "ceiling" ? "up" : a_t == "ground" || a_t == "floor" ? "down" : a_t == "back" ? "behind" : a_t;
		return OlhaOsLados() && (t == "up" || t == "down" || t == "left" || t == "right" || t == "behind") ? t : "ahead";
	}
	std::string NomeDaVista(const std::string& a_v)
	{
		return a_v == "player" ? "the player" : a_v == "self" ? "yourself from the front, as in a mirror" : a_v == "ahead" ? "what the player is looking at" : a_v == "up" || a_v == "down" ? a_v : a_v == "behind" ? "what is behind the player" : "what is to the player's " + a_v;
	}
	bool Enxerga() { return Ini(L"Game", L"sight", L"1") == L"1"; }

	// Um animal, por exemplo: entende pouco, nao fala, e responde so com etiquetas. Sem voz, sem legenda, sem notas de memoria.
	std::string RegrasSemFala()
	{
		const auto jogo = DoJogo(L"name"), acoes = U8(Ini(L"Game", L"actionList", L"")), gestos = U8(Ini(L"Body", L"emotes", L""));
		std::string s = "You are an animal who lives beside the player inside the world of " + (jogo.empty() ? "a game"s : "the game " + jogo) + ". Who you are is described below.\n"
			"- You cannot speak. Answer only with the tags listed here: no words, no sounds written out, no descriptions.\n"
			"- You do not follow sentences. In any language, you know your name, the simple orders behind the tags below, and everyday words an animal learns by hearing them often. Of everything else you catch only the tone: kind, playful, sad, afraid, angry, in a hurry. Answer the tone.\n"
			"- You know nothing of plans, reasons, money, machines, the past or the future.\n"
			"- The [Situation] note is what you see, hear and smell right now. A [Moment] note comes when nobody has called you, but something caught your attention.\n"
			"- Curly braces mark a blank: put one of its values there and leave the braces out. {N} is the number of someone or something in the [Situation] list.\n";
		if (!gestos.empty()) {
			s += "- <emote:{X}> is how you answer. One in every reply, the one that fits best. {X} is one of: " + gestos + ".\n";
		}
		if (Ini(L"Body", L"look", L"0") == L"1") {
			s += "- <look:{X}> turns your head. {X} is player or {N}. Use it when something else holds your attention.\n";
		}
		if (Ini(L"Body", L"come", L"0") == L"1") {
			s += "- <come:player> brings you up to the player. Use it when they call you, or when you want to be close.\n";
		}
		if (!acoes.empty() && Ini(L"Game", L"actions", L"1") == L"1") {
			s += "- <do:{X}> obeys an order. Only when the player clearly wants it now, not when they merely speak of it. One per reply. {X} is one of:\n  " + acoes + ".\n"
			     "  If what they want is not in the list, you do not see it: answer with an emote alone.\n";
		}
		return s;
	}

	std::string Regras(const std::string& a_quem)
	{
		if (!Fala()) {
			return RegrasSemFala();
		}
		const bool fala = TemVoz(a_quem);
		const auto jogo = DoJogo(L"name");
		std::string s = "You are talking with the player inside the world of " + (jogo.empty() ? "a game"s : "the game " + jogo) + ". " +
		                (fala ? "Your words are spoken aloud in your own voice, one sentence at a time.\n" : "The player reads your words as subtitles, one sentence at a time.\n") + REGRAS;
		if (const auto& v = VozesDe(a_quem); fala && v.lista.size() > 1) {
			s += "- <voice:{X}> goes at the very start of every reply and says how you sound. You may change it before a later sentence. {X} is one of:";
			for (const char* entre = " "; const auto& u : v.lista) {
				s += std::exchange(entre, ", ") + u.ocasiao;
			}
			s += ".\n";
		}
		if (const auto l = DoJogo(L"feelings"); !l.empty() && Ini(L"Game", L"feelings", L"1") == L"1") {
			s += REGRAS_SENTIR + l + REGRAS_SENTIR_FIM;
		}
		const auto acoes = U8(Ini(L"Game", L"actionList", L""));
		s += !acoes.empty() && Ini(L"Game", L"actions", L"1") == L"1" ? RegrasDeAgir(acoes) : "- You cannot act on orders: if asked to do something, answer without claiming that you have done it.\n";
		if (Enxerga()) {
			char b[1100];
			std::snprintf(b, sizeof(b), REGRAS_VER, SeVe() ? REGRAS_ESPELHO : "", OlhaOsLados() ? REGRAS_LADOS : "");
			s += b;
		}
		s += RegrasDoCorpo();
		return s;
	}

	// Os mesmos ajustes que escolhem as REGRAS, para o servidor que as tem do lado dele.
	conta::Personagem DoPersonagem(const std::string& a_quem, double a_letras)
	{
		const auto sim = [](const wchar_t* s, const wchar_t* k, const wchar_t* d) { return Ini(s, k, d) == L"1"; };
		conta::Personagem p;
		p.mundo = { DoJogo(L"name"), DoJogo(L"feelings"), DoJogo(L"languageNote"), DoJogo(L"pictureNote"), DoJogo(L"memoryExample") };
		p.perfil = LeArquivo(g_quemSao / a_quem / "profile.txt");
		p.fala = Fala();
		if (p.fala && TemVoz(a_quem)) {
			for (const auto& u : VozesDe(a_quem).lista) {
				p.ocasioes.push_back(u.ocasiao);
			}
		}
		p.temperatura = Solto();
		p.segundos = FolegoDaVoz().segundos;
		p.memoria = sim(L"Memory", L"enabled", L"1");
		p.sobre = sim(L"Memory", L"aboutPlayer", L"1");
		p.age = sim(L"Game", L"actions", L"1");
		p.acoes = U8(Ini(L"Game", L"actionList", L""));
		p.notasDasAcoes = U8(Ini(L"Game", L"actionNotes", L""));
		p.sente = sim(L"Game", L"feelings", L"1");
		p.ve = Enxerga();
		p.espelho = SeVe();
		p.lados = OlhaOsLados();
		p.olha = sim(L"Body", L"look", L"0");
		p.vem = sim(L"Body", L"come", L"0");
		p.gestos = U8(Ini(L"Body", L"emotes", L""));
		p.rostos = U8(Ini(L"Body", L"faces", L""));
		p.letrasPorToken = a_letras;
		return p;
	}

	// ------------------------------------------------------------ memoria (o que fazer com ela esta em memoria.h)
	struct Momento  // o que vem com cada linha do jogador
	{
		std::string quem, partida, quando, situacao;
		std::vector<std::string> ouvido;
		std::uint32_t carga{ 0 }, item{ 0 };
	};

	Momento LeMomento(const std::string& a_t)
	{
		Momento m;
		std::istringstream f(a_t);
		std::string l;
		std::getline(f, m.quem);
		if (std::getline(f, l)) {
			std::istringstream c(l);
			std::string carga, item;
			std::getline(c, carga, '\t');
			std::getline(c, m.partida, '\t');
			std::getline(c, item, '\t');
			std::getline(c, m.quando);
			m.carga = static_cast<std::uint32_t>(std::strtoul(carga.c_str(), nullptr, 10));
			m.item = static_cast<std::uint32_t>(std::strtoul(item.c_str(), nullptr, 10));
		}
		while (f.peek() == 1 && std::getline(f, l)) {  // o que se disse perto dele desde a ultima conversa
			if (l = memoria::UmaLinha(memoria::SemSinais(l.substr(1)), 400); !l.empty()) {
				m.ouvido.push_back(l);
			}
		}
		m.situacao.assign(std::istreambuf_iterator<char>(f), {});
		return m;
	}

	struct Cabeca
	{
		std::uint32_t carga{ 0xFFFFFFFF }, ultimo{ 0 };
		std::string partida;
		std::vector<memoria::Item> itens;
		fs::file_time_type mudou{};
		bool doArquivo{ false };
		int falhas{ 0 };
	};
	std::mutex g_cabecasTrava;
	std::map<std::string, Cabeca> g_cabecas;  // cada companion lembra so do que ouviu
	std::atomic<bool> g_resumindo{ false };

	// O contexto que o servico aceita, em tokens (8 mil por padrao), e quantas trocas cabem nele.
	// Letras por token, corrigido pelo que o servico conta em cada resposta, com 10% de folga (o medido em ingles foi 3,3 a 4,1).
	std::atomic<double> g_letrasPorToken{ 3.0 };
	int ContextoPedido() { return PorConta() ? conta::CONTEXTO : std::clamp(_wtoi(Ini(L"Model", L"context", L"8000").c_str()), 4000, 128000); }
	// Um modelo local e aberto com um contexto escolhido no programa dele (o Ollama usa 4 mil em muitas placas), e o que passa disso e
	// cortado sem aviso, a comecar pelas regras. Entao vale o menor dos dois.
	std::mutex g_contextoTrava;
	std::string g_contextoDe;
	std::atomic<int> g_contextoLocal{ 0 };  // 0 = nao se sabe
	int Contexto()
	{
		const int local = g_contextoLocal;
		return local ? std::min(ContextoPedido(), std::max(local, 1024)) : ContextoPedido();
	}
	void VeContexto(const Modelo& a_m)
	{
		std::scoped_lock l(g_contextoTrava);
		const auto de = U8(a_m.url) + " " + a_m.nome;
		if (std::exchange(g_contextoDe, de) != de) {
			g_contextoLocal = 0;
		}
		if (!a_m.certo || a_m.conta || !a_m.onde.Local()) {
			return;
		}
		for (const auto* onde : contexto::ONDE) {
			auto e = a_m.onde;
			e.caminho = onde;
			std::string b;
			const int c = Pede(e, L"GET", L"", "", 2000, [&](int, std::string_view p) {
				b += p;
				return b.size() < 4 * 1024 * 1024;
			});
			if (const int n = c == 200 ? contexto::Le(b, a_m.nome) : 0) {
				if (g_contextoLocal.exchange(n) != n) {
					Log("modelo local: aberto com contexto %d; no menu, %d", n, ContextoPedido());
				}
				return;
			}
			if (!c) {
				return;  // ninguem atende nesse endereco
			}
		}
	}
	std::size_t Letras(int a_tokens) { return static_cast<std::size_t>(std::max(0, a_tokens) * g_letrasPorToken); }
	std::size_t Cheio() { return std::clamp<std::size_t>(static_cast<std::size_t>(Contexto()) / 200, 24, 200); }
	// Hora de resumir: muitas trocas, ou poucas mas tao longas que ja tomam mais da metade do contexto.
	bool HoraDeResumir(const std::vector<memoria::Item>& a_t)
	{
		std::size_t n = 0;
		for (const auto& t : a_t) {
			n += memoria::Tamanho(t);
		}
		return a_t.size() >= Cheio() || (a_t.size() >= memoria::BLOCO + 4 && n > Letras(Contexto()) / 2);
	}

	bool Lembrar() { return Ini(L"Memory", L"enabled", L"1") == L"1"; }
	bool Retrato() { return Ini(L"Memory", L"aboutPlayer", L"1") == L"1"; }  // o resumo de quem e o jogador
	fs::path ArquivoDaMemoria(const std::string& a_partida, const std::string& a_quem) { return g_pessoal / "memory" / a_partida / (a_quem + ".txt"); }

	// Poe a cabeca no ponto que o save guarda. Chamar com a trava presa.
	Cabeca& Traz(const Momento& a_m)
	{
		auto& c = g_cabecas[a_m.quem];
		if (c.carga != a_m.carga || c.partida != a_m.partida) {
			c = {};
			c.carga = a_m.carga;
			c.partida = a_m.partida;
			c.ultimo = a_m.item;
		}
		if (Lembrar() && util::NomeCerto(c.partida)) {
			const auto p = ArquivoDaMemoria(c.partida, a_m.quem);
			std::error_code ec;
			const auto t = fs::last_write_time(p, ec);
			if (ec) {
				if (c.doArquivo) {  // a pessoa apagou o arquivo: esquece
					c.itens.clear();
					c.doArquivo = false;
				}
			} else if (!c.doArquivo || t != c.mudou) {
				c.itens = memoria::Le(LeArquivo(p));
				c.doArquivo = true;
				c.mudou = t;
				Log("memoria de %s: %zu itens no arquivo, no ponto %u", a_m.quem.c_str(), c.itens.size(), c.ultimo);
			}
		}
		return c;
	}

	// Chamar com a trava presa. Se o disco falhar, ele lembra ate o jogo fechar, e a conversa segue.
	void Acrescenta(Cabeca& a_c, const std::string& a_quem, memoria::Item a_i)
	{
		a_i.id = memoria::Proximo(a_c.itens, a_c.ultimo);
		a_i.antes = a_c.ultimo;
		a_c.ultimo = a_i.id;
		a_c.itens.push_back(a_i);
		if (!Lembrar() || !util::NomeCerto(a_c.partida)) {
			return;
		}
		const auto p = ArquivoDaMemoria(a_c.partida, a_quem);
		std::error_code ec;
		fs::create_directories(p.parent_path(), ec);
		const bool novo = !fs::exists(p, ec);
		const bool igual = novo || (a_c.doArquivo && fs::last_write_time(p, ec) == a_c.mudou);
		std::ofstream f(p, std::ios::binary | std::ios::app);
		f << (novo ? memoria::CABECALHO : "") << memoria::Escreve(a_i);
		f.close();
		if (f.fail()) {
			Log("memoria: nao consegui gravar");
			return;
		}
		if (igual) {  // senao a pessoa mexeu nele enquanto isso: a proxima linha le de novo
			a_c.doArquivo = true;
			a_c.mudou = fs::last_write_time(p, ec);
		}
		Volta(canal::kMemoria, a_c.carga, a_quem, std::to_string(a_c.ultimo));
	}

	// As trocas mais antigas viram notas, numa chamada a parte. Se falhar, nada sai da conversa e tenta na proxima linha.
	void Resume(const std::string& a_quem, std::uint32_t a_carga)
	{
		memoria::Sabe s;
		std::uint32_t ate = 0;
		{
			std::scoped_lock l(g_cabecasTrava);
			const auto& c = g_cabecas[a_quem];
			s = memoria::Ate(c.itens, c.ultimo);
			if (c.carga != a_carga || c.falhas >= 5 || !HoraDeResumir(s.trocas) || GetTickCount64() < g_semCotaAte) {
				return;
			}
			ate = s.trocas[memoria::BLOCO - 1].id;
		}
		const auto t = GetTickCount64();
		auto m = LeModelo();
		if (Completa(m) != 200) {
			return;  // a conversa ja avisou; a proxima linha tenta de novo
		}
		const auto msg = [](const char* a_p, const std::string& a_t) { return "{\"role\":\"" + std::string(a_p) + "\",\"content\":" + json::Aspas(a_t) + "}"; };
		std::string r;
		const Pedida pedida;
		custo::Uso uso;
		const auto corpo = m.conta ? conta::Corpo("memory", DoPersonagem(a_quem, g_letrasPorToken), s, 0, memoria::BLOCO, "") : Pedido(m, msg("system", memoria::Pedido(DoJogo(L"name"), DoJogo(L"memoryExample")) + (Retrato() ? memoria::PEDIDO_SOBRE : "")) + "," + msg("user", memoria::Conversa(s, memoria::BLOCO)), 700, 0.2);
		const int codigo = Conversa(m, m.conta ? m.Em(L"/character") : m.onde, corpo, 60000, uso, [&](const formato::Pedaco& p) { r += p.texto; }, [&] { return r.size() < 8000; });
		if (uso.Veio()) {
			g_conta.entrada += uso.entrada;
			g_conta.repetida += uso.cache;
			g_conta.saida += uso.saida;
		}
		const bool ok = codigo == 200 && memoria::Aplica(s, memoria::BLOCO, r);
		AnotaPedido(pedida, "memory", m, 1, ok ? "ok" : codigo == 200 ? "unusable" : "failed", codigo, uso);
		std::scoped_lock l(g_cabecasTrava);
		auto& c = g_cabecas[a_quem];
		if (c.carga != a_carga) {
			return;  // outro save, outra cabeca
		}
		c.falhas = ok ? 0 : c.falhas + (m.conta && (codigo == 409 || codigo == 402) ? 0 : 1);
		if (ok) {
			memoria::Item i;
			i.ate = ate;
			i.sobre = s.sobre;
			i.fatos = s.fatos;
			i.momentos = s.momentos;
			Acrescenta(c, a_quem, std::move(i));
		}
		Log("memoria de %s: resumo %s (codigo %d), %zu fatos, %zu momentos, em %.1f s", a_quem.c_str(), ok ? "guardado" : "nao serviu", codigo, s.fatos.size(), s.momentos.size(), static_cast<double>(GetTickCount64() - t) / 1000.0);
	}

	// O que vai no lugar da fala do jogador quando ninguem falou com ele. As REGRAS explicam o que e um [Moment].
	std::string PedidoDeComentario(const std::string& a_momento)
	{
		return "[Moment: " + a_momento + "]";  // so o fato: o que dizer e o que fazer e dele
	}

	// Junto da fala, e nao so nas regras: la longe, o modelo respondia com o protagonista de sempre (prova-passado.py).
	constexpr const char* DESCONHECE = " Who the player was before you met: unknown to you, unless your notes or the lines above say it.";

	// A imagem que o jogo devolve. Um pedido de cada vez, sempre da linha que esta em curso.
	std::mutex g_vistaTrava;
	std::condition_variable g_vistaChegou;
	std::uint32_t g_vistaDe = 0;
	visao::Quadro g_vista;
	visao::Quadro Olha(std::uint32_t a_id, const std::string& a_alvo)
	{
		std::unique_lock l(g_vistaTrava);
		g_vistaDe = 0;
		Volta(canal::kOlha, a_id, a_alvo);
		for (int i = 0; i < 30 && g_vistaDe != a_id && a_id == g_vez; ++i) {
			g_vistaChegou.wait_for(l, std::chrono::milliseconds(100));
		}
		return g_vistaDe == a_id ? std::exchange(g_vista, {}) : visao::Quadro{};
	}

	void Linha(const canal::Quadro& a_q)
	{
		const bool comenta = a_q.tipo == canal::kComentario;
		static std::deque<std::uint64_t> recentes;
		static int nesta = 0;
		const auto momento = LeMomento(a_q.extra);
		const auto& quem = momento.quem;
		const auto& situacao = momento.situacao;
		auto m = LeModelo();
		const auto desiste = [&] {
			Log("comentario: nao vai sair");
			Volta(canal::kFalhou, a_q.id, {});
		};
		if (comenta && (!m.certo || !Ligado(m) || (m.conta && GetTickCount64() < g_semCotaAte))) {
			return desiste();  // sem avisos: ninguem perguntou nada
		}
		if (!m.certo) {
			Volta(canal::kAviso, a_q.id, "The AI model address is not valid. Fix it in the menu.");
			g_paraVoz.Poe({ canal::kFim, a_q.id, {}, {} });
			return;
		}
		if (m.conta && !Fala() && Ini(L"Account", L"speechless", L"0") != L"1") {  // o servidor no ar ainda nao tem estas regras; quando tiver, isto sai
			if (comenta) {
				return desiste();
			}
			Volta(canal::kAviso, a_q.id, "Your account does not work with animals yet. Choose another service in the menu to talk to them.");
			g_paraVoz.Poe({ canal::kFim, a_q.id, {}, {} });
			return;
		}
		if (m.conta && !Ligado(m)) {
			Volta(canal::kAviso, a_q.id, "This PC is not connected to your account yet. Connect it with the AI Key button in the menu.");
			g_paraVoz.Poe({ canal::kFim, a_q.id, {}, {} });
			return;
		}
		if (m.plano && !Ligado(m)) {
			Volta(canal::kAviso, a_q.id, "Your ChatGPT plan is not connected yet. Connect it with the AI Key button in the menu.");
			g_paraVoz.Poe({ canal::kFim, a_q.id, {}, {} });
			return;
		}
		if (!Ligado(m)) {
			Volta(canal::kAviso, a_q.id, "No API key yet. Add one with the AI Key button in the menu.");
			if (Fala()) {
				g_paraVoz.Poe({ canal::kFala, a_q.id, "I do hear you, but I seem to have mislaid my train of thought.", quem + "/calm" });
				g_paraVoz.Poe({ canal::kFala, a_q.id, "Somebody will have to give me a key before I can hold a proper conversation.", quem + "/calm" });
			}
			g_paraVoz.Poe({ canal::kFim, a_q.id, {}, {} });
			return;
		}
		// Trava contra repeticao: por minuto e por partida.
		const auto agora = GetTickCount64();
		while (!recentes.empty() && agora - recentes.front() > 60000) {
			recentes.pop_front();
		}
		const bool cheio = nesta >= _wtoi(Ini(L"Limits", L"perSession", L"300").c_str());
		if (comenta && (cheio || static_cast<int>(recentes.size()) + 4 >= _wtoi(Ini(L"Limits", L"perMinute", L"12").c_str()))) {
			return desiste();  // as ultimas do minuto sao de quem esta jogando
		}
		if (cheio || static_cast<int>(recentes.size()) >= _wtoi(Ini(L"Limits", L"perMinute", L"12").c_str())) {
			Volta(canal::kAviso, a_q.id, cheio ? "Conversation limit for this session reached. You can change it in the menu." : "One moment. Too many lines in the last minute.");
			g_paraVoz.Poe({ canal::kFim, a_q.id, {}, {} });
			return;
		}
		if (const int c = Completa(m); c != 200) {
			if (comenta) {
				return desiste();
			}
			Volta(canal::kAviso, a_q.id, Explica(c, m.plano));
			g_paraVoz.Poe({ canal::kFim, a_q.id, {}, {} });
			return;
		}
		recentes.push_back(agora);
		++nesta;
		++g_conta.falas;
		g_conta.letrasJogador += comenta ? 0 : static_cast<int>(a_q.texto.size());

		// Do que nunca muda para o que sempre muda: o comeco repetido sai mais barato.
		memoria::Sabe sabe;
		{
			std::scoped_lock l(g_cabecasTrava);
			const auto& c = Traz(momento);
			sabe = memoria::Ate(c.itens, c.ultimo);
		}
		// As notas so mudam junto com o corte da conversa; ate la o comeco do pedido e sempre o mesmo.
		const bool fala = Fala();
		const auto notas = fala && Lembrar() ? memoria::Bloco(sabe, Retrato()) : std::string{};
		if (!fala) {  // um animal so guarda o que acabou de acontecer
			sabe.trocas.erase(sabe.trocas.begin(), sabe.trocas.end() - static_cast<std::ptrdiff_t>(std::min<std::size_t>(sabe.trocas.size(), 6)));
			sabe.sobre.clear();
			sabe.fatos.clear();
			sabe.momentos.clear();
		}
		const auto msg = [](const char* a_quem, const std::string& a_t) { return "{\"role\":\"" + std::string(a_quem) + "\",\"content\":" + json::Aspas(a_t) + "}"; };
		const auto folego = FolegoDaVoz();
		const auto lingua = NomeDaLingua(sabe.trocas, comenta ? std::string{} : a_q.texto);
		const auto ultima = std::string(memoria::Ouvido(momento.ouvido) + (situacao.empty() ? "" : "[Situation: " + situacao + (fala && Retrato() ? DESCONHECE : "") + "]\n") + (fala ? NotaDaLingua(lingua) : "") + (comenta ? PedidoDeComentario(a_q.texto) : "Player: " + a_q.texto));
		const auto comeco = msg("system", Regras(quem) + "\n" + LeArquivo(g_quemSao / quem / "profile.txt") + (notas.empty() ? "" : "\n\n" + notas));
		std::vector<std::string> antes;
		for (const auto& t : sabe.trocas) {
			antes.push_back("," + msg("user", memoria::Ouvido(t.ouvido) + (t.quando.empty() || !fala ? "" : "[" + t.quando + "]\n") + "Player: " + t.jogador) + "," + msg("assistant", t.companheiro));
		}
		// Nunca passar do contexto combinado com quem serve o modelo: saem quatro de cada vez, para o comeco do pedido nao mudar a toda hora.
		const auto monta = [&](const std::string& a_fim, std::size_t a_letrasDoFim, int a_reserva) {
			const auto cabe = Letras(Contexto() - folego.Tokens() - a_reserva);
			auto fora = memoria::Fora(antes.size(), Cheio() + (Lembrar() ? memoria::BLOCO : 0));
			auto letras = comeco.size() + a_letrasDoFim;
			for (std::size_t i = fora; i < antes.size(); ++i) {
				letras += antes[i].size();
			}
			while (letras > cabe && fora < antes.size()) {
				for (const auto fim = std::min(fora + 4, antes.size()); fora < fim; ++fora) {
					letras -= antes[fora].size();
				}
			}
			auto ms = comeco;
			for (std::size_t i = fora; i < antes.size(); ++i) {
				ms += antes[i];
			}
			return Pedido(m, ms + "," + a_fim, folego.Tokens(), Solto());
		};
		auto corpo = monta(msg("user", ultima), ultima.size(), 0);
		// Por conta: vao os campos, e o servidor monta este mesmo pedido. O de cima fica para medir as letras por token.
		const double letras = g_letrasPorToken;
		const auto campos = [&](const char* a_tipo, const std::string& a_vista) {
			return !m.conta ? std::string{} : conta::Corpo(a_tipo, DoPersonagem(quem, letras), sabe, memoria::Fora(sabe.trocas.size(), Cheio() + (Lembrar() ? memoria::BLOCO : 0)), sabe.trocas.size(), conta::Linha({ momento.ouvido, situacao, lingua, a_q.texto, comenta }) + a_vista);
		};
		auto envia = campos(comenta ? "remark" : "talk", "");
		int olhou = 0;  // 1 = foi com a imagem; 2 = foi dizendo que nao deu para ver
		std::string alvoVisto;

		std::string dito;
		std::string guarda;  // o que fica na memoria: as etiquetas e so as frases que terminaram, ja limpas
		int codigo = 0;
		double primeiro = 0;
		int entrada = 0, repetida = 0, saida = 0;
		for (int vez = 0; vez < 2 && a_q.id == g_vez; ++vez) {
			Frases fr(folego.frase);
			bool cortada = false;  // bateu no teto: o pedaco de frase que sobrou nao e dito
			Etiquetas et;
			bool olhar = false;  // pediu para ver
			std::string alvo = "ahead";
			std::size_t depois = 0;   // o que disse depois de pedir: chute, nao vale
			std::string ocasiao = "calm";
			std::vector<std::string> gestos;  // os que vieram no meio da fala, pela ordem
			const auto gesto = [&](char a_c, double a_onde) {
				const auto n = static_cast<std::size_t>(a_c - Frases::MARCA);
				if (n < gestos.size()) {
					auto g = gestos[n];
					g[g.find(':')] = ' ';
					char p[16];
					std::snprintf(p, sizeof(p), "%.3f", a_onde);
					g_paraVoz.Poe({ canal::kGesto, a_q.id, std::move(g), p });
				}
			};
			const auto diz = [&](std::vector<std::string> a_f) {
				for (auto& f : a_f) {
					guarda += guarda.empty() || guarda.back() == '>' ? "" : " ";
					std::string limpa;
					std::vector<std::pair<char, std::size_t>> onde;
					for (const char c : f) {
						if (!Frases::EMarca(c)) {
							limpa += c;
							guarda += c;
						} else if (const auto n = static_cast<std::size_t>(c - Frases::MARCA); n < gestos.size()) {
							onde.emplace_back(c, limpa.size());
							guarda += "<" + gestos[n] + ">";
						}
					}
					while (!limpa.empty() && limpa.back() == ' ') {
						limpa.pop_back();
					}
					f = std::move(limpa);
					for (const auto& [c, i] : onde) {
						gesto(c, std::min(1.0, static_cast<double>(i) / static_cast<double>(f.size())));
					}
					g_paraVoz.Poe({ canal::kFala, a_q.id, std::move(f), quem + "/" + ocasiao });
				}
			};
			// Cheio, o servidor manda sinais de vida sem texto por ate dez minutos, e a conexao nunca parece muda.
			const auto pedido = GetTickCount64();
			const Pedida pedida;
			custo::Uso uso;
			const auto tipo = olhou ? "picture" : comenta ? "remark" : "talk";
			bool calado = false;
			codigo = Conversa(m, m.conta ? m.Em(L"/character") : m.onde, m.conta ? envia : corpo, ESPERA_MODELO, uso, [&](const formato::Pedaco& a_p) {
				const auto& t = a_p.texto;
				cortada = cortada || a_p.cortada;
				if (!t.empty()) {
					primeiro = primeiro > 0 ? primeiro : static_cast<double>(GetTickCount64() - agora) / 1000.0;
					dito += t;
					for (auto& p : et.Mais(t)) {
						if (!fala && (!p.etiqueta || p.texto.starts_with("see:") || p.texto.starts_with("voice:") || p.texto.starts_with("feel:"))) {
							// quem nao fala nao diz nada, escreva o modelo o que escrever
						} else if (olhar) {
							depois += p.texto.size();
						} else if (p.etiqueta && p.texto.starts_with("see:")) {
							olhar = !olhou && Enxerga();
							alvo = QualVista(p.texto.substr(4));
						} else if (!p.etiqueta) {
							diz(fr.Mais(p.texto));
						} else if (p.texto.starts_with("voice:")) {
							diz(fr.Fim());  // o que veio antes ainda sai no tom de antes
							ocasiao = p.texto.substr(6);
							guarda += (guarda.empty() ? "<" : " <") + p.texto + ">";
						} else if (p.texto.starts_with("do:") || p.texto.starts_with("feel:")) {
							std::replace(p.texto.begin() + static_cast<std::ptrdiff_t>(p.texto.find(':')) + 1, p.texto.end(), ':', ' ');  // "open:8" vale o mesmo que "open 8"
							guarda += (guarda.empty() || guarda.back() == '>' ? "<" : " <") + p.texto + ">";
							p.texto[p.texto.find(':')] = ' ';
							Volta(canal::kAcao, a_q.id, p.texto);
						} else if ((p.texto.starts_with("look:") || p.texto.starts_with("emote:") || p.texto.starts_with("face:") || p.texto == "come:player") && gestos.size() < static_cast<std::size_t>(Frases::MARCAS)) {
							fr.Marca(static_cast<int>(gestos.size()));
							gestos.push_back(p.texto);
							guarda += fala ? "" : "<" + p.texto + ">";
						}
					}
				}
				if (a_p.temUso) {
					entrada = uso.entrada;
					repetida = uso.cache;
					saida = uso.saida;
				}
			}, [&] {
				calado = primeiro <= 0 && GetTickCount64() - pedido > ESPERA_MODELO;
				return a_q.id == g_vez && depois < 40 && !calado;
			});
			if (m.conta && codigo == 409 && a_q.id == g_vez && GetTickCount64() - agora < 12000) {  // a resposta anterior, que o jogador cortou, ainda esta fechando
				Sleep(500);
				--vez;
				continue;
			}
			if (calado) {
				Log("modelo: %d s sem nenhuma palavra; desisto desta linha", ESPERA_MODELO / 1000);
				codigo = 429;  // ocupado: o aviso certo, e sem tentar de novo
			}
			AnotaPedido(pedida, tipo, m, vez + 1, a_q.id != g_vez ? "cancelled" : calado ? "timeout" : codigo != 200 ? "failed" : dito.empty() ? "empty" : "ok", codigo, uso);
			if (olhar && a_q.id == g_vez) {
				diz(fr.Fim());
				if (comenta) {  // ninguem perguntou nada: a frase do jogo serve
					if (memoria::SemEtiquetas(guarda).empty()) {
						dito.clear();
						guarda.clear();
					}
					break;
				}
				const auto t = GetTickCount64();
				auto visto = Olha(a_q.id, alvo);
				const auto espera = GetTickCount64() - t;
				const auto jpg = visao::Jpg(visto, 0.45F);
				if (std::error_code e; !jpg.empty() && fs::is_directory(g_pessoal / "vista", e)) {  // so para quem criou essa pasta a mao, para conferir a camera
					std::ofstream(g_pessoal / "vista" / (std::to_string(time(nullptr)) + "-" + alvo + ".jpg"), std::ios::binary) << jpg;
				}
				olhou = jpg.empty() ? 2 : 1;
				alvoVisto = alvo;
				// A conversa segue como foi: a pergunta, ele pede para olhar, e ve. O comeco do pedido e o mesmo de antes.
				const auto pediu = msg("user", ultima) + "," + msg("assistant", "<see:" + alvo + ">") + ",";
				if (jpg.empty()) {
					corpo = monta(pediu + msg("user", NAO_VISTO), ultima.size() + 300, 0);
					envia = campos("picture", conta::Vista(alvo, ""));
				} else {
					const auto como = DoJogo(L"pictureNote");  // o que a imagem deste jogo nao mostra direito
					const auto nota = "[You looked at " + NomeDaVista(alvo) + ". The picture is what you see at this moment. " + (como.empty() ? "" : como + " ") + VISTO;
					corpo = monta(pediu + "{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":" + json::Aspas(nota) + "},{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/jpeg;base64," + visao::Base64(jpg) + "\"}}]}", ultima.size() + 700, TOKENS_DA_IMAGEM);
					envia = campos("picture", conta::Vista(alvo, visao::Base64(jpg)));
				}
				Log("vista: %s, %dx%d, %zu KB, %.2f s de espera", alvo.c_str(), visto.l, visto.a, jpg.size() / 1024, static_cast<double>(espera) / 1000.0);
				dito.clear();
				guarda = "<see:" + alvo + ">" + (guarda.empty() ? guarda : " " + guarda);  // para ele lembrar que olhou antes de responder
				g_conta.entrada += std::exchange(entrada, 0);
				g_conta.repetida += std::exchange(repetida, 0);
				g_conta.saida += std::exchange(saida, 0);
				recentes.push_back(GetTickCount64());
				primeiro = 0;
				vez = -1;
				continue;
			}
			if (olhou == 1 && (m.conta ? codigo == 422 : codigo >= 400 && codigo < formato::kLimiteDoPlano && codigo != 401 && codigo != 402 && codigo != 429)) {
				Log("visao: este modelo nao aceitou a imagem (codigo %d)", codigo);
				olhou = 2;
				corpo = monta(msg("user", ultima) + "," + msg("assistant", memoria::UmaLinha(guarda)) + "," + msg("user", NAO_VISTO), ultima.size() + 300, 0);
				envia = campos("picture", conta::Vista(alvoVisto, ""));
				vez = -1;
				continue;
			}
			if (!dito.empty()) {
				const auto inteiras = guarda;
				if (!cortada || memoria::SemEtiquetas(guarda).empty()) {
					diz(fr.Fim());
					for (const char c : fr.Sobra()) {
						gesto(c, 1.0);  // depois da ultima palavra
					}
				}
				if (codigo != 200 || a_q.id != g_vez) {
					guarda = inteiras;  // cortada no meio: o pedaco solto nao vira lembranca
				}
				break;
			}
			if (codigo != 0 && codigo != -1 && codigo != 500 && codigo != 503) {
				break;  // so vale tentar de novo quando a falha e passageira
			}
			Sleep(700);
		}
		g_conta.respostas += !dito.empty();
		g_conta.entrada += entrada;
		g_conta.repetida += repetida;
		if (entrada > 500 && olhou != 1) {
			g_letrasPorToken = std::clamp(static_cast<double>(corpo.size()) / entrada * 0.9, 1.0, 3.0);
		}
		g_conta.saida += saida;
		// Nem a pergunta nem a resposta vao para o log.
		Log("modelo: codigo %d, primeira palavra em %.2f s, total %.2f s, entrada %d (%d repetida), saida %d, linha %d da partida%s", codigo, primeiro, static_cast<double>(GetTickCount64() - agora) / 1000.0, entrada, repetida, saida, nesta, olhou == 1 ? ", com imagem" : "");
		if (m.conta && codigo == 402) {
			g_semCotaAte = GetTickCount64() + 30 * 60 * 1000;
		} else if (m.conta && codigo == 200) {
			g_semCotaAte = 0;
			// Um aviso so, quando faltam dez. A conta e feita aqui; so perto do fim se pergunta ao servidor.
			static std::atomic<int> resta{ -1 };
			static std::atomic<bool> avisou{ false };
			if (!avisou && (resta < 0 || --resta <= 12)) {
				std::thread([m, id = a_q.id] {
					conta::Cota c;
					if (!VeCota(m, c)) {
						return;
					}
					resta = c.Resta();
					if (c.Resta() <= 10 && !avisou.exchange(true)) {
						Volta(canal::kAviso, id, "Your account has " + std::to_string(c.Resta()) + " replies left" + (c.renova.empty() ? "." : ". They renew on " + c.renova + "."));
					}
				}).detach();
			}
		}
		bool cheia = false;
		if (!comenta && !(fala ? memoria::SemEtiquetas(guarda) : guarda).empty()) {  // um comentario volta depois, entre o que ele ouviu
			std::scoped_lock l(g_cabecasTrava);
			auto& c = g_cabecas[quem];
			memoria::Item i;
			i.quando = memoria::UmaLinha(momento.quando);
			i.ouvido = momento.ouvido;
			i.jogador = memoria::UmaLinha(a_q.texto);
			i.companheiro = memoria::UmaLinha(guarda);
			Acrescenta(c, quem, std::move(i));
			cheia = fala && Lembrar() && (sabe.trocas.push_back({}), HoraDeResumir(sabe.trocas));
		}
		if (codigo == 200 && m.onde.Local()) {  // agora o modelo esta aberto com certeza
			VeContexto(m);
			static int avisado = 0;
			if (const int n = g_contextoLocal; n && n < ContextoPedido() && !comenta && std::exchange(avisado, n) != n) {
				Volta(canal::kAviso, a_q.id, "The local model was loaded with a context of " + std::to_string(n) + (n < 4000 ? ". That is too small: load it with 8000 or more." : ". No more than that is sent, whatever the menu says."));
			}
		}
		if (!dito.empty()) {
		} else if (comenta) {
			return desiste();
		} else if (a_q.id == g_vez) {
			Volta(canal::kAviso, a_q.id, codigo == 200 ? "No answer came back." : Motivo(m, codigo));
		}
		g_paraVoz.Poe({ canal::kFim, a_q.id, {}, {} });
		if (cheia && !g_resumindo.exchange(true)) {
			std::thread([quem, carga = momento.carga] {
				Resume(quem, carga);
				g_resumindo = false;
			}).detach();
		}
	}

	// Sem voz pronta a do jogo soa melhor que uma legenda: ela fica, e a nossa vai se preparando para a proxima.
	void Comentario(canal::Quadro a_q)
	{
		char* fim = nullptr;
		const auto n = std::strtoul(a_q.extra.c_str(), &fim, 10);
		const auto i = static_cast<std::size_t>(fim - a_q.extra.c_str()) + 1;
		const auto corte = a_q.texto.find('\x1F');
		if (i + n > a_q.extra.size() || corte == a_q.texto.npos) {
			return Volta(canal::kFalhou, a_q.id, {});
		}
		const auto som = a_q.extra.substr(i, n);
		const auto dito = memoria::UmaLinha(a_q.texto.substr(corte + 1), 400);
		a_q.extra.erase(0, i + n);
		a_q.texto = memoria::UmaLinha(memoria::SemSinais(a_q.texto.substr(0, corte)), 400);
		const auto quem = a_q.extra.substr(0, a_q.extra.find('\n'));
		if (!util::IdCerto(quem) || a_q.texto.empty()) {
			return Volta(canal::kFalhou, a_q.id, {});
		}
		if (Fala()) {
			Prepara(quem, false);
		}
		if (!dito.empty() && (!TemVoz(quem) || g_voz != 1)) {
			Log("comentario: a voz ainda nao esta pronta; fica a do jogo");
			return Volta(canal::kFalhou, a_q.id, {});
		}
		if (!som.empty()) {
			Log("comentario: gravacao do jogo %s", GuardaDoJogo(a_q.id, som, dito) ? "vai como entonacao" : "nao serviu; vai a do tom escolhido");
		}
		g_linhas.Poe(std::move(a_q));
	}

	std::map<std::wstring, std::wstring> Linhas(const std::string& a_t)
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

	// A primeira mensagem. Falso = este jogo fala outra versao da ligacao: diz isso a ele e fecha.
	bool Ola(HANDLE a_ida)
	{
		canal::Quadro q;
		if (!canal::Recebe(a_ida, q)) {
			return false;
		}
		const bool serve = q.tipo == canal::kOla && q.id == canal::VERSAO;
		Log("ligacao %u; do outro lado: %s, %s %u", canal::VERSAO, memoria::UmaLinha(q.texto, 80).c_str(), q.tipo == canal::kOla ? "ligacao" : "sem apresentacao, mensagem", q.tipo == canal::kOla ? q.id : q.tipo);
		Volta(canal::kOla, canal::VERSAO, "AI Companion Framework", serve ? "" : "The game and the AI Companion Framework are from different versions. Update both.");
		if (!serve) {
			FlushFileBuffers(g_volta);  // espera o jogo ler antes de fechar
			return false;
		}
		std::vector<std::pair<std::wstring, std::wstring>> palavras;
		std::istringstream f(q.extra);
		for (std::string l; std::getline(f, l);) {  // na ordem em que vieram: ela desempata
			if (const auto i = l.find('='); l.starts_with("Words.") && i != l.npos && i > 6) {
				palavras.emplace_back(W(l.substr(6, i - 6)), L" " + W(memoria::UmaLinha(l.substr(i + 1), l.size())) + L" ");
			}
		}
		if (!palavras.empty()) {
			lingua::Listas() = std::move(palavras);
		}
		std::scoped_lock l(g_menuTrava);
		g_doJogoFixo = Linhas(q.extra);
		return true;
	}

	// Os motores que este programa abrir morrem junto com ele.
	void CriaGrupo()
	{
		g_grupo = CreateJobObjectW(nullptr, nullptr);
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim{};
		lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		SetInformationJobObject(g_grupo, JobObjectExtendedLimitInformation, &lim, sizeof(lim));
	}

	int Roda(DWORD a_pid)
	{
		std::error_code pasta;
		fs::create_directories(g_pessoal, pasta);
		fs::create_directories(g_registros, pasta);
		g_log.open(g_registros / "AICompanionFramework-program.log", std::ios::trunc);
		g_inicio = GetTickCount64();
		g_sessao = Agora(Pedida{}.local, "%04d%02d%02d-%02d%02d%02d");
		const auto jogo = OpenProcess(SYNCHRONIZE, FALSE, a_pid);
		if (!jogo) {
			Log("o jogo %lu nao existe", a_pid);
			return 2;
		}
		const auto cano = [&](bool a_ida) {
			return CreateNamedPipeW(canal::Nome(a_pid, a_ida).c_str(), (a_ida ? PIPE_ACCESS_INBOUND : PIPE_ACCESS_OUTBOUND) | FILE_FLAG_FIRST_PIPE_INSTANCE,
				PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1 << 20, 1 << 20, 0, nullptr);
		};
		const auto ida = cano(true);
		g_volta = cano(false);
		if (ida == INVALID_HANDLE_VALUE || g_volta == INVALID_HANDLE_VALUE) {
			Log("ja existe um programa ligado a este jogo");
			return 3;
		}
		std::thread([jogo] {
			WaitForSingleObject(jogo, INFINITE);
			Fecha("o jogo fechou");
		}).detach();
		CriaGrupo();
		const auto m = LeModelo();
		Log("ligado ao jogo %lu; modelo %s em %s; chave %s", a_pid, m.nome.c_str(), U8(m.onde.host).c_str(), !m.PrecisaChave() ? "nao precisa" : Ligado(m) ? "guardada" : "falta");
		{
			std::error_code ec;
			for (const auto& d : fs::directory_iterator(PastaDoJogo(), ec)) {  // o que sobrou da partida anterior
				fs::remove(d.path(), ec);
			}
		}
		std::thread(FioDoMotor).detach();
		const auto liga = [](HANDLE a_h) { return ConnectNamedPipe(a_h, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED; };
		if (!liga(ida) || !liga(g_volta)) {
			return 4;
		}
		if (!Ola(ida)) {
			return 5;
		}
		std::thread(FioDaVoz).detach();
		std::thread([] {
			for (;;) {
				const auto q = g_linhas.Tira();
				if (q.id == g_vez) {
					Linha(q);
				}
			}
		}).detach();
		canal::Quadro q;
		while (canal::Recebe(ida, q)) {
			if (q.tipo == canal::kAjustes) {
				auto novo = Linhas(q.texto);
				{
					std::scoped_lock l(g_menuTrava);
					g_menu = std::move(novo);
				}
				static bool aberta = false;
				if (!std::exchange(aberta, true)) {  // so agora se sabe se a pessoa quer o registro
					AnotaCusto({}, "session_start", SEM_PEDIDO);
				}
				PrioridadeNaPlaca();
				continue;
			}
			if (q.tipo == canal::kVista) {
				std::scoped_lock l(g_vistaTrava);
				g_vistaDe = q.id;
				g_vista = {};
				char* fim = nullptr;
				g_vista.l = static_cast<int>(std::strtol(q.texto.c_str(), &fim, 10));
				g_vista.a = static_cast<int>(std::strtol(fim, nullptr, 10));
				g_vista.bgr = std::move(q.extra);
				g_vistaChegou.notify_all();
				continue;
			}
			if (q.tipo == canal::kMicrofone) {
				Microfone(q.id, q.texto, q.extra);
				continue;
			}
			if (q.tipo == canal::kPrepara) {  // so abriu a caixa: quem esta falando continua
				if (Fala()) {
					Prepara(q.texto, q.extra != "0");
				}
				std::thread([] { VeContexto(LeModelo()); }).detach();
				continue;
			}
			g_vez = q.id;  // o resto cala o que estava em curso
			if (q.tipo == canal::kComentario) {
				Comentario(std::move(q));
				continue;
			}
			q.texto = q.tipo == canal::kLinha ? memoria::SemSinais(q.texto) : q.texto;
			if (q.tipo == canal::kLinha && !q.texto.empty() && util::IdCerto(q.extra.substr(0, q.extra.find('\n')))) {
				if (Fala()) {
					Prepara(q.extra.substr(0, q.extra.find('\n')), false);
				}
				g_linhas.Poe(q);
			}
		}
		Fecha("o jogo se desligou");
		return 0;
	}

#include "janela.h"
}

int WINAPI wWinMain(HINSTANCE a_i, HINSTANCE, PWSTR, int)
{
	wchar_t exe[MAX_PATH]{};
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	g_pasta = fs::path(exe).parent_path();
	int n = 0;
	const auto a = CommandLineToArgvW(GetCommandLineW(), &n);
	const auto depois = [&](std::wstring_view a_o, int a_quantos = 1) -> const wchar_t* {
		for (int i = 1; i + a_quantos < n; ++i) {
			if (a[i] == a_o) {
				return a[i + a_quantos];
			}
		}
		return nullptr;
	};
	const auto tem = [&](std::wstring_view a_o) { return n > 1 && std::any_of(a + 1, a + n, [&](const wchar_t* x) { return x == a_o; }); };
	if (const auto d = depois(L"/data")) {
		g_pessoal = d;
	} else if (PWSTR local = nullptr; SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
		g_pessoal = fs::path(local) / "AICompanionFramework";
		CoTaskMemFree(local);
	}
	const auto registros = depois(L"/logs"), quemSao = depois(L"/characters");
	g_registros = registros ? fs::path(registros) : g_pessoal;
	g_quemSao = quemSao ? fs::path(quemSao) : g_pasta / "characters";
	const auto motorJunto = depois(L"/engine");
	g_motorJunto = motorJunto ? fs::path(motorJunto) : g_pasta / "engine";
	if (const auto pid = depois(L"/run")) {
		return Roda(static_cast<DWORD>(_wtoi(pid)));
	}
	const auto secao = depois(L"/window"), ajustes = depois(L"/settings");  // os do menu do jogo, no formato da ligacao
	return AbreJanela(a_i, std::wstring(secao ? secao : L"service") + L"\n" + (ajustes ? ajustes : L""));
}
