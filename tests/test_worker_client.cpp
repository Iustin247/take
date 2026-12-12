#include <catch2/catch_test_macros.hpp>

#include "ai/Sanitize.h"
#include "ai/Worker.h"
#include "core/Project.h"

using namespace take;
using namespace take::ai;

namespace
{
juce::File findPython()
{
    for (const auto* p : { "C:/Program Files/Python312/python.exe", "C:/Python312/python.exe" })
        if (juce::File (p).existsAsFile())
            return juce::File (p);
    return {};
}

WorkerProcess::Config fakeConfig()
{
    WorkerProcess::Config c;
    c.python = findPython();
    c.workerDir = juce::File (TAKE_WORKER_DIR);
    c.fake = true;
    return c;
}
} // namespace

TEST_CASE ("The worker starts hidden, says hello, and stops when TAKE lets go", "[worker]")
{
    if (! findPython().existsAsFile())
        SKIP ("No Python on this machine");
    WorkerProcess worker (fakeConfig());
    juce::WaitableEvent got;
    juce::var reply;
    worker.deliver = [] (std::function<void()> fn) { fn(); };
    worker.onMessage = [&] (const juce::var& m) { reply = m; got.signal(); };
    REQUIRE (worker.start().isEmpty());
    CHECK (worker.isRunning());
    auto* hello = new juce::DynamicObject();
    hello->setProperty ("type", "hello");
    REQUIRE (worker.send (juce::var (hello)));
    REQUIRE (got.wait (10000));
    CHECK (reply.getProperty ("type", {}).toString() == "hello");
    CHECK (reply.getProperty ("engines", {}).size() == 1);
    worker.stop();
    CHECK_FALSE (worker.isRunning());
}

TEST_CASE ("The music model engine: a take from the worker comes back sanitized", "[worker]")
{
    if (! findPython().existsAsFile())
        SKIP ("No Python on this machine");
    Project project;
    auto plan = makePlan (project.state(), { Where::Kind::Bars, {}, 0, 4 }, WriteMode::NewVersion);
    const auto json = WorkerNotes::planToJson (plan, 5);
    CHECK (json.getProperty ("parts", {}).size() == 4);
    CHECK (json.getProperty ("chords", {}).size() == 4);

    WorkerNotes engine (fakeConfig(), "fake");
    engine.deliverOverride = [] (std::function<void()> fn) { fn(); };
    juce::WaitableEvent done;
    Take result;
    juce::String error;
    int progressCalls = 0;
    engine.start (plan, 5, 1, [&] (const Progress&) { ++progressCalls; },
                  [&] (Take t, juce::String e) { result = std::move (t); error = e; done.signal(); });
    REQUIRE (done.wait (20000));
    CHECK (error.isEmpty());
    REQUIRE (result.parts.size() == 4);
    CHECK (progressCalls > 0);
    CHECK (result.engine == "Music model on this PC");
    for (const auto& part : result.parts)
        for (const auto& n : part.notes)
        {
            const auto [lo, hi] = sanitize::pitchRange (part.role);
            CHECK ((n.pitch >= lo && n.pitch <= hi));
            CHECK ((n.t >= 0 && n.t < 4 * 3840));
        }

    // Without its setup the music model says so, and no worker starts.
    WorkerProcess::Config missing;
    missing.modelDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("no-take-model");
    WorkerNotes model (missing);
    juce::String why;
    CHECK_FALSE (model.available (why));
    CHECK (why.contains ("0.75 GB"));
}
