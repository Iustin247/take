#include "ai/Gemini.h"
#include "ai/Sanitize.h"
#include "core/FxTable.h"
#include "core/Paths.h"

#include <juce_events/juce_events.h>

namespace take::ai
{
namespace
{
    class UrlTransport : public HttpTransport
    {
    public:
        HttpResponse post (const juce::String& url, const juce::StringPairArray& headers, const juce::String& body, int timeoutMs) override
        {
            HttpResponse r;
            juce::String headerText;
            for (const auto& k : headers.getAllKeys())
                headerText << k << ": " << headers[k] << "\r\n";
            int status = 0;
            auto stream = juce::URL (url).withPOSTData (body).createInputStream (
                juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                    .withExtraHeaders (headerText)
                    .withConnectionTimeoutMs (timeoutMs)
                    .withStatusCode (&status)
                    .withHttpRequestCmd ("POST"));
            if (stream == nullptr)
            {
                r.error = "TAKE could not reach Google. Is the computer online?";
                return r;
            }
            r.status = status;
            r.body = stream->readEntireStreamAsString();
            return r;
        }
    };

    juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> props)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [k, v] : props)
            o->setProperty (k, v);
        return juce::var (o);
    }

    juce::var arr (std::initializer_list<juce::var> items)
    {
        juce::Array<juce::var> a;
        for (const auto& i : items)
            a.add (i);
        return a;
    }
} // namespace

std::unique_ptr<HttpTransport> makeHttpsTransport()
{
    return std::make_unique<UrlTransport>();
}

namespace gemini
{
    Settings load (bool useEnvironment)
    {
        Settings s;
        const auto file = paths::onlineConfigFile();
        const auto json = juce::JSON::parse (file.loadFileAsString());
        if (useEnvironment)
            s.key = juce::SystemStats::getEnvironmentVariable ("GEMINI_API_KEY", {}).trim();
        if (s.key.isEmpty())
            s.key = json.getProperty ("apiKey", {}).toString().trim();
        if (const auto model = json.getProperty ("model", {}).toString().trim(); model.isNotEmpty() && model.length() < 64)
            s.model = model.retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789.-_");
        s.consented = json.getProperty ("consented", false);
        return s;
    }

    void saveConsent()
    {
        const auto file = paths::onlineConfigFile();
        auto json = juce::JSON::parse (file.loadFileAsString());
        if (! json.isObject())
            json = juce::var (new juce::DynamicObject());
        json.getDynamicObject()->setProperty ("consented", true);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (juce::JSON::toString (json));   // keeps the key as it was; never written anywhere else
    }

    juce::String whatIsSent (bool notes)
    {
        if (notes)
            return "TAKE will send Google your prompt and, for the bars you chose: the tempo, meter, key, the chords, the section names, "
                   "which parts to write and the notes already in those bars and the 8 before them. No audio, no file names, nothing else. "
                   "Google may bill your API key for each request.";
        return "TAKE will send Google your words and the current sound's settings (or the song's tempo, for plugins). No audio, no file names, "
               "nothing else. Google may bill your API key for each request.";
    }

    juce::String scrub (const juce::String& text, const juce::String& key)
    {
        if (key.length() < 4)
            return text;
        return text.replace (key, "[key]");
    }

    juce::String Answer::tokens() const
    {
        auto fmt = [] (int n) { return juce::String (n).length() > 3 ? juce::String (n / 1000) + "," + juce::String (n % 1000).paddedLeft ('0', 3) : juce::String (n); };
        return fmt (inputTokens) + " tokens in, " + fmt (outputTokens) + " out";
    }

    Answer ask (HttpTransport& http, const Settings& settings, const juce::String& prompt, const juce::var& schema, const juce::String& system)
    {
        Answer a;
        if (settings.key.isEmpty())
        {
            a.message = "Gemini needs an API key: set GEMINI_API_KEY, or put it in ~/.take/online.json as \"apiKey\".";
            return a;
        }
        if (! settings.consented)
        {
            a.message = "Gemini has not been allowed yet.";
            return a;
        }
        juce::StringPairArray headers;
        headers.set ("x-goog-api-key", settings.key);
        headers.set ("Content-Type", "application/json");
        headers.set ("Api-Revision", apiRevision);
        auto body = obj ({ { "model", settings.model },
                           { "input", prompt },
                           { "response_format", obj ({ { "type", "text" }, { "mime_type", "application/json" }, { "schema", schema } }) },
                           { "store", false } });
        if (system.isNotEmpty())
            body.getDynamicObject()->setProperty ("system_instruction", system);

        const auto response = http.post (endpoint, headers, juce::JSON::toString (body, true), 60000);
        if (response.status == 0)
        {
            a.message = scrub (response.error.isNotEmpty() ? response.error : juce::String ("No answer from Google."), settings.key);
            return a;
        }
        const auto json = juce::JSON::parse (response.body);
        if (auto usage = json.getProperty ("usage", {}); usage.isObject())
        {
            a.inputTokens = juce::jmax (0, (int) usage.getProperty ("total_input_tokens", 0));
            a.outputTokens = juce::jmax (0, (int) usage.getProperty ("total_output_tokens", 0));
        }
        if (response.status < 200 || response.status >= 300)
        {
            const auto reason = json.getProperty ("error", {}).getProperty ("message", {}).toString();
            a.message = scrub ("Google said no (" + juce::String (response.status) + ")" + (reason.isNotEmpty() ? ": " + reason.substring (0, 300) : juce::String (".")), settings.key);
            return a;
        }
        const auto status = json.getProperty ("status", "completed").toString();
        if (status == "failed" || status == "cancelled" || status == "incomplete")
        {
            juce::StringArray reasons;
            if (auto* errors = json.getProperty ("errors", {}).getArray())
                for (const auto& e : *errors)
                    reasons.add (e.getProperty ("message", {}).toString().substring (0, 200));
            // Google's reason, passed on.
            a.message = scrub ("Google did not answer (" + status + ")" + (reasons.isEmpty() ? juce::String (".") : ": " + reasons.joinIntoString ("; ")), settings.key);
            return a;
        }
        auto text = json.getProperty ("output_text", {}).toString();
        if (text.isEmpty())
            if (auto* steps = json.getProperty ("steps", {}).getArray())
                for (const auto& step : *steps)
                    if (step.getProperty ("type", {}).toString() == "model_output")
                        if (auto* content = step.getProperty ("content", {}).getArray())
                            for (const auto& c : *content)
                                text << c.getProperty ("text", {}).toString();
        a.json = juce::JSON::parse (text);
        if (! a.json.isObject())
        {
            a.message = "Gemini's answer was not the JSON TAKE asked for.";
            return a;
        }
        a.ok = true;
        return a;
    }

    juce::String notesPrompt (const Plan& plan, std::uint32_t seed)
    {
        juce::String p;
        p << "Write MIDI notes for a song section. Tempo " << juce::String (plan.bpm, 1) << " BPM, " << plan.beatsPerBar << " beats a bar, key "
          << juce::StringArray { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }[plan.keyRoot] << (plan.minor ? " minor" : " major") << ". ";
        p << "Write " << plan.numBars << " bars. Chords per bar: ";
        juce::StringArray chords;
        for (int b = plan.firstBar; b < plan.firstBar + plan.numBars && b < (int) plan.chords.size(); ++b)
            chords.add (juce::StringArray { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }[plan.chords[(size_t) b].root]
                        + (plan.chords[(size_t) b].minor ? "m" : ""));
        p << chords.joinIntoString (" ") << ". Sections: ";
        juce::StringArray secs;
        for (const auto& s : plan.sections)
            if (s.firstBar < plan.firstBar + plan.numBars && s.firstBar + s.numBars > plan.firstBar)
                secs.add (s.name + " from bar " + juce::String (s.firstBar - plan.firstBar + 1));
        p << secs.joinIntoString (", ") << ". Parts: ";
        juce::StringArray roles;
        for (const auto& part : plan.parts)
            roles.add (roleName (part.role));
        p << roles.joinIntoString (", ") << ". ";
        p << "Each note is [pitch, start, length, velocity]: MIDI pitch, start and length in beats from the first bar written (start 0 is its downbeat), "
             "velocity 1 to 127. Bass stays between MIDI 28 and 60, keys 36 to 96, pad 36 to 84, lead 48 to 100; drums use 36 kick, 38 snare, "
             "42 closed hat, 46 open hat, 49 crash. Intro and outro have no drums or lead. ";
        if (! plan.context.empty())
            p << "There are already " << (int) plan.context.size() << " notes around these bars; fit with them. ";
        if (plan.prompt.isNotEmpty())
            p << "The musician asks: \"" << plan.prompt.substring (0, 400) << "\". ";
        p << "Variation " << (int) (seed % 1000) << ".";
        return p;
    }

    juce::var notesSchema (const Plan& plan)
    {
        juce::Array<juce::var> roles;
        for (const auto& part : plan.parts)
            roles.add (roleName (part.role));
        const auto note = obj ({ { "type", "array" }, { "items", obj ({ { "type", "number" } }) }, { "minItems", 3 }, { "maxItems", 4 } });
        const auto part = obj ({ { "type", "object" },
                                 { "properties", obj ({ { "role", obj ({ { "type", "string" }, { "enum", roles } }) },
                                                        { "notes", obj ({ { "type", "array" }, { "items", note } }) } }) },
                                 { "required", arr ({ "role", "notes" }) } });
        return obj ({ { "type", "object" },
                      { "properties", obj ({ { "parts", obj ({ { "type", "array" }, { "items", part } }) } }) },
                      { "required", arr ({ "parts" }) } });
    }

    juce::String soundPrompt (const juce::String& words, const Patch& current)
    {
        // Ranges in words, not schema limits: a schema with ~45 hard limits is rejected ("too many states").
        juce::String p = "Design a synth sound for TAKE's two-layer synth from these words: \"" + words.substring (0, 300) + "\". "
                         "Answer with two different ideas, each a name and the parameters that should change from the current sound. Parameters and their ranges: ";
        juce::StringArray list;
        for (int i = 0; i < pp::count; ++i)
        {
            const auto& info = paramInfo (i);
            list.add (juce::String (info.key) + " (" + info.label + ", " + juce::String (info.minValue, 3) + " to " + juce::String (info.maxValue, 3)
                      + (juce::String (info.unit).isNotEmpty() ? " " + juce::String (info.unit) : juce::String()) + ", now " + juce::String (current[i], 3) + ")");
        }
        return p + list.joinIntoString ("; ") + ". Waves: 0 sine, 1 triangle, 2 saw, 3 square, 4 noise, 5 felt.";
    }

    juce::var soundSchema()
    {
        const auto idea = obj ({ { "type", "object" },
                                 { "properties", obj ({ { "name", obj ({ { "type", "string" } }) },
                                                        { "params", obj ({ { "type", "object" }, { "additionalProperties", obj ({ { "type", "number" } }) } }) } }) },
                                 { "required", arr ({ "name", "params" }) } });
        return obj ({ { "type", "object" },
                      { "properties", obj ({ { "ideas", obj ({ { "type", "array" }, { "items", idea }, { "minItems", 2 }, { "maxItems", 2 } }) } }) },
                      { "required", arr ({ "ideas" }) } });
    }

    juce::String rackPrompt (const juce::String& words, double bpm)
    {
        juce::String p = "Build an effect rack for TAKE from these words: \"" + words.substring (0, 300) + "\". The song is at " + juce::String (bpm, 1)
                       + " BPM: make echo times follow it. Up to 4 effects, each with up to 3 parameters in this order: ";
        juce::StringArray list;
        for (int i = 0; i < (int) Fx::count; ++i)
        {
            const auto& info = fxInfo ((Fx) i);
            juce::StringArray params;
            for (int k = 0; k < info.numParams; ++k)
                params.add (juce::String (info.params[(size_t) k].name) + " " + juce::String (info.params[(size_t) k].minValue, 2) + " to "
                            + juce::String (info.params[(size_t) k].maxValue, 2));
            list.add (juce::String (info.key) + " (" + params.joinIntoString (", ") + ")");
        }
        return p + list.joinIntoString ("; ") + ". Up to 3 macros, each moving device parameters (device and param are 0-based indexes) from one value to another. "
                   "Say why in one sentence.";
    }

    juce::var rackSchema()
    {
        juce::Array<juce::var> keys;
        for (int i = 0; i < (int) Fx::count; ++i)
            keys.add (fxInfo ((Fx) i).key);
        const auto device = obj ({ { "type", "object" },
                                   { "properties", obj ({ { "fx", obj ({ { "type", "string" }, { "enum", keys } }) },
                                                          { "params", obj ({ { "type", "array" }, { "items", obj ({ { "type", "number" } }) }, { "maxItems", 3 } }) } }) },
                                   { "required", arr ({ "fx", "params" }) } });
        const auto move = obj ({ { "type", "object" },
                                 { "properties", obj ({ { "device", obj ({ { "type", "integer" } }) }, { "param", obj ({ { "type", "integer" } }) },
                                                        { "from", obj ({ { "type", "number" } }) }, { "to", obj ({ { "type", "number" } }) } }) } });
        const auto macro = obj ({ { "type", "object" },
                                  { "properties", obj ({ { "name", obj ({ { "type", "string" } }) },
                                                         { "moves", obj ({ { "type", "array" }, { "items", move } }) } }) } });
        return obj ({ { "type", "object" },
                      { "properties", obj ({ { "name", obj ({ { "type", "string" } }) }, { "why", obj ({ { "type", "string" } }) },
                                             { "devices", obj ({ { "type", "array" }, { "items", device }, { "maxItems", 4 } }) },
                                             { "macros", obj ({ { "type", "array" }, { "items", macro }, { "maxItems", 3 } }) } }) },
                      { "required", arr ({ "name", "devices" }) } });
    }
} // namespace gemini

// ---- Gemini as a notes engine ------------------------------------------------------------------------------------

GeminiNotes::GeminiNotes (std::function<std::unique_ptr<HttpTransport>()> make) : makeTransport (std::move (make)) {}

GeminiNotes::~GeminiNotes()
{
    alive->store (false);
    pool.removeAllJobs (true, 70000);
}

bool GeminiNotes::available (juce::String& why) const
{
    if (gemini::load().key.isEmpty())
    {
        why = "no key: set GEMINI_API_KEY";
        return false;
    }
    return true;
}

void GeminiNotes::start (const Plan& plan, std::uint32_t seed, int number, std::function<void (const Progress&)> progress,
                         std::function<void (Take, juce::String)> done)
{
    auto token = alive;
    auto transport = std::shared_ptr<HttpTransport> (makeTransport());
    const auto settings = gemini::load();
    auto* self = this;
    if (progress)
        progress ({ -1.0, -1.0, "asking Gemini" });
    pool.addJob ([token, transport, settings, plan, seed, number, done, self]
    {
        auto answer = gemini::ask (*transport, settings, gemini::notesPrompt (plan, seed), gemini::notesSchema (plan),
                                   "You write MIDI parts for a music studio. Answer only with the JSON asked for.");
        juce::StringArray notes;
        Take take;
        juce::String error = answer.message;
        if (answer.ok)
        {
            take = sanitize::take (answer.json, plan, number, "Gemini", notes);
            if (take.parts.empty())
                error = "Gemini's answer had no usable notes.";
        }
        const auto tokens = answer.tokens();
        juce::MessageManager::callAsync ([token, self, take, error, tokens, done]
        {
            if (! token->load())
                return;
            self->tokens = tokens;
            done (take, error);
        });
    });
}

void GeminiNotes::cancel()
{
    alive->store (false);
    alive = std::make_shared<std::atomic<bool>> (true);
}
} // namespace take::ai
