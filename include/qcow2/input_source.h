#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>

#ifdef _WIN32
#include "disk_reader.h"
#endif

// Единый источник байтов: обычный файл или устройство Windows.
// Создание QCOW2 не должно зависеть от того, откуда прочитаны байты.
class InputSource {
public:
    InputSource() = default;
    InputSource(const InputSource&) = delete;
    InputSource& operator=(const InputSource&) = delete;

    ~InputSource() { close(); }

    bool open(const std::string& path, std::string& error) {
        close();
        error.clear();

#ifdef _WIN32
        // Пути устройств Windows имеют вид \\.\PhysicalDrive0.
        if (path.rfind("\\\\.\\", 0) == 0) {
            DWORD code = 0;
            disk_ = open_disk_for_read(path, size_, code);
            if (disk_ == INVALID_HANDLE_VALUE) {
                error = "Не удалось открыть диск. Код Windows: " + std::to_string(code);
                return false;
            }
            return true;
        }
#endif

        file_.open(path, std::ios::binary);
        if (!file_.is_open()) {
            error = "Не удалось открыть исходный файл";
            return false;
        }

        std::error_code code;
        const auto size = std::filesystem::file_size(path, code);
        if (code) {
            error = "Не удалось узнать размер исходного файла: " + code.message();
            close();
            return false;
        }
        size_ = size;
        return true;
    }

    std::uint64_t size() const { return size_; }
    bool is_disk() const {

    

#ifdef _WIN32
        return disk_ != INVALID_HANDLE_VALUE;
#else
        return false;

#endif
    }

    bool validate_output_location(const std::string& source_path, const std::string& output_path, std::string& error_code)const {
#ifdef _WIN32
        if (disk_ != INVALID_HANDLE_VALUE) {
            return chack_output_not_on_disk(disk_,source_path,output_path,error_code);
		}
#else
		(void)source_path;
		(void)output_path;
#endif
		error_code.clear();
        return true;
    }

    bool get_disk_serial_number(std::string& serial_number, std::string& error) {
        serial_number.clear();
        error.clear();
    #ifdef _WIN32
        if(disk_ == INVALID_HANDLE_VALUE) {
            error = "источник не является диском";
			return false;
		}
        DWORD error_code = 0;

        if(!::get_disk_serial_number(disk_, serial_number, error_code)) {
            error = "не удалось получить серийный номер диска. Код Windows: " + std::to_string(error_code);
            return false;
		}
        return true;
#else
        error = "получение серийного номера диска поддерживается только на Windows";
		return false;
#endif
    }
    // Возвращает число действительно прочитанных байтов.
    bool read(char* buffer, std::size_t amount, std::size_t& read_bytes,
              std::string& error) {
        read_bytes = 0;
        error.clear();

#ifdef _WIN32
        if (disk_ != INVALID_HANDLE_VALUE) {
            if (amount > (std::numeric_limits<DWORD>::max)()) {
                error = "Слишком большой запрос чтения диска";
                return false;
            }
            DWORD count = 0;
            DWORD code = 0;
            if (!read_disk_block(disk_, buffer, static_cast<DWORD>(amount), count, code)) {
                error = "Ошибка чтения диска. Код Windows: " + std::to_string(code);
                return false;
            }
            read_bytes = count;
            return true;
        }
#endif

        if (!file_.is_open()) {
            error = "Источник не открыт";
            return false;
        }
        if (amount > static_cast<std::size_t>((std::numeric_limits<std::streamsize>::max)())) {
            error = "Слишком большой запрос чтения файла";
            return false;
        }
        file_.read(buffer, static_cast<std::streamsize>(amount));
        read_bytes = static_cast<std::size_t>(file_.gcount());
        if (file_.bad()) {
            error = "Ошибка чтения файла";
            return false;
        }
        return true;
    }

    // Возвращается к указанному байту исходника, например после паузы.
    bool seek(std::uint64_t offset, std::string& error) {
        error.clear();
        if (offset > size_ ||
            offset > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) {
            error = "Недопустимая позиция в источнике";
            return false;
        }

#ifdef _WIN32
        if (disk_ != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER position{};
            position.QuadPart = static_cast<LONGLONG>(offset);
            if (!SetFilePointerEx(disk_, position, nullptr, FILE_BEGIN)) {
                const DWORD code = GetLastError();
                error = "Не удалось перейти к позиции на диске. Код Windows: " + std::to_string(code);
                return false;
            }
            return true;
        }
#endif

        if (!file_.is_open()) {
            error = "Источник не открыт";
            return false;
        }
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
        if (!file_) {
            error = "Не удалось перейти к позиции в файле";
            return false;
        }
        return true;
    }

    void close() {
#ifdef _WIN32
        if (disk_ != INVALID_HANDLE_VALUE) {
            CloseHandle(disk_);
            disk_ = INVALID_HANDLE_VALUE;
        }
#endif
        if (file_.is_open()) {
            file_.close();
        }
        file_.clear();
        size_ = 0;
    }

private:
    std::ifstream file_;
    std::uint64_t size_ = 0;
#ifdef _WIN32
    HANDLE disk_ = INVALID_HANDLE_VALUE;
#endif
};
