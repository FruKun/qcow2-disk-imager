#include "core/compressor.h"
#include "core/qcow2_format.h"

struct cluster_placement
{
    std::uint64_t data_offset = 0;
    std::uint64_t stored_size = 0;
    std::uint64_t l2_entry = 0;
    bool compressed = false;
};

static bool compress_cluster(const std::vector<char> &input, std::vector<unsigned char> &compressed, std::string &error)
{ // сжатие класитера в формате raw deflate
    if (input.size() != 65536)
    {
        error = "неверный размер кластера для сжатия";
        return false;
    }

    z_stream compressor{}; // для хранения состояния сжатия

    int result = deflateInit2(&compressor, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY); //

    if (result != Z_OK)
    {
        error = "не удалось запустить сжатие кластера";
        return false;
    }

    unsigned long max_size = deflateBound(&compressor, static_cast<unsigned long>(input.size())); // опр размера буфера + запас

    compressed.resize(max_size);

    compressor.next_in = const_cast<Bytef *>(reinterpret_cast<const Bytef *>(input.data())); // где находжится буфер

    compressor.avail_in = static_cast<uInt>(input.size()); // сколько входных данных доступно для чтения

    compressor.next_out = compressed.data(); // получение адреса начала подготовленного буфен=ра

    compressor.avail_out = static_cast<uInt>(compressed.size()); // сколько свободных байтов доступно в буфере

    result = deflate(&compressor, Z_FINISH); // сжатие всего кластера

    if (result != Z_STREAM_END)
    {
        deflateEnd(&compressor); // очистка ресурсов zlib
        error = "не удалось сжать кластер";
        return false;
    }

    compressed.resize(compressor.total_out); // уменьшение вектора до факт размера сжатых данных

    deflateEnd(&compressor); // очистка ресурсов zlib

    return true;
}

static bool make_compressed_l2_entry(std::uint64_t data_offset, std::uint64_t compressed_size, std::uint64_t &entry, std::string &error)
{
    constexpr std::uint64_t sector_size = 512;
    constexpr std::uint64_t cluster_size = 65536;

    if (compressed_size == 0 or compressed_size > cluster_size)
    { // проверка размера
        error = "неверный размер сжатого кластера";
        return false;
    }

    if (data_offset % sector_size != 0)
    {
        error = "смещение сжатого кластера не кратно 512";
        return false;
    }

    if (data_offset >= (std::uint64_t{1} << 54))
    {
        error = "смещение кластера слишком большое";
        return false;
    }

    std::uint64_t sector_count = (compressed_size + sector_size - 1) / sector_size; // округление кол-ва байтов вверх до целого сектора
    std::uint64_t additional_sectors = sector_count - 1;                            // хранение числа векторов в l2 после первого
    std::uint64_t compressed_flag = std::uint64_t{1} << 62;                         // сообщение, что кластер сждатый
    entry = compressed_flag | (additional_sectors << 54) | data_offset;             // сбор записи = флаг+кол-во доп сектьоров+адрес данных

    return true;
}

static bool plan_cluster_placement(std::uint64_t &next_offset, std::uint64_t compressed_size, cluster_placement &placement, std::string &error)
{
    constexpr std::uint64_t sector_size = 512;
    constexpr std::uint64_t cluster_size = 65536;

    if (compressed_size == 0)
    {
        error = "размер сжатых данных не может быть равен 0";
        return false;
    }

    std::uint64_t compressed_storage_size = ((compressed_size + sector_size - 1) / sector_size) * sector_size; // сколько замймут сжатые данные, если их дополнить до полного сектора

    if (compressed_storage_size < cluster_size)
    {
        placement.compressed = true;
        placement.data_offset = next_offset;
        placement.stored_size = compressed_storage_size;

        if (!make_compressed_l2_entry(placement.data_offset, compressed_size, placement.l2_entry, error))
        {
            return false;
        }

        next_offset += placement.stored_size; // поз след данных после этгго блока
    }

    else
    {
        placement.compressed = false;
        std::uint64_t aligned_offset = ((next_offset + cluster_size - 1) / cluster_size) * cluster_size;

        placement.data_offset = aligned_offset;
        placement.stored_size = cluster_size;
        placement.l2_entry = (std::uint64_t{1} << 63) | placement.data_offset;
        next_offset = aligned_offset + cluster_size;
    }
    return true;
}

static bool write_uncompressed_l2_entry(std::ostream &image, std::uint64_t l2_table_offset, std::uint64_t cluster_index, std::uint64_t entry)
{
    std::streampos data_position = image.tellp(); // поз конца записи

    if (data_position == std::streampos(-1))
    {
        return false;
    }

    std::uint64_t entry_offset = l2_table_offset + cluster_index * 8;      // запись в l2 занимает 8 байтов
    image.seekp(static_cast<std::streamoff>(entry_offset), std::ios::beg); // переход к нужнрой записи табл

    if (!image)
    {
        return false;
    }

    write_uint64_be(image, entry);

    if (!image)
    {
        return false;
    }

    image.seekp(data_position); // возвр в поз, где ьбудет новый клатер

    return static_cast<bool>(image);
}