#pragma once

#include "ai/Generate.h"

#include <map>
#include <memory>

// The engines behind generating (spec section 10), chosen in a "With" dropdown: the music model on this PC
// (notes), Gemini (notes and words), and the built-in rules, labelled "not AI" (notes and words). A request goes
// only to the engine it names.
namespace take::ai
{
struct Progress
{
    double fraction = -1.0;      // 0..1, or < 0 while there is not enough to judge by
    double secondsLeft = -1.0;   // < 0: unknown
    juce::String what;
};

class NotesEngine
{
public:
    virtual ~NotesEngine() = default;
    virtual juce::String key() const = 0;            // "model", "gemini", "builtin"
    virtual juce::String title() const = 0;          // "Music model on this PC"
    virtual bool available (juce::String& why) const = 0;
    virtual double estimateSeconds (const Plan& plan) const = 0;

    // One take. progress and done are called on the message thread; done exactly once (unless cancelled).
    virtual void start (const Plan& plan, std::uint32_t seed, int number,
                        std::function<void (const Progress&)> progress,
                        std::function<void (Take take, juce::String error)> done) = 0;
    virtual void cancel() = 0;
};

// The built-in composer, "not AI".
class BuiltInNotes : public NotesEngine
{
public:
    ~BuiltInNotes() override;
    juce::String key() const override { return "builtin"; }
    juce::String title() const override { return "Built in (not AI)"; }
    bool available (juce::String&) const override { return true; }
    double estimateSeconds (const Plan&) const override { return 1.0; }
    void start (const Plan&, std::uint32_t seed, int number, std::function<void (const Progress&)>,
                std::function<void (Take, juce::String)> done) override;
    void cancel() override { alive = std::make_shared<bool> (true); }

private:
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

class Service
{
public:
    Service();
    void add (std::unique_ptr<NotesEngine> engine);
    NotesEngine* notes (const juce::String& key) const;   // nullptr if unknown
    juce::StringArray noteKeys() const;                   // model, gemini, builtin (those registered)

private:
    std::map<juce::String, std::unique_ptr<NotesEngine>> engines;
};
} // namespace take::ai
