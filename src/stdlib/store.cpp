#include "data.hpp"

#include <fstream>
#include <random>

namespace daoyu {
namespace {
namespace fs = std::filesystem;

struct PendingWrite {
    fs::path directory;
    fs::path file;

    ~PendingWrite() {
        std::error_code ignored;
        fs::remove(file, ignored);
        fs::remove(directory, ignored);
    }
};

} // namespace

Value store(const Call& call) {
    const auto* path = std::get_if<std::string>(&call.arguments[0]);
    const auto* content = std::get_if<std::string>(&call.arguments[1]);
    if (!path || path->empty() || path->find('\0') != std::string::npos || path->find("://") != std::string::npos) {
        call.pos.fail("存：第一个参数需要是本地文件路径");
    }
    if (!content) call.pos.fail("存：内容需要是字符串，可先用「文」转换");
    const fs::path destination(*path);
    std::error_code error;
    const auto status = fs::symlink_status(destination, error);
    if (error && error != std::errc::no_such_file_or_directory) {
        call.pos.fail("存：无法检查目标「" + *path + "」：" + error.message());
    }
    if (fs::exists(status) && !fs::is_regular_file(status)) {
        call.pos.fail("存：目标「" + *path + "」需要是普通文件");
    }
    // Reserve a private name in the destination filesystem before opening the file.
    std::random_device random;
    const auto staging = destination.parent_path() / (".daoyu-" + std::to_string(random()));
    if (!fs::create_directory(staging, error)) {
        call.pos.fail("存：无法在「" + *path + "」旁创建临时目录" + (error ? "：" + error.message() : ""));
    }
    PendingWrite pending{staging, staging / "content"};
    std::ofstream stream(pending.file, std::ios::binary);
    if (!stream) call.pos.fail("存：无法打开临时文件");
    stream.write(content->data(), static_cast<std::streamsize>(content->size()));
    stream.close();
    if (!stream) call.pos.fail("存：写入「" + *path + "」失败");
    if (fs::exists(status)) {
        fs::permissions(pending.file, status.permissions(), error);
        if (error) call.pos.fail("存：无法保留原文件权限：" + error.message());
    }
    fs::rename(pending.file, destination, error);
    if (error) call.pos.fail("存：无法保存「" + *path + "」：" + error.message());
    return Integer(content->size());
}

} // namespace daoyu
