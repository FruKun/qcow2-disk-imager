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

bool chack_output_not_on_disk(HANDLE source, const std::string& source_path, const std::string& image_path, std::string& error_message);//проверяет что путь образа не совпадает с путем исходного диска

#endif