#pragma once
// runtime/abi/cfire_ai_abi.h — C11/C++23 ABI for ext:ai (libcfire_ai.a)

#ifndef CFIRE_AI_ABI_H
#define CFIRE_AI_ABI_H

#include "../cfire_abi.h"

#define CFIRE_AI_ERR ((int32_t)-1)
#define CFIRE_AI_ERR_NOT_FOUND ((int32_t)2)

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_ai_kv_entry {
    cfire_owned_str key;
    cfire_owned_str val;
} cfire_ai_kv_entry;

typedef struct cfire_ai_zip_entry_view {
    cfire_str_view name;
    cfire_str_view content;
} cfire_ai_zip_entry_view;

typedef struct cfire_ai_doc_section {
    int32_t         index;
    cfire_owned_str title;
    cfire_owned_str text;
} cfire_ai_doc_section;

typedef struct cfire_ai_document {
    cfire_owned_str       path;
    cfire_owned_str       mime_type;
    cfire_owned_str       format;
    cfire_owned_str       text;
    cfire_ai_doc_section* sections;
    size_t                section_count;
} cfire_ai_document;

typedef struct cfire_ai_attachment {
    cfire_owned_str   filename;
    cfire_owned_str   mime_type;
    cfire_owned_bytes data;
    cfire_owned_str   extracted_text;
} cfire_ai_attachment;

typedef struct cfire_ai_attachment_view {
    cfire_str_view   filename;
    cfire_str_view   mime_type;
    cfire_bytes_view data;
    cfire_str_view   extracted_text;
} cfire_ai_attachment_view;

typedef struct cfire_ai_tool_call_view {
    cfire_str_view id;
    cfire_str_view name;
    cfire_str_view arguments_json;
} cfire_ai_tool_call_view;

typedef struct cfire_ai_message_view {
    cfire_str_view                  role;
    cfire_str_view                  content;
    const cfire_ai_attachment_view* attachments;
    size_t                          attachment_count;
    const cfire_ai_tool_call_view*  tool_calls;
    size_t                          tool_call_count;
    cfire_str_view                  tool_call_id;
    cfire_str_view                  tool_name;
    int32_t                         is_error;
} cfire_ai_message_view;

typedef struct cfire_ai_tool_view {
    cfire_str_view name;
    cfire_str_view description;
    cfire_str_view schema_json;
} cfire_ai_tool_view;

typedef struct cfire_ai_tool_call_owned {
    cfire_owned_str id;
    cfire_owned_str name;
    cfire_owned_str arguments_json;
} cfire_ai_tool_call_owned;

typedef struct cfire_ai_chat_response {
    cfire_owned_str           text;
    cfire_owned_str           model;
    cfire_ai_tool_call_owned* tool_calls;
    size_t                    tool_call_count;
    int64_t                   input_tokens;
    int64_t                   output_tokens;
} cfire_ai_chat_response;

typedef void (*cfire_ai_token_cb)(cfire_str_view delta, void* user_data);

typedef cfire_status_t (*cfire_ai_mcp_invoke_fn)(
    void*            ctx,
    cfire_str_view   tool_name,
    cfire_str_view   args_json,
    cfire_owned_str* out_text,
    cfire_error*     out_err
);

// Deflate, ZIP & XML primitives
cfire_owned_bytes cfire_ai_inflate_raw(cfire_bytes_view src, size_t max_out);
cfire_owned_bytes cfire_ai_inflate_zlib_or_raw(cfire_bytes_view src);
uint32_t          cfire_ai_crc32_bytes(cfire_str_view s);
cfire_owned_str   cfire_ai_xml_unescape(cfire_str_view s);
cfire_owned_str   cfire_ai_trim_ws(cfire_str_view sv);
cfire_owned_str   cfire_ai_extract_xml_text_runs(cfire_str_view xml, cfire_str_view tag_name);
void              cfire_ai_extract_zip_entries(cfire_bytes_view zip_bytes, cfire_ai_kv_entry** out_entries, size_t* out_count);
void              cfire_ai_free_kv_entries(cfire_ai_kv_entry* entries, size_t count);
cfire_owned_bytes cfire_ai_create_zip(const cfire_ai_zip_entry_view* entries, size_t count);

// Vector / RAG chunking & local embeddings
void cfire_ai_chunk_text(cfire_str_view text, int32_t max_chars, int32_t overlap, cfire_owned_str** out_chunks, size_t* out_count);
void cfire_ai_free_str_array(cfire_owned_str* strs, size_t count);
void cfire_ai_embed_trigram_hash(cfire_str_view text, size_t dims, float** out_vec, size_t* out_len);
void cfire_ai_embed_apple_nl(cfire_str_view text, float** out_vec, size_t* out_len);
void cfire_ai_free_float_vec(float* vec, size_t len);
float cfire_ai_dot_product(const float* a, size_t a_len, const float* b, size_t b_len);
float cfire_ai_cosine_similarity(const float* a, size_t a_len, const float* b, size_t b_len);
float cfire_ai_l2_distance(const float* a, size_t a_len, const float* b, size_t b_len);
void  cfire_ai_normalize(const float* v, size_t len, float** out_vec, size_t* out_len);

// Documents, OCR, image embeddings, language detection & attachments
cfire_owned_str cfire_ai_detect_mime_type(cfire_str_view path_or_name, cfire_bytes_view bytes);
cfire_status_t  cfire_ai_ocr_bytes(cfire_bytes_view data, cfire_owned_str* out_text, cfire_error* out_err);
cfire_status_t  cfire_ai_ocr_file(cfire_str_view path, cfire_owned_str* out_text, cfire_error* out_err);
cfire_status_t  cfire_ai_parse_document(cfire_bytes_view bytes, cfire_str_view filename, cfire_ai_document* out_doc, cfire_error* out_err);
cfire_status_t  cfire_ai_load_document(cfire_str_view path, cfire_ai_document* out_doc, cfire_error* out_err);
void            cfire_ai_document_free(cfire_ai_document* doc);
void            cfire_ai_make_attachment(cfire_str_view filename, cfire_bytes_view data, cfire_str_view mime_type, cfire_ai_attachment* out_att);
cfire_status_t  cfire_ai_load_attachment(cfire_str_view path, cfire_ai_attachment* out_att, cfire_error* out_err);
void            cfire_ai_attachment_free(cfire_ai_attachment* att);
cfire_status_t  cfire_ai_embed_image_bytes(cfire_str_view model, cfire_bytes_view bytes, cfire_str_view mime_type, float** out_vec, size_t* out_len, cfire_error* out_err);
cfire_status_t  cfire_ai_embed_image_file(cfire_str_view model, cfire_str_view path, float** out_vec, size_t* out_len, cfire_error* out_err);
cfire_owned_str cfire_ai_detect_language(cfire_str_view text);

// Apple FoundationModels, Client & MCP
int32_t         cfire_ai_apple_available(void);
void            cfire_ai_apple_prewarm(cfire_str_view instructions);
cfire_owned_str cfire_ai_getenv(cfire_str_view name);

cfire_status_t cfire_ai_client_chat(
    int32_t                     provider,
    cfire_str_view              api_key,
    cfire_str_view              base_url,
    cfire_str_view              model,
    const cfire_ai_message_view* messages,
    size_t                      message_count,
    const cfire_ai_tool_view*   tools,
    size_t                      tool_count,
    cfire_str_view              system_prompt,
    cfire_str_view              response_schema_json,
    cfire_ai_chat_response*     out_res,
    cfire_error*                out_err
);
void cfire_ai_chat_response_free(cfire_ai_chat_response* res);

cfire_status_t cfire_ai_client_stream(
    int32_t                      provider,
    cfire_str_view               api_key,
    cfire_str_view               base_url,
    cfire_str_view               model,
    const cfire_ai_message_view* messages,
    size_t                       message_count,
    cfire_ai_token_cb            on_token,
    void*                        user_data,
    cfire_owned_str*             out_full,
    cfire_error*                 out_err
);

cfire_status_t cfire_ai_client_embed(
    int32_t        provider,
    cfire_str_view api_key,
    cfire_str_view base_url,
    cfire_str_view model,
    cfire_str_view text,
    float**        out_vec,
    size_t*        out_len,
    cfire_error*   out_err
);

cfire_status_t cfire_ai_embed_by_model(
    cfire_str_view model,
    cfire_str_view text,
    float**        out_vec,
    size_t*        out_len,
    cfire_error*   out_err
);

cfire_status_t cfire_ai_client_ocr_file(
    int32_t          provider,
    cfire_str_view   api_key,
    cfire_str_view   base_url,
    cfire_str_view   default_model,
    cfire_str_view   path,
    cfire_owned_str* out_text,
    cfire_error*     out_err
);

cfire_owned_str cfire_ai_mcp_handle_jsonrpc(
    cfire_str_view            server_name,
    cfire_str_view            server_version,
    cfire_str_view            line,
    const cfire_ai_tool_view* tools,
    size_t                    tool_count,
    cfire_ai_mcp_invoke_fn    invoke_fn,
    void*                     invoke_ctx
);

int32_t cfire_ai_mcp_serve_stdio(
    cfire_str_view            server_name,
    cfire_str_view            server_version,
    const cfire_ai_tool_view* tools,
    size_t                    tool_count,
    cfire_ai_mcp_invoke_fn    invoke_fn,
    void*                     invoke_ctx
);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_AI_ABI_H
