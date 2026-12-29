#pragma once
// O servico por conta: em vez de uma chave, o jogador liga este PC a conta dele, e em vez de um texto pronto o programa manda so os
// campos do personagem. As regras, o modelo e o tamanho do contexto sao do servidor. Aqui so se montam e se leem os textos; a rede e
// do main.cpp. Desligado de fabrica: so existe quando o programa e compilado com AICF_ACCOUNT (docs/BUILDING.md).
#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "memoria.h"
#include "texto.h"

namespace conta
{
#ifdef AICF_ACCOUNT
	constexpr bool LIGADA = true;
#else
	constexpr bool LIGADA = false;
#endif
	constexpr int CONTEXTO = 8000;  // fixo no servidor
	constexpr int SEGUNDOS = 60;    // a resposta mais longa que ele aceita

	// O maximo de cada campo, no servidor. Um campo maior faz o pedido inteiro ser recusado, entao o corte e aqui.
	constexpr std::size_t MAX_SITUACAO = 6000, MAX_GESTOS = 800, MAX_PERFIL = 6000, MAX_ACOES = 2000, MAX_NOTAS = 600, MAX_FALA = 2000, MAX_RESPOSTA = 4000, MAX_QUANDO = 160,
		MAX_OUVIDO = 600, MAX_OUVIDOS = 60, MAX_SOBRE = 900, MAX_FATO = 300, MAX_FATOS = 60, MAX_MOMENTO = 400, MAX_MOMENTOS = 32, MAX_TROCAS = 200, MAX_OCASIOES = 20, MAX_IMAGEM = 600000;

	// Sem partir um caractere no meio. Em bytes, que nunca sao menos que as letras que o servidor conta.
	inline std::string Ate(std::string a_t, std::size_t a_max)
	{
		if (a_t.size() > a_max) {
			while (a_max && (static_cast<unsigned char>(a_t[a_max]) & 0xC0) == 0x80) {
				--a_max;
			}
			a_t.resize(a_max);
		}
		return a_t;
	}

	// Entre os nossos colchetes o servidor nao aceita outros, nem quebra de linha.
	inline std::string SemColchetes(std::string a_t, std::size_t a_max)
	{
		for (auto& c : a_t) {
			c = c == '[' ? '(' : c == ']' ? ')' : static_cast<unsigned char>(c) < 0x20 || c == 0x7F ? ' ' : c;
		}
		return Ate(std::move(a_t), a_max);
	}

	// Uma lista "a, b, c" cortada entre dois nomes, nunca no meio de um.
	inline std::string Lista(const std::string& a_t, std::size_t a_max)
	{
		if (a_t.size() <= a_max) {
			return a_t;
		}
		const auto i = a_t.rfind(", ", a_max);
		return i == a_t.npos ? std::string{} : a_t.substr(0, i);
	}

	// So letras, espacos e parenteses: "Chinese (Simplified, China)" vira "Chinese (Simplified China)".
	inline std::string Lingua(const std::string& a_t)
	{
		std::string s;
		for (const char c : a_t) {
			const auto u = static_cast<unsigned char>(c);
			s += u >= 0x80 || (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || c == '(' || c == ')' ? std::string(1, c) : c == ',' || c == '\'' || c == '.' ? "" : " ";
		}
		s = memoria::UmaLinha(s, 40);
		return s.empty() ? "English" : s;
	}

	struct Mundo
	{
		std::string nome, sentimentos, notaDaLingua, notaDaImagem, exemplo;
	};
	struct Personagem
	{
		Mundo mundo;
		std::string perfil;
		std::vector<std::string> ocasioes;
		double temperatura{ 1.0 };
		int segundos{ 60 };
		bool fala{ true };  // falso = um animal: so vai quando e falso, e o servidor usa as regras curtas
		bool memoria{ true }, sobre{ true }, age{ false }, sente{ true }, ve{ true }, espelho{ true }, lados{ true }, olha{ false }, vem{ false };
		std::string acoes, notasDasAcoes, gestos, rostos;
		double letrasPorToken{ 3.0 };
	};
	struct Fala
	{
		std::vector<std::string> ouvido;
		std::string situacao, lingua, texto;
		bool momento{ false };  // ninguem falou com ele: aconteceu alguma coisa
	};

	inline std::string Textos(const std::vector<std::string>& a_v, std::size_t a_max, std::size_t a_quantos)  // os mais novos ficam no fim
	{
		std::string s = "[";
		for (auto i = a_v.size() > a_quantos ? a_v.size() - a_quantos : 0; i < a_v.size(); ++i) {
			s += (s.size() > 1 ? "," : "") + json::Aspas(Ate(a_v[i], a_max));
		}
		return s + "]";
	}

	// a_de, a_ate: as trocas que vao. As que o servidor deixaria de fora de qualquer jeito nem saem daqui.
	inline std::string Corpo(const char* a_tipo, const Personagem& a_p, const memoria::Sabe& a_s, std::size_t a_de, std::size_t a_ate, const std::string& a_resto)
	{
		const auto campo = [](const char* k, const std::string& v) { return "\"" + std::string(k) + "\":" + json::Aspas(v); };
		const auto chave = [](const char* k, bool v) { return ",\"" + std::string(k) + "\":" + (v ? "true" : "false"); };
		std::string mundo;
		const auto poe = [&](const char* k, const std::string& v) { mundo += v.empty() ? "" : (mundo.empty() ? "" : ",") + campo(k, v); };
		poe("name", Ate(a_p.mundo.nome, 80));
		poe("feelings", Lista(a_p.mundo.sentimentos, 300));
		poe("languageNote", SemColchetes(a_p.mundo.notaDaLingua, 300));
		poe("pictureNote", Ate(a_p.mundo.notaDaImagem, 500));
		poe("memoryExample", Ate(a_p.mundo.exemplo, 300));
		char n[64]{};
		std::snprintf(n, sizeof(n), "\"temperature\":%.1f,\"maxSeconds\":%d", std::clamp(a_p.temperatura, 0.0, 1.5), std::clamp(a_p.segundos, 10, SEGUNDOS));
		std::string b = "{" + campo("kind", a_tipo) + ",\"world\":{" + mundo + "}," + campo("profile", Ate(a_p.perfil, MAX_PERFIL)) + (a_p.fala ? "" : ",\"speech\":false") + ",\"occasions\":" + Textos(a_p.ocasioes, 30, MAX_OCASIOES) +
		                ",\"settings\":{" + n + chave("memory", a_p.memoria) + chave("aboutPlayer", a_p.sobre) + chave("actions", a_p.age) + "," + campo("actionList", Ate(a_p.acoes, MAX_ACOES)) + "," +
		                campo("actionNotes", Ate(a_p.notasDasAcoes, MAX_NOTAS)) + chave("feelings", a_p.sente) + chave("sight", a_p.ve) + chave("mirror", a_p.espelho) + chave("lookAround", a_p.lados) +
		                chave("look", a_p.olha) + chave("come", a_p.vem) + "," + campo("emotes", Lista(a_p.gestos, MAX_GESTOS)) + "," + campo("faces", Lista(a_p.rostos, MAX_GESTOS)) +
		                "},\"memory\":{" + campo("about", Ate(a_s.sobre, MAX_SOBRE)) + ",\"facts\":" + Textos(a_s.fatos, MAX_FATO, MAX_FATOS) + ",\"moments\":" + Textos(a_s.momentos, MAX_MOMENTO, MAX_MOMENTOS) + ",\"exchanges\":[";
		a_ate = std::min(a_ate, a_s.trocas.size());
		a_de = std::max(a_de, a_ate > MAX_TROCAS ? a_ate - MAX_TROCAS : 0);
		for (auto i = a_de; i < a_ate; ++i) {
			const auto& t = a_s.trocas[i];
			b += (i > a_de ? ",{" : "{") + campo("when", SemColchetes(t.quando, MAX_QUANDO)) + ",\"heard\":" + Textos(t.ouvido, MAX_OUVIDO, MAX_OUVIDOS) + "," + campo("player", Ate(t.jogador, MAX_FALA)) + "," + campo("character", Ate(t.companheiro, MAX_RESPOSTA)) + "}";
		}
		std::snprintf(n, sizeof(n), "]},\"bytesPerToken\":%.6f", std::clamp(a_p.letrasPorToken, 1.0, 3.0));
		return b + n + a_resto + "}";
	}

	inline std::string Linha(const Fala& a_f)
	{
		return ",\"line\":{\"heard\":" + Textos(a_f.ouvido, MAX_OUVIDO, MAX_OUVIDOS) + ",\"situation\":" + json::Aspas(SemColchetes(a_f.situacao, MAX_SITUACAO)) + ",\"language\":" + json::Aspas(Lingua(a_f.lingua)) + "," +
		       (a_f.momento ? "\"moment\":" : "\"player\":") + json::Aspas(Ate(a_f.texto, MAX_FALA)) + "}";
	}

	// a_jpg: em base64; vazio = o jogo nao conseguiu a imagem, ou o modelo nao a quis.
	inline std::string Vista(const std::string& a_alvo, const std::string& a_jpg)
	{
		return ",\"view\":{\"target\":" + json::Aspas(a_alvo) + ",\"jpeg\":" + (a_jpg.empty() || a_jpg.size() > MAX_IMAGEM ? "null" : "\"" + a_jpg + "\"") + "}";
	}

	// ------------------------------------------------------------ ligar a conta
	struct Pedida
	{
		std::string segredo;  // so deste programa; nunca aparece na tela nem no log
		std::string codigo;   // o que o jogador le e confirma na pagina
		std::string pagina;
		int dura{ 0 }, espera{ 5 };
	};

	// A pagina so abre no navegador se for do mesmo endereco, e sem nada que o Windows pudesse ler como outra coisa.
	inline bool PaginaCerta(const std::string& a_url, const std::string& a_origem)
	{
		return a_url.size() < 300 && a_url.size() > a_origem.size() && a_url.starts_with(a_origem) && a_url[a_origem.size()] == '/' &&
		       std::all_of(a_url.begin(), a_url.end(), [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::string_view(":/?=&-_.~").find(static_cast<char>(c)) != std::string_view::npos; });
	}

	inline bool LePedida(std::string_view a_t, const std::string& a_origem, Pedida& a_p)
	{
		json::Valor v;
		if (!json::Leitor(a_t).Le(v)) {
			return false;
		}
		a_p = { v["deviceCode"].texto, v["userCode"].texto, v["url"].texto, std::clamp(static_cast<int>(v["expiresIn"].numero), 0, 3600), std::clamp(static_cast<int>(v["interval"].numero), 2, 60) };
		return !a_p.segredo.empty() && !a_p.codigo.empty() && a_p.codigo.size() <= 20 && a_p.dura && PaginaCerta(a_p.pagina, a_origem);
	}

	// Uma chave so entra no cabecalho se for uma palavra: nada que pudesse virar outra linha dele.
	inline bool ChaveCerta(const std::string& a_k)
	{
		return a_k.size() >= 20 && a_k.size() <= 200 && std::all_of(a_k.begin(), a_k.end(), [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; });
	}

	struct Cota
	{
		int usado{ 0 }, total{ 0 };
		std::string renova;  // "January 1"
		int Resta() const { return std::max(0, total - usado); }
	};
	inline bool LeCota(std::string_view a_t, Cota& a_c)
	{
		json::Valor v;
		if (!json::Leitor(a_t).Le(v) || v["total"].numero <= 0) {
			return false;
		}
		a_c = { static_cast<int>(v["used"].numero), static_cast<int>(v["total"].numero), {} };
		constexpr const char* MESES[]{ "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
		int a = 0, m = 0, d = 0;
		if (sscanf_s(v["renews"].texto.c_str(), "%4d-%2d-%2d", &a, &m, &d) == 3 && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
			a_c.renova = std::string(MESES[m - 1]) + " " + std::to_string(d);
		}
		return true;
	}

	// a_onde: o endereco do site, sem https. O servidor so manda o codigo; a frase e nossa.
	inline std::string Explica(int a_codigo, const std::string& a_onde, const Cota& a_c = {})
	{
		switch (a_codigo) {
		case 0: case -1: return "Could not reach " + a_onde + ". Check your connection.";
		case 400: return "This line was too big, or this mod is out of date.";
		case 401: return "This PC is not connected to your account any more. Connect it again with the AI Key button in the menu.";
		case 402: return "Your account has used all its replies for now." + (a_c.renova.empty() ? "" : " They renew on " + a_c.renova + ".") + " See " + a_onde + "/games.";
		case 403: return "Your account cannot use this yet. See " + a_onde + "/games.";
		case 409: return "The last reply is still ending. Try again in a moment.";
		case 410: return "The code expired or was refused. Press Connect for a new one.";
		case 429: return "Too many tries, or the service is busy. Try again in a moment.";
		default: return "The service is having trouble. Try again in a moment.";
		}
	}
}
