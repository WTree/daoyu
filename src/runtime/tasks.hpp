#pragma once

#include "daoyu/runtime.hpp"

#include <deque>
#include <future>
#include <list>

namespace daoyu {

struct TaskResult {
    Value value;
    std::string output;
};

struct Task {
    Position pos;
    std::shared_future<TaskResult> result;
    std::shared_ptr<ThreadPool> pool{};
    bool running = false;
    bool observed = false;
    std::list<std::shared_ptr<Task>>::iterator pendingPosition{};
};

class Scheduler {
    using Work = std::packaged_task<TaskResult()>;
    std::shared_ptr<ThreadPool> defaultPool;
    std::deque<std::pair<std::shared_ptr<Task>, Work>> ready;
    std::list<std::shared_ptr<Task>> pending;
    std::ostream& output;

public:
    explicit Scheduler(std::ostream& output) : output(output) {}
    Value submit(Position pos, std::function<Value()> function);
    Value submitWorker(Position pos, const std::shared_ptr<ThreadPool>& pool,
                       const Builtin& function, Call args);
    Value wait(const Value& value, Position pos);
    void finish();
};

} // namespace daoyu
