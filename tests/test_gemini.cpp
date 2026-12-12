#include <catch2/catch_test_macros.hpp>

#include "ai/Gemini.h"
#include "ai/Sanitize.h"
#include "core/Paths.h"
#include "core/Project.h"

using namespace take;
using namespace take::ai;

namespace
{
// A transport that records the request and answers with a canned response. No network.
struct FakeHttp : HttpTransport
{
    int calls = 0;
    juce::String url, body;
    juce::StringPairArray headers;
    HttpResponse reply;

    HttpResponse post (const juce::String& u, const juce::StringPairArray& h, const juce::String& b, int) override
    {
        ++calls;
        url = u;
        headers = h;
        body = b;
        return reply;
    }
};

gemini::Settings testSettings()
{
    gemini::Settings s;
    s.key = "TEST-KEY-1234567890";
    s.consented = true;
    return s;
}

juce::String completed (const juce::String& outputText)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("status", "completed");
    o->setProperty ("output_text", outputText);
    auto* usage = new juce::DynamicObject();
    usage->setProperty ("total_input_tokens", 1234);
    usage->setProperty ("total_output_tokens", 567);
    o->setProperty ("usage", juce::var (usage));
    return juce::JSON::toString (juce::var (o));
}

int countKey (const juce::var& v, const juce::String& key)
{
    int n = 0;
    if (auto* o = v.getDynamicObject())
        for (const auto& p : o->getProperties())
            n += (p.name.toString() == key ? 1 : 0) + countKey (p.value, key);
    if (auto* a = v.getArray())
        for (const auto& item : *a)
            n += countKey (item, key);
    return n;
}
} // namespace

TEST_CASE ("Gemini: the request follows the Interactions API, structured JSON, store false", "[gemini]")
{
    FakeHttp http;
    http.reply = { 200, completed (R"({"parts":[{"role":"bass","notes":[[40,0,1,100]]}]})"), {} };
    Project project;
    const auto plan = makePlan (project.state(), { Where::Kind::Bars, {}, 0, 4 }, WriteMode::NewVersion);
    const auto answer = gemini::ask (http, testSettings(), gemini::notesPrompt (plan, 1), gemini::notesSchema (plan));

    CHECK (answer.ok);
    CHECK (http.url == "https://generativelanguage.googleapis.com/v1beta/interactions");
    CHECK (http.headers["x-goog-api-key"] == "TEST-KEY-1234567890");
    CHECK (http.headers["Api-Revision"] == "2026-05-20");
    const auto body = juce::JSON::parse (http.body);
    CHECK ((bool) body.getProperty ("store", true) == false);
    CHECK (body.getProperty ("model", {}).toString() == "gemini-3.8-flash");
    CHECK (body.getProperty ("response_format", {}).getProperty ("mime_type", {}).toString() == "application/json");
    CHECK (body.getProperty ("response_format", {}).getProperty ("schema", {}).isObject());
    CHECK_FALSE (http.body.contains ("TEST-KEY"));          // the key goes in a header only
    CHECK (answer.tokens() == "1,234 tokens in, 567 out");

    juce::StringArray notes;
    const auto take = sanitize::take (answer.json, plan, 1, "Gemini", notes);
    REQUIRE (take.parts.size() == 1);
    CHECK (take.parts[0].notes.size() == 1);
}

TEST_CASE ("Gemini: no key or no consent means no request", "[gemini]")
{
    FakeHttp http;
    auto s = testSettings();
    s.key.clear();
    CHECK (gemini::ask (http, s, "x", {}).message.contains ("GEMINI_API_KEY"));
    s = testSettings();
    s.consented = false;
    CHECK_FALSE (gemini::ask (http, s, "x", {}).ok);
    CHECK (http.calls == 0);
    CHECK (gemini::whatIsSent (true).contains ("may bill"));
    CHECK (gemini::whatIsSent (true).contains ("No audio"));
}

TEST_CASE ("Gemini: Google's reason is passed on, and the key never shows in a message", "[gemini]")
{
    FakeHttp http;
    http.reply = { 400, R"({"error":{"code":400,"message":"API key TEST-KEY-1234567890 not valid","status":"INVALID_ARGUMENT"}})", {} };
    auto answer = gemini::ask (http, testSettings(), "x", {});
    CHECK_FALSE (answer.ok);
    CHECK (answer.message.contains ("not valid"));
    CHECK_FALSE (answer.message.contains ("TEST-KEY"));
    CHECK (answer.message.contains ("[key]"));

    http.reply = { 200, R"({"status":"failed","errors":[{"code":"safety","message":"Blocked for safety reasons."}]})", {} };
    answer = gemini::ask (http, testSettings(), "x", {});
    CHECK (answer.message == "Google did not answer (failed): Blocked for safety reasons.");

    http.reply = { 200, completed ("this is not json"), {} };
    CHECK (gemini::ask (http, testSettings(), "x", {}).message.contains ("not the JSON"));

    http.reply = { 0, {}, "TAKE could not reach Google. Is the computer online?" };
    CHECK (gemini::ask (http, testSettings(), "x", {}).message.contains ("online"));

    // The answer can also come as steps.
    http.reply = { 200, R"({"status":"completed","steps":[{"type":"model_output","content":[{"type":"text","text":"{\"ok\":1}"}]}]})", {} };
    CHECK (gemini::ask (http, testSettings(), "x", {}).ok);
}

TEST_CASE ("Gemini: the sound schema has no hard number limits; ranges are in the words", "[gemini]")
{
    const auto schema = gemini::soundSchema();
    CHECK (countKey (schema, "minimum") == 0);
    CHECK (countKey (schema, "maximum") == 0);
    const auto prompt = gemini::soundPrompt ("dark pad", *findFactorySound ("Warm Pad"));
    CHECK (prompt.contains ("cutoff (Cutoff, 20.000 to 20000.000 Hz"));
    CHECK (countKey (gemini::rackSchema(), "enum") == 1);
    CHECK (gemini::rackPrompt ("echo", 100.0).contains ("100.0 BPM"));
}

TEST_CASE ("Gemini settings come from online.json; tests never read the real key", "[gemini]")
{
    const auto file = paths::onlineConfigFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText (R"({"apiKey":"FILE-KEY","model":"gemini-3.6-flash; rm -rf"})");
    auto s = gemini::load (false);
    CHECK (s.key == "FILE-KEY");
    CHECK (s.model == "gemini-3.6-flashrm-rf");   // only safe characters
    CHECK_FALSE (s.consented);
    gemini::saveConsent();
    s = gemini::load (false);
    CHECK (s.consented);
    CHECK (s.key == "FILE-KEY");                   // the key is kept as it was
    file.deleteFile();
}
