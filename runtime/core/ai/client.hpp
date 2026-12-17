#pragma once
// runtime/core/ai/client.hpp — Thin C++23 Wrapper for Unified LLM Client (libcfire_ai.a)

#include "vision.hpp"

#include <algorithm>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cfire::ai {

[[nodiscard]] inline auto apple_available() noexcept -> bool {
    return cfire_ai_apple_available() != 0;
}

inline void apple_prewarm(std::string_view instructions = "") noexcept {
    cfire_ai_apple_prewarm(cfire::abi::view(instructions));
}

namespace detail {

struct MarshalledMessages {
    std::vector<cfire_ai_attachment_view> att_views;
    std::vector<cfire_ai_tool_call_view> tc_views;
    std::vector<cfire_ai_message_view> msg_views;

    explicit MarshalledMessages(const std::vector<Message>& messages) {
        size_t total_atts = 0;
        size_t total_tcs = 0;
        for (const auto& m : messages) {
            total_atts += m.attachments.size();
            total_tcs += m.tool_calls.size();
        }
        att_views.reserve(total_atts);
        tc_views.reserve(total_tcs);
        msg_views.reserve(messages.size());
        for (const auto& m : messages) {
            const cfire_ai_attachment_view* att_ptr = nullptr;
            if (!m.attachments.empty()) {
                size_t start = att_views.size();
                for (const auto& a : m.attachments) {
                    att_views.push_back(cfire_ai_attachment_view{
                        .filename = cfire::abi::view(a.filename),
                        .mime_type = cfire::abi::view(a.mime_type),
                        .data = cfire::abi::bytes_view(a.data),
                        .extracted_text = cfire::abi::view(a.extracted_text),
                    });
                }
                att_ptr = att_views.data() + start;
            }
            const cfire_ai_tool_call_view* tc_ptr = nullptr;
            if (!m.tool_calls.empty()) {
                size_t start = tc_views.size();
                for (const auto& tc : m.tool_calls) {
                    tc_views.push_back(cfire_ai_tool_call_view{
                        .id = cfire::abi::view(tc.id),
                        .name = cfire::abi::view(tc.name),
                        .arguments_json = cfire::abi::view(tc.arguments_json),
                    });
                }
                tc_ptr = tc_views.data() + start;
            }
            msg_views.push_back(cfire_ai_message_view{
                .role = cfire::abi::view(m.role),
                .content = cfire::abi::view(m.content),
                .attachments = att_ptr,
                .attachment_count = m.attachments.size(),
                .tool_calls = tc_ptr,
                .tool_call_count = m.tool_calls.size(),
                .tool_call_id = cfire::abi::view(m.tool_call_id),
                .tool_name = cfire::abi::view(m.tool_name),
                .is_error = m.is_error ? 1 : 0,
            });
        }
    }
};

} // namespace detail

class Client {
public:
    using MockHandler = std::function<std::expected<ChatResponse, cfire::Error>(
        const std::vector<Message>&,
        const std::vector<Tool>&
    )>;

    Provider provider = Provider::Local;
    std::string api_key{};
    std::string base_url{"local://on-device"};
    std::string default_model{"local"};
    std::shared_ptr<MockHandler> mock_handler_{};

    Client() = default;
    Client(Provider p, std::string key, std::string url, std::string model = "local")
        : provider(p), api_key(std::move(key)), base_url(std::move(url)), default_model(std::move(model)) {}
    explicit Client(MockHandler handler)
        : provider(Provider::Mock),
          api_key(""),
          base_url("mock://local"),
          default_model("mock"),
          mock_handler_(std::make_shared<MockHandler>(std::move(handler))) {}

    auto set_model(std::string_view m) -> void {
        default_model = std::string(m);
    }

    [[nodiscard]] auto model() const noexcept -> const std::string& {
        return default_model;
    }

    [[nodiscard]] auto ask(
        std::string_view prompt
    ) const -> std::expected<std::string, cfire::Error> {
        return ask(default_model, prompt, "");
    }

    [[nodiscard]] auto ask(
        std::string_view model,
        std::string_view prompt,
        std::string_view system_prompt = ""
    ) const -> std::expected<std::string, cfire::Error> {
        std::vector<Message> msgs = { Message{.role = "user", .content = std::string(prompt)} };
        auto res = chat(model, msgs, system_prompt);
        if (!res) return std::unexpected(res.error());
        return res->text;
    }

    [[nodiscard]] auto ask_with_file(
        std::string_view prompt,
        const std::filesystem::path& file_path
    ) const -> std::expected<std::string, cfire::Error> {
        return ask_with_file(default_model, prompt, file_path, "");
    }

    [[nodiscard]] auto ask_with_file(
        std::string_view model,
        std::string_view prompt,
        const std::filesystem::path& file_path,
        std::string_view system_prompt = ""
    ) const -> std::expected<std::string, cfire::Error> {
        auto m = user_with_file(std::string(prompt), file_path);
        if (!m) return std::unexpected(m.error());
        std::vector<Message> msgs = { std::move(*m) };
        auto res = chat(model, msgs, system_prompt);
        if (!res) return std::unexpected(res.error());
        return res->text;
    }

    [[nodiscard]] auto chat(
        const std::vector<Message>& messages
    ) const -> std::expected<ChatResponse, cfire::Error> {
        return chat_internal(default_model, messages, {}, "", "");
    }

    [[nodiscard]] auto chat(
        std::string_view model,
        const std::vector<Message>& messages,
        std::string_view system_prompt = ""
    ) const -> std::expected<ChatResponse, cfire::Error> {
        return chat_internal(model, messages, {}, system_prompt, "");
    }

    [[nodiscard]] auto chat_with_tools(
        const std::vector<Message>& messages,
        const std::vector<Tool>& tools
    ) const -> std::expected<ChatResponse, cfire::Error> {
        return chat_internal(default_model, messages, tools, "", "");
    }

    [[nodiscard]] auto chat_with_tools(
        std::string_view model,
        const std::vector<Message>& messages,
        const std::vector<Tool>& tools,
        std::string_view system_prompt = ""
    ) const -> std::expected<ChatResponse, cfire::Error> {
        return chat_internal(model, messages, tools, system_prompt, "");
    }

    template <typename T>
    [[nodiscard]] auto generate_struct(
        std::string_view prompt
    ) const -> std::expected<T, cfire::Error> {
        return generate_struct<T>(default_model, prompt, "", 1);
    }

    template <typename T>
    [[nodiscard]] auto generate_struct_once(
        std::string_view prompt,
        std::string_view system_prompt = ""
    ) const -> std::expected<T, cfire::Error> {
        return generate_struct<T>(default_model, prompt, system_prompt, 0);
    }

    template <typename T>
    [[nodiscard]] auto generate_struct(
        std::string_view model,
        std::string_view prompt,
        std::string_view system_prompt = "",
        std::int32_t max_retries = 1
    ) const -> std::expected<T, cfire::Error> {
        std::string schema_str = cfire::json::schema<T>();
        std::vector<Message> msgs = { Message{.role = "user", .content = std::string(prompt)} };
        std::int32_t limit = std::max<std::int32_t>(0, max_retries);
        for (std::int32_t attempt = 0; attempt <= limit; ++attempt) {
            auto res = chat_internal(model, msgs, {}, system_prompt, schema_str);
            if (!res) return std::unexpected(res.error());
            std::string clean_json = detail::strip_markdown_code_fence(res->text);
            if (clean_json.empty() && !res->tool_calls.empty()) {
                clean_json = res->tool_calls.front().arguments_json;
            }
            auto parsed = cfire::json::parse<T>(clean_json);
            if (parsed) return parsed;
            if (attempt < limit) {
                msgs.push_back(assistant(res->text.empty() ? clean_json : res->text));
                msgs.push_back(user(
                    std::string("Validation failed: ") + parsed.error().message() +
                    ". Please respond with valid JSON matching the required schema."));
                continue;
            }
            return std::unexpected(parsed.error());
        }
        return cfire::make_error("generate_struct exhausted retries");
    }

    template <typename T>
    [[nodiscard]] auto generate_struct_from_file(
        std::string_view prompt,
        const std::filesystem::path& file_path
    ) const -> std::expected<T, cfire::Error> {
        return generate_struct_from_file<T>(default_model, prompt, file_path, "", 1);
    }

    template <typename T>
    [[nodiscard]] auto generate_struct_from_file(
        std::string_view model,
        std::string_view prompt,
        const std::filesystem::path& file_path,
        std::string_view system_prompt = "",
        std::int32_t max_retries = 1
    ) const -> std::expected<T, cfire::Error> {
        auto m = user_with_file(std::string(prompt), file_path);
        if (!m) return std::unexpected(m.error());
        std::string schema_str = cfire::json::schema<T>();
        std::vector<Message> msgs = { std::move(*m) };
        std::int32_t limit = std::max<std::int32_t>(0, max_retries);
        for (std::int32_t attempt = 0; attempt <= limit; ++attempt) {
            auto res = chat_internal(model, msgs, {}, system_prompt, schema_str);
            if (!res) return std::unexpected(res.error());
            std::string clean_json = detail::strip_markdown_code_fence(res->text);
            if (clean_json.empty() && !res->tool_calls.empty()) {
                clean_json = res->tool_calls.front().arguments_json;
            }
            auto parsed = cfire::json::parse<T>(clean_json);
            if (parsed) return parsed;
            if (attempt < limit) {
                msgs.push_back(assistant(res->text.empty() ? clean_json : res->text));
                msgs.push_back(user(
                    std::string("Validation failed: ") + parsed.error().message() +
                    ". Please respond with valid JSON matching the required schema."));
                continue;
            }
            return std::unexpected(parsed.error());
        }
        return cfire::make_error("generate_struct_from_file exhausted retries");
    }

    [[nodiscard]] auto embed_image(
        const std::filesystem::path& path
    ) const -> std::expected<std::vector<float>, cfire::Error> {
        return embed_image(default_model, path);
    }

    [[nodiscard]] auto embed_image(
        std::string_view model,
        const std::filesystem::path& path
    ) const -> std::expected<std::vector<float>, cfire::Error> {
        return cfire::ai::embed_image(model, path);
    }

    [[nodiscard]] auto ocr(
        const std::filesystem::path& path
    ) const -> std::expected<std::string, cfire::Error> {
        std::string p = detail::fs_path_to_utf8(path);
        cfire_owned_str out{};
        cfire_error err{};
        if (cfire_ai_client_ocr_file(
                static_cast<int32_t>(provider),
                cfire::abi::view(api_key),
                cfire::abi::view(base_url),
                cfire::abi::view(default_model),
                cfire::abi::view(p),
                &out,
                &err) != CFIRE_OK) {
            cfire_owned_str_free(&out);
            return cfire::abi::take_err(err);
        }
        cfire_error_free(&err);
        return cfire::abi::take_str(out);
    }

    [[nodiscard]] auto detect_language(
        std::string_view text
    ) const -> std::string {
        return cfire::ai::detect_language(text);
    }

    template <typename OnToken>
    [[nodiscard]] auto stream(
        std::string_view prompt,
        OnToken&& on_token
    ) const -> std::expected<std::string, cfire::Error> {
        return stream(default_model, prompt, std::forward<OnToken>(on_token));
    }

    template <typename OnToken>
    [[nodiscard]] auto stream(
        const std::vector<Message>& messages,
        OnToken&& on_token
    ) const -> std::expected<std::string, cfire::Error> {
        return stream(default_model, messages, std::forward<OnToken>(on_token));
    }

    template <typename OnToken>
    [[nodiscard]] auto stream(
        std::string_view model,
        std::string_view prompt,
        OnToken&& on_token
    ) const -> std::expected<std::string, cfire::Error> {
        std::vector<Message> vec = { Message{.role = "user", .content = std::string(prompt)} };
        return stream(model, vec, std::forward<OnToken>(on_token));
    }

    template <typename OnToken>
    [[nodiscard]] auto stream(
        std::string_view model,
        std::initializer_list<Message> messages,
        OnToken&& on_token
    ) const -> std::expected<std::string, cfire::Error> {
        std::vector<Message> vec(messages);
        return stream(model, vec, std::forward<OnToken>(on_token));
    }

    template <typename OnToken>
    [[nodiscard]] auto stream(
        std::string_view model,
        const std::vector<Message>& messages,
        OnToken&& on_token
    ) const -> std::expected<std::string, cfire::Error> {
        if (provider == Provider::Mock && mock_handler_) {
            auto mres = (*mock_handler_)(messages, {});
            if (!mres) return std::unexpected(mres.error());
            on_token(mres->text);
            return mres->text;
        }
        detail::MarshalledMessages marshalled(messages);
        auto trampoline = [](cfire_str_view tok, void* ud) {
            auto* cb = static_cast<std::decay_t<OnToken>*>(ud);
            (*cb)(cfire::abi::to_sv(tok));
        };
        cfire_owned_str full_out{};
        cfire_error err{};
        if (cfire_ai_client_stream(
                static_cast<int32_t>(provider),
                cfire::abi::view(api_key),
                cfire::abi::view(base_url),
                cfire::abi::view(model),
                marshalled.msg_views.data(),
                marshalled.msg_views.size(),
                trampoline,
                &on_token,
                &full_out,
                &err) != CFIRE_OK) {
            cfire_owned_str_free(&full_out);
            return cfire::abi::take_err(err);
        }
        cfire_error_free(&err);
        return cfire::abi::take_str(full_out);
    }

    [[nodiscard]] auto embed(
        std::string_view text
    ) const -> std::expected<std::vector<float>, cfire::Error> {
        return embed(default_model, text);
    }

    [[nodiscard]] auto embed(
        std::string_view model,
        std::string_view text
    ) const -> std::expected<std::vector<float>, cfire::Error> {
        float* raw = nullptr;
        size_t len = 0;
        cfire_error err{};
        if (cfire_ai_client_embed(
                static_cast<int32_t>(provider),
                cfire::abi::view(api_key),
                cfire::abi::view(base_url),
                cfire::abi::view(model),
                cfire::abi::view(text),
                &raw,
                &len,
                &err) != CFIRE_OK) {
            cfire_ai_free_float_vec(raw, len);
            return cfire::abi::take_err(err);
        }
        cfire_error_free(&err);
        return detail::take_float_vec(raw, len);
    }

private:
    [[nodiscard]] auto chat_internal(
        std::string_view model,
        const std::vector<Message>& messages,
        const std::vector<Tool>& tools,
        std::string_view system_prompt,
        std::string_view response_schema_json
    ) const -> std::expected<ChatResponse, cfire::Error> {
        if (provider == Provider::Mock && mock_handler_) {
            return (*mock_handler_)(messages, tools);
        }
        detail::MarshalledMessages marshalled(messages);
        std::vector<cfire_ai_tool_view> tool_views;
        tool_views.reserve(tools.size());
        for (const auto& t : tools) {
            tool_views.push_back(cfire_ai_tool_view{
                .name = cfire::abi::view(t.name),
                .description = cfire::abi::view(t.description),
                .schema_json = cfire::abi::view(t.schema_json),
            });
        }
        cfire_ai_chat_response raw{};
        cfire_error err{};
        if (cfire_ai_client_chat(
                static_cast<int32_t>(provider),
                cfire::abi::view(api_key),
                cfire::abi::view(base_url),
                cfire::abi::view(model),
                marshalled.msg_views.data(),
                marshalled.msg_views.size(),
                tool_views.data(),
                tool_views.size(),
                cfire::abi::view(system_prompt),
                cfire::abi::view(response_schema_json),
                &raw,
                &err) != CFIRE_OK) {
            cfire_ai_chat_response_free(&raw);
            return cfire::abi::take_err(err);
        }
        cfire_error_free(&err);
        ChatResponse out;
        out.text = cfire::abi::take_str(raw.text);
        out.model = cfire::abi::take_str(raw.model);
        out.input_tokens = raw.input_tokens;
        out.output_tokens = raw.output_tokens;
        out.tool_calls.reserve(raw.tool_call_count);
        for (size_t i = 0; i < raw.tool_call_count; ++i) {
            out.tool_calls.push_back(ToolCall{
                .id = std::string(cfire::abi::to_sv(raw.tool_calls[i].id)),
                .name = std::string(cfire::abi::to_sv(raw.tool_calls[i].name)),
                .arguments_json = std::string(cfire::abi::to_sv(raw.tool_calls[i].arguments_json)),
            });
        }
        cfire_ai_chat_response_free(&raw);
        return out;
    }
};

[[nodiscard]] inline auto local() -> Client {
    return Client(Provider::Local, "", "local://on-device", "local");
}

[[nodiscard]] inline auto apple() -> Client {
    return Client(Provider::Apple, "", "apple://foundation-models", "apple-foundation-models");
}

[[nodiscard]] inline auto openai(std::string_view api_key = "", std::string_view model = "gpt-4o-mini") -> Client {
    std::string key = api_key.empty()
        ? cfire::abi::take_str(cfire_ai_getenv(cfire::abi::view("OPENAI_API_KEY")))
        : std::string(api_key);
    return Client(Provider::OpenAI, std::move(key), "https://api.openai.com", std::string(model));
}

[[nodiscard]] inline auto anthropic(std::string_view api_key = "", std::string_view model = "claude-3-5-sonnet-latest") -> Client {
    std::string key = api_key.empty()
        ? cfire::abi::take_str(cfire_ai_getenv(cfire::abi::view("ANTHROPIC_API_KEY")))
        : std::string(api_key);
    return Client(Provider::Anthropic, std::move(key), "https://api.anthropic.com", std::string(model));
}

[[nodiscard]] inline auto gemini(std::string_view api_key = "", std::string_view model = "gemini-2.5-flash") -> Client {
    std::string key = api_key.empty()
        ? cfire::abi::take_str(cfire_ai_getenv(cfire::abi::view("GEMINI_API_KEY")))
        : std::string(api_key);
    return Client(Provider::Gemini, std::move(key), "https://generativelanguage.googleapis.com", std::string(model));
}

[[nodiscard]] inline auto ollama(std::string_view host = "http://127.0.0.1:11434", std::string_view model = "llama3.2") -> Client {
    std::string url(host);
    while (!url.empty() && url.back() == '/') url.pop_back();
    return Client(Provider::Ollama, "", std::move(url), std::string(model));
}

[[nodiscard]] inline auto openai_compatible(std::string_view base_url, std::string_view api_key = "", std::string_view model = "default") -> Client {
    std::string url(base_url);
    while (!url.empty() && url.back() == '/') url.pop_back();
    return Client(Provider::OpenAICompatible, std::string(api_key), std::move(url), std::string(model));
}

template <typename Fn>
[[nodiscard]] inline auto mock(Fn&& handler) -> Client {
    return Client([fn = std::forward<Fn>(handler)](
        const std::vector<Message>& messages,
        const std::vector<Tool>& tools
    ) mutable -> std::expected<ChatResponse, cfire::Error> {
        using Ret = std::invoke_result_t<decltype(fn)&, const std::vector<Message>&, const std::vector<Tool>&>;
        if constexpr (detail::is_std_expected<std::decay_t<Ret>>::value) {
            return fn(messages, tools);
        } else {
            return fn(messages, tools);
        }
    });
}

[[nodiscard]] inline auto mock_sequence(std::vector<ChatResponse> responses) -> Client {
    auto idx = std::make_shared<std::size_t>(0);
    auto seq = std::make_shared<std::vector<ChatResponse>>(std::move(responses));
    return Client([idx, seq](
        const std::vector<Message>&,
        const std::vector<Tool>&
    ) -> std::expected<ChatResponse, cfire::Error> {
        if (seq->empty()) {
            return cfire::make_error("ai.mock_sequence configured with empty response list");
        }
        std::size_t cur = (*idx < seq->size()) ? (*idx)++ : (seq->size() - 1);
        return (*seq)[cur];
    });
}

[[nodiscard]] inline auto embed(
    std::string_view model,
    std::string_view text
) -> std::expected<std::vector<float>, cfire::Error> {
    float* raw = nullptr;
    size_t len = 0;
    cfire_error err{};
    if (cfire_ai_embed_by_model(cfire::abi::view(model), cfire::abi::view(text), &raw, &len, &err) != CFIRE_OK) {
        cfire_ai_free_float_vec(raw, len);
        return cfire::abi::take_err(err);
    }
    cfire_error_free(&err);
    return detail::take_float_vec(raw, len);
}

} // namespace cfire::ai
