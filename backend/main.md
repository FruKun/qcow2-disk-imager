#include <iostream>  
#include <fstream>
#include <vector>
#include <string>
#include <iomanip>
#include <cstring>
#include <cstdint> 
#include <filesystem>
#include <conio.h>




int main() {
    setlocale(LC_ALL, "Russian");
    std::vector<char> buffer(64 * 1024);
    std::string file_path;
    std::string file_end_path;
    std::cout << "введите путь к исходному файлу: ";
    std::getline(std::cin, file_path);
    std::cout << "введите путь куда скопировать файл: ";
    std::getline(std::cin, file_end_path);

	std::ifstream input_file(file_path, std::ios::binary);
    if(!input_file.is_open()) {// ошибка откр файла
        std::cerr << "ошибка открытия исходного файла: " << file_path << std::endl;
        return 1;
	}

    std::filesystem::path source_path(file_path);
    std::filesystem::path destination_folder(file_end_path);

    std::string name = source_path.stem().string();
    std::string extension = source_path.extension().string();

	std::error_code size_error;
	std::uintmax_t total_size = std::filesystem::file_size(source_path, size_error);
    if(size_error) {
        std::cerr << "ошибка получения размера файла: " << size_error.message() << std::endl;
        return 1;
	}


    std::string copy_name = name + "_copy" + extension;
	std::filesystem::path destination_path = destination_folder / copy_name;
    
    //ошибка проверки сущ файла
	std::error_code copy_error;
    std::uintmax_t already_copied = 0;
	bool copy_exists = std::filesystem::exists(destination_path, copy_error);
    if (copy_error) {
                std::cerr << "ошибка проверки существования файла: " << copy_error.message() << std::endl;
				return 1;
    }

    if (copy_exists) {// ошибка получения размера сущ файла
		already_copied = std::filesystem::file_size(destination_path, copy_error);
        if(copy_error) {
            std::cerr << "ошибка получения размера уже существующего файла: " << copy_error.message() << std::endl;
            return 1;
		}

        std::cout << "уже скопированно байтов: " << already_copied;

        //вопрос об продолжении копирования
        std::cout << "\n найденная копия" << destination_path << std::endl;
        std::cout << "продолжить копирование (y/n): ";
        std::string answer;
        std::getline(std::cin, answer);
        if (answer != "Y" and answer != "y") {
            std::cout << "копирование отменено" << std::endl;
            return 0;
        }
    }
    else {
		std::cout << "частичная копия не найдена" << std::endl;
    }

    if(already_copied > total_size) {// размер коп файла>исходного
        std::cerr << "размер уже скопированного файла больше исходного файла" << std::endl;
        return 1;
	}

	input_file.seekg(static_cast<std::streamoff>(already_copied), std::ios::beg);
    if(!input_file) {// ошибка установки поз
        std::cerr << "ошибка установки позиции чтения в исходном файле" << std::endl;
        return 1;
	}


    std::ofstream output_file(destination_path, std::ios::binary | std::ios::app);
    if(!output_file.is_open()) { // ошибка откр файла
        std::cerr << "ошибка открытия файла для записи: " << file_end_path << std::endl;
        return 1;
    }


	std::uintmax_t total_bytes_copied = already_copied;
	int block_copied = 0;
    bool stopped = false;

    std::cout << "для остановки процесса копирование нажмите s или ы" << std::endl;


    while (true) {// цикл записи 
		input_file.read(buffer.data(), buffer.size());
        std::streamsize bytes_read = input_file.gcount();
        if (bytes_read <= 0) {
            break;
		}

        if (output_file.bad()) {// ошибка чтения
                    std::cerr << "ошибка чтения в файл: " << destination_path << std::endl;
                    return 1;
                }

		output_file.write(buffer.data(), bytes_read);
		
        if(output_file.fail()) { // ошибка записи файла
            std::cerr << "ошибка записи в файл: " << destination_path << std::endl;
            return 1;
		}
        total_bytes_copied += bytes_read;

        double progress = static_cast<double>(total_bytes_copied) / total_size * 100;
        std::cout << "\rпрогресс копирования: " << std::fixed << std::setprecision(1) << progress << "%";

		/*block_copied++;
        if (block_copied == 3) {
            stopped = true;
            break;
		}*/

        if (_kbhit()) { // кнопка для остановки
			auto key = _getwch();
            if (key == L's' || key == L'S' || key == L'ы' || key == L'Ы') {
                stopped = true;
                break;
			}
        }
        
    }

    if (!output_file) { // ошибка записи
        std::cerr << "ошибка записи в файл: " << std::endl;
        return 1;
    }

    input_file.close();
    output_file.close();
	buffer.clear();

    if (stopped) { // пауза
		std::cout << std::endl;// стоп копирование
		std::cout << "копирование остановлено пользователем." << std::endl;
    }
    else {
        std::cout << "файл успешно скопирован!" << std::endl;
    }


	std::cout << "колличество скопированных байтов: " << total_bytes_copied << std::endl;
	return 0;
}
