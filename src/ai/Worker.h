#pragma once

#include "ai/Service.h"

#include <juce_core/juce_core.h>
#include <atomic>
#include <map>

// The Python worker (spec section 10): launched hidden; it prints TAKE_WORKER_PORT n; then JSON lines over
// 127.0.0.1. A Windows job object ends it if TAKE goes away, and it also exits when its stdin closes.
namespace take::ai
{
class WorkerProcess
{
public:
    struct Config
    {
        juce::File python;        // the model's environment (or any Python for the fake engine)
        juce::File workerDir;     // the folder holding take_worker
        juce::File modelDir;      // where setup_model.ps1 put the model
        bool fake = false;        // offer the fake engine (tests)
    };

    explicit WorkerProcess (Config config);
    ~WorkerProcess();

    // Starts the process and connects (waits up to `timeoutMs` for the port). Returns an error, or empty.
    juce::String start (int timeoutMs = 20000);
    bool isRunning() const;
    void stop();

    bool send (const juce::var& message);

    // Messages from the worker. By default delivered on the message thread; tests deliver them directly.
    std::function<void (const juce::var&)> onMessage;
    std::function<void (std::function<void()>)> deliver;

private:
    class Reader;
    Config config;
    void* process = nullptr;      // HANDLEs (Windows)
    void* job = nullptr;
    void* stdinWrite = nullptr;
    std::unique_ptr<juce::StreamingSocket> socket;
    std::unique_ptr<Reader> reader;
    juce::CriticalSection writeLock;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};

// The music model on this PC, through the worker. `engineName` is "model" (or "fake" in tests).
class WorkerNotes : public NotesEngine
{
public:
    WorkerNotes (WorkerProcess::Config config, juce::String engineName = "model");
    ~WorkerNotes() override;

    juce::String key() const override { return engineName == "model" ? "model" : engineName; }
    juce::String title() const override { return "Music model on this PC"; }
    bool available (juce::String& why) const override;
    double estimateSeconds (const Plan& plan) const override;
    void start (const Plan& plan, std::uint32_t seed, int number, std::function<void (const Progress&)> progress,
                std::function<void (Take, juce::String)> done) override;
    void cancel() override;

    WorkerProcess* process() { return worker.get(); }
    // Tests: deliver the worker's messages on its reader thread instead of the message thread.
    std::function<void (std::function<void()>)> deliverOverride;

    // The JSON the worker gets for a plan (tests check it).
    static juce::var planToJson (const Plan& plan, std::uint32_t seed);

    // Where the model and its environment live, and the worker's code next to Take.exe.
    static WorkerProcess::Config defaultConfig();

private:
    void handle (const juce::var& message);

    WorkerProcess::Config config;
    juce::String engineName;
    std::unique_ptr<WorkerProcess> worker;
    struct Job
    {
        Plan plan;
        int number = 1;
        double startedAt = 0.0;
        std::function<void (const Progress&)> progress;
        std::function<void (Take, juce::String)> done;
    };
    std::map<juce::String, Job> jobs;
    int nextId = 1;
};
} // namespace take::ai
