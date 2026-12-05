#include "core/checkpoint.h"
#include "core/refcount.h"

static bool save_compressed_checkpoint(std::ofstream &output, const std::string &file_end_path, const std::string &file_start_path, std::uintmax_t source_size, std::uintmax_t bytes_done, std::uint64_t next_offset, const std::vector<std::uint16_t> &refcounts, std::uint64_t refcount_offset, const std::string &disk_serial_nimber, std::string &error_message)
{
    std::string state_path = file_end_path + ".compressed.resume";
    std::error_code state_error;
    bool state_exists = std::filesystem::exists(state_path, state_error); // проверка сущ файла

    if (state_error)
    {
        error_message = "не удалось создать файл состояния";
        return false;
    }

    if (!write_refcounts_block(output, refcounts, refcount_offset))
    {
        error_message = "не удалось сохранить счетчик refcounts";
        return false;
    }

    output.close();
    if (!output)
    {
        error_message = "не удалось закрыть файл состояния";
        return false;
    }

    std::ofstream state_file(state_path);

    if (!state_file.is_open())
    {
        error_message = "не удалось открыть файл состояния";
        return false;
    }

    state_file << "QCOW2_COMPRESSED_V2\n"; // меткса сджатого файла
    state_file << std::quoted(file_start_path) << "\n";
    state_file << source_size << "\n";
    state_file << bytes_done << "\n";
    state_file << next_offset << "\n";

    if (!disk_serial_nimber.empty())
    {
        state_file << std::quoted(disk_serial_nimber) << "\n"; // запись серийного номера диска
    }

    state_file.close();

    if (!state_file)
    {
        error_message = "не удалось сохранить файл состояния";
        return false;
    }
    return true;
}

static bool load_compressed_checkpoint(const std::string &image_path, const std::string &source_path, std::uintmax_t source_size, std::uint64_t metadata_end, compressed_checkpoint &checkpoint, std::string &disk_serial_number, std::string &error_message)
{
    std::string state_path = image_path + ".compressed.resume";
    std::ifstream state_file(state_path);

    if (!state_file.is_open())
    {
        error_message = "не удалось открыть файл состояния";
        return false;
    }

    std::string marker;
    std::string saved_source_path;
    std::uintmax_t saved_source_size = 0;

    if (!(state_file >> marker >> std::quoted(saved_source_path) >> saved_source_size >> checkpoint.bytes_done >> checkpoint.next_offset))
    {
        error_message = "не удалось прочитать файл состояния";
        return false;
    }

    if (marker != "QCOW2_COMPRESSED_V2")
    {
        error_message = "неизвестный формат состояния файла";
        return false;
    }

    if (!disk_serial_number.empty())
    {
        std::string seved_serial_number;
        if (!(state_file >> std::quoted(seved_serial_number)) or seved_serial_number != disk_serial_number)
        {
            error_message = "не удалось прочитать серийный номер диска из файла состояния";
            return false;
        }
    }
    else
    {
        std::error_code path_error;
        bool same_path = std::filesystem::equivalent(saved_source_path, source_path, path_error);

        if (path_error or !same_path)
        {
            error_message = "путь исходного файла не совпадает с сохраненным в файле состояния";
            return false;
        }
    }
    if (saved_source_size != source_size || checkpoint.bytes_done == 0 || checkpoint.bytes_done >= source_size || checkpoint.bytes_done % 65536 != 0)
    { // проверка размера и кол-ва обр байтов
        error_message = "неверное количество обработанных байтов";
        return false;
    }

    if (checkpoint.next_offset < metadata_end or checkpoint.next_offset % 512 != 0)
    {
        error_message = "неверная позиция записи в образе";
        return false;
    }

    std::error_code image_error;
    std::uintmax_t image_size = std::filesystem::file_size(image_path, image_error);

    if (image_error or image_size != checkpoint.next_offset)
    {
        error_message = "размер образа не совподает с состоянием";
        return false;
    }
    return true;
}
static bool reopen_compressed_image(std::ofstream &output, const std::string &image_path, std::uint64_t next_offset, std::string &error_message)
{ // открытие образа для продолжения записи

    output.open(image_path, std::ios::binary | std::ios::in | std::ios::out);

    if (!output.is_open())
    {
        error_message = "не удалось открыть незаконченный образ";
        return false;
    }

    output.seekp(static_cast<std::streamoff>(next_offset), std::ios::beg);

    if (!output)
    {
        error_message = "не удалось перейти к месту продолжения записи";
        return false;
    }

    return true;
}

static bool prepare_compressed_resume(InputSource &input, const std::string &image_path, const std::string &source_path, std::uintmax_t source_size, std::uint64_t metadata_end, compressed_checkpoint &checkpoint, std::vector<std::uint16_t> &refcounts, std::uint64_t refcount_offset, std::string &disk_serial_nubmer, std::string &error_message)
{ // подготовка данных для продолжения сжатия
    if (!load_compressed_checkpoint(image_path, source_path, source_size, metadata_end, checkpoint, disk_serial_nubmer, error_message))
    {
        return false;
    }

    std::ifstream image(image_path, std::ios::binary);

    if (!image.is_open())
    {
        error_message = "не удалось открыть образ для чтения счетчиков";
        return false;
    }

    if (!read_compressed_refcounts(image, refcounts, refcount_offset, error_message))
    {
        return false;
    }

    if (!input.seek(checkpoint.bytes_done, error_message))
    {
        return false;
    }
    return true;
}