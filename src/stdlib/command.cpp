#include "command.hpp"

#include <cerrno>
#include <cstring>
#include <ostream>

#if defined(__unix__) || defined(__APPLE__)
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
#endif

namespace daoyu {

#if defined(__unix__) || defined(__APPLE__)
namespace {

struct Pipe {
    int reader = -1;
    int writer = -1;

    explicit Pipe(Position pos) {
        int fds[2];
        if (pipe(fds) != 0) pos.fail("无法创建命令输出管道");
        reader = fds[0];
        writer = fds[1];
    }
    ~Pipe() {
        if (reader >= 0) close(reader);
        if (writer >= 0) close(writer);
    }
};

pid_t spawn(const Call& call, char* const* argv, Pipe& pipe) {
    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (error) call.pos.fail("无法初始化命令");
    error = posix_spawn_file_actions_addclose(&actions, pipe.reader);
    if (!error) error = posix_spawn_file_actions_adddup2(&actions, pipe.writer, STDOUT_FILENO);
    if (!error && pipe.writer != STDOUT_FILENO) {
        error = posix_spawn_file_actions_addclose(&actions, pipe.writer);
    }
    pid_t child;
    if (!error) error = posix_spawnp(&child, argv[0], &actions, nullptr, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) call.pos.fail("无法执行「" + std::string(argv[0]) + "」：" + std::strerror(error));
    close(pipe.writer);
    pipe.writer = -1;
    return child;
}

} // namespace
#endif

Value runCommand(const Call& call, std::ostream* output) {
#if defined(__unix__) || defined(__APPLE__)
    if (call.arguments.empty() || !call.options.empty()) call.pos.fail("命令需要程序名和可选参数");
    std::vector<char*> argv;
    const auto append = [&](const Value& value) {
        const auto* text = std::get_if<std::string>(&value);
        if (!text || text->find('\0') != std::string::npos) call.pos.fail("命令参数必须是无空字节的字符串");
        argv.push_back(const_cast<char*>(text->c_str()));
    };
    append(call.arguments.front());
    if (call.arguments.size() == 2 && std::holds_alternative<std::shared_ptr<const Array>>(call.arguments[1])) {
        for (const auto& item : std::get<std::shared_ptr<const Array>>(call.arguments[1])->elements) append(item);
    } else {
        for (std::size_t i = 1; i < call.arguments.size(); ++i) append(call.arguments[i]);
    }
    if (!*argv.front()) call.pos.fail("程序名不能为空");
    argv.push_back(nullptr);
    if (output) output->flush();
    Pipe pipe(call.pos);
    const pid_t child = spawn(call, argv.data(), pipe);
    std::string captured;
    bool tooLarge = false;
    bool readFailed = false;
    char buffer[8192];
    while (true) {
        const auto count = read(pipe.reader, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            readFailed = count < 0;
            break;
        }
        if (output) {
            output->write(buffer, count);
            output->flush();
        } else if (captured.size() + count > 16 * 1024 * 1024) {
            tooLarge = true;
            break;
        } else {
            captured.append(buffer, count);
        }
    }
    close(pipe.reader);
    pipe.reader = -1;
    int status;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) call.pos.fail("无法获取命令退出状态");
    }
    if (tooLarge) call.pos.fail("取输出：内容超过 16 MiB");
    if (readFailed) call.pos.fail("读取命令输出失败");
    if (WIFSIGNALED(status)) call.pos.fail("命令被信号 " + std::to_string(WTERMSIG(status)) + " 终止");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        call.pos.fail("命令退出码 " + std::to_string(WEXITSTATUS(status)));
    }
    if (output) return Integer(0);
    return captured;
#else
    call.pos.fail("当前平台不支持执行命令");
#endif
}

} // namespace daoyu
