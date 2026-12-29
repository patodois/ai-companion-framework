#pragma once
// The three ways of talking to a model. The program always builds the conversation in the common format (chat/completions); here it becomes
// Anthropic's (/v1/messages) or OpenAI's (/v1/responses), and what comes back from the three becomes the same thing. No network: tested in tests.cpp.
#include "cost.h"
#include "text.h"

#include <string>
#include <string_view>
#include <vector>

namespace formatOf
{
	enum Which { kShared, kAnthropic, kAnswers };

	// The end of the address decides: this also works for an address typed by hand.
	inline Which From(std::wstring_view a_pathTo)
	{
		a_pathTo = a_pathTo.substr(0, a_pathTo.find(L'?'));
		while (!a_pathTo.empty() && a_pathTo.back() == L'/') {
			a_pathTo.remove_suffix(1);
		}
		return a_pathTo.ends_with(L"/messages") ? kAnthropic : a_pathTo.ends_with(L"/responses") ? kAnswers : kShared;
	}

	// Reasons an HTTP number does not tell. They stay above the real ones.
	enum { kPlanLimit = 460, kPlanInvalid = 461, kRefused = 462 };

	// Models that think before talking spend from the same ceiling as the answer: without this slack it would come out empty.
	constexpr int THINKING = 4000;

	inline bool Has(std::string_view a_t, std::string_view a_p) { return a_t.find(a_p) != a_t.npos; }

	// When refused, these models can hand the same request to another one of the house, without the player noticing. Only these accept it.
	inline bool HasReserve(std::string_view a_m)
	{
		return a_m.starts_with("claude-opus-5") || a_m.starts_with("claude-fable-5-") || a_m.starts_with("claude-sonnet-5-");
	}

	// What makes the model answer right away. Kept together in a single piece, so it can be taken out if a model does not know it (WithoutSettings).
	struct Setting
	{
		std::string text;
		bool thinks{ false };
	};
	inline Setting Fast(Which a_q, std::string_view a_m)
	{
		if (a_q == kAnthropic) {
			if (a_m.starts_with("claude-haiku-5")) {
				return { R"(,"thinking":{"type":"disabled"},"output_config":{"effort":"low"})", false };
			}
			const bool old = Has(a_m, "claude-3") || Has(a_m, "haiku-4") || Has(a_m, "sonnet-4-5") || Has(a_m, "sonnet-4-0") || Has(a_m, "opus-4-1") || Has(a_m, "opus-4-0");
			return old ? Setting{} : Setting{ R"(,"output_config":{"effort":"low"})", true };
		}
		if (a_q == kAnswers) {
			const bool noThinking = Has(a_m, "luna") || Has(a_m, "terra");
			return noThinking ? Setting{ R"(,"reasoning":{"effort":"none"})", false } : Setting{ R"(,"reasoning":{"effort":"low"})", true };
		}
		return {};
	}

	// The same request, without those settings. Empty = there were none.
	inline std::string WithoutSettings(Which a_q, const std::string& a_model, const std::string& a_body)
	{
		const auto a = Fast(a_q, a_model).text;
		const auto i = a.empty() ? a_body.npos : a_body.find(a);
		return i == a_body.npos || i > 400 ? std::string{} : a_body.substr(0, i) + a_body.substr(i + a.size());
	}

	// a_messages: the list in the common format, without the brackets. a_plan: through the ChatGPT plan, which accepts no ceiling for the answer.
	// The result only comes out empty if the list is not JSON.
	inline std::string Body(Which a_q, const std::string& a_model, const std::string& a_messages, int a_maximum, bool a_plan)
	{
		json::ValueOf v;
		const auto wholeOne = "[" + a_messages + "]";
		if (!json::Reader(wholeOne).Read(v)) {
			return {};
		}
		const bool claude = a_q == kAnthropic;
		const auto setting = Fast(a_q, a_model);
		const auto ceiling = std::to_string(a_maximum + (setting.thinks ? THINKING : 0));
		// Up to their last answer the conversation repeats next time: worth keeping. The last two, because the very last may be just the request to look.
		std::vector<bool> store(v.list.size());
		for (std::size_t i = v.list.size(), n = 0; i-- > 0 && n < 2;) {
			if (v.list[i]["role"].text == "assistant") {
				store[i] = true;
				++n;
			}
		}
		constexpr const char* STORE = R"(,"cache_control":{"type":"ephemeral"})";
		std::string rules, restOf;
		for (std::size_t i = 0; i < v.list.size(); ++i) {
			const auto& m = v.list[i];
			const auto& whom = m["role"].text;
			const auto& c = m["content"];
			if (whom == "system") {
				rules += (rules.empty() ? "" : "\n\n") + c.text;
				continue;
			}
			std::string inside;
			const auto put = [&](const std::string& a_t) { inside += (inside.empty() ? "" : ",") + a_t; };
			const auto text = [&](const std::string& a_t) {
				if (!a_t.empty()) {  // an empty text makes Anthropic refuse the whole request
					put(std::string("{\"type\":\"") + (claude ? "text" : whom == "assistant" ? "output_text" : "input_text") + "\",\"text\":" + json::Quotes(a_t) + (claude && store[i] ? STORE : "") + "}");
				}
			};
			if (c.kind == json::ValueOf::kList) {
				for (const auto& p : c.list) {
					const auto& url = p["image_url"]["url"].text;
					const auto cutAt = url.find(";base64,");
					if (p["type"].text == "text") {
						text(p["text"].text);
					} else if (claude && url.starts_with("data:") && cutAt != url.npos) {
						put("{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":" + json::Quotes(url.substr(5, cutAt - 5)) + ",\"data\":" + json::Quotes(url.substr(cutAt + 8)) + "}}");
					} else if (!url.empty()) {
						put("{\"type\":\"input_image\",\"image_url\":" + json::Quotes(url) + "}");
					}
				}
			} else if (!claude) {
				inside = c.text.empty() ? "" : json::Quotes(c.text);  // a lone text goes straight in: this works for both sides of the conversation
			} else {
				text(c.text);
			}
			if (!inside.empty()) {
				const bool direct = !claude && c.kind != json::ValueOf::kList;
				restOf += (restOf.empty() ? "" : ",") + ("{\"role\":" + json::Quotes(whom)) + ",\"content\":" + (direct ? inside : "[" + inside + "]") + "}";
			}
		}
		auto b = "{\"model\":" + json::Quotes(a_model) + setting.text + ",\"stream\":true";
		if (claude) {
			b += ",\"max_tokens\":" + ceiling + (HasReserve(a_model) ? ",\"fallbacks\":\"default\"" : "");
			b += rules.empty() ? "" : ",\"system\":[{\"type\":\"text\",\"text\":" + json::Quotes(rules) + STORE + "}]";
			return b + ",\"messages\":[" + restOf + "]}";
		}
		b += ",\"store\":false" + (a_plan ? std::string{} : ",\"max_output_tokens\":" + ceiling);
		b += rules.empty() ? "" : ",\"instructions\":" + json::Quotes(rules);
		return b + ",\"input\":[" + restOf + "]}";
	}

	// What an event of the answer brought.
	struct Chunk
	{
		std::string text;
		bool cutOff{ false };  // hit the ceiling
		bool finishAt{ false };      // the service said it is done
		int errorText{ 0 };          // stopped in the middle, and why
		bool hasUsage{ false };
	};

	// An error written in JSON becomes a number the program can explain. 0 = it says nothing new.
	inline int Ratio(const json::ValueOf& a_v)
	{
		const auto& e = a_v["error"].kind == json::ValueOf::kObjectOf ? a_v["error"] : a_v;
		const auto& code = e["code"].text;
		const auto& kind = e["type"].text;
		const auto& spoken = e["message"].text;
		const auto eh = [&](std::string_view a_t) { return code == a_t || kind == a_t; };
		if (eh("subscription_sharing_usage_limit_exceeded")) {
			return kPlanLimit;
		}
		if (eh("subscription_sharing_user_not_eligible") || eh("chatpass_v2_scope_not_authorized") || eh("chatpass_v2_invalid_authorization_context")) {
			return kPlanInvalid;
		}
		if (eh("subscription_sharing_usage_unavailable") || eh("subscription_sharing_user_unavailable") || eh("overloaded_error") || eh("server_error") || eh("api_error") || eh("server_is_overloaded")) {
			return 503;
		}
		if (eh("insufficient_quota") || eh("billing_error") || Has(spoken, "credit balance")) {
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
	inline int Ratio(std::string_view a_body)
	{
		json::ValueOf v;
		return json::Reader(a_body).Read(v) ? Ratio(v) : 0;
	}

	inline Chunk Read(Which a_q, const json::ValueOf& a_v, cost::Usage& a_u)
	{
		Chunk p;
		const auto brokeIt = [&](const json::ValueOf& a_e) {
			const int r = Ratio(a_e);
			p.errorText = r ? r : -1;
		};
		const auto number = [](const json::ValueOf& a_n) { return static_cast<int>(a_n.number); };
		const auto& kind = a_v["type"].text;
		if (a_q == kAnthropic) {
			if (kind == "message_start") {
				const auto& u = a_v["message"]["usage"];
				a_u.cache = number(u["cache_read_input_tokens"]);
				a_u.input = number(u["input_tokens"]) + number(u["cache_creation_input_tokens"]) + a_u.cache;
				a_u.output = number(u["output_tokens"]);
				p.hasUsage = true;
			} else if (kind == "content_block_delta" && a_v["delta"]["type"].text == "text_delta") {
				p.text = a_v["delta"]["text"].text;
			} else if (kind == "message_delta") {
				const auto& because = a_v["delta"]["stop_reason"].text;
				p.cutOff = because == "max_tokens";
				p.errorText = because == "refusal" ? kRefused : 0;
				a_u.output = std::max(a_u.output, number(a_v["usage"]["output_tokens"]));
				p.hasUsage = true;
			} else if (kind == "message_stop") {
				p.finishAt = true;
			} else if (kind == "error") {
				brokeIt(a_v);
			}
			return p;
		}
		if (a_q == kAnswers) {
			const auto& r = a_v["response"];
			if (kind == "response.output_text.delta") {
				p.text = a_v["delta"].text;
			} else if (kind == "response.refusal.delta") {
				p.errorText = kRefused;
			} else if (kind == "response.failed") {
				brokeIt(r);
			} else if (kind == "error") {
				brokeIt(a_v);
			} else if (kind == "response.completed" || kind == "response.incomplete") {
				const auto& because = r["incomplete_details"]["reason"].text;
				p.finishAt = true;
				p.cutOff = because == "max_output_tokens";
				p.errorText = because == "content_filter" ? kRefused : 0;
				const auto& u = r["usage"];
				if (u.kind == json::ValueOf::kObjectOf) {
					a_u.input = number(u["input_tokens"]);
					a_u.cache = number(u["input_tokens_details"]["cached_tokens"]);
					a_u.output = number(u["output_tokens"]);
					p.hasUsage = true;
				}
			}
			return p;
		}
		p.text = a_v["choices"][0]["delta"]["content"].text;
		p.cutOff = a_v["choices"][0]["finish_reason"].text == "length";
		if (a_v["error"].kind == json::ValueOf::kObjectOf) {
			brokeIt(a_v);
		}
		if (const auto& u = a_v["usage"]; u.kind == json::ValueOf::kObjectOf) {
			a_u.input = number(u["prompt_tokens"]);
			// DeepSeek one way, the others the other way.
			a_u.cache = static_cast<int>(std::max(u["prompt_cache_hit_tokens"].number, u["prompt_tokens_details"]["cached_tokens"].number));
			a_u.output = number(u["completion_tokens"]);
			p.hasUsage = true;
		}
		return p;
	}

	// The model of the plan, when the person did not choose: the fastest their account shows. a_value = the answer of GET /v1/models.
	inline std::string Choose(const json::ValueOf& a_v)
	{
		std::string firstOf, best;
		int remarkNote = 0;
		for (const auto& m : a_v["models"].list) {
			const auto& s = m["slug"].text;
			if (s.empty() || m["visibility"].text != "list") {
				continue;
			}
			firstOf = firstOf.empty() ? s : firstOf;
			const int n = Has(s, "luna") ? 2 : Has(s, "terra") ? 1 : 0;
			if (n > remarkNote) {
				remarkNote = n;
				best = s;
			}
		}
		return best.empty() ? firstOf : best;
	}
}
