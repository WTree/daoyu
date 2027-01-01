#include "tasks.hpp"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <sstream>
#include <thread>

namespace daoyu {

class ThreadPool {
    using Work = std::packaged_task<TaskResult()>;
    std::mutex mutex;
    std::condition_variable available;
    std::deque<Work> queue;
    std::vector<std::thread> workers;
    bool stopping = false;

    void run() {
        while (true) {
            Work work;
            {
                std::unique_lock lock(mutex);
                available.wait(lock, [&] { return stopping || !queue.empty(); });
                if (queue.empty()) return;
                work = std::move(queue.front());
                queue.pop_front();
            }
            work();
        }
    }

    void shutdown() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        available.notify_all();
        for (auto& worker : workers) worker.join();
    }

public:
    explicit ThreadPool(std::size_t size) {
        try {
            for (std::size_t i = 0; i < size; ++i) workers.emplace_back([this] { run(); });
        } catch (...) {
            shutdown();
            throw;
        }
    }

    ~ThreadPool() { shutdown(); }

    void submit(Work work) {
        {
            std::lock_guard lock(mutex);
            queue.push_back(std::move(work));
        }
        available.notify_one();
    }
};

Value createThreadPool(const Call& call) {
    if (call.arguments.size() != 1 || !call.options.empty()) call.pos.fail("用法：线程池(丝 = 4)");
    const auto* count = std::get_if<Integer>(&call.arguments[0]);
    if (!count || *count < 1 || *count > 64) call.pos.fail("线程池大小需要 1 到 64 之间的整数");
    try {
        return std::make_shared<ThreadPool>(count->convert_to<std::size_t>());
    } catch (const std::system_error& error) {
        call.pos.fail(std::string("无法创建线程池：") + error.what());
    }
}

Value Scheduler::submit(Position pos, std::function<Value()> function) {
    Work work([function = std::move(function)] { return TaskResult{function(), {}}; });
    auto task = std::make_shared<Task>(Task{pos, work.get_future().share()});
    task->pendingPosition = pending.insert(pending.end(), task);
    ready.emplace_back(task, std::move(work));
    return task;
}

Value Scheduler::submitWorker(Position pos, const std::shared_ptr<ThreadPool>& pool,
                              const Builtin& function, Call args) {
    if (!pool && !defaultPool) {
        defaultPool = std::get<std::shared_ptr<ThreadPool>>(createThreadPool({pos, {Integer(4)}, {}}));
    }
    Work work([worker = function.worker, args = std::move(args)] {
        std::ostringstream captured;
        auto value = worker(args, captured);
        return TaskResult{std::move(value), captured.str()};
    });
    auto task = std::make_shared<Task>(Task{pos, work.get_future().share(), pool});
    task->pendingPosition = pending.insert(pending.end(), task);
    (pool ? pool : defaultPool)->submit(std::move(work));
    return task;
}

Value Scheduler::wait(const Value& value, Position pos) {
    const auto* pointer = std::get_if<std::shared_ptr<Task>>(&value);
    if (!pointer || !*pointer) pos.fail("「待」需要异步任务，例如「待 衍 取(地址)」");
    const auto& task = *pointer;
    if (task->running) pos.fail("任务循环等待");
    // Run script work on the interpreter thread while external work is pending.
    while (!ready.empty() && task->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        auto next = std::move(ready.front());
        ready.pop_front();
        next.first->running = true;
        next.second();
        next.first->running = false;
    }
    const bool first = !task->observed;
    // Keep the result available through script handles, but release the
    // scheduler's ownership as soon as the task has been observed.
    if (first) {
        task->observed = true;
        pending.erase(task->pendingPosition);
    }
    try {
        const auto& result = task->result.get();
        if (first && !result.output.empty()) output << result.output;
        return result.value;
    } catch (const std::exception& error) {
        pos.fail("异步任务失败，" + std::string(error.what()));
    }
}

void Scheduler::finish() {
    while (!pending.empty()) {
        auto task = pending.front();
        wait(task, task->pos);
    }
}

} // namespace daoyu
