
#include "core/compressor.h"

static bool add_placement_refcounts(std::vector<std::uint16_t> &refcounts, const cluster_placement &placement, std::string &error);
static bool write_refcounts_block(std::ostream &output, const std::vector<std::uint16_t> &refcounts, std::uint64_t refcount_offset);
static bool read_compressed_refcounts(std::ifstream &image, std::vector<std::uint16_t> &refcounts, std::uint64_t refcount_offset, std::string &error_message);
