#pragma once

#include <csignal>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <string>
#include <sys/resource.h>

// While this exists, a write that makes a file larger than `limit` fails, and moves the folder
// `from` to `to` at that moment. It is the only way to have something happen between two writes.
class LargeWrites
{
  public:
    LargeWrites(std::size_t limit, const std::filesystem::path &from,
                const std::filesystem::path &to)
    {
        s_from = from.string();
        s_to = to.string();
        getrlimit(RLIMIT_FSIZE, &m_before);
        const rlimit now{.rlim_cur = limit, .rlim_max = m_before.rlim_max};
        m_handler = std::signal(
            SIGXFSZ, [](int) { static_cast<void>(std::rename(s_from.c_str(), s_to.c_str())); });
        setrlimit(RLIMIT_FSIZE, &now);
    }
    ~LargeWrites()
    {
        setrlimit(RLIMIT_FSIZE, &m_before);
        static_cast<void>(std::signal(SIGXFSZ, m_handler));
    }
    LargeWrites(const LargeWrites &) = delete;
    LargeWrites &operator=(const LargeWrites &) = delete;
    LargeWrites(LargeWrites &&) = delete;
    LargeWrites &operator=(LargeWrites &&) = delete;

  private:
    static inline std::string s_from;
    static inline std::string s_to;
    rlimit m_before{};
    void (*m_handler)(int) = nullptr;
};
