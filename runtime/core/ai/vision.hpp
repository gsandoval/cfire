#pragma once
// runtime/core/ai/vision.hpp — Thin C++23 Wrapper for Multimodal Documents, OCR & Vision (libcfire_ai.a)

#include "documents.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cfire::ai {
namespace detail {

[[nodiscard]] inline auto unpack_document(cfire_ai_document& raw) -> Document {
    Document doc;
    doc.path = cfire::abi::take_str(raw.path);
    doc.mime_type = cfire::abi::take_str(raw.mime_type);
    doc.format = cfire::abi::take_str(raw.format);
    doc.text = cfire::abi::take_str(raw.text);
    doc.sections.reserve(raw.section_count);
    for (size_t i = 0; i < raw.section_count; ++i) {
        doc.sections.push_back(DocumentSection{
            .index = raw.sections[i].index,
            .title = std::string(cfire::abi::to_sv(raw.sections[i].title)),
            .text = std::string(cfire::abi::to_sv(raw.sections[i].text)),
        });
    }
    cfire_ai_document_free(&raw);
    return doc;
}

[[nodiscard]] inline auto unpack_attachment(cfire_ai_attachment& raw) -> Attachment {
    Attachment att;
    att.filename = cfire::abi::take_str(raw.filename);
    att.mime_type = cfire::abi::take_str(raw.mime_type);
    att.data = cfire::abi::take_bytes(raw.data);
    att.extracted_text = cfire::abi::take_str(raw.extracted_text);
    cfire_ai_attachment_free(&raw);
    return att;
}

[[nodiscard]] inline auto fs_path_to_utf8(const std::filesystem::path& p) -> std::string {
#if defined(_WIN32)
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
#else
    return p.string();
#endif
}

} // namespace detail

[[nodiscard]] inline auto create_zip(const std::vector<ZipEntry>& entries) -> std::vector<std::uint8_t> {
    std::vector<cfire_ai_zip_entry_view> views;
    views.reserve(entries.size());
    for (const auto& e : entries) {
        views.push_back(cfire_ai_zip_entry_view{
            .name = cfire::abi::view(e.name),
            .content = cfire::abi::view(e.content),
        });
    }
    return cfire::abi::take_bytes(cfire_ai_create_zip(views.data(), views.size()));
}

[[nodiscard]] inline auto detect_mime_type(std::string_view path_or_name, std::span<const std::uint8_t> bytes = {}) -> std::string {
    return cfire::abi::take_str(
        cfire_ai_detect_mime_type(cfire::abi::view(path_or_name), cfire::abi::bytes_view(bytes)));
}

[[nodiscard]] inline auto ocr_bytes(std::span<const std::uint8_t> data) -> std::expected<std::string, cfire::Error> {
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_ai_ocr_bytes(cfire::abi::bytes_view(data), &out, &err) != CFIRE_OK) {
        cfire_owned_str_free(&out);
        return cfire::abi::take_err(err);
    }
    cfire_error_free(&err);
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto ocr(const std::filesystem::path& path) -> std::expected<std::string, cfire::Error> {
    std::string p = detail::fs_path_to_utf8(path);
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_ai_ocr_file(cfire::abi::view(p), &out, &err) != CFIRE_OK) {
        cfire_owned_str_free(&out);
        return cfire::abi::take_err(err);
    }
    cfire_error_free(&err);
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto parse_document(std::span<const std::uint8_t> bytes, std::string_view filename = "document.txt")
    -> std::expected<Document, cfire::Error>
{
    cfire_ai_document raw{};
    cfire_error err{};
    if (cfire_ai_parse_document(cfire::abi::bytes_view(bytes), cfire::abi::view(filename), &raw, &err) != CFIRE_OK) {
        cfire_ai_document_free(&raw);
        return cfire::abi::take_err(err);
    }
    cfire_error_free(&err);
    return detail::unpack_document(raw);
}

[[nodiscard]] inline auto parse_document(std::string_view content, std::string_view filename = "document.md")
    -> std::expected<Document, cfire::Error>
{
    return parse_document(cfire::as_u8(std::span<const char>(content.data(), content.size())), filename);
}

[[nodiscard]] inline auto load_document(const std::filesystem::path& path)
    -> std::expected<Document, cfire::Error>
{
    std::string p = detail::fs_path_to_utf8(path);
    cfire_ai_document raw{};
    cfire_error err{};
    if (cfire_ai_load_document(cfire::abi::view(p), &raw, &err) != CFIRE_OK) {
        cfire_ai_document_free(&raw);
        return cfire::abi::take_err(err);
    }
    cfire_error_free(&err);
    return detail::unpack_document(raw);
}

[[nodiscard]] inline auto chunk_document(
    const Document& doc,
    std::int32_t max_chars = 512,
    std::int32_t overlap = 64
) -> std::vector<DocumentSection> {
    std::vector<DocumentSection> out;
    if (doc.sections.empty()) {
        for (auto& ch : chunk_text(doc.text, max_chars, overlap)) {
            out.push_back(DocumentSection{.index = 1, .title = doc.path, .text = std::move(ch)});
        }
        return out;
    }
    for (const auto& sec : doc.sections) {
        auto pieces = chunk_text(sec.text, max_chars, overlap);
        if (pieces.empty() && !sec.text.empty()) {
            out.push_back(sec);
        } else {
            for (auto& p : pieces) {
                out.push_back(DocumentSection{
                    .index = sec.index,
                    .title = sec.title,
                    .text = std::move(p)
                });
            }
        }
    }
    return out;
}

[[nodiscard]] inline auto make_attachment(
    std::string_view filename,
    std::span<const std::uint8_t> data,
    std::string_view mime_type = ""
) -> Attachment {
    cfire_ai_attachment raw{};
    cfire_ai_make_attachment(
        cfire::abi::view(filename),
        cfire::abi::bytes_view(data),
        cfire::abi::view(mime_type),
        &raw);
    return detail::unpack_attachment(raw);
}

[[nodiscard]] inline auto load_attachment(const std::filesystem::path& path)
    -> std::expected<Attachment, cfire::Error>
{
    std::string p = detail::fs_path_to_utf8(path);
    cfire_ai_attachment raw{};
    cfire_error err{};
    if (cfire_ai_load_attachment(cfire::abi::view(p), &raw, &err) != CFIRE_OK) {
        cfire_ai_attachment_free(&raw);
        return cfire::abi::take_err(err);
    }
    cfire_error_free(&err);
    return detail::unpack_attachment(raw);
}

[[nodiscard]] inline auto user_with_file(std::string content, const std::filesystem::path& path)
    -> std::expected<Message, cfire::Error>
{
    auto att = load_attachment(path);
    if (!att) return std::unexpected(att.error());
    return user_with_attachment(std::move(content), std::move(*att));
}

[[nodiscard]] inline auto embed_image_bytes(
    std::string_view model,
    std::span<const std::uint8_t> bytes,
    std::string_view mime_type = "image/png"
) -> std::expected<std::vector<float>, cfire::Error> {
    float* raw = nullptr;
    size_t len = 0;
    cfire_error err{};
    if (cfire_ai_embed_image_bytes(
            cfire::abi::view(model),
            cfire::abi::bytes_view(bytes),
            cfire::abi::view(mime_type),
            &raw,
            &len,
            &err) != CFIRE_OK) {
        cfire_ai_free_float_vec(raw, len);
        return cfire::abi::take_err(err);
    }
    cfire_error_free(&err);
    return detail::take_float_vec(raw, len);
}

[[nodiscard]] inline auto embed_image(
    std::string_view model,
    const std::filesystem::path& path
) -> std::expected<std::vector<float>, cfire::Error> {
    std::string p = detail::fs_path_to_utf8(path);
    float* raw = nullptr;
    size_t len = 0;
    cfire_error err{};
    if (cfire_ai_embed_image_file(cfire::abi::view(model), cfire::abi::view(p), &raw, &len, &err) != CFIRE_OK) {
        cfire_ai_free_float_vec(raw, len);
        return cfire::abi::take_err(err);
    }
    cfire_error_free(&err);
    return detail::take_float_vec(raw, len);
}

[[nodiscard]] inline auto detect_language(std::string_view text) -> std::string {
    return cfire::abi::take_str(cfire_ai_detect_language(cfire::abi::view(text)));
}

} // namespace cfire::ai
