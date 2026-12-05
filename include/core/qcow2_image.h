#pragma once
#include <iostream>
#include <fstream>
#include <string>
#include <filesystem>
#include <iomanip>
#include <functional>

inline constexpr int IMAGE_COMPLETED = 0; // образ полностью записан
inline constexpr int IMAGE_ERROR = 1;     // произошла ошибка
inline constexpr int IMAGE_PAUSED = 2;    // запись остановлена, состояние сохранили

int create_qcow2_image(const std::string &file_start_path, const std::string &file_end_path, const std::function<void(int)> &progress, const std::function<bool()> pause, std::string &error_message);
int create_compressed_qcow2(const std::string &file_start_path, const std::string &file_end_path, const std::function<void(int)> &progress, const std::function<bool()> &pause, std::string &error_message);
