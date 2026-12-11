#include <iostream>
#include <fstream>
#include <string>
#include <filesystem>
#include <iomanip>
#include "core/qcow2_image.h"
#include "platform/console_input.h"
#include "platform/input_source.h"

struct WaitBeforeExit
{
	~WaitBeforeExit()
	{
		std::cout << "\nНажмите Enter, чтобы закрыть программу...";
		std::cout.flush();

		std::cin.clear();
		std::string line;
		std::getline(std::cin, line);
	}
};

int main()
{
	WaitBeforeExit wait_before_exit;

#ifdef _WIN32
	SetConsoleOutputCP(CP_UTF8);
	SetConsoleCP(CP_UTF8);
#endif
	setlocale(LC_ALL, ".UTF8");
	std::string file_start_path;
	std::string file_end_path;
	std::string error_message;

	std::cout << "введите путь к физическому диску, например \\\\.\\PhysicalDrive0:";
	std::getline(std::cin, file_start_path);

#ifdef _WIN32
	if (file_start_path.rfind(R"(\\.\PhysicalDrive)", 0) != 0)
	{
		std::cerr << "введите путь к физическому диску" << std::endl;
		return IMAGE_ERROR;
	}
#endif

	std::cout << "введите путь к образу QCOW2: ";
	std::getline(std::cin, file_end_path);

#ifdef _WIN32
	try
	{
		std::error_code path_error;
		std::filesystem::path requested(file_end_path); // путь который ввел пользоватлеьб

		if (!file_end_path.empty())
		{
			bool requested_exists = std::filesystem::exists(requested, path_error);

			if (path_error)
			{
				std::cerr << "Не удалось проверить указанный путь: " << path_error.message() << std::endl;
				return IMAGE_ERROR;
			}

			// Если путь ведёт к папке, добавляем стандартное имя образа.
			if (requested_exists && std::filesystem::is_directory(requested, path_error))
			{
				requested /= "disk_image.qcow2";
				file_end_path = requested.string();
			}

			if (path_error)
			{
				std::cerr << "Не удалось проверить папку: " << path_error.message() << std::endl;
				return IMAGE_ERROR;
			}
		}

		std::filesystem::path parent = requested.parent_path(); // узнаем папку из пути

		if (parent.empty())
		{
			parent = ".";
		}
		bool parent_exists = std::filesystem::exists(parent, path_error);

		if (path_error)
		{
			std::cerr << "не удалось проверить путь к образу: " << path_error.message() << std::endl;
			return IMAGE_ERROR;
		}

		if (file_end_path.empty() or !parent_exists)
		{
			std::vector<wchar_t> exe_path(32768, 0);

			DWORD lenght = GetModuleFileNameW(nullptr, exe_path.data(), static_cast<DWORD>(exe_path.size()));

			if (lenght == 0 or lenght == exe_path.size())
			{
				std::cerr << "не удалось получить путь к исполняемому файлу" << std::endl;
				return IMAGE_ERROR;
			}

			std::filesystem::path app_dir = std::filesystem::path(exe_path.data()).parent_path(); // папка приложения
			std::filesystem::path image_dir = app_dir / "images";								  // папка для образов
			std::filesystem::path filename = requested.filename();								  // имя файла из пути который ввел пользователь

			if (filename.empty())
			{
				filename = "disk_image.qcow2";
			}

			bool folder_exists = std::filesystem::exists(image_dir, path_error);

			if (path_error)
			{
				std::cerr << "не удалось проверить путь к папке образов: " << path_error.message() << std::endl;
				return IMAGE_ERROR;
			}

			InputSource source;

			if (!source.open(file_start_path, error_message))
			{
				std::cerr << "не удалось открыть исходный файл: " << error_message << std::endl;
				return IMAGE_ERROR;
			}

			std::filesystem::path check_path = (folder_exists ? image_dir : app_dir) / filename;

			if (!source.validate_output_location(file_start_path, check_path.string(), error_message))
			{
				std::cerr << "не удалось проверить путь к образу: " << error_message << std::endl;
				return IMAGE_ERROR;
			}

			std::filesystem::create_directories(image_dir, path_error);

			if (path_error)
			{
				std::cerr << "не удалось создать папку для образов: " << path_error.message() << std::endl;
				return IMAGE_ERROR;
			}

			file_end_path = (image_dir / filename).string();

			std::cout << "образ будет создан в: " << file_end_path << std::endl;
		}
	}
	catch (const std::exception &e)
	{
		std::cerr << "ошибка при обработке пути к образу: " << e.what() << std::endl;
		return IMAGE_ERROR;
	}

#endif

	auto show_progress = [](int percent)
	{
		std::cout << "\r выполнено: " << percent << "%" << std::flush;
	};

	auto check_pause = []()
	{
		return pause_requested();
	};

	std::cout << "Выбери режим(1-без сжатия, 2-с сжатием):";
	std::string mode;
	std::getline(std::cin, mode);
	int result;

	if (mode == "1")
	{
		result = create_qcow2_image(file_start_path, file_end_path, show_progress, check_pause, error_message);
	}
	else if (mode == "2")
	{
		result = create_compressed_qcow2(file_start_path, file_end_path, show_progress, check_pause, error_message);
	}
	else
	{
		std::cerr << "Неправильно выбран режим, даны режимы 1 или 2 " << std::endl;
		return IMAGE_ERROR;
	}

	if (result == IMAGE_COMPLETED)
	{
		std::cout << "образ создан" << std::endl;
		return 0;
	}

	if (result == IMAGE_PAUSED)
	{
		std::cout << "Запись остановлена. Для продолжения нужно снова запустить программу с теми же путями" << std::endl;
		return 0;
	}

	if (!error_message.empty())
	{
		std::cerr << "ошибка: " << error_message << std::endl;
	}
	else
	{
		std::cerr << "создание образа завершилось с ошибкой" << std::endl;
	}
	return IMAGE_ERROR;
}
