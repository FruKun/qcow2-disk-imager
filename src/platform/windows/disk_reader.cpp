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

bool read_disk_block(HANDLE disk, char *buffer, DWORD block_size, DWORD &read_bytes, DWORD &error_code)
{
	read_bytes = 0;
	error_code = 0;
	if (!ReadFile(disk, buffer, block_size, &read_bytes, nullptr))
	{
		error_code = GetLastError();
		return false;
	}

	return true;
}

HANDLE open_disk_for_read(const std::string &disk_path, std::uint64_t &disk_size, DWORD &error_code)
{
	disk_size = 0;
	error_code = 0;

	HANDLE disk = CreateFileA(disk_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);

	if (disk == INVALID_HANDLE_VALUE)
	{
		error_code = GetLastError();
		return INVALID_HANDLE_VALUE;
	}

	GET_LENGTH_INFORMATION length;
	DWORD returned = 0;

	if (!DeviceIoControl(disk, IOCTL_DISK_GET_LENGTH_INFO, nullptr, 0, &length, sizeof(length), &returned, nullptr))
	{
		error_code = GetLastError();
		CloseHandle(disk);
		return INVALID_HANDLE_VALUE;
	}

	if (length.Length.QuadPart <= 0)
	{
		error_code = ERROR_INVALID_PARAMETER;
		CloseHandle(disk);
		return INVALID_HANDLE_VALUE;
	}

	disk_size = static_cast<std::uint64_t>(length.Length.QuadPart);
	return disk;
}

bool get_disk_serial_number(HANDLE disk, std::string &serial_number, DWORD &error_code)
{
	serial_number.clear();
	error_code = 0;

	STORAGE_PROPERTY_QUERY query{};
	query.PropertyId = StorageDeviceProperty;
	query.QueryType = PropertyStandardQuery;

	std::vector<unsigned char> buffer(4096, 0); // для сведений о диске
	DWORD returned = 0;

	if (!DeviceIoControl(disk, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), buffer.data(), static_cast<DWORD>(buffer.size()), &returned, nullptr))
	{
		error_code = GetLastError();
		return false;
	}

	if (returned < offsetof(STORAGE_DEVICE_DESCRIPTOR, SerialNumberOffset) + sizeof(ULONG) or returned > buffer.size())
	{
		error_code = ERROR_INVALID_DATA;
		return false;
	}

	const auto *descriptor = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR *>(buffer.data());

	DWORD offset = descriptor->SerialNumberOffset; // где лежит номер

	if (offset == 0 or offset >= returned)
	{
		error_code = ERROR_INVALID_DATA;
		return false;
	}

	const char *begin = reinterpret_cast<const char *>(buffer.data() + offset);	  // начало адреса с серийным номером
	const char *limit = reinterpret_cast<const char *>(buffer.data() + returned); // адрес после последнего байта ответа
	const char *end = std::find(begin, limit, '\0');							  // поиск конца строки

	if (end == limit)
	{
		error_code = ERROR_INVALID_DATA;
		return false;
	}

	serial_number.assign(begin, end);
	auto first = serial_number.find_first_not_of(" \t\r\n");

	if (first == std::string::npos)
	{
		serial_number.clear();
		error_code = ERROR_NOT_FOUND;
		return false;
	}

	auto last = serial_number.find_last_not_of(" \t\r\n");
	serial_number = serial_number.substr(first, last - first + 1);
	return true;
}

bool chack_output_not_on_disk(HANDLE source, const std::string &source_path, const std::string &image_path, std::string &error_message)
{
	const std::string prefix = R"(\\.\PhysicalDrive)";

	if (source_path.rfind(prefix, 0) != 0 or source_path.size() == prefix.size())
	{
		error_message = "только физические диски проверяются на совпадение с путем образа";
		return false;
	}

	for (std::size_t i = prefix.size(); i < source_path.size(); ++i)
	{
		if (source_path[i] < '0' or source_path[i] > '9')
		{
			error_message = "неверный путь к физическому диску";
			return false;
		}
	}

	STORAGE_DEVICE_NUMBER serial_number{};
	DWORD returned = 0;

	if (!DeviceIoControl(source, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &serial_number, sizeof(serial_number), &returned, nullptr))
	{
		DWORD code = GetLastError();
		error_message = "ошибка номера диска: " + std::to_string(code);
		return false;
	}

	if (returned < sizeof(serial_number) or serial_number.DeviceType != FILE_DEVICE_DISK or serial_number.DeviceNumber == 0xffffffffu)
	{
		error_message = "не удалось получить номер диска";
		return false;
	}

	std::error_code ec;
	auto destination = std::filesystem::absolute(std::filesystem::path(image_path), ec);

	if (ec)
	{
		error_message = "не удалось получить абсолютный путь к образу: " + ec.message();
		return false;
	}

	auto status = std::filesystem::symlink_status(destination, ec);

	if (ec && ec != std::errc::no_such_file_or_directory)
	{
		error_message = "не удалось получить статус образа: " + ec.message();
		return false;
	}

	ec.clear();
	std::filesystem::path existing;

	if (std::filesystem::exists(status) or std::filesystem::is_symlink(status))
	{
		existing = destination;
	}
	else
	{
		existing = destination.parent_path();
	}

	existing = std::filesystem::canonical(existing, ec);

	if (ec)
	{
		error_message = "не удалось получить канонический путь к образу: " + ec.message();
		return false;
	}

	std::vector<wchar_t> mount(32768, 0);
	std::vector<wchar_t> volume_name(32768, 0);

	if (!GetVolumePathNameW(existing.c_str(), mount.data(), static_cast<DWORD>(mount.size())))
	{
		DWORD code = GetLastError();
		error_message = "не удалось получить путь тома: " + std::to_string(code);
		return false;
	}

	if (!GetVolumeNameForVolumeMountPointW(mount.data(), volume_name.data(), static_cast<DWORD>(volume_name.size())))
	{
		DWORD code = GetLastError();
		error_message = "не удалось получить имя тома: " + std::to_string(code);
		return false;
	}

	std::wstring name(volume_name.data());

	if (name.empty() or name.back() != L'\\')
	{
		error_message = "не удалось получить имя тома";
		return false;
	}

	name.pop_back();

	HANDLE volume = CreateFileW(name.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);

	if (volume == INVALID_HANDLE_VALUE)
	{
		DWORD code = GetLastError();
		error_message = "не удалось открыть том: " + std::to_string(code);
		return false;
	}

	std::vector<std::uint64_t> storage(8192, 0);
	returned = 0;

	BOOL succes = DeviceIoControl(volume, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, storage.data(), static_cast<DWORD>(storage.size() * sizeof(storage[0])), &returned, nullptr);

	DWORD code = succes ? ERROR_SUCCESS : GetLastError();
	CloseHandle(volume);

	if (!succes)
	{
		error_message = "не удалось получить номер тома: " + std::to_string(code);
		return false;
	}

	const std::size_t offset = offsetof(VOLUME_DISK_EXTENTS, Extents);

	if (returned < offset or returned > storage.size() * sizeof(storage[0]))
	{
		error_message = "не удалось получить сведения о диске";
		return false;
	}

	const auto *extents = reinterpret_cast<const VOLUME_DISK_EXTENTS *>(storage.data());

	DWORD count = extents->NumberOfDiskExtents;

	if (count == 0 or count > (returned - offset) / sizeof(DISK_EXTENT))
	{
		error_message = "не удалось получить сведения о диске";
		return false;
	}

	for (DWORD i = 0; i < count; ++i)
	{
		if (extents->Extents[i].DiskNumber == serial_number.DeviceNumber)
		{
			error_message = "образ не может быть на том же диске, что и источник";
			return false;
		}
	}

	return true;
}
