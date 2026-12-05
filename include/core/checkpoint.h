#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <iostream>
#include "platform/input_source.h"

struct compressed_checkpoint
{
    std::uintmax_t bytes_done = 0; // сколько исх байтов оьбрат\ботано

    std::uintmax_t next_offset = 0; // поз след блока в образе
};

static bool save_compressed_checkpoint(std::ofstream &output,
                                       const std::string &file_end_path,
                                       const std::string &file_start_path,
                                       std::uintmax_t source_size,
                                       std::uintmax_t bytes_done,
                                       std::uint64_t next_offset,
                                       const std::vector<std::uint16_t> &refcounts,
                                       std::uint64_t refcount_offset,
                                       const std::string &disk_serial_nimber,
                                       std::string &error_message);

static bool load_compressed_checkpoint(const std::string &image_path,
                                       const std::string &source_path,
                                       std::uintmax_t source_size,
                                       std::uint64_t metadata_end,
                                       compressed_checkpoint &checkpoint,
                                       std::string &disk_serial_number,
                                       std::string &error_message);

static bool reopen_compressed_image(std::ofstream &output, const std::string &image_path, std::uint64_t next_offset, std::string &error_message);
static bool prepare_compressed_resume(InputSource &input,
                                      const std::string &image_path,
                                      const std::string &source_path,
                                      std::uintmax_t source_size,
                                      std::uint64_t metadata_end,
                                      compressed_checkpoint &checkpoint,
                                      std::vector<std::uint16_t> &refcounts,
                                      std::uint64_t refcount_offset,
                                      std::string &disk_serial_nubmer,
                                      std::string &error_message);