#pragma once

#include "ai/PluginAdvisor.h"
#include "ai/Service.h"
#include "core/Patch.h"

// Gemini, online (spec section 10): the Interactions API over plain HTTPS, structured JSON output, store: false.
// The key comes from GEMINI_API_KEY or ~/.take/online.json; it is never shown, logged or put in an error.
// Before the first use TAKE says exactly what is sent and that the key may be billed. Token counts are shown;
// Google's reason is passed on when it refuses. Every answer goes through the sanitizer.
namespace take::ai
{
struct HttpResponse
{
    int status = 0;          // 0: no answer (network)
    juce::String body;
    juce::String error;      // the transport's own problem, if any
};

class HttpTransport
{
public:
    virtual ~HttpTransport() = default;
    virtual HttpResponse post (const juce::String& url, const juce::StringPairArray& headers, const juce::String& body, int timeoutMs) = 0;
};

// The real one, over juce::URL (HTTPS).
std::unique_ptr<HttpTransport> makeHttpsTransport();

namespace gemini
{
    inline constexpr const char* endpoint = "https://generativelanguage.googleapis.com/v1beta/interactions";
    inline constexpr const char* apiRevision = "2026-05-20";
    inline constexpr const char* defaultModel = "gemini-3.8-flash";

    struct Settings
    {
        juce::String key;        // never shown or logged
        juce::String model = defaultModel;
        bool consented = false;  // the user has seen what is sent and that the key may be billed
    };
    // From GEMINI_API_KEY (first) or ~/.take/online.json {"apiKey", "model", "consented"}.
    Settings load (bool useEnvironment = true);   // tests pass false: they never read a real key
    void saveConsent();

    // What is sent, in plain words, for the first-use question.
    juce::String whatIsSent (bool notes);

    struct Answer
    {
        bool ok = false;
        juce::var json;                    // the structured answer
        juce::String message;              // what went wrong (Google's reason if it refused), never the key
        int inputTokens = 0, outputTokens = 0;
        juce::String tokens() const;       // "1,234 tokens in, 567 out"
    };

    // One request: the prompt and a JSON schema for the answer. Blocking: call it off the message thread.
    Answer ask (HttpTransport& http, const Settings& settings, const juce::String& prompt, const juce::var& schema,
                const juce::String& systemInstruction = {});

    // Removes the key from any text before it is shown.
    juce::String scrub (const juce::String& text, const juce::String& key);

    // The prompts and schemas for each kind of request.
    juce::String notesPrompt (const Plan& plan, std::uint32_t seed);
    juce::var notesSchema (const Plan& plan);
    juce::String soundPrompt (const juce::String& words, const Patch& current);
    juce::var soundSchema();
    juce::String rackPrompt (const juce::String& words, double bpm);
    juce::var rackSchema();
} // namespace gemini

// Gemini as a notes engine (one request per take, off the message thread).
class GeminiNotes : public NotesEngine
{
public:
    explicit GeminiNotes (std::function<std::unique_ptr<HttpTransport>()> makeTransport = makeHttpsTransport);
    ~GeminiNotes() override;
    juce::String key() const override { return "gemini"; }
    juce::String title() const override { return "Gemini (online)"; }
    bool available (juce::String& why) const override;
    double estimateSeconds (const Plan&) const override { return 12.0; }
    void start (const Plan& plan, std::uint32_t seed, int number, std::function<void (const Progress&)> progress,
                std::function<void (Take, juce::String)> done) override;
    void cancel() override;
    juce::String lastTokens() const { return tokens; }

private:
    std::function<std::unique_ptr<HttpTransport>()> makeTransport;
    juce::ThreadPool pool { 1 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    juce::String tokens;
};
} // namespace take::ai
