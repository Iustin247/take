#include <catch2/catch_test_macros.hpp>

#include "TestUtil.h"
#include "ui/Commands.h"
#include "ui/Session.h"

using namespace take;
using namespace take::ui;

namespace
{
Session::Options headless()
{
    Session::Options o;
    o.openAudioDevice = false;
    o.openMidi = false;   // tests never touch real MIDI devices
    o.usePrefs = false;
    return o;
}
} // namespace

TEST_CASE ("Stopping keeps the playhead where it stopped, even before the audio thread has caught up", "[session]")
{
    // Found by the self-test: with no audio running after Stop, the playhead used to follow the stale engine.
    Session session (headless());
    session.setPlayhead (0);
    session.play();
    session.pumpAudio (48000);   // 1 s at 120 BPM = 1920 ticks
    const Tick atStop = session.playhead();
    CHECK (atStop == 1920);

    session.stop();
    CHECK (! session.isPlaying());
    CHECK (session.playhead() == atStop);

    session.setPlayhead (960);   // no audio processed since
    CHECK (session.playhead() == 960);
}

TEST_CASE ("Play starts from the playhead", "[session]")
{
    Session session (headless());
    session.setPlayhead (3840);
    session.play();
    CHECK (session.isPlaying());
    session.pumpAudio (24000);
    CHECK (session.playhead() == 3840 + 960);
    session.togglePlay();
    CHECK (! session.isPlaying());
}

TEST_CASE ("Edits mark the song as edited and rebuild what plays", "[session]")
{
    Session session (headless());
    CHECK (! session.isDirty());
    session.project().beginGesture();
    doc::addTrack (session.project(), TrackKind::Midi, Family::Keys, "Keys");
    CHECK (session.isDirty());

    test::TempDir temp;
    REQUIRE (session.saveAs (temp.dir.getChildFile ("Song.take")).wasOk());
    CHECK (! session.isDirty());
    CHECK (session.title() == "Song");
}

TEST_CASE ("The command registry: shortcuts, tooltips, search, enabled state", "[commands]")
{
    CommandRegistry reg;
    int ran = 0;
    bool allowed = true;

    Command play;
    play.id = "transport.play";
    play.name = "Play or stop";
    play.menu = "Transport";
    play.keys = { key (juce::KeyPress::spaceKey) };
    play.run = [&ran] { ++ran; };
    reg.add (play);

    Command undo;
    undo.id = "edit.undo";
    undo.name = "Undo";
    undo.menu = "Edit";
    undo.keys = { key ('Z', ctrl()) };
    undo.run = [&ran] { ran += 10; };
    undo.enabled = [&allowed] { return allowed; };
    reg.add (undo);

    CHECK (reg.tooltip ("transport.play") == "Play or stop (Space)");
    CHECK (reg.shortcutText ("edit.undo") == "Ctrl+Z");
    CHECK (CommandRegistry::describe (key (juce::KeyPress::leftKey, ctrlShift())) == "Ctrl+Shift+Left");

    CHECK (reg.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK (ran == 1);
    CHECK (reg.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0)));
    CHECK (ran == 11);
    CHECK (! reg.keyPressed (juce::KeyPress ('x')));

    allowed = false;
    CHECK (! reg.run ("edit.undo"));
    CHECK (ran == 11);

    const auto found = reg.search ("pla");
    REQUIRE (found.size() == 1);
    CHECK (found[0]->id == "transport.play");
    CHECK (reg.search ("").size() == 2);
}
