/*
 * KR Material Studio v2.0.0 - Stable C-ABI Specification
 * ABI Version: 2
 *
 * Memory ownership:
 * - Every JSON/string buffer returned via char** out_json is allocated by the
 *   Rust core using its global allocator and MUST be freed by calling
 *   kr_mat_free_string(ptr). Never call free() or delete[] across language borders.
 * - Input strings must be valid UTF-8, NUL-terminated C strings.
 * - Functions never panic or throw exceptions across the C-ABI boundary.
 *
 * Return codes (int32_t):
 *   0 = KR_OK
 *   1 = KR_ERR_INVALID_ARG
 *   2 = KR_ERR_IO
 *   3 = KR_ERR_PARSE
 *   4 = KR_ERR_NOT_FOUND
 *   5 = KR_ERR_AMBIGUOUS
 *   6 = KR_ERR_SECURITY
 *   7 = KR_ERR_INTERNAL
 */
#ifndef KR_MATERIAL_ABI_H
#define KR_MATERIAL_ABI_H

#include <stdint.h>

#define KR_MAT_ABI_VERSION 2

#define KR_OK            0
#define KR_ERR_INVALID   1
#define KR_ERR_IO        2
#define KR_ERR_PARSE     3
#define KR_ERR_NOT_FOUND 4
#define KR_ERR_AMBIGUOUS 5
#define KR_ERR_SECURITY  6
#define KR_ERR_INTERNAL  7

#ifdef __cplusplus
extern "C" {
#endif

int32_t kr_mat_abi_version(void);
void    kr_mat_free_string(char* ptr);

int32_t kr_mat_scan_library(const char* materials_dir, const char* db_path, char** out_json);
int32_t kr_mat_load_db(const char* db_path, char** out_json);
int32_t kr_mat_search(const char* db_path, const char* query, const char* filters_json, char** out_json);
int32_t kr_mat_inspect(const char* db_path, const char* id_or_name, char** out_json);
int32_t kr_mat_validate(const char* db_path, const char* id_or_name, char** out_json);
int32_t kr_mat_validate_all(const char* db_path, char** out_json);
int32_t kr_mat_duplicates(const char* db_path, char** out_json);
int32_t kr_mat_stats(const char* db_path, char** out_json);

int32_t kr_mat_rename(const char* db_path, const char* id_or_name, const char* display_name, char** out_json);
int32_t kr_mat_categorize(const char* db_path, const char* id_or_name, const char* category, char** out_json);
int32_t kr_mat_tag(const char* db_path, const char* id_or_name, const char* add_csv, const char* remove_csv, char** out_json);
int32_t kr_mat_favorite(const char* db_path, const char* id_or_name, int32_t value, char** out_json);

int32_t kr_mat_zip_inspect(const char* zip_path, char** out_json);
int32_t kr_mat_zip_import(const char* zip_path, const char* materials_dir, const char* db_path, int32_t no_overwrite, char** out_json);
int32_t kr_mat_zip_export(const char* db_path, const char* id_or_name, const char* out_zip, int32_t no_overwrite, char** out_json);

int32_t kr_mat_fbx_inspect(const char* fbx_path, char** out_json);
int32_t kr_mat_fbx_extract(const char* fbx_path, const char* out_dir, int32_t embedded_only, char** out_json);

int32_t kr_mat_synthetic_bench(int32_t count, const char* out_db_path, char** out_json);

#ifdef __cplusplus
}
#endif

#endif /* KR_MATERIAL_ABI_H */
