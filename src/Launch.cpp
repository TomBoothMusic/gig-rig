#include "Launch.h"

#if JUCE_LINUX || JUCE_MAC
 #include <spawn.h>
 #include <sys/wait.h>
 #include <unistd.h>
 #include <fcntl.h>
 #include <poll.h>
 #include <signal.h>
 #include <vector>
 extern char** environ;
#else
 #include <atomic>
 #include <thread>
#endif

namespace gigrig::launch
{

#if JUCE_LINUX || JUCE_MAC

namespace
{
    std::vector<char*> asArgv (const juce::StringArray& words)
    {
        std::vector<char*> argv;

        for (auto& w : words)
            argv.push_back (const_cast<char*> (w.toRawUTF8()));

        argv.push_back (nullptr);
        return argv;
    }
}

bool open (const juce::String& what)
{
    if (what.isEmpty())
        return false;

   #if JUCE_MAC
    const juce::StringArray words { "open", what };
   #else
    const juce::StringArray words { "xdg-open", what };
   #endif

    auto argv = asArgv (words);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init (&actions);
    posix_spawn_file_actions_addopen (&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);

    posix_spawnattr_t attr;
    posix_spawnattr_init (&attr);
   #ifdef POSIX_SPAWN_SETSID
    posix_spawnattr_setflags (&attr, POSIX_SPAWN_SETSID);       // its own session: it outlives the app and no key press reaches it
   #endif

    pid_t pid = 0;
    const bool ok = posix_spawnp (&pid, argv[0], &actions, &attr, argv.data(), environ) == 0;

    posix_spawnattr_destroy (&attr);
    posix_spawn_file_actions_destroy (&actions);

    if (ok)
    {
        // Nobody waits for it: a small thread collects its ending so it does not linger as a dead entry.
        juce::Thread::launch ([pid] { int status = 0; while (::waitpid (pid, &status, 0) < 0 && errno == EINTR) {} });
    }

    return ok;
}

Result run (const juce::StringArray& words, int limitMs, const juce::String& input, int keepBytes)
{
    Result r;
    const auto keep = (size_t) juce::jmax (1024, keepBytes);

    if (words.isEmpty())
        return r;

    int fds[2] = { -1, -1 };
    int in[2] = { -1, -1 };

    if (::pipe (fds) != 0)
        return r;

    if (input.isNotEmpty() && ::pipe (in) != 0)
    {
        ::close (fds[0]);
        ::close (fds[1]);
        return r;
    }

    ::fcntl (fds[0], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init (&actions);

    if (input.isNotEmpty())
    {
        ::fcntl (in[1], F_SETFD, FD_CLOEXEC);
        posix_spawn_file_actions_adddup2 (&actions, in[0], STDIN_FILENO);
        posix_spawn_file_actions_addclose (&actions, in[0]);
    }
    else
    {
        posix_spawn_file_actions_addopen (&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    }

    posix_spawn_file_actions_adddup2 (&actions, fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2 (&actions, fds[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose (&actions, fds[1]);

    auto argv = asArgv (words);
    pid_t pid = 0;
    r.started = posix_spawnp (&pid, argv[0], &actions, nullptr, argv.data(), environ) == 0;
    posix_spawn_file_actions_destroy (&actions);
    ::close (fds[1]);

    if (input.isNotEmpty())
    {
        ::close (in[0]);

        // A few lines fit the pipe whole, so this never waits on the program. A program that is not there: nothing to write.
        if (r.started)
        {
            const auto bytes = input.toStdString();
            const auto oldPipe = ::signal (SIGPIPE, SIG_IGN);
            size_t sent = 0;

            while (sent < bytes.size())
            {
                const auto n = ::write (in[1], bytes.data() + sent, bytes.size() - sent);

                if (n > 0)                          sent += (size_t) n;
                else if (n < 0 && errno == EINTR)   continue;
                else                                break;
            }

            ::signal (SIGPIPE, oldPipe);
        }

        ::close (in[1]);
    }

    if (! r.started)
    {
        ::close (fds[0]);
        return r;
    }

    const auto endAt = juce::Time::getMillisecondCounterHiRes() + (double) juce::jmax (0, limitMs);
    juce::MemoryOutputStream said;
    bool outputEnded = false;
    int status = 0;

    for (;;)
    {
        if (! outputEnded)
        {
            pollfd p { fds[0], POLLIN, 0 };

            if (::poll (&p, 1, 20) > 0)
            {
                char buf[4096];
                const auto got = ::read (fds[0], buf, sizeof (buf));

                if (got > 0)
                {
                    if (said.getDataSize() < keep)
                        said.write (buf, (size_t) got);
                }
                else if (got == 0 || errno != EINTR)
                {
                    outputEnded = true;
                }
            }
        }
        else
        {
            juce::Thread::sleep (5);
        }

        const auto done = ::waitpid (pid, &status, WNOHANG);

        if (done == pid)
        {
            r.finished = true;
            break;
        }

        if (done < 0 && errno != EINTR)
            break;

        if (juce::Time::getMillisecondCounterHiRes() >= endAt)
        {
            ::kill (pid, SIGKILL);
            while (::waitpid (pid, &status, 0) < 0 && errno == EINTR) {}
            break;
        }
    }

    if (r.finished)
    {
        // Whatever it wrote just before it ended is still in the pipe.
        ::fcntl (fds[0], F_SETFL, O_NONBLOCK);
        char buf[4096];
        ssize_t got = 0;

        while ((got = ::read (fds[0], buf, sizeof (buf))) > 0 && said.getDataSize() < keep)
            said.write (buf, (size_t) got);

        r.exitCode = WIFEXITED (status) ? WEXITSTATUS (status) : -1;
    }

    ::close (fds[0]);
    r.said = said.toString();
    return r;
}

#else   // Windows: starting a program there shares nothing, so the ordinary ways are right.

bool open (const juce::String& what)
{
    if (what.containsIgnoreCase ("://"))
        return juce::URL (what).launchInDefaultBrowser();

    return juce::File (what).startAsProcess();
}

Result run (const juce::StringArray& words, int limitMs, const juce::String&, int keepBytes)
{
    Result r;
    juce::ChildProcess process;
    r.started = process.start (words);

    if (! r.started)
        return r;

    // What the program writes is read as it comes (19 Dec 2026): waiting for its end first left a program that writes
    // more than the pipe holds, a web page from curl, waiting for ever on a full pipe. A read here comes back when the
    // program has ended, so a watcher stops one that is still going at the time limit.
    const auto keep = (size_t) juce::jmax (1024, keepBytes);
    std::atomic<bool> done { false }, stopped { false };

    std::thread watcher ([&]
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) juce::jmax (0, limitMs);

        while (! done.load() && juce::Time::getMillisecondCounter() < end)
            juce::Thread::sleep (10);

        if (! done.load())
        {
            stopped = true;
            process.kill();
        }
    });

    juce::MemoryOutputStream said;
    char buf[4096];

    for (;;)
    {
        const auto got = process.readProcessOutput (buf, (int) sizeof (buf));

        if (got <= 0)
            break;

        if (said.getDataSize() < keep)
            said.write (buf, (size_t) got);
    }

    process.waitForProcessToFinish (stopped.load() ? 1000 : juce::jmax (100, limitMs));
    done = true;
    watcher.join();

    r.finished = ! stopped.load();
    r.said = said.toString();
    r.exitCode = r.finished ? (int) process.getExitCode() : -1;
    return r;
}

#endif

} // namespace gigrig::launch
