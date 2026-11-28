#include <iostream>
#include <fstream>
#include <string>
#include <filesystem>
#include <iomanip>
#include "qcow2/qcow2.h"
#include "platform/console_input.h"

int main()
{
	setlocale(LC_ALL, "Russian");
	std::string file_start_path;
	std::string file_end_path;
	std::string error_message;

	std::cout << "введите путь исходного файла" << std::endl;
	std::getline(std::cin, file_start_path);

	std::cout << "введите путь к образу QCOW2" << std::endl;
	std::getline(std::cin, file_end_path);

	auto show_progress = [](int percent)
	{
		std::cout << "\r выполнено: " << percent << "%" << std::flush;
	};

	auto check_pause = []()
	{
		return pause_requested();
	};

	int result = create_qcow2_image(file_start_path, file_end_path, show_progress, check_pause, error_message);

	if (result == IMAGE_COMPLETED)
	{
		std::cout << "образ создан" << std::endl;
		return 0;
	}

	if (result == IMAGE_PAUSED)
	{
		std::cout << "запись остановлена, для продолжения записи нажмите S" << std::endl;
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
