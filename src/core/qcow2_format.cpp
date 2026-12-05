#include "core/qcow2_format.h"

void write_uint32_be(std::ofstream &file, std::uint32_t value)
{
    unsigned char bytes[4];
    bytes[0] = static_cast<unsigned char>((value >> 24) & 0xFF);
    bytes[1] = static_cast<unsigned char>((value >> 16) & 0xFF);
    bytes[2] = static_cast<unsigned char>((value >> 8) & 0xFF);
    bytes[3] = static_cast<unsigned char>((value >> 0) & 0xFF);
    file.write(reinterpret_cast<char *>(bytes), sizeof(bytes));
}
void write_uint64_be(std::ostream &file, std::uint64_t value)
{
    unsigned char bytes[8];
    bytes[0] = static_cast<unsigned char>((value >> 56) & 0xFF);
    bytes[1] = static_cast<unsigned char>((value >> 48) & 0xFF);
    bytes[2] = static_cast<unsigned char>((value >> 40) & 0xFF);
    bytes[3] = static_cast<unsigned char>((value >> 32) & 0xFF);
    bytes[4] = static_cast<unsigned char>((value >> 24) & 0xFF);
    bytes[5] = static_cast<unsigned char>((value >> 16) & 0xFF);
    bytes[6] = static_cast<unsigned char>((value >> 8) & 0xFF);
    bytes[7] = static_cast<unsigned char>((value >> 0) & 0xFF);
    file.write(reinterpret_cast<char *>(bytes), sizeof(bytes));
}