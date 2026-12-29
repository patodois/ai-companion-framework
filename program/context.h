#pragma once
// With how many context tokens a local server opened the model. Each one tells it in its own way; 0 = it did not say, or no model is open.
#include <algorithm>
#include <string>

#include "text.h"

namespace contextOf
{
	// In the order they are asked: Ollama, LM Studio, llama.cpp.
	constexpr const wchar_t* WHERE[]{ L"/api/ps", L"/api/v1/models", L"/props" };

	// The smallest among those that match: a request longer than the context is cut without warning. With no name, whatever is open counts.
	inline int Read(const std::string& a_body, const std::string& a_model)
	{
		json::ValueOf v;
		if (!json::Reader(a_body).Read(v)) {
			return 0;
		}
		int mine = 0, othersSize = 0;
		const auto account = [&](const json::ValueOf& a_n, bool a_mine) {
			const int n = a_n.number > 0 && a_n.number < 1e8 ? static_cast<int>(a_n.number) : 0;
			const auto smallest = [n](int& a_x) { a_x = !n ? a_x : a_x ? std::min(a_x, n) : n; };
			smallest(othersSize);
			if (a_mine) {
				smallest(mine);
			}
		};
		const auto same = [&](const json::ValueOf& a_t) { return !a_t.text.empty() && (a_t.text == a_model || a_t.text == a_model + ":latest"); };
		for (const auto& m : v["models"].list) {
			account(m["context_length"], same(m["name"]) || same(m["model"]));
			for (const auto& i : m["loaded_instances"].list) {
				account(i["config"]["context_length"], same(m["key"]) || same(i["id"]));
			}
		}
		account(v["default_generation_settings"]["n_ctx"], true);
		return mine ? mine : a_model.empty() ? othersSize : 0;
	}
}
