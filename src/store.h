// In-memory blob cache, endpoint table, ring sampler, and metric batch formatting.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct EndpointRecord {
  uint64_t generation;
  uint64_t flags;
  char region[64];
  char zone[48];
  char *uri_buf;
};

struct CachePolicy {
  char prefix[48];
  size_t prefix_len;
  uint32_t ttl_sec;
};

struct BlobView {
  const char *data;
  size_t size;
};

class BlobCache {
 public:
  BlobCache();

  void put(const std::string &key, const char *data, size_t len);
  BlobView find_slice(const std::string &key);
  size_t evict_prefix(const std::string &prefix);

  void update_policy(const char *prefix, uint32_t ttl_sec);
  size_t copy_policy_prefix(char *out, size_t out_cap) const;

 private:
  mutable std::mutex mu_;
  std::unordered_map<std::string, std::vector<char>> entries_;
  std::shared_ptr<const CachePolicy> policy_;
};

bool init_endpoint_record(EndpointRecord *rec, const char *region);
void free_endpoint_record(EndpointRecord *rec);
bool update_endpoint_uri(EndpointRecord *rec, const char *uri, size_t uri_len);

char *serialize_metrics_batch(const char *batch_spec, size_t *written_out);
uint32_t record_ring_sample(const char *sample, size_t len);
size_t lookup_with_background_trim(BlobCache *cache, const char *key,
                                   char *out, size_t out_cap);
