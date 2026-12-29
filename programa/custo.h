#pragma once
// Quanto custou cada pedido ao modelo: so numeros, uma linha por pedido, num arquivo que cresce e nunca e apagado.
// Nada do que foi dito e nenhuma chave passa por aqui.
#include <cstdio>
#include <string>
#include <string_view>

namespace custo
{
	constexpr const char* CABECALHO = "utc,local,session,minute,type,model,route,attempt,result,http,tokens_in,tokens_in_cached,tokens_out,peak,usd\n";

	struct Uso
	{
		int entrada{ -1 }, cache{ 0 }, saida{ 0 };
		bool Veio() const { return entrada >= 0; }  // um pedido cortado no meio nao diz quanto gastou
	};

	// So o deepseek-flash do endereco oficial tem preco aqui. Lido em 29/12/2026 em api-docs.deepseek.com/quick_start/pricing.
	inline bool TemPreco(std::string_view a_rota, std::string_view a_modelo) { return a_rota == "api.deepseek.com" && (a_modelo == "deepseek-flash" || a_modelo == "deepseek-v4-flash"); }

	// 01:00-04:00 e 06:00-10:00 UTC, de segunda (1) a sexta (5). Os feriados chineses, que saem do pico, nao sao conhecidos aqui.
	inline bool Pico(int a_diaDaSemana, int a_hora) { return a_diaDaSemana >= 1 && a_diaDaSemana <= 5 && ((a_hora >= 1 && a_hora < 4) || (a_hora >= 6 && a_hora < 10)); }

	inline double Dolar(const Uso& a_u, bool a_pico) { return ((a_u.entrada - a_u.cache) * 0.15 + a_u.cache * 0.003 + a_u.saida * 0.60) * (a_pico ? 2.0 : 1.0) / 1e6; }

	// Vazio = nao se sabe. Zero = um modelo no proprio PC.
	inline std::string Preco(std::string_view a_rota, std::string_view a_modelo, bool a_local, const Uso& a_u, bool a_pico)
	{
		if (!a_local && (!a_u.Veio() || !TemPreco(a_rota, a_modelo))) {
			return {};
		}
		char b[32];
		std::snprintf(b, sizeof(b), "%.8f", a_local ? 0.0 : Dolar(a_u, a_pico));
		return b;
	}

	// O nome do modelo e o endereco vem do menu: nada neles pode virar outra coluna.
	inline std::string Campo(std::string a_s)
	{
		for (auto& c : a_s) {
			c = c == ',' || c == '"' || static_cast<unsigned char>(c) < ' ' ? ' ' : c;
		}
		return a_s.substr(0, 80);
	}
}
