#pragma once
#include <vector>
#include <zlib.h>
#include <string>
#include <cstdint>
#include <fstream>

struct cluster_placement
{
    std::uint64_t data_offset = 0;
    std::uint64_t stored_size = 0;
    std::uint64_t l2_entry = 0;
    bool compressed = false;
};

static bool compress_cluster(const std::vector<char> &input, std::vector<unsigned char> &compressed, std::string &error);
static bool make_compressed_l2_entry(std::uint64_t data_offset, std::uint64_t compressed_size, std::uint64_t &entry, std::string &error);
static bool plan_cluster_placement(std::uint64_t &next_offset, std::uint64_t compressed_size, cluster_placement &placement, std::string &error);
static bool write_uncompressed_l2_entry(std::ostream &image, std::uint64_t l2_table_offset, std::uint64_t cluster_index, std::uint64_t entry);
