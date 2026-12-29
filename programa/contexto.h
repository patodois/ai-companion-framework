#pragma once
// Com quantos tokens de contexto um servidor local abriu o modelo. Cada um conta de um jeito; 0 = nao disse, ou nao ha modelo aberto.
#include <algorithm>
#include <string>

#include "texto.h"

namespace contexto
{
	// Na ordem em que se pergunta: Ollama, LM Studio, llama.cpp.
	constexpr const wchar_t* ONDE[]{ L"/api/ps", L"/api/v1/models", L"/props" };

	// O menor entre os que servem: um pedido maior que o contexto e cortado sem aviso. Sem nome, vale o que estiver aberto.
	inline int Le(const std::string& a_corpo, const std::string& a_modelo)
	{
		json::Valor v;
		if (!json::Leitor(a_corpo).Le(v)) {
			return 0;
		}
		int meu = 0, algum = 0;
		const auto conta = [&](const json::Valor& a_n, bool a_meu) {
			const int n = a_n.numero > 0 && a_n.numero < 1e8 ? static_cast<int>(a_n.numero) : 0;
			const auto menor = [n](int& a_x) { a_x = !n ? a_x : a_x ? std::min(a_x, n) : n; };
			menor(algum);
			if (a_meu) {
				menor(meu);
			}
		};
		const auto igual = [&](const json::Valor& a_t) { return !a_t.texto.empty() && (a_t.texto == a_modelo || a_t.texto == a_modelo + ":latest"); };
		for (const auto& m : v["models"].lista) {
			conta(m["context_length"], igual(m["name"]) || igual(m["model"]));
			for (const auto& i : m["loaded_instances"].lista) {
				conta(i["config"]["context_length"], igual(m["key"]) || igual(i["id"]));
			}
		}
		conta(v["default_generation_settings"]["n_ctx"], true);
		return meu ? meu : a_modelo.empty() ? algum : 0;
	}
}
