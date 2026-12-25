#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

/** Spreads the turns of a loop over several threads that stay around. Not for the audio thread. */
class ParallelLoop
{
public:
    /** 0 helpers: the calling thread does it all alone. */
    explicit ParallelLoop (int numHelpers)
    {
        for (int i = 0; i < numHelpers; ++i)
            helpers.emplace_back ([this, i] { help (i + 1); });
    }

    ~ParallelLoop()
    {
        {
            const std::lock_guard lock (mutex);
            leaving = true;
        }

        started.notify_all();

        for (auto& helper : helpers)
            helper.join();
    }

    ParallelLoop (const ParallelLoop&) = delete;
    ParallelLoop& operator= (const ParallelLoop&) = delete;

    /** How many threads may be at it at once. */
    int getNumWorkers() const noexcept      { return (int) helpers.size() + 1; }

    /** Calls turn (index, worker) for every index below count and returns when all are done. worker counts the threads from 0. */
    void run (int count, const std::function<void (int index, int worker)>& turn)
    {
        if (count <= 1 || helpers.empty())
        {
            for (int i = 0; i < count; ++i)
                turn (i, 0);

            return;
        }

        {
            const std::lock_guard lock (mutex);
            work = &turn;
            numTurns = count;
            nextTurn = 0;
            stillAtIt = (int) helpers.size();
            ++round;
        }

        started.notify_all();
        takeTurns (turn, count, 0);

        std::unique_lock lock (mutex);
        finished.wait (lock, [this] { return stillAtIt == 0; });
        work = nullptr;
    }

private:
    void takeTurns (const std::function<void (int, int)>& turn, int count, int worker)
    {
        for (int i = nextTurn++; i < count; i = nextTurn++)
            turn (i, worker);
    }

    void help (int worker)
    {
        unsigned seen = 0;
        std::unique_lock lock (mutex);

        for (;;)
        {
            started.wait (lock, [&] { return leaving || round != seen; });

            if (leaving)
                return;

            seen = round;
            const auto& turn = *work;
            const int count = numTurns;
            lock.unlock();
            takeTurns (turn, count, worker);
            lock.lock();

            if (--stillAtIt == 0)
                finished.notify_one();
        }
    }

    std::vector<std::thread> helpers;
    std::mutex mutex;
    std::condition_variable started, finished;
    const std::function<void (int, int)>* work = nullptr;
    std::atomic<int> nextTurn { 0 };
    int numTurns = 0, stillAtIt = 0;
    unsigned round = 0;
    bool leaving = false;
};
