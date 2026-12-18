#pragma once
// A single background thread that runs "latest request wins" jobs.
//
// submit() cancels whatever is running (by raising the cancel flag the job polls) and queues the
// new job; queued-but-not-started jobs are simply replaced. This is exactly what an interactive
// viewer wants: if the user keeps zooming, stale reference orbits are abandoned immediately.
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

class Worker {
public:
    using Job = std::function<void(const std::atomic<bool>& cancel)>;

    Worker() : m_thread([this] { loop(); }) {}
    ~Worker()
    {
        {
            std::lock_guard lock(m_mutex);
            m_quit = true;
            m_cancel = true;
        }
        m_cv.notify_one();
        m_thread.join();
    }

    void submit(Job job)
    {
        {
            std::lock_guard lock(m_mutex);
            m_pending = std::move(job);
            m_cancel = true; // ask the running job (if any) to stop
        }
        m_cv.notify_one();
    }

    bool busy() const { return m_busy.load(); }

private:
    void loop()
    {
        for (;;) {
            Job job;
            {
                std::unique_lock lock(m_mutex);
                m_cv.wait(lock, [this] { return m_quit || m_pending; });
                if (m_quit) return;
                job = std::move(m_pending);
                m_pending = nullptr;
                m_cancel = false;
                m_busy = true;
            }
            job(m_cancel);
            m_busy = false;
        }
    }

    std::mutex m_mutex;
    std::condition_variable m_cv;
    Job m_pending;
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_busy{false};
    bool m_quit = false;
    std::thread m_thread; // declared last: started after the other members are constructed
};
