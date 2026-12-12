#include "ai/Worker.h"
#include "ai/Sanitize.h"
#include "core/Paths.h"

#include <juce_events/juce_events.h>

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace take::ai
{
// ---- reading the worker's lines -----------------------------------------------------------------------------

class WorkerProcess::Reader : public juce::Thread
{
public:
    explicit Reader (WorkerProcess& o) : juce::Thread ("TAKE worker reader"), owner (o) {}

    void run() override
    {
        juce::MemoryBlock pending;
        char buffer[8192];
        while (! threadShouldExit())
        {
            const int ready = owner.socket->waitUntilReady (true, 200);
            if (ready < 0)
                break;
            if (ready == 0)
                continue;
            const int n = owner.socket->read (buffer, (int) sizeof (buffer), false);
            if (n <= 0)
                break;
            pending.append (buffer, (size_t) n);
            for (;;)
            {
                const auto* data = static_cast<const char*> (pending.getData());
                const auto size = pending.getSize();
                size_t newline = 0;
                while (newline < size && data[newline] != '\n')
                    ++newline;
                if (newline >= size)
                    break;
                const auto line = juce::String::fromUTF8 (data, (int) newline);
                pending.removeSection (0, newline + 1);
                auto message = juce::JSON::parse (line);
                if (! message.isObject())
                    continue;
                auto token = owner.alive;
                auto* self = &owner;
                owner.deliver ([token, self, message]
                {
                    if (token->load() && self->onMessage)
                        self->onMessage (message);
                });
            }
        }
    }

private:
    WorkerProcess& owner;
};

// ---- the process -----------------------------------------------------------------------------------------------

WorkerProcess::WorkerProcess (Config c) : config (std::move (c))
{
    deliver = [] (std::function<void()> fn) { juce::MessageManager::callAsync (std::move (fn)); };
}

WorkerProcess::~WorkerProcess()
{
    stop();
}

bool WorkerProcess::isRunning() const
{
#if JUCE_WINDOWS
    if (process == nullptr)
        return false;
    DWORD code = 0;
    return GetExitCodeProcess ((HANDLE) process, &code) && code == STILL_ACTIVE;
#else
    return false;
#endif
}

void WorkerProcess::stop()
{
    alive->store (false);
    if (reader != nullptr)
        reader->signalThreadShouldExit();
    if (socket != nullptr)
        socket->close();
    if (reader != nullptr)
        reader->stopThread (2000);
    reader.reset();
    socket.reset();
#if JUCE_WINDOWS
    if (stdinWrite != nullptr)
        CloseHandle ((HANDLE) stdinWrite);   // the worker sees its stdin close and exits
    if (process != nullptr)
    {
        if (WaitForSingleObject ((HANDLE) process, 1500) == WAIT_TIMEOUT)
            TerminateProcess ((HANDLE) process, 1);
        CloseHandle ((HANDLE) process);
    }
    if (job != nullptr)
        CloseHandle ((HANDLE) job);           // kill-on-close: nothing is left behind
#endif
    stdinWrite = process = job = nullptr;
    alive = std::make_shared<std::atomic<bool>> (true);
}

juce::String WorkerProcess::start (int timeoutMs)
{
    if (isRunning() && socket != nullptr)
        return {};
    stop();
#if JUCE_WINDOWS
    if (! config.python.existsAsFile())
        return "Python for the music model is missing. Run setup_model.ps1 again.";
    if (! config.workerDir.getChildFile ("take_worker").isDirectory())
        return "The worker's files are missing next to TAKE.";

    SECURITY_ATTRIBUTES sa { sizeof (sa), nullptr, TRUE };
    HANDLE inRead = nullptr, inWrite = nullptr, outRead = nullptr, outWrite = nullptr;
    if (! CreatePipe (&inRead, &inWrite, &sa, 0) || ! CreatePipe (&outRead, &outWrite, &sa, 0))
        return "Could not start the worker.";
    SetHandleInformation (inWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation (outRead, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW (L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

    STARTUPINFOW si {};
    si.cb = sizeof (si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = inRead;
    si.hStdOutput = outWrite;
    si.hStdError = nul;   // tracebacks are not shown; nothing secret is passed to the worker anyway

    juce::String command = "\"" + config.python.getFullPathName() + "\" -u -m take_worker.server";
    if (config.modelDir != juce::File())
        command << " --model-dir \"" << config.modelDir.getFullPathName() << "\"";
    if (config.fake)
        command << " --fake";
    auto wide = command.toWideCharPointer();
    std::vector<wchar_t> cmd (wide, wide + command.length() + 1);
    PROCESS_INFORMATION pi {};
    const auto cwd = config.workerDir.getFullPathName();
    const BOOL ok = CreateProcessW (nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                                    cwd.toWideCharPointer(), &si, &pi);
    CloseHandle (inRead);
    CloseHandle (outWrite);
    if (nul != INVALID_HANDLE_VALUE)
        CloseHandle (nul);
    if (! ok)
    {
        CloseHandle (inWrite);
        CloseHandle (outRead);
        return "Could not start the worker.";
    }
    // Put it in a job that ends it when TAKE ends, then let it run.
    job = CreateJobObjectW (nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject ((HANDLE) job, JobObjectExtendedLimitInformation, &limits, sizeof (limits));
    AssignProcessToJobObject ((HANDLE) job, pi.hProcess);
    ResumeThread (pi.hThread);
    CloseHandle (pi.hThread);
    process = pi.hProcess;
    stdinWrite = inWrite;

    // The first line it prints is TAKE_WORKER_PORT n.
    std::string line;
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (juce::Time::getMillisecondCounter() < deadline && line.find ('\n') == std::string::npos)
    {
        DWORD available = 0;
        if (! PeekNamedPipe (outRead, nullptr, 0, nullptr, &available, nullptr))
            break;
        if (available == 0)
        {
            if (! isRunning())
                break;
            juce::Thread::sleep (20);
            continue;
        }
        char c[256];
        DWORD got = 0;
        if (! ReadFile (outRead, c, juce::jmin ((DWORD) sizeof (c), available), &got, nullptr) || got == 0)
            break;
        line.append (c, got);
    }
    CloseHandle (outRead);
    const auto text = juce::String (line).trim();
    if (! text.startsWith ("TAKE_WORKER_PORT "))
    {
        stop();
        return "The worker did not start (is the model's Python environment complete?).";
    }
    const int port = text.fromFirstOccurrenceOf (" ", false, false).getIntValue();
    socket = std::make_unique<juce::StreamingSocket>();
    if (port <= 0 || ! socket->connect ("127.0.0.1", port, 3000))
    {
        stop();
        return "Could not connect to the worker.";
    }
    reader = std::make_unique<Reader> (*this);
    reader->startThread();
    return {};
#else
    return "The worker runs on Windows only.";
#endif
}

bool WorkerProcess::send (const juce::var& message)
{
    if (socket == nullptr)
        return false;
    const auto line = juce::JSON::toString (message, true) + "\n";
    const juce::ScopedLock sl (writeLock);
    return socket->write (line.toRawUTF8(), (int) line.getNumBytesAsUTF8()) > 0;
}

// ---- the engine ------------------------------------------------------------------------------------------------

WorkerNotes::WorkerNotes (WorkerProcess::Config c, juce::String name) : config (std::move (c)), engineName (std::move (name)) {}

WorkerNotes::~WorkerNotes()
{
    jobs.clear();
    worker.reset();
}

WorkerProcess::Config WorkerNotes::defaultConfig()
{
    WorkerProcess::Config c;
    c.modelDir = paths::modelDir();
    c.python = c.modelDir.getChildFile ("venv").getChildFile ("Scripts").getChildFile ("python.exe");
    c.workerDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getChildFile ("worker");
    return c;
}

bool WorkerNotes::available (juce::String& why) const
{
    if (engineName != "model")
        return true;
    if (! config.modelDir.getChildFile ("READY").existsAsFile() || ! config.python.existsAsFile())
    {
        why = "not set up: about 0.75 GB";
        return false;
    }
    if (! config.workerDir.getChildFile ("take_worker").isDirectory())
    {
        why = "the worker's files are missing";
        return false;
    }
    return true;
}

double WorkerNotes::estimateSeconds (const Plan& plan) const
{
    // About 25 notes a second on a recent CPU; a busy part has about 6 notes a bar.
    return 3.0 + (double) plan.parts.size() * plan.numBars * 6.0 / 25.0;
}

juce::var WorkerNotes::planToJson (const Plan& plan, std::uint32_t seed)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("bpm", plan.bpm);
    o->setProperty ("beatsPerBar", plan.beatsPerBar);
    o->setProperty ("keyRoot", plan.keyRoot);
    o->setProperty ("minor", plan.minor);
    o->setProperty ("firstBar", plan.firstBar);
    o->setProperty ("numBars", plan.numBars);
    o->setProperty ("prompt", plan.prompt);
    o->setProperty ("seed", (int) (seed & 0x7fffffff));
    juce::Array<juce::var> chords, parts, context;
    for (int b = plan.firstBar; b < plan.firstBar + plan.numBars && b < (int) plan.chords.size(); ++b)
    {
        auto* c = new juce::DynamicObject();
        c->setProperty ("root", plan.chords[(size_t) b].root);
        c->setProperty ("minor", plan.chords[(size_t) b].minor);
        chords.add (juce::var (c));
    }
    for (const auto& p : plan.parts)
    {
        auto* part = new juce::DynamicObject();
        part->setProperty ("role", roleName (p.role));
        parts.add (juce::var (part));
    }
    for (const auto& n : plan.context)
    {
        auto* c = new juce::DynamicObject();
        c->setProperty ("role", roleName (n.role));
        c->setProperty ("pitch", n.pitch);
        c->setProperty ("start", n.startBeats);
        c->setProperty ("length", n.lengthBeats);
        context.add (juce::var (c));
    }
    o->setProperty ("chords", chords);
    o->setProperty ("parts", parts);
    o->setProperty ("context", context);
    return juce::var (o);
}

void WorkerNotes::start (const Plan& plan, std::uint32_t seed, int number, std::function<void (const Progress&)> progress,
                         std::function<void (Take, juce::String)> done)
{
    auto fail = [done] (juce::String why) { juce::MessageManager::callAsync ([done, why] { done ({}, why); }); };
    juce::String why;
    if (! available (why))
        return fail ("The music model is " + why + ".");
    if (worker == nullptr)
    {
        worker = std::make_unique<WorkerProcess> (config);
        worker->onMessage = [this] (const juce::var& m) { handle (m); };
        if (deliverOverride)
            worker->deliver = deliverOverride;
    }
    if (const auto error = worker->start(); error.isNotEmpty())
        return fail (error);

    const auto id = "r" + juce::String (nextId++);
    jobs[id] = { plan, number, juce::Time::getMillisecondCounterHiRes() * 0.001, std::move (progress), std::move (done) };
    auto* m = new juce::DynamicObject();
    m->setProperty ("type", "generate");
    m->setProperty ("id", id);
    m->setProperty ("engine", engineName);   // only the engine it names
    m->setProperty ("plan", planToJson (plan, seed));
    if (! worker->send (juce::var (m)))
    {
        auto job = jobs[id];
        jobs.erase (id);
        juce::MessageManager::callAsync ([job] { job.done ({}, "Could not reach the worker."); });
    }
}

void WorkerNotes::cancel()
{
    for (const auto& [id, job] : jobs)
    {
        auto* m = new juce::DynamicObject();
        m->setProperty ("type", "cancel");
        m->setProperty ("id", id);
        if (worker != nullptr)
            worker->send (juce::var (m));
    }
    jobs.clear();   // a late answer is ignored
}

void WorkerNotes::handle (const juce::var& message)
{
    const auto id = message.getProperty ("id", {}).toString();
    const auto it = jobs.find (id);
    if (it == jobs.end())
        return;
    auto& job = it->second;
    const auto type = message.getProperty ("type", {}).toString();
    if (type == "progress")
    {
        Progress p;
        p.fraction = juce::jlimit (0.0, 1.0, (double) message.getProperty ("fraction", 0.0));
        p.what = message.getProperty ("what", {}).toString().substring (0, 40);
        const double elapsed = juce::Time::getMillisecondCounterHiRes() * 0.001 - job.startedAt;
        // A time left once there is enough to judge by.
        if (p.fraction >= 0.05 && elapsed >= 2.0)
            p.secondsLeft = elapsed * (1.0 - p.fraction) / p.fraction;
        if (job.progress)
            job.progress (p);
    }
    else if (type == "result" || type == "error" || type == "cancelled")
    {
        auto finished = std::move (job);
        jobs.erase (it);
        if (type == "cancelled")
            return;
        if (type == "error")
        {
            finished.done ({}, message.getProperty ("message", "The worker failed.").toString().substring (0, 300));
            return;
        }
        juce::StringArray notes;
        auto take = sanitize::take (message.getProperty ("answer", {}), finished.plan, finished.number, title(), notes);
        finished.done (take, take.parts.empty() ? juce::String ("The model wrote nothing usable.") : juce::String());
    }
}
} // namespace take::ai
