#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <cstdint>
#include <string>

HANDLE open_disk_for_read(const std::string& disk_path,std::uint64_t& disk_size,DWORD& error_code);//открывает диск только для чтения и возвращает его размер

bool read_disk_block(HANDLE disk, char* buffer, DWORD block_size,DWORD& read_bytes, DWORD& error_code);//читает очередной блок с уже открытого диска

bool get_disk_serial_number(HANDLE disk, std::string& serial_number, DWORD& error_code);//получает серийный номер диска
#endif
