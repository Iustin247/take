#include "core/ProjectIO.h"
#include "core/Doc.h"
#include "core/Ids.h"
#include "core/Project.h"

#include <charconv>
#include <cmath>

namespace take::io
{
// ---- Writing ---------------------------------------------------------------------------------------

namespace
{
    // How many digits juce::JSON's number reader keeps for this text. It keeps 18, and it counts
    // zeros after the decimal point, so "0.000" followed by 17 digits loses the last ones.
    int digitsCountedByJuceReader (const std::string& text)
    {
        int count = 0;
        bool seenNonZero = false, afterPoint = false;
        for (char c : text)
        {
            if (c == 'e' || c == 'E')
                break;
            if (c == '.')
                afterPoint = true;
            else if (c >= '0' && c <= '9')
            {
                if (afterPoint || seenNonZero || c != '0')
                    ++count;
                if (c != '0')
                    seenNonZero = true;
            }
        }
        return count;
    }
} // namespace

juce::String formatDouble (double value)
{
    if (! std::isfinite (value))
        return "null";

    char buffer[64] {};
    auto result = std::to_chars (buffer, buffer + sizeof (buffer) - 1, value);   // shortest exact form
    std::string text (buffer, result.ptr);

    if (digitsCountedByJuceReader (text) > 17)
    {
        result = std::to_chars (buffer, buffer + sizeof (buffer) - 1, value, std::chars_format::scientific);
        text.assign (buffer, result.ptr);
    }

    if (text.find_first_of (".eE") == std::string::npos)
        text += ".0";   // keep it a double when read back

    return juce::String (text);
}

namespace
{
    void writeString (juce::MemoryOutputStream& out, const juce::String& s)
    {
        out << '"';
        for (auto p = s.getCharPointer(); ! p.isEmpty();)
        {
            const auto c = p.getAndAdvance();
            switch (c)
            {
                case '"':  out << "\\\""; break;
                case '\\': out << "\\\\"; break;
                case '\n': out << "\\n"; break;
                case '\r': out << "\\r"; break;
                case '\t': out << "\\t"; break;
                default:
                    if (c < 0x20)
                        out << "\\u" << juce::String::toHexString ((int) c).paddedLeft ('0', 4);
                    else
                        out << juce::String::charToString (c);
                    break;
            }
        }
        out << '"';
    }

    void writeValue (juce::MemoryOutputStream& out, const juce::var& v)
    {
        if (v.isBool())
            out << ((bool) v ? "true" : "false");
        else if (v.isInt())
            out << juce::String ((int) v);
        else if (v.isInt64())
            out << juce::String ((juce::int64) v);
        else if (v.isDouble())
            out << formatDouble ((double) v);
        else if (v.isString())
            writeString (out, v.toString());
        else if (const auto* array = v.getArray())
        {
            out << '[';
            for (int i = 0; i < array->size(); ++i)
            {
                if (i > 0)
                    out << ", ";
                writeValue (out, array->getReference (i));
            }
            out << ']';
        }
        else
            out << "null";   // void, objects, binary data and methods are not part of the document
    }

    void writeIndent (juce::MemoryOutputStream& out, int depth)
    {
        for (int i = 0; i < depth; ++i)
            out << "  ";
    }

    // Nodes without children stay on one line, so notes and points are compact and diff well.
    void writeNode (juce::MemoryOutputStream& out, const juce::ValueTree& node, int depth)
    {
        out << "{\"type\": ";
        writeString (out, node.getType().toString());

        if (node.getNumProperties() > 0)
        {
            out << ", \"props\": {";
            for (int i = 0; i < node.getNumProperties(); ++i)
            {
                const auto name = node.getPropertyName (i);
                if (i > 0)
                    out << ", ";
                writeString (out, name.toString());
                out << ": ";
                writeValue (out, node.getProperty (name));
            }
            out << '}';
        }

        if (node.getNumChildren() > 0)
        {
            out << ", \"children\": [\n";
            for (int i = 0; i < node.getNumChildren(); ++i)
            {
                writeIndent (out, depth + 1);
                writeNode (out, node.getChild (i), depth + 1);
                if (i + 1 < node.getNumChildren())
                    out << ',';
                out << '\n';
            }
            writeIndent (out, depth);
            out << ']';
        }

        out << '}';
    }
} // namespace

juce::String treeToJson (const juce::ValueTree& tree)
{
    juce::MemoryOutputStream out;
    writeNode (out, tree, 0);
    return out.toUTF8();
}

juce::String projectToJson (const juce::ValueTree& project)
{
    juce::MemoryOutputStream out;
    out << "{\n  \"format\": \"take\",\n  \"version\": " << formatVersion << ",\n  \"project\": ";
    writeNode (out, project, 1);
    out << "\n}\n";
    return out.toUTF8();
}

// ---- Reading ---------------------------------------------------------------------------------------

namespace
{
    bool isPlainValue (const juce::var& v)
    {
        return v.isBool() || v.isInt() || v.isInt64() || v.isDouble() || v.isString();
    }

    juce::ValueTree readNode (const juce::var& json, int depth, juce::String& error)
    {
        if (depth > 64)
        {
            error = "The project is nested too deeply.";
            return {};
        }

        auto* object = json.getDynamicObject();
        if (object == nullptr)
        {
            error = "A part of the project is not a JSON object.";
            return {};
        }

        const auto typeName = object->getProperty ("type").toString();
        if (typeName.isEmpty() || ! juce::Identifier::isValidIdentifier (typeName))
        {
            error = "A part of the project has no valid type.";
            return {};
        }

        juce::ValueTree node { juce::Identifier (typeName) };

        if (auto* props = object->getProperty ("props").getDynamicObject())
        {
            for (const auto& prop : props->getProperties())
            {
                if (! juce::Identifier::isValidIdentifier (prop.name.toString()))
                    continue;

                const auto& value = prop.value;
                if (isPlainValue (value))
                {
                    node.setProperty (prop.name, value, nullptr);
                }
                else if (const auto* array = value.getArray())
                {
                    juce::Array<juce::var> clean;
                    for (const auto& item : *array)
                        if (isPlainValue (item))
                            clean.add (item);
                    node.setProperty (prop.name, clean, nullptr);
                }
                // null and nested objects are dropped
            }
        }

        if (const auto* children = object->getProperty ("children").getArray())
        {
            for (const auto& child : *children)
            {
                auto childNode = readNode (child, depth + 1, error);
                if (error.isNotEmpty())
                    return {};
                node.appendChild (childNode, nullptr);
            }
        }

        return node;
    }

    // Drops audio file names that could point outside the audio folder.
    int removeUnsafeAssetNames (juce::ValueTree& project)
    {
        int removed = 0;
        for (auto asset : doc::container (project, ids::ASSETS))
        {
            if (asset.hasType (ids::ASSET) && asset.hasProperty (ids::file)
                && ! isSafeAssetFileName (asset.getProperty (ids::file).toString()))
            {
                asset.removeProperty (ids::file, nullptr);
                ++removed;
            }
        }
        return removed;
    }
} // namespace

juce::ValueTree projectFromJson (const juce::String& text, juce::String& error)
{
    error.clear();

    juce::var json;
    const auto parsed = juce::JSON::parse (text, json);
    if (parsed.failed())
    {
        error = "This is not a TAKE project (" + parsed.getErrorMessage() + ").";
        return {};
    }

    auto* root = json.getDynamicObject();
    if (root == nullptr || root->getProperty ("format").toString() != "take")
    {
        error = "This is not a TAKE project.";
        return {};
    }

    const auto& version = root->getProperty ("version");
    if (! (version.isInt() || version.isInt64()) || (int) version < 1)
    {
        error = "This project has no valid format version.";
        return {};
    }
    if ((int) version > formatVersion)
    {
        error = "This project was saved by a newer version of TAKE.";
        return {};
    }

    auto project = readNode (root->getProperty ("project"), 0, error);
    if (error.isNotEmpty())
        return {};

    if (! project.hasType (ids::PROJECT))
    {
        error = "This file does not contain a TAKE project.";
        return {};
    }

    doc::normalise (project);
    removeUnsafeAssetNames (project);
    return project;
}

// ---- Files -----------------------------------------------------------------------------------------

juce::File audioFolderFor (const juce::File& projectFile)
{
    return projectFile.getSiblingFile (projectFile.getFileNameWithoutExtension() + " Audio");
}

bool isSafeAssetFileName (const juce::String& name)
{
    if (name.isEmpty() || name.length() > 200)
        return false;
    if (name == "." || name == ".." || name.containsAnyOf ("/\\:"))
        return false;
    return juce::File::createLegalFileName (name) == name;
}

juce::Result saveProject (Project& project, const juce::File& file)
{
    if (file == juce::File())
        return juce::Result::fail ("No file was given.");

    const auto newAudio = audioFolderFor (file);
    if (! newAudio.isDirectory())
    {
        if (const auto made = newAudio.createDirectory(); made.failed())
            return juce::Result::fail ("Could not make the audio folder " + newAudio.getFullPathName() + ": " + made.getErrorMessage());
    }

    // Saving somewhere new: bring the project's audio along.
    const auto oldAudio = project.audioFolder();
    if (oldAudio.isDirectory() && oldAudio != newAudio)
    {
        for (const auto& asset : doc::container (project.state(), ids::ASSETS))
        {
            const auto name = asset.getProperty (ids::file).toString();
            if (! isSafeAssetFileName (name))
                continue;

            const auto from = oldAudio.getChildFile (name);
            const auto to = newAudio.getChildFile (name);
            if (from.existsAsFile() && ! to.existsAsFile() && ! from.copyFileTo (to))
                return juce::Result::fail ("Could not copy " + name + " into " + newAudio.getFullPathName() + ".");
        }
    }

    const auto json = projectToJson (project.state());

    juce::TemporaryFile temp (file);
    {
        juce::FileOutputStream out (temp.getFile());
        if (! out.openedOk())
            return juce::Result::fail ("Could not write " + file.getFullPathName() + ".");
        out.writeText (json, false, false, "\n");
        out.flush();
        if (out.getStatus().failed())
            return juce::Result::fail ("Could not write " + file.getFullPathName() + ": " + out.getStatus().getErrorMessage());
    }
    if (! temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Could not replace " + file.getFullPathName() + ".");

    project.setFile (file);
    project.setAudioFolder (newAudio);
    return juce::Result::ok();
}

LoadResult loadProject (const juce::File& file)
{
    LoadResult result;

    if (! file.existsAsFile())
    {
        result.error = "There is no file at " + file.getFullPathName() + ".";
        return result;
    }

    constexpr juce::int64 maxBytes = 512 * 1024 * 1024;
    if (file.getSize() > maxBytes)
    {
        result.error = "The project file is too large to be a TAKE project.";
        return result;
    }

    juce::String error;
    auto tree = projectFromJson (file.loadFileAsString(), error);
    if (error.isNotEmpty())
    {
        result.error = error;
        return result;
    }

    result.project = std::make_unique<Project> (tree);
    result.project->setFile (file);
    result.project->setAudioFolder (audioFolderFor (file));

    for (const auto& asset : doc::container (tree, ids::ASSETS))
    {
        const auto name = asset.getProperty (ids::file).toString();
        if (name.isEmpty())
            result.warnings.add ("An audio file in this project has an unusable name and was left out.");
        else if (! result.project->audioFolder().getChildFile (name).existsAsFile())
            result.warnings.add ("Missing audio: " + name);
    }

    return result;
}
} // namespace take::io
