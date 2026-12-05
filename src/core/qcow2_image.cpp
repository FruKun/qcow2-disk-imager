#include "core/compressor.h"
#include "core/checkpoint.h"
#include "core/qcow2_image.h"
#include "core/qcow2_format.h"
#include "core/refcount.h"

static bool check_output_space(	const std::string& image_path, std::uintmax_t bytes_needed,	std::string& error_message)
{
	
	std::filesystem::path folder = std::filesystem::path(image_path).parent_path();// получаем папку, в которой будет находиться образ
	
	if (folder.empty()) {// если указано только имя файла, используем текущую папку
		folder = ".";
	}

	std::error_code space_error;

	
	std::filesystem::space_info disk_space = std::filesystem::space(folder, space_error);// available — сколько байтов доступно программе

	if (space_error) {
		error_message ="Не удалось узнать свободное место: " + space_error.message();
		return false;
	}

	if (disk_space.available < bytes_needed) {
		error_message =	"Недостаточно места. Нужно байтов: " + std::to_string(bytes_needed) +", доступно: " +std::to_string(disk_space.available);
		return false;
	}

	return true;
}

int create_qcow2_image(const std::string &file_start_path, const std::string &file_end_path, const std::function<void(int)> &progress, const std::function<bool()> pause, std::string &error_message)
{

	error_message.clear();

	unsigned char header[] = {
		0x51, 0x46, 0x49, 0xFB};

	InputSource file_start;

	if (!file_start.open(file_start_path, error_message))
	{
		return IMAGE_ERROR;
	}

	if (!file_start.validate_output_location(file_start_path, file_end_path, error_message))
	{
		return IMAGE_ERROR;
	}

	std::uintmax_t source_size = file_start.size();
	std::string disk_serial_number;

	if (file_start.is_disk() and !file_start.get_disk_serial_number(disk_serial_number, error_message))
	{
		return IMAGE_ERROR;
	}

	if (source_size > 10ULL * 1024 * 1024 * 1024 * 1024)
	{
		error_message = "пока поддерживаются файлы размером до 10тб";
		return IMAGE_ERROR;
	}
	std::uintmax_t cluster_count = source_size / 65536;

	if (source_size % 65536 != 0)
	{ // сколько нужно кластеров для хранения файла
		cluster_count++;
	}
	std::uintmax_t data_clusters_to_write = cluster_count;

	if (data_clusters_to_write == 0)
	{
		data_clusters_to_write = 1;
	}

	std::uintmax_t l2_count = data_clusters_to_write / 8192;
	if (data_clusters_to_write % 8192 != 0)
	{
		l2_count++;
	}

	std::uintmax_t l1_cluster_count = (l2_count + 8191) / 8192; // сколько кластеров нужно для хранения l1

	std::uintmax_t refcounts_per_block = 65536 / 2; // кол-во счетчиков в 1 блоке refcount

	std::uintmax_t cluster_without_refcount_blocks = 2 + l1_cluster_count + l2_count + data_clusters_to_write; // все кластеры

	std::uintmax_t refcount_block_count = 1;

	while (cluster_without_refcount_blocks + refcount_block_count > refcount_block_count * refcounts_per_block)
	{
		refcount_block_count++; // доб. блоков, пока не хватит на все кластеры
	}

	std::cout << "сколько нужно блоков refcount: " << refcount_block_count << std::endl;

	std::error_code destination_error;
	bool destination_exists =
		std::filesystem::exists(file_end_path, destination_error);

	if (destination_error)
	{
		error_message = "не удалось проверить выходной путь";
		return IMAGE_ERROR;
	}

	if (destination_exists)
	{
		std::string state_path = file_end_path + ".resume";
		std::ifstream state_file(state_path); // поиск файла сост

		if (!state_file.is_open())
		{
			error_message = "образ сущ, но файл состояния не найден";
			return IMAGE_ERROR;
		}

		std::string saved_source_path;
		std::uintmax_t saved_source_size = 0;
		std::uintmax_t saved_bytes_done = 0;
		std::uintmax_t saved_data_offset = 0; // перем для сохр параметров

		if (!(state_file >> std::quoted(saved_source_path) >> saved_source_size >> saved_bytes_done >> saved_data_offset))
		{
			error_message = "не удалось прочиттать файл состояния";
			return IMAGE_ERROR;
		}

		if (file_start.is_disk())
		{
			std::string saved_disk_serial;

			if (!(state_file >> std::quoted(saved_disk_serial)) or saved_disk_serial != disk_serial_number)
			{
				error_message = "не удалось прочитать серийный номер диска из файла состояния";
				return IMAGE_ERROR;
			}
		}
		else
		{
			std::error_code path_error;
			bool same_path = std::filesystem::equivalent(saved_source_path, file_start_path, path_error);

			if (path_error or !same_path)
			{
				error_message = "путь исходного файла не совпадает с сохраненным в файле состояния";
				return IMAGE_ERROR;
			}
		}

		if (saved_source_size != source_size or saved_bytes_done == 0 or saved_bytes_done % 65536 != 0 or saved_bytes_done >= source_size)
		{
			error_message = "неверные данные размера или поз. в файле";
			return IMAGE_ERROR;
		}

		std::uintmax_t expenced_data_offset = (2 + l1_cluster_count + refcount_block_count + l2_count) * 65536; // для сравннения сохр. нач. данных и данными для тек. расчета

		if (saved_data_offset != expenced_data_offset)
		{
			error_message = "положение данных в файле не совпадает";
			return IMAGE_ERROR;
		}

		std::error_code image_error;
		std::uintmax_t image_size = std::filesystem::file_size(file_end_path, image_error); // для проверки длины част обр, что она ожидаемая

		if (image_error or image_size != saved_data_offset + saved_bytes_done)
		{
			error_message = "размер част. обр. не совпадает";
			return IMAGE_ERROR;
		}

		std::uintmax_t bytes_needed = data_clusters_to_write * 65536ULL - saved_bytes_done;

		if(!check_output_space(file_end_path, bytes_needed, error_message))	{
			return IMAGE_ERROR;
		}

		std::ifstream partial_image(file_end_path, std::ios::binary); // открываем частичный образ для чтения

		if (!partial_image.is_open())
		{
			error_message = "ошибка открития частичного образа";
			return IMAGE_ERROR;
		}

		partial_image.seekg(static_cast<std::streamoff>(saved_data_offset), std::ios::beg); // смещение

		if (!partial_image)
		{
			error_message = "не удалось сместиться до данных образа";
			return IMAGE_ERROR;
		}

		if (!file_start.seek(0, error_message))
		{
			return IMAGE_ERROR;
		}

		std::vector<char> source_buffer(65536); // буфер для исходника
		std::vector<char> image_buffer(65536);	// буфер для данных образа

		std::uintmax_t bytes_left_to_check = saved_bytes_done; // сколько зап. байтов осталось сравнить

		while (bytes_left_to_check > 0)
		{
			std::uintmax_t bytes_to_check = std::min<std::uintmax_t>(bytes_left_to_check, 65536); // сравниваем не больше 64 кб

			std::streamsize count = static_cast<std::streamsize>(bytes_to_check);

			std::size_t source_read = 0;

			if (!file_start.read(source_buffer.data(), static_cast<std::size_t>(count), source_read, error_message))
			{
				return IMAGE_ERROR;
			}

			partial_image.read(image_buffer.data(), count);

			if (partial_image.bad() or source_read != static_cast<std::size_t>(count) or partial_image.gcount() != count)
			{
				error_message = "не удалось прочитать все данные для сравнения";
				return IMAGE_ERROR;
			}

			if (!std::equal(source_buffer.begin(), source_buffer.begin() + count, image_buffer.begin()))
			{
				error_message = " данные исходника и образа не совпадют";
				return IMAGE_ERROR;
			}
			bytes_left_to_check -= bytes_to_check;
		}

		partial_image.close();
		state_file.close();

		if (!file_start.seek(saved_bytes_done, error_message))
		{
			return IMAGE_ERROR;
		}

		std::fstream resume_image(file_end_path, std::ios::binary | std::ios::in | std::ios::out); // открываем образ для чтения и записи
		if (!resume_image.is_open())
		{
			error_message = "не удалось открыть образ для чтения и записи";
			return IMAGE_ERROR;
		}

		resume_image.seekp(static_cast<std::streamoff>(saved_data_offset + saved_bytes_done)); // переходим на поз, куда будем записывать некст кластер

		if (!resume_image)
		{
			error_message = "не удалось перейти на позицию для записи кластера";
			return IMAGE_ERROR;
		}

		std::uintmax_t resume_bytes_done = saved_bytes_done;			   // сколько байтов исх файла уже успели записать
		std::uintmax_t resume_remaining = source_size - resume_bytes_done; // сколько байтов осталось прочитать
		std::vector<char> resume_cluster(65536, 0);						   // буфер размера с кластера

		while (resume_remaining > 0)
		{
			std::fill(resume_cluster.begin(), resume_cluster.end(), 0);						  // очистка буфера
			std::uintmax_t bytes_to_read = std::min<std::uintmax_t>(resume_remaining, 65536); // читаем ост байты
			std::streamsize read_size = static_cast<std::streamsize>(bytes_to_read);

			std::size_t actual_read = 0;

			if (!file_start.read(resume_cluster.data(), static_cast<std::size_t>(read_size), actual_read, error_message))
			{
				return IMAGE_ERROR;
			}

			if (actual_read != static_cast<std::size_t>(read_size))
			{
				error_message = "не удалось прочитать все блок";
				return IMAGE_ERROR;
			}

			resume_image.write(resume_cluster.data(), static_cast<std::streamsize>(resume_cluster.size())); // запись кластера

			if (!resume_image)
			{
				error_message = "ошибка записи даанных в образ";
				return IMAGE_ERROR;
			}

			std::uint64_t cluster_index = resume_bytes_done / 65536ULL;							// сколько байтов записали до текущего кластера
			std::uint64_t cluster_offset = saved_data_offset + resume_bytes_done;				// поз записанного кластера
			std::uint64_t l2_offset = (2 + l1_cluster_count + refcount_block_count) * 65536ULL; // поз начала таблицы l2
			std::uint64_t l2_entry = (std::uint64_t{1} << 63) | cluster_offset;

			if (!write_uncompressed_l2_entry(resume_image, l2_offset, cluster_index, l2_entry))
			{
				error_message = "не удалось обновить таблицу L2 при продолжении";
				return IMAGE_ERROR;
			}

			resume_bytes_done += bytes_to_read;
			resume_remaining -= bytes_to_read;

			if (resume_bytes_done % (128ULL * 65536) == 0 or resume_remaining == 0)
			{
				double percent = static_cast<double>(resume_bytes_done) / static_cast<double>(source_size) * 100.0;

				if (progress)
				{
					progress(static_cast<int>(percent));
				}
			}

			if (pause && pause())
			{

				if (resume_remaining > 0)
				{
					resume_image.close();
					if (!resume_image)
					{
						error_message = "ошибка закрытия образа при остановке";
						return IMAGE_ERROR;
					}

					std::ofstream update_state(state_path, std::ios::out | std::ios::trunc);

					if (!update_state.is_open())
					{
						error_message = "не удалось обновить файл остояния";
						return IMAGE_ERROR;
					}

					update_state << std::quoted(file_start_path) << "\n"; // запись пути к исх фалйу
					update_state << source_size << "\n";				  // общий разхмер исх. файла
					update_state << resume_bytes_done << "\n";			  // кол-во записанных байтов
					update_state << saved_data_offset << "\n";			  // место, с которого начинаются данные внутри образа

					if (file_start.is_disk())
					{
						update_state << std::quoted(disk_serial_number) << "\n"; // запись серийного номера диска
					}

					update_state.close();

					if (!update_state)
					{
						error_message = "не удалось сохр новое состаяние";
						return IMAGE_ERROR;
					}

					std::cout << "Остановка записи" << std::endl << "Состаяние сохранено" << std::endl;

					return IMAGE_PAUSED;
				}
			}
		}

		std::cout << std::endl;

		resume_image.close();
		if (!resume_image)
		{
			error_message = "ошибка закрытия образа";
			return IMAGE_ERROR;
		}

		std::error_code remove_error;
		std::filesystem::remove(state_path, remove_error);

		if (remove_error)
		{
			error_message = "ошибка удаления файла состояния";
			return IMAGE_ERROR;
		}

		std::cout << "запись образа завершена" << std::endl;
		return 0;
	}

	std::uintmax_t bytes_needed = (2 + l1_cluster_count + refcount_block_count + l2_count + data_clusters_to_write) * 65536ULL;
	if(!check_output_space(file_end_path, bytes_needed, error_message))	{
		return IMAGE_ERROR;
	}

	std::ofstream output_file(file_end_path, std::ios::binary);

	if (output_file.is_open())
	{
		std::cout << "файл открыт для записи" << std::endl;
	}
	else
	{
		error_message = "ошибка открытия файла";
		return IMAGE_ERROR;
	}

	output_file.write(reinterpret_cast<char *>(header), sizeof(header));

	std::uint32_t version = 3; // версия формата файла
	write_uint32_be(output_file, version);

	std::uint64_t backing_file_offset = 0; // смещение до имени файла, на который ссылается данный файл
	write_uint64_be(output_file, backing_file_offset);

	std::uint32_t backing_file_size = 0; // размер имени файла, на который ссылается данный файл, в байтах
	write_uint32_be(output_file, backing_file_size);

	std::uint32_t cluster_bits = 16; // количество бит, используемых для адресации кластера
	write_uint32_be(output_file, cluster_bits);

	std::uint64_t virtual_disk_size = ((source_size + 511) / 512) * 512; // создаем место кратное 512

	if (virtual_disk_size == 0)
	{
		virtual_disk_size = 512;
	}
	write_uint64_be(output_file, virtual_disk_size);

	std::uint32_t crypt_method = 0; // метод шифрования, у нас идет без
	write_uint32_be(output_file, crypt_method);

	std::uint32_t l1_size = static_cast<uint32_t>(l2_count); // кол-во записей в табл l1
	write_uint32_be(output_file, l1_size);

	std::uint64_t l1_table_offset = 65536; // смещение до таблицы l1
	write_uint64_be(output_file, l1_table_offset);

	std::uint64_t refcount_table_offset = (1 + l1_cluster_count) * 65536; // смещение до таблицы счетчиков ссылок
	write_uint64_be(output_file, refcount_table_offset);

	std::uint32_t refcount_table_clusters = 1; // кол-во кластеров в таблице счетчиков ссылок
	write_uint32_be(output_file, refcount_table_clusters);

	std::uint32_t nb_snapshots = 0; // кол-во снимков
	write_uint32_be(output_file, nb_snapshots);

	std::uint64_t snapshot_offset = 0; // расположение снимков
	write_uint64_be(output_file, snapshot_offset);

	std::uint64_t incompatible_features = 0; // особенности, которые программа должна понимать, чтобы открыть образ
	write_uint64_be(output_file, incompatible_features);

	std::uint64_t compatible_features = 0; // особенности, которые программа может игнорировать, чтобы открыть образ
	write_uint64_be(output_file, compatible_features);

	std::uint64_t autoclear_features = 0; // особенности со специальными правилами сброса при работе с образом
	write_uint64_be(output_file, autoclear_features);

	std::uint32_t refcount_order = 4; // сколько бит занимает один счётчик(2^4 = 16)
	write_uint32_be(output_file, refcount_order);

	std::uint32_t header_length = 104; // длина заголовка
	write_uint32_be(output_file, header_length);

	std::vector<char> padding(65536 - header_length, 0);
	output_file.write(padding.data(), padding.size());

	std::uint64_t l2_table_offset = (2 + l1_cluster_count + refcount_block_count) * 65536;

	for (std::uintmax_t i = 0; i < l2_count; i++)
	{ // запись всех таблиц из l2 в l1
		std::uint64_t l2_current_offset = l2_table_offset + i * 65536;
		std::uint64_t l1_entry = (std::uint64_t{1} << 63) | l2_current_offset; // для записи добовляем старшитй бит
		write_uint64_be(output_file, l1_entry);
	}

	std::vector<char> l1_padding(l1_cluster_count * 65536 - l2_count * 8, 0); // заполнение l1 неулями
	output_file.write(l1_padding.data(), l1_padding.size());

	for (std::uintmax_t i = 0; i < refcount_block_count; i++)
	{ // запись в таблицу refcount адресов блоков
		std::uint64_t refcount_block_offset = (2 + l1_cluster_count + i) * 65536;
		write_uint64_be(output_file, refcount_block_offset);
	}

	// Дополняем таблицу refcount до размера одного кластера.
	std::vector<char> refcount_table_padding(65536 - refcount_block_count * 8, 0); // заполнение табл. нулями

	output_file.write(refcount_table_padding.data(), refcount_table_padding.size());

	std::uintmax_t total_used_cluster = 2 + l1_cluster_count + refcount_block_count + l2_count + data_clusters_to_write; // всего используется кластеров

	for (std::uintmax_t block_index = 0; block_index < refcount_block_count; block_index++)
	{												// запись каждого блока счетчиков
		std::vector<char> refcount_block(65536, 0); // буфер для записи счетчиков
		for (std::uintmax_t j = 0; j < 32768; j++)
		{
			std::uintmax_t global_cluster_index = block_index * 32768 + j; // переменна для опр того, к какому кластеру образа относится счетчик
			if (global_cluster_index < total_used_cluster)
			{ // входит ли кластер в число занятых
				refcount_block[j * 2 + 1] = 1;
			}
		}
		output_file.write(refcount_block.data(), refcount_block.size());
	}

	std::uint64_t data_offset = (2 + l1_cluster_count + refcount_block_count + l2_count) * 65536; // смещение до блока данных

	std::uint64_t bytes_done = 0; // количество прочитанных байтов
	double percent_done = 0.0;	  // процент прочитанных байтов

	std::vector<char> data_cluster(65536, 0);
	std::uintmax_t remaining = source_size; // сколько байтов осталось прочитать

	std::vector<char> l2_empty(65536, 0);

	for (std::uintmax_t table_index = 0; table_index < l2_count; table_index++)
	{
		output_file.write(l2_empty.data(), l2_empty.size());
	}

	if (!output_file)
	{
		error_message = "не удалось записать пустые таблицы L2";
		return IMAGE_ERROR;
	}

	std::cout << "для остановки нажмите S или Ы" << std::endl;

	for (std::uintmax_t i = 0; i < data_clusters_to_write; i++)
	{
		std::fill(data_cluster.begin(), data_cluster.end(), 0);					   // очистка буфера
		std::uintmax_t bytes_to_read = std::min<std::uintmax_t>(remaining, 65536); // сколько байтов прочитанно
		if (bytes_to_read > 0)
		{
			std::size_t actual_read = 0;

			if (!file_start.read(data_cluster.data(), static_cast<std::size_t>(bytes_to_read), actual_read, error_message))
			{
				return IMAGE_ERROR;
			}

			if (actual_read != bytes_to_read)
			{
				error_message = "Не удалось полностью прочитать блок";
				return IMAGE_ERROR;
			}
		}

		output_file.write(data_cluster.data(), data_cluster.size());

		if (!output_file)
		{
			error_message = "ошибка записи образа";
			return IMAGE_ERROR;
		}

		std::uint64_t l2_offset = (2 + l1_cluster_count + refcount_block_count) * 65536ULL; // адрес L2 табл
		std::uint64_t cluster_offset = data_offset + i * 65536ULL;							// адрес записанного кластера
		std::uint64_t l2_entry = (std::uint64_t{1} << 63) | cluster_offset;

		if (!write_uncompressed_l2_entry(output_file, l2_offset, i, l2_entry))
		{
			error_message = "не удалось обновить таблицу L2";
			return IMAGE_ERROR;
		}

		remaining -= bytes_to_read;	 // сколько байтов осталось прочитать
		bytes_done += bytes_to_read; // сколько прочитано бавтой

		if (i % 128 == 0 or i + 1 == data_clusters_to_write)
		{
			if (source_size == 0)
			{
				percent_done = 100.0;
			}
			else
			{
				percent_done = static_cast<double>(bytes_done) / source_size * 100.0;
			}

			if (progress)
			{
				progress(static_cast<int>(percent_done));
			}
		}
		if (pause && pause())
		{
			if (bytes_done < source_size)
			{
				output_file.close();
				if (!output_file)
				{
					error_message = "ошибка зыкрытия";
					return IMAGE_ERROR;
				}
				std::string state_path = file_end_path + ".resume"; // путь файла для прод

				std::error_code state_error;
				bool state_exists = std::filesystem::exists(state_path, state_error);

				if (state_error or state_exists)
				{
					error_message = "нельзя сосздать файл состояние";
					return IMAGE_ERROR;
				}

				std::ofstream state_file(state_path);

				if (!state_file.is_open())
				{
					error_message = "не удалось открыть файл состояния";
					return IMAGE_ERROR;
				}

				state_file << std::quoted(file_start_path) << "\n";
				state_file << source_size << "\n";
				state_file << bytes_done << "\n";
				state_file << data_offset << "\n";

				if (file_start.is_disk())
				{
					state_file << std::quoted(disk_serial_number) << "\n"; // запись серийного номера диска
				}

				state_file.close();
				if (!state_file)
				{
					error_message = "не удалось закрыть файл состояния";
					return IMAGE_ERROR;
				}

				std::cout << "\nостановка процесса" << std::endl;

				return IMAGE_PAUSED;
			}
		}
	}
	std::cout << std::endl;

	output_file.close();
	if (!output_file)
	{
		error_message = "ошибка закрытия файла";
		return IMAGE_ERROR;
	}
	else
	{
		std::cout << "файл закрыт" << std::endl;
	}

	return 0;
}

int create_compressed_qcow2(const std::string &file_start_path, const std::string &file_end_path, const std::function<void(int)> &progress, const std::function<bool()> &pause, std::string &error_message)
{
	error_message.clear();

	InputSource input;

	if (!input.open(file_start_path, error_message))
	{
		return IMAGE_ERROR;
	}

	if (!input.validate_output_location(file_start_path, file_end_path, error_message))
	{
		return IMAGE_ERROR;
	}

	std::uintmax_t source_size = input.size();
	std::string disk_serial_number;

	if (input.is_disk() and !input.get_disk_serial_number(disk_serial_number, error_message))
	{
		return IMAGE_ERROR;
	}

	if (source_size > 10ULL * 1024 * 1024 * 1024 * 1024)
	{
		error_message = "файл >10тб";
		return IMAGE_ERROR;
	}

	std::uint64_t data_cluster = (source_size + 65536 - 1) / 65536; // сколько кластеров по 64 кб нужно

	if (data_cluster == 0)
	{
		data_cluster = 1;
	}

	std::uint64_t l2_count = (data_cluster + 8191) / 8192;
	std::uint64_t l1_cluster_count = (l2_count + 8191) / 8192;

	std::error_code destination_error;
	bool destination_exists = std::filesystem::exists(file_end_path, destination_error);

	if (destination_error)
	{
		error_message = "не удалось проверить путь к образу";
		return IMAGE_ERROR;
	}

	constexpr std::uint64_t cluster_size = 65536;
	std::uint64_t refcounts_block_count = 1;
	while (2 + l1_cluster_count + l2_count + data_cluster + refcounts_block_count > refcounts_block_count * 32768ULL)
	{
		refcounts_block_count++;
	}

	std::uint64_t metadata_cluster = 2 + l1_cluster_count + refcounts_block_count + l2_count;
	std::uint64_t l2_offset = (2 + l1_cluster_count + refcounts_block_count) * cluster_size; // начало l2 табл после всех блоков счетчиков
	std::uint64_t next_offset = metadata_cluster * cluster_size;							 // 1 своб поз после служебных данных
	std::vector<char> zeros(cluster_size, 0);
	std::vector<uint16_t> refcounts(refcounts_block_count * 32768, 0);
	std::uintmax_t resume_bytes_done = 0;
	std::ofstream output;
	std::string state_path = file_end_path + ".compressed.resume";
	std::error_code state_error;
	bool state_exists = std::filesystem::exists(state_path, state_error);

	if (state_error or state_exists != destination_exists)
	{
		error_message = "образ и файл состояния не совпадают";
		return IMAGE_ERROR;
	}

	if (!destination_exists)
	{

		std::uintmax_t min_bytes_need = metadata_cluster * cluster_size + 512;

		if(!check_output_space(file_end_path, min_bytes_need, error_message))	{
			return IMAGE_ERROR;
		}

		output.open(file_end_path, std::ios::binary);

		if (!output.is_open())
		{
			error_message = "не удалось создать образ";
			return IMAGE_ERROR;
		}

		const unsigned char magic[] = {0x51, 0x46, 0x49, 0xFB};

		output.write(reinterpret_cast<const char *>(magic), sizeof(magic));

		write_uint32_be(output, 3);	 // верс формата
		write_uint64_be(output, 0);	 // backing file нету
		write_uint32_be(output, 0);	 // длина имени
		write_uint32_be(output, 16); // размер клстера

		std::uint64_t virtual_size = ((source_size + 511) / 512) * 512;

		if (virtual_size == 0)
		{
			virtual_size = 512;
		}

		write_uint64_be(output, virtual_size);
		write_uint32_be(output, 0);										// шифр не исп
		write_uint32_be(output, static_cast<std::uint32_t>(l2_count));	// в l1 будет пол 1 записи га каждую l2
		write_uint64_be(output, cluster_size);							// адрес l1табл
		write_uint64_be(output, (1 + l1_cluster_count) * cluster_size); // адрес refcount тьабл
		write_uint32_be(output, 1);										// refcounts зангимает 1 клстеро
		write_uint32_be(output, 0);										// снимков нет кол-во = 0
		write_uint64_be(output, 0);										// снимков нет адрес = 0
		write_uint64_be(output, 0);										// incompatible features
		write_uint64_be(output, 0);										// compatible features
		write_uint64_be(output, 0);										// autoclear features
		write_uint32_be(output, 4);										// 16 бит счетчик refcount
		write_uint32_be(output, 104);									// разрещ заголовка

		output.write(zeros.data(), cluster_size - 104);

		for (std::uint64_t i = 0; i < l2_count; i++)
		{
			std::uint64_t current_l2_offset = l2_offset + i * cluster_size;
			std::uint64_t l1_entry = (std::uint64_t{1} << 63) | current_l2_offset;
			write_uint64_be(output, l1_entry);
		}
		output.write(zeros.data(), static_cast<std::streamsize>(l1_cluster_count * cluster_size - l2_count * 8));

		for (std::uint64_t i = 0; i < refcounts_block_count; i++)
		{
			std::uint64_t block_offset = (2 + l1_cluster_count + i) * cluster_size;
			write_uint64_be(output, block_offset);
		}

		output.write(zeros.data(), static_cast<std::streamsize>(cluster_size - refcounts_block_count * 8));

		for (uint64_t i = 0; i < refcounts_block_count; i++)
		{
			output.write(zeros.data(), cluster_size);
		}

		for (std::uint64_t i = 0; i < l2_count; i++)
		{
			output.write(zeros.data(), cluster_size);
		}

		if (!output)
		{
			error_message = "не удалось записать служебные данные";
			return IMAGE_ERROR;
		}

		for (std::uint64_t i = 0; i < metadata_cluster; i++)
		{
			refcounts[i] = 1;
		}
	}

	else
	{
		compressed_checkpoint checkpoint;

		if (!prepare_compressed_resume(input, file_end_path, file_start_path, source_size, next_offset, checkpoint, refcounts, (2 + l1_cluster_count) * cluster_size, disk_serial_number, error_message))
		{
			return IMAGE_ERROR;
		}

		if (!check_output_space(file_end_path, 512, error_message)) {
			return IMAGE_ERROR;
		}

		if (!reopen_compressed_image(output, file_end_path, checkpoint.next_offset, error_message))
		{
			return IMAGE_ERROR;
		}

		resume_bytes_done = checkpoint.bytes_done;
		next_offset = checkpoint.next_offset;
	}

	std::vector<char> cluster_buffer(cluster_size, 0);				// буфер исх кластерва
	std::vector<unsigned char> compressed_data;						// буфер для резуцльтата сжатия
	std::uintmax_t remaining = source_size - resume_bytes_done;		// сколько байтов исх файла осталосбь просчитать
	std::uint64_t first_cluster = resume_bytes_done / cluster_size; // получения номера блока, с которого нужно продолжать

	for (std::uint64_t i = first_cluster; i < data_cluster; i++)
	{
		std::fill(cluster_buffer.begin(), cluster_buffer.end(), 0);
		std::uint64_t bytes_to_read = std::min<std::uint64_t>(remaining, cluster_size);

		std::size_t actual_read = 0;

		if (!input.read(cluster_buffer.data(), static_cast<std::size_t>(bytes_to_read), actual_read, error_message))
		{
			return IMAGE_ERROR;
		}

		if (actual_read != bytes_to_read)
		{
			error_message = "не удалось прочитать блок";
			return IMAGE_ERROR;
		}

		if (!compress_cluster(cluster_buffer, compressed_data, error_message))
		{
			return IMAGE_ERROR;
		}

		cluster_placement placement;

		if (!plan_cluster_placement(next_offset, compressed_data.size(), placement, error_message))
		{
			return IMAGE_ERROR;
		}

		if (!add_placement_refcounts(refcounts, placement, error_message))
		{
			return IMAGE_ERROR;
		}

		output.seekp(static_cast<std::streamoff>(placement.data_offset), std::ios::beg); // переходим к месту исходя из plun_cluster_placemen

		if (!output)
		{
			error_message = "не удалось перейти к месту записи данных";
			return IMAGE_ERROR;
		}

		if (placement.compressed)
		{ // если сжатие выгодное, то записываем данные
			output.write(reinterpret_cast<const char *>(compressed_data.data()), static_cast<std::streamsize>(compressed_data.size()));

			std::uint64_t padding_size = placement.stored_size - compressed_data.size(); // заполнение 0 оставшегося места

			output.write(zeros.data(), static_cast<std::streamsize>(padding_size));
		}
		else
		{
			output.write(cluster_buffer.data(), cluster_size);
		}

		if (!output)
		{
			error_message = "ошибка записи данных образа";
			return IMAGE_ERROR;
		}

		if (!write_uncompressed_l2_entry(output, l2_offset, i, placement.l2_entry))
		{
			error_message = "не удалось обновить таблицу L2";
			return IMAGE_ERROR;
		}

		remaining -= bytes_to_read;

		if (remaining > 0 && pause && pause())
		{
			std::uintmax_t bytes_done = source_size - remaining; // сколько байтов обработали

			if (!save_compressed_checkpoint(output, file_end_path, file_start_path, source_size, bytes_done, next_offset, refcounts, (2 + l1_cluster_count) * cluster_size, disk_serial_number, error_message))
			{

				return IMAGE_ERROR;
			}

			return IMAGE_PAUSED;
		}

		if (progress && source_size > 0 && remaining > 0 && i % 128 == 0)
		{
			double percent = static_cast<double>(source_size - remaining) / static_cast<double>(source_size) * 100.0;

			progress(static_cast<int>(percent));
		}
	}

	if (!write_refcounts_block(output, refcounts, (2 + l1_cluster_count) * cluster_size))
	{
		error_message = "не удалось записать счетчик refounts";
		return IMAGE_ERROR;
	}

	output.close();

	if (!output)
	{
		error_message = "ошибка закрытия образа";
		return IMAGE_ERROR;
	}

	if (progress)
	{
		progress(100);
	}

	if (destination_exists)
	{
		std::error_code remove_error;
		std::filesystem::remove(state_path, remove_error);

		if (remove_error)
		{
			error_message = "образ создан,но удаления файла образа завершилось ошибкой";
			return IMAGE_ERROR;
		}
	}

	return IMAGE_COMPLETED;
}
