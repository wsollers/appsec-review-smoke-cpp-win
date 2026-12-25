// Bundle entry reading, index loading, detached signature check, and stage snapshots.
#pragma once

#include <cstddef>

long open_bundle_entry(const char *rel_entry, char *out, size_t out_cap);
long load_bundle_index(const char *bundle_id, char *out, size_t out_cap);
int verify_bundle_signature(const char *key_selector);
int write_stage_snapshot(const char *snap_name, const char *payload, size_t payload_len);
