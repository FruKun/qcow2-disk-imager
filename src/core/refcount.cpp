#include "core/refcount.h"

static bool add_placement_refcounts(std::vector<std::uint16_t> &refcounts, const cluster_placement &placement, std::string &error)
{
    constexpr std::uint64_t cluster_size = 65536;

    if (refcounts.empty() or refcounts.size() % 32768 != 0)
    {
        error = "неверный размер массива счетчиков";
        return false;
    }

    std::uint64_t covered_bytes = static_cast<std::uint64_t>(refcounts.size()) * cluster_size; // макс кол-во байтов орбраза, которое может описать данный счетчик

    if (placement.stored_size == 0 or placement.data_offset >= covered_bytes or placement.stored_size > covered_bytes - placement.data_offset)
    {
        error = "блок данных выходит за пределы счетчика";
        return false;
    }

    std::uint64_t first_cluster = placement.data_offset / cluster_size;                              // индкс 1 кластьера, которые затрагивает данный размещенный блок
    std::uint64_t last_cluster = (placement.data_offset + placement.stored_size - 1) / cluster_size; // индкс ласт кластьера, которые затрагивает данный размещенный блок

    for (std::uint64_t i = first_cluster; i <= last_cluster; i++)
    {
        if (refcounts[i] == 65535)
        {
            error = "переполнение счетчика ссылок";
            return false;
        }
    }

    for (std::uint64_t i = first_cluster; i <= last_cluster; i++)
    {
        refcounts[i]++;
    }
    return true;
}

static bool write_refcounts_block(std::ostream &output, const std::vector<std::uint16_t> &refcounts, std::uint64_t refcount_offset)
{
    if (refcounts.empty() or refcounts.size() % 32768 != 0)
    {
        return false;
    }

    std::streampos previous_position = output.tellp(); // запоминаем поз, для дальнешего продолжения записи

    if (previous_position == std::streampos(-1))
    {
        return false;
    }

    output.seekp(static_cast<std::streamoff>(refcount_offset), std::ios::beg); // перерходим нга 3 кластер refcounts

    for (std::uint16_t count : refcounts)
    {
        char bytes[2] = {static_cast<char>(count >> 8), static_cast<char>(count & 0xFF)};

        output.write(bytes, sizeof(bytes));
    }

    if (!output)
    {
        return false;
    }

    output.seekp(previous_position); // возр на прежнюю позицию
    return static_cast<bool>(output);
}

static bool read_compressed_refcounts(std::ifstream &image, std::vector<std::uint16_t> &refcounts, std::uint64_t refcount_offset, std::string &error_message)
{
    constexpr std::size_t cluster_size = 65536;
    std::vector<unsigned char> buffer(refcounts.size() * 2);
    image.seekg(static_cast<std::streamoff>(refcount_offset), std::ios::beg);

    if (!image)
    {
        error_message = "не удалось перейти к блоку refcounts";
        return false;
    }

    image.read(reinterpret_cast<char *>(buffer.data()), static_cast<std::streamsize>(buffer.size()));

    if (!image or image.gcount() != static_cast<std::streamsize>(buffer.size()))
    {
        error_message = "не удалось прочитать блок refcounts";
        return false;
    }

    for (std::size_t i = 0; i < refcounts.size(); i++)
    {
        refcounts[i] = (static_cast<std::uint16_t>(buffer[i * 2]) << 8) | buffer[i * 2 + 1]; // сбор числа из 2 бита	старщший + младший
    }
    return true;
}