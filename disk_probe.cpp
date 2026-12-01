#include <windows.h>
#include <winioctl.h>
#include <iostream>
#include <string>
#include <vector>
#include <new>
#include <cstdint>
#include "platform/disk_reader.h"
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <system_error>

bool read_disk_block(HANDLE disk,char* buffer, DWORD block_size, DWORD& read_bytes, DWORD& error_code) {
	read_bytes = 0;
	error_code = 0;
	if(!ReadFile(disk,buffer,block_size, &read_bytes, nullptr)) {
		error_code = GetLastError();
		return false;
	}

	return true;
}

HANDLE open_disk_for_read(const std::string& disk_path, std::uint64_t& disk_size, DWORD& error_code) {
	disk_size = 0;
	error_code = 0;
	
	HANDLE disk = CreateFileA(disk_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);

	if(disk == INVALID_HANDLE_VALUE) {
		error_code = GetLastError();
		return INVALID_HANDLE_VALUE;
	}

	GET_LENGTH_INFORMATION length;
	DWORD returned = 0;

	if(!DeviceIoControl(disk, IOCTL_DISK_GET_LENGTH_INFO, nullptr, 0, &length, sizeof(length), &returned, nullptr)) {
		error_code = GetLastError();
		CloseHandle(disk);
		return INVALID_HANDLE_VALUE;
	}

	if (length.Length.QuadPart <= 0) {
		error_code = ERROR_INVALID_PARAMETER;
		CloseHandle(disk);
		return INVALID_HANDLE_VALUE;
	}

	disk_size = static_cast<std::uint64_t>(length.Length.QuadPart);
	return disk;
}

bool get_disk_serial_number(HANDLE disk, std::string& serial_number, DWORD& error_code) {
	serial_number.clear();
	error_code = 0;

	STORAGE_PROPERTY_QUERY query{};
	query.PropertyId = StorageDeviceProperty;
	query.QueryType = PropertyStandardQuery;

	std::vector<unsigned char> buffer(4096, 0);//для сведений о диске
	DWORD returned = 0;

	if(!DeviceIoControl(disk, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), buffer.data(), static_cast<DWORD>(buffer.size()), &returned, nullptr)) {
		error_code = GetLastError();
		return false;
	}

	if(returned<offsetof(STORAGE_DEVICE_DESCRIPTOR, SerialNumberOffset) + sizeof(ULONG) or returned > buffer.size()) {
		error_code = ERROR_INVALID_DATA;
		return false;
	}

	const auto* descriptor = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buffer.data());

	DWORD offset = descriptor->SerialNumberOffset;//где лежит номер

	if(offset == 0 or offset >= returned) {
		error_code = ERROR_INVALID_DATA;
		return false;
	}

	const char* begin = reinterpret_cast<const char*>(buffer.data() + offset);//начало адреса с серийным номером
	const char* limit = reinterpret_cast<const char*>(buffer.data() + returned);//адрес после последнего байта ответа
	const char* end = std::find(begin, limit, '\0');//поиск конца строки

	if(end == limit) {
		error_code = ERROR_INVALID_DATA;
		return false;
	}

	serial_number.assign(begin, end);
	auto first = serial_number.find_first_not_of(" \t\r\n");

	if(first == std::string::npos) {
		serial_number.clear();
		error_code = ERROR_NOT_FOUND;
		return false;
	}

	auto last = serial_number.find_last_not_of(" \t\r\n");
	serial_number = serial_number.substr(first, last - first + 1);
	return true;
}