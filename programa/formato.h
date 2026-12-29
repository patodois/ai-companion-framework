#pragma once
// Os tres jeitos de falar com um modelo. O programa monta sempre a conversa no formato comum (chat/completions); aqui ela vira
// o da Anthropic (/v1/messages) ou o da OpenAI (/v1/responses), e o que volta dos tres vira a mesma coisa. Sem rede: testado em testes.cpp.
#include "custo.h"
#include "texto.h"

#include <string>
#include <string_view>
#include <vector>

namespace formato
{
	enum Qual { kComum, kAnthropic, kRespostas };

	// Quem decide e o fim do endereco: serve tambem para um endereco escrito a mao.
	inline Qual De(std::wstring_view a_caminho)
	{
		a_caminho = a_caminho.substr(0, a_caminho.find(L'?'));
		while (!a_caminho.empty() && a_caminho.back() == L'/') {
			a_caminho.remove_suffix(1);
		}
		return a_caminho.ends_with(L"/messages") ? kAnthropic : a_caminho.ends_with(L"/responses") ? kRespostas : kComum;
	}

	// Motivos que um numero de HTTP nao diz. Ficam acima dos de verdade.
	enum { kLimiteDoPlano = 460, kPlanoNaoVale = 461, kRecusou = 462 };

	// Quem pensa antes de falar gasta do mesmo teto da resposta: sem esta folga ela sairia vazia.
	constexpr int PENSAR = 4000;

	inline bool Tem(std::string_view a_t, std::string_view a_p) { return a_t.find(a_p) != a_t.npos; }

	// Recusado, estes modelos podem passar o mesmo pedido a outro da casa, sem o jogador notar. So estes aceitam.
	inline bool TemReserva(std::string_view a_m)
	{
		return a_m.starts_with("claude-opus-5") || a_m.starts_with("claude-fable-5-") || a_m.starts_with("claude-sonnet-5-");
	}

	// O que faz o modelo responder logo. Fica junto num pedaco so, para dar para tirar se um modelo nao conhecer (SemAjustes).
	struct Ajuste
	{
		std::string texto;
		bool pensa{ false };
	};
	inline Ajuste Rapido(Qual a_q, std::string_view a_m)
	{
		if (a_q == kAnthropic) {
			if (a_m.starts_with("claude-haiku-5")) {
				return { R"(,"thinking":{"type":"disabled"},"output_config":{"effort":"low"})", false };
			}
			const bool velho = Tem(a_m, "claude-3") || Tem(a_m, "haiku-4") || Tem(a_m, "sonnet-4-5") || Tem(a_m, "sonnet-4-0") || Tem(a_m, "opus-4-1") || Tem(a_m, "opus-4-0");
			return velho ? Ajuste{} : Ajuste{ R"(,"output_config":{"effort":"low"})", true };
		}
		if (a_q == kRespostas) {
			const bool semPensar = Tem(a_m, "luna") || Tem(a_m, "terra");
			return semPensar ? Ajuste{ R"(,"reasoning":{"effort":"none"})", false } : Ajuste{ R"(,"reasoning":{"effort":"low"})", true };
		}
		return {};
	}

	// O mesmo pedido, sem esses ajustes. Vazio = nao havia nenhum.
	inline std::string SemAjustes(Qual a_q, const std::string& a_modelo, const std::string& a_corpo)
	{
		const auto a = Rapido(a_q, a_modelo).texto;
		const auto i = a.empty() ? a_corpo.npos : a_corpo.find(a);
		return i == a_corpo.npos || i > 400 ? std::string{} : a_corpo.substr(0, i) + a_corpo.substr(i + a.size());
	}

	// a_mensagens: a lista do formato comum, sem os colchetes. a_plano: pelo plano do ChatGPT, que nao aceita teto de resposta.
	// O resultado sai vazio so se a lista nao for JSON.
	inline std::string Corpo(Qual a_q, const std::string& a_modelo, const std::string& a_mensagens, int a_maximo, bool a_plano)
	{
		json::Valor v;
		const auto inteira = "[" + a_mensagens + "]";
		if (!json::Leitor(inteira).Le(v)) {
			return {};
		}
		const bool claude = a_q == kAnthropic;
		const auto ajuste = Rapido(a_q, a_modelo);
		const auto teto = std::to_string(a_maximo + (ajuste.pensa ? PENSAR : 0));
		// Ate a ultima resposta dele a conversa se repete na proxima vez: vale guardar. As duas ultimas, porque a derradeira pode ser so o pedido para olhar.
		std::vector<bool> guarda(v.lista.size());
		for (std::size_t i = v.lista.size(), n = 0; i-- > 0 && n < 2;) {
			if (v.lista[i]["role"].texto == "assistant") {
				guarda[i] = true;
				++n;
			}
		}
		constexpr const char* GUARDA = R"(,"cache_control":{"type":"ephemeral"})";
		std::string regras, resto;
		for (std::size_t i = 0; i < v.lista.size(); ++i) {
			const auto& m = v.lista[i];
			const auto& quem = m["role"].texto;
			const auto& c = m["content"];
			if (quem == "system") {
				regras += (regras.empty() ? "" : "\n\n") + c.texto;
				continue;
			}
			std::string dentro;
			const auto poe = [&](const std::string& a_t) { dentro += (dentro.empty() ? "" : ",") + a_t; };
			const auto texto = [&](const std::string& a_t) {
				if (!a_t.empty()) {  // um texto vazio faz a Anthropic recusar o pedido inteiro
					poe(std::string("{\"type\":\"") + (claude ? "text" : quem == "assistant" ? "output_text" : "input_text") + "\",\"text\":" + json::Aspas(a_t) + (claude && guarda[i] ? GUARDA : "") + "}");
				}
			};
			if (c.tipo == json::Valor::kLista) {
				for (const auto& p : c.lista) {
					const auto& url = p["image_url"]["url"].texto;
					const auto corte = url.find(";base64,");
					if (p["type"].texto == "text") {
						texto(p["text"].texto);
					} else if (claude && url.starts_with("data:") && corte != url.npos) {
						poe("{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":" + json::Aspas(url.substr(5, corte - 5)) + ",\"data\":" + json::Aspas(url.substr(corte + 8)) + "}}");
					} else if (!url.empty()) {
						poe("{\"type\":\"input_image\",\"image_url\":" + json::Aspas(url) + "}");
					}
				}
			} else if (!claude) {
				dentro = c.texto.empty() ? "" : json::Aspas(c.texto);  // um texto so vai direto: vale para os dois lados da conversa
			} else {
				texto(c.texto);
			}
			if (!dentro.empty()) {
				const bool direto = !claude && c.tipo != json::Valor::kLista;
				resto += (resto.empty() ? "" : ",") + ("{\"role\":" + json::Aspas(quem)) + ",\"content\":" + (direto ? dentro : "[" + dentro + "]") + "}";
			}
		}
		auto b = "{\"model\":" + json::Aspas(a_modelo) + ajuste.texto + ",\"stream\":true";
		if (claude) {
			b += ",\"max_tokens\":" + teto + (TemReserva(a_modelo) ? ",\"fallbacks\":\"default\"" : "");
			b += regras.empty() ? "" : ",\"system\":[{\"type\":\"text\",\"text\":" + json::Aspas(regras) + GUARDA + "}]";
			return b + ",\"messages\":[" + resto + "]}";
		}
		b += ",\"store\":false" + (a_plano ? std::string{} : ",\"max_output_tokens\":" + teto);
		b += regras.empty() ? "" : ",\"instructions\":" + json::Aspas(regras);
		return b + ",\"input\":[" + resto + "]}";
	}

	// O que um evento da resposta trouxe.
	struct Pedaco
	{
		std::string texto;
		bool cortada{ false };  // bateu no teto
		bool fim{ false };      // o servico disse que terminou
		int erro{ 0 };          // parou no meio, e por que
		bool temUso{ false };
	};

	// Um erro escrito em JSON vira um numero que o programa sabe explicar. 0 = nao diz nada de novo.
	inline int Razao(const json::Valor& a_v)
	{
		const auto& e = a_v["error"].tipo == json::Valor::kObjeto ? a_v["error"] : a_v;
		const auto& codigo = e["code"].texto;
		const auto& tipo = e["type"].texto;
		const auto& dito = e["message"].texto;
		const auto eh = [&](std::string_view a_t) { return codigo == a_t || tipo == a_t; };
		if (eh("subscription_sharing_usage_limit_exceeded")) {
			return kLimiteDoPlano;
		}
		if (eh("subscription_sharing_user_not_eligible") || eh("chatpass_v2_scope_not_authorized") || eh("chatpass_v2_invalid_authorization_context")) {
			return kPlanoNaoVale;
		}
		if (eh("subscription_sharing_usage_unavailable") || eh("subscription_sharing_user_unavailable") || eh("overloaded_error") || eh("server_error") || eh("api_error") || eh("server_is_overloaded")) {
			return 503;
		}
		if (eh("insufficient_quota") || eh("billing_error") || Tem(dito, "credit balance")) {
			return 402;
		}
		if (eh("rate_limit_error") || eh("rate_limit_exceeded")) {
			return 429;
		}
		if (eh("authentication_error") || eh("invalid_api_key") || eh("subscription_sharing_invalid_user")) {
			return 401;
		}
		return 0;
	}
	inline int Razao(std::string_view a_corpo)
	{
		json::Valor v;
		return json::Leitor(a_corpo).Le(v) ? Razao(v) : 0;
	}

	inline Pedaco Le(Qual a_q, const json::Valor& a_v, custo::Uso& a_u)
	{
		Pedaco p;
		const auto quebrou = [&](const json::Valor& a_e) {
			const int r = Razao(a_e);
			p.erro = r ? r : -1;
		};
		const auto numero = [](const json::Valor& a_n) { return static_cast<int>(a_n.numero); };
		const auto& tipo = a_v["type"].texto;
		if (a_q == kAnthropic) {
			if (tipo == "message_start") {
				const auto& u = a_v["message"]["usage"];
				a_u.cache = numero(u["cache_read_input_tokens"]);
				a_u.entrada = numero(u["input_tokens"]) + numero(u["cache_creation_input_tokens"]) + a_u.cache;
				a_u.saida = numero(u["output_tokens"]);
				p.temUso = true;
			} else if (tipo == "content_block_delta" && a_v["delta"]["type"].texto == "text_delta") {
				p.texto = a_v["delta"]["text"].texto;
			} else if (tipo == "message_delta") {
				const auto& porque = a_v["delta"]["stop_reason"].texto;
				p.cortada = porque == "max_tokens";
				p.erro = porque == "refusal" ? kRecusou : 0;
				a_u.saida = std::max(a_u.saida, numero(a_v["usage"]["output_tokens"]));
				p.temUso = true;
			} else if (tipo == "message_stop") {
				p.fim = true;
			} else if (tipo == "error") {
				quebrou(a_v);
			}
			return p;
		}
		if (a_q == kRespostas) {
			const auto& r = a_v["response"];
			if (tipo == "response.output_text.delta") {
				p.texto = a_v["delta"].texto;
			} else if (tipo == "response.refusal.delta") {
				p.erro = kRecusou;
			} else if (tipo == "response.failed") {
				quebrou(r);
			} else if (tipo == "error") {
				quebrou(a_v);
			} else if (tipo == "response.completed" || tipo == "response.incomplete") {
				const auto& porque = r["incomplete_details"]["reason"].texto;
				p.fim = true;
				p.cortada = porque == "max_output_tokens";
				p.erro = porque == "content_filter" ? kRecusou : 0;
				const auto& u = r["usage"];
				if (u.tipo == json::Valor::kObjeto) {
					a_u.entrada = numero(u["input_tokens"]);
					a_u.cache = numero(u["input_tokens_details"]["cached_tokens"]);
					a_u.saida = numero(u["output_tokens"]);
					p.temUso = true;
				}
			}
			return p;
		}
		p.texto = a_v["choices"][0]["delta"]["content"].texto;
		p.cortada = a_v["choices"][0]["finish_reason"].texto == "length";
		if (a_v["error"].tipo == json::Valor::kObjeto) {
			quebrou(a_v);
		}
		if (const auto& u = a_v["usage"]; u.tipo == json::Valor::kObjeto) {
			a_u.entrada = numero(u["prompt_tokens"]);
			// DeepSeek de um jeito, os outros do outro.
			a_u.cache = static_cast<int>(std::max(u["prompt_cache_hit_tokens"].numero, u["prompt_tokens_details"]["cached_tokens"].numero));
			a_u.saida = numero(u["completion_tokens"]);
			p.temUso = true;
		}
		return p;
	}

	// O modelo do plano, quando a pessoa nao escolheu: o mais rapido que a conta dela mostra. a_v = a resposta de GET /v1/models.
	inline std::string Escolhe(const json::Valor& a_v)
	{
		std::string primeiro, melhor;
		int nota = 0;
		for (const auto& m : a_v["models"].lista) {
			const auto& s = m["slug"].texto;
			if (s.empty() || m["visibility"].texto != "list") {
				continue;
			}
			primeiro = primeiro.empty() ? s : primeiro;
			const int n = Tem(s, "luna") ? 2 : Tem(s, "terra") ? 1 : 0;
			if (n > nota) {
				nota = n;
				melhor = s;
			}
		}
		return melhor.empty() ? primeiro : melhor;
	}
}
