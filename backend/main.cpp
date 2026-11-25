#include <iostream>  
#include <fstream>
#include <vector>
#include <string>
#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <conio.h>
#include <iomanip>
#include <cstring>
#include <algorithm>




void write_uint32_be(std::ofstream& file, std::uint32_t value) {
	unsigned char bytes[4];
	bytes[0] = static_cast<unsigned char>((value >> 24) & 0xFF);
	bytes[1] = static_cast<unsigned char>((value >> 16) & 0xFF);
	bytes[2] = static_cast<unsigned char>((value >> 8) & 0xFF);
	bytes[3] = static_cast<unsigned char>((value >> 0) & 0xFF);
	file.write(reinterpret_cast<char*>(bytes), sizeof(bytes));
}
void write_uint64_be(std::ofstream& file, std::uint64_t value) {
	unsigned char bytes[8];
	bytes[0] = static_cast<unsigned char>((value >> 56) & 0xFF);
	bytes[1] = static_cast<unsigned char>((value >> 48) & 0xFF);
	bytes[2] = static_cast<unsigned char>((value >> 40) & 0xFF);
	bytes[3] = static_cast<unsigned char>((value >> 32) & 0xFF);
	bytes[4] = static_cast<unsigned char>((value >> 24) & 0xFF);
	bytes[5] = static_cast<unsigned char>((value >> 16) & 0xFF);
	bytes[6] = static_cast<unsigned char>((value >> 8) & 0xFF);
	bytes[7] = static_cast<unsigned char>((value >> 0) & 0xFF);
	file.write(reinterpret_cast<char*>(bytes), sizeof(bytes));
}



int main() {
	setlocale(LC_ALL, "Russian");
	std::string file_end_path;
	std::string file_start_path;


	unsigned char header[] = {
		0x51, 0x46, 0x49, 0xFB};

	std::cout << "введите путь файла, который хотите скопировать: ";
	std::getline(std::cin, file_start_path);
	std::ifstream file_start(file_start_path, std::ios::binary);
	if (!file_start.is_open()) {
		std::cout << "файл не открыт" << std::endl;
		return 1;
	}

	std::error_code file_error;
	std::uintmax_t source_size = std::filesystem::file_size(file_start_path, file_error); // узнаем размер фалйа

	if (file_error) {
		std::cerr << "Не удалось узнать размер исходного файла" << std::endl;
		return 1;
	}

	if (source_size > 1024ULL * 1024 * 1024) {
		std::cerr << "пока поддерживаются файлы размером до 1гб"<< std::endl;
		return 1;
	}
	std::uintmax_t cluster_count = source_size / 65536;

	if (source_size % 65536 != 0) {//сколько нужно кластеров для хранения файла
		cluster_count++;
	}
	std::uintmax_t data_clusters_to_write = cluster_count;

	if (data_clusters_to_write == 0) {
		data_clusters_to_write = 1;
	}

	std::uintmax_t l2_count = data_clusters_to_write/ 8192;
	if (data_clusters_to_write % 8192 != 0) {
		l2_count++;
	}

	std::uintmax_t refcounts_per_block = 65536 / 2;//кол-во счетчиков в 1 блоке refcount

	std::uintmax_t cluster_without_refcount_blocks = 3 + l2_count + data_clusters_to_write;// все кластеры

	std::uintmax_t refcount_block_count = 1;

	while (cluster_without_refcount_blocks + refcount_block_count > refcount_block_count * refcounts_per_block) {
		refcount_block_count++;// доб. блоков, пока не хватит на все кластеры
	}

	std::cout << "сколько нужно блоков refcount: " << refcount_block_count << std::endl;




	std::cout << "введите путь куда скопировать файл: ";
	std::getline(std::cin, file_end_path);

	std::error_code destination_error;
	bool destination_exists =
		std::filesystem::exists(file_end_path, destination_error);

	if (destination_error) {
		std::cerr << "не удалось проверить выходной путь" << std::endl;
		return 1;
	}

	if (destination_exists) {
		std::string state_path = file_end_path + ".resume";
		std::ifstream state_file(state_path);//поиск файла сост

		if (!state_file.is_open()) {
			std::cerr << "образ сущ, но файл состояния не найден" << std::endl;
			return 1;
			

			
		}

		std::string saved_source_path;
		std::uintmax_t saved_source_size = 0;
		std::uintmax_t saved_bytes_done = 0;
		std::uintmax_t saved_data_offset = 0;//перем для сохр параметров

		if (!(state_file >> std::quoted(saved_source_path)>>saved_source_size>>saved_bytes_done>>saved_data_offset)) {
			std::cerr << "не удалось прочиттать файл состояния" << std::endl;
			return 1;


		}
		std::error_code path_error;
		bool same_source = std::filesystem::equivalent(saved_source_path, file_start_path, path_error);//проверка , что указон тот же файл
		
		if (path_error or !same_source) {
			std::cerr << "исх. файл не совпадает с сохр. файлом" << std::endl;
			return 1;
		}

		if (saved_source_size != source_size or saved_bytes_done == 0 or saved_bytes_done % 65536 != 0 or saved_bytes_done >= source_size) {
			std::cerr << "неверные данные размера или поз. в файле" << std::endl;
			return 1;
		}

		std::uintmax_t expenced_data_offset = (3 + refcount_block_count + l2_count) * 65536;// для сравннения сохр. нач. данных и данными для тек. расчета

		if (saved_data_offset != expenced_data_offset) {
			std::cerr << "положение данных в файле не совпадает" << std::endl;
			return 1;
		}

		std::error_code image_error;
		std::uintmax_t image_size = std::filesystem::file_size(file_end_path, image_error);//для проверки длины част обр, что она ожидаемая

		if (image_error or image_size != saved_data_offset + saved_bytes_done) {
			std::cerr << "размер част. обр. не совпадает" << std::endl;
			return 1;
		}
		std::ifstream partial_image(file_end_path, std::ios::binary);// открываем частичный образ для чтения

		if (!partial_image.is_open()) {
			std::cerr << "ошибка открития частичного образа" << std::endl;
			return 1;	
		
		}

		partial_image.seekg(static_cast<std::streamoff>(saved_data_offset), std::ios::beg);//смещение

		if (!partial_image) {
			std::cerr << "не удалось сместиться до данных образа" << std::endl;
			return 1;
		}

		file_start.clear();
		file_start.seekg(0, std::ios::beg);

		if (!file_start) {
			std::cerr << "не удалось перейти к началу файла" << std::endl;
			return 1;
		}

		std::vector<char> source_buffer(65536);//буфер для исходника
		std::vector<char> image_buffer(65536);//буфер для данных образа

		std::uintmax_t bytes_left_to_check = saved_bytes_done;//сколько зап. байтов осталось сравнить

		while (bytes_left_to_check > 0) {
			std::uintmax_t bytes_to_check = std::min<std::uintmax_t>(bytes_left_to_check, 65536);//сравниваем не больше 64 кб

			std::streamsize count = static_cast<std::streamsize>(bytes_to_check);

			file_start.read(source_buffer.data(), count);
			partial_image.read(image_buffer.data(), count);

			if (file_start.bad() or partial_image.bad() or file_start.gcount() != count or partial_image.gcount() != count) {
				std::cerr << "ошибка чтения при сравнении данных" << std::endl;
				return 1;
			}

			if (!std::equal(source_buffer.begin(), source_buffer.begin() + count, image_buffer.begin())) {
				std::cerr << " данные исходника и образа не совпадют" << std::endl;
				return 1;
			}
			bytes_left_to_check -= bytes_to_check;
		}
		

		file_start.clear();
		file_start.seekg(0, std::ios::beg);

		if (!file_start) {
			std::cerr << "не удалось вернуться к началу исходника" << std::endl;
			return 1;
		}


		std::cout << "файл состаяния прочитан" << std::endl;
		std::cout << "прочитанно байтов: " << saved_bytes_done << std::endl;

		return 0;

	}



	std::ofstream output_file(file_end_path, std::ios::binary);




	if (output_file.is_open()) {
				std::cout << "файл открыт для записи" << std::endl;
	}
	else{
		std::cout << "ошибка открытия файла" << std::endl;
		return 1;
	}	

	output_file.write(reinterpret_cast<char*>(header), sizeof(header));



	std::uint32_t version = 3;// версия формата файла
	write_uint32_be(output_file, version);

	std::uint64_t backing_file_offset = 0;// смещение до имени файла, на который ссылается данный файл
	write_uint64_be(output_file, backing_file_offset);

	std::uint32_t backing_file_size = 0;// размер имени файла, на который ссылается данный файл, в байтах
	write_uint32_be(output_file, backing_file_size);

	std::uint32_t cluster_bits = 16;// количество бит, используемых для адресации кластера
	write_uint32_be(output_file, cluster_bits);

	std::uint64_t virtual_disk_size = ((source_size + 511) / 512) * 512;//создаем место кратное 512

	if (virtual_disk_size == 0) {
		virtual_disk_size = 512;
	}
	write_uint64_be(output_file, virtual_disk_size);

	std::uint32_t crypt_method = 0;// метод шифрования, у нас идет без
	write_uint32_be(output_file, crypt_method);

	std::uint32_t l1_size = static_cast<uint32_t>(l2_count);// кол-во записей в табл l1
	write_uint32_be(output_file, l1_size);

	std::uint64_t l1_table_offset = 65536;// смещение до таблицы l1
	write_uint64_be(output_file, l1_table_offset);

	std::uint64_t refcount_table_offset = 131072;// смещение до таблицы счетчиков ссылок
	write_uint64_be(output_file, refcount_table_offset);

	std::uint32_t refcount_table_clusters = 1;// кол-во кластеров в таблице счетчиков ссылок
	write_uint32_be(output_file, refcount_table_clusters);

	std::uint32_t nb_snapshots = 0;// кол-во снимков
	write_uint32_be(output_file, nb_snapshots);

	std::uint64_t snapshot_offset = 0;// расположение снимков
	write_uint64_be(output_file, snapshot_offset);	

	std::uint64_t incompatible_features = 0;// особенности, которые программа должна понимать, чтобы открыть образ
	write_uint64_be(output_file, incompatible_features);

	std::uint64_t compatible_features = 0;// особенности, которые программа может игнорировать, чтобы открыть образ
	write_uint64_be(output_file, compatible_features);

	std::uint64_t autoclear_features = 0;// особенности со специальными правилами сброса при работе с образом
	write_uint64_be(output_file, autoclear_features);

	std::uint32_t refcount_order = 4;// сколько бит занимает один счётчик(2^4 = 16)
	write_uint32_be(output_file, refcount_order);

	std::uint32_t header_length = 104;// длина заголовка
	write_uint32_be(output_file, header_length);

	std::vector<char> padding(65536 - header_length, 0);
	output_file.write(padding.data(), padding.size());
	
	std::uint64_t l2_table_offset = (3 + refcount_block_count) * 65536; 

	for (std::uintmax_t i = 0; i < l2_count; i++) {// запись всех таблиц из l2 в l1
		std::uint64_t l2_current_offset = l2_table_offset + i * 65536;
		std::uint64_t l1_entry =(std::uint64_t{ 1 } << 63) | l2_current_offset;//для записи добовляем старшитй бит
				write_uint64_be(output_file, l1_entry);
	}

	std::vector<char> l1_padding(65536 - l2_count * 8, 0);//заполнение l1 неулями
	output_file.write(l1_padding.data(), l1_padding.size());

	for (std::uintmax_t i = 0; i < refcount_block_count; i++) {// запись в таблицу refcount адресов блоков
		std::uint64_t refcount_block_offset = (3 + i) * 65536;
		write_uint64_be(output_file, refcount_block_offset);
	}

	// Дополняем таблицу refcount до размера одного кластера.
	std::vector<char> refcount_table_padding(65536 - refcount_block_count * 8, 0); // заполнение табл. нулями

	output_file.write(refcount_table_padding.data(),refcount_table_padding.size());



	std::uintmax_t total_used_cluster = 3 + refcount_block_count + l2_count + data_clusters_to_write;// всего используется кластеров

	for (std::uintmax_t block_index = 0; block_index < refcount_block_count;block_index++) {// запись каждого блока счетчиков
		std::vector<char> refcount_block(65536, 0);// буфер для записи счетчиков
		for (std::uintmax_t j = 0; j < 32768; j++) {
			std::uintmax_t global_cluster_index = block_index * 32768 + j;// переменна для опр того, к какому кластеру образа относится счетчик
			if (global_cluster_index < total_used_cluster) {// входит ли кластер в число занятых
				refcount_block[j * 2 + 1] = 1;
			}
		}
		output_file.write(refcount_block.data(),refcount_block.size());
	}


	std::uint64_t data_offset = (3+refcount_block_count+l2_count) * 65536;// смещение до блока данных

	std::uint64_t bytes_done = 0;//количество прочитанных байтов
	double percent_done = 0.0;//процент прочитанных байтов


	std::vector<char> data_cluster(65536, 0);
	std::uintmax_t remaining = source_size;//сколько байтов осталось прочитать

	for (std::uintmax_t table_index = 0; table_index < l2_count; table_index++) {
		std::uintmax_t first_cluster = table_index * 8192;//номер первого кластера данных для этой L2.
		std::uintmax_t clusters_left = data_clusters_to_write - first_cluster;// сколько кластеров данных осталось для записи после этой L2
		std::uintmax_t entries_in_table = std::min<std::uintmax_t>(clusters_left, 8192);// сколько записей в этой конкретной таблице L2
		for (std::uintmax_t j = 0; j < entries_in_table; j++) {
			std::uintmax_t data_cluster_index = first_cluster + j;// индекс кластера данных
			std::uint64_t current_offset = data_offset + data_cluster_index * 65536;// смещение до кластера данных
			std::uint64_t l2_entry = (std::uint64_t{ 1 } << 63) | current_offset;// формируем запись L2
			write_uint64_be(output_file, l2_entry);
		}
		std::vector<char> l2_padding(65536 - entries_in_table * 8, 0);//заполнение оставшегося менста нулями
		if (!l2_padding.empty()) {
			output_file.write(l2_padding.data(), l2_padding.size());
		}
	}

	std::cout << "для остановки нажмите S или Ы" << std::endl;


	for (std::uintmax_t i = 0; i < data_clusters_to_write; i++) {
		std::fill(data_cluster.begin(), data_cluster.end(), 0);//очистка буфера
		std::uintmax_t bytes_to_read =std::min<std::uintmax_t>(remaining, 65536);//сколько байтов прочитанно
		if (bytes_to_read > 0) {
			file_start.read(data_cluster.data(),static_cast<std::streamsize>(bytes_to_read));
			if (file_start.bad() or file_start.gcount() != static_cast<std::streamsize>(bytes_to_read)) {
				std::cerr << "Ошибка чтения исходного файла" << std::endl;
				return 1;
			}
		}

		output_file.write(data_cluster.data(), data_cluster.size());

		if (!output_file) {
			std::cerr << "ошибка записи образа" << std::endl;
			return 1;
		}

		remaining -= bytes_to_read;//сколько байтов осталось прочитать
		bytes_done += bytes_to_read;//сколько прочитано бавтой

		if (i % 128 == 0 or i + 1 == data_clusters_to_write) {
			if (source_size == 0) {
				percent_done = 100.0;
			}
			else {
				percent_done =static_cast<double>(bytes_done) / source_size * 100.0;
			}

			std::cout << "\rОбработано: "<< static_cast<int>(percent_done)<< "%" << std::flush;

		}
		if (_kbhit()) {
			int key = _getch();
			if ((key == 'S' or key == 's' or key == 'Ы' or key == 'ы') and bytes_done < source_size) {
				output_file.close();
				if (!output_file) {
					std::cout << "ошибка зыкрытия" << std::endl;
					return 1;

				}
				std::string state_path = file_end_path + ".resume";//путь файла для прод

				std::error_code state_error;
				bool state_exists = std::filesystem::exists(state_path, state_error);

				if (state_error or state_exists) {
					std::cerr << "нельзя сосздать файл состояние" << std::endl;
					return 1;
				}

				std::ofstream state_file(state_path);

				if (!state_file.is_open()) {
					std::cout << "не удалось открыть файл состояния" << std::endl;
					return 1;
				}

				state_file << std::quoted(file_start_path) << "\n";
				state_file << source_size << "\n";
				state_file << bytes_done << "\n";
				state_file << data_offset << "\n";

				state_file.close();
				if (!state_file) {
					std::cerr << "не удалось закрыть файл состояния" << std::endl;
					return 1;
				}


				std::cout << "остановка процесса" << std::endl;

				return 0;

			}
		}
	}
	std::cout << std::endl;

	

	output_file.close();
	if(!output_file) {
		std::cout << "ошибка закрытия файла" << std::endl;
		return 1;
	}
	else {
		std::cout << "файл закрыт" << std::endl;
	}


	return 0;

}