#include "Macros.h"
#include "../UndoStep.h"

#include <set>

namespace Aerion
{
    Macro Macro::create (const juce::String& name)
    {
        return { "macro." + juce::Uuid().toString().substring (0, 12), name, {} };
    }

    namespace Macros
    {
        static const char* const settingsKey = "macros";

        bool canBeStep (const juce::String& id)
        {
            for (auto* prefix : { "macro.", "gesture.", "file.", "help.", "app." })
                if (id.startsWith (prefix)) return false;

            static const std::set<juce::String> no {
                "edit.undo", "edit.redo", "edit.macros",
                "transport.metronomeSettings",
                "clip.detectTempo", "clip.detectKey", "clip.detectChords", "clip.convertToMidi", "clip.separateStems", "clip.breakDown",
                "clip.setGain", "clip.setPitch", "clip.setSpeed", "clip.editPitch", "clip.correctPitch", "chord.toMidi",
                "audio.rescanPlugins", "audio.midiMappings", "audio.controlSurfaces", "audio.timecodeSync", "audio.refractModels",
                "view.saveWorkspace", "view.resetWorkspace", "view.editTheme", "view.customise", "view.behaviour",
                "view.workspacePresets", "view.exportWorkspace", "view.importWorkspace",
                "track.freeze", "track.saveTemplate", "track.showTemplates" };
            if (no.count (id) > 0) return false;

            for (auto& a : AerionActionCatalog::actions())
                if (a.id == id) return a.rebindable;
            return false;
        }

        juce::String nameOf (const juce::String& id)
        {
            for (auto& a : AerionActionCatalog::actions())
                if (a.id == id) return a.name;
            return id;
        }

        std::unique_ptr<juce::XmlElement> toXml (const MacroList& list)
        {
            auto xml = std::make_unique<juce::XmlElement> ("aerionMacros");
            xml->setAttribute ("version", 1);
            for (auto& m : list)
            {
                auto* e = xml->createNewChildElement ("macro");
                e->setAttribute ("id", m.id);
                e->setAttribute ("name", m.name);
                for (auto& s : m.steps)
                    e->createNewChildElement ("step")->setAttribute ("action", s);
            }
            return xml;
        }

        std::optional<MacroList> fromXml (const juce::XmlElement& xml, juce::StringArray* dropped)
        {
            if (! xml.hasTagName ("aerionMacros"))
                return {};
            MacroList list;
            std::set<juce::String> ids;
            for (auto* e : xml.getChildWithTagNameIterator ("macro"))
            {
                if ((int) list.size() >= maxMacros) break;
                Macro m { e->getStringAttribute ("id"), e->getStringAttribute ("name").trim().substring (0, 60), {} };
                if (! m.id.startsWith ("macro.") || m.id.length() > 40 || ! m.id.substring (6).containsOnly ("0123456789abcdef")
                     || m.id.length() < 10 || ! ids.insert (m.id).second)
                    m.id = Macro::create ({}).id;
                if (m.name.isEmpty()) m.name = "Macro";
                for (auto* s : e->getChildWithTagNameIterator ("step"))
                {
                    const auto action = s->getStringAttribute ("action");
                    if (m.steps.size() < maxSteps && canBeStep (action)) m.steps.add (action);
                    else if (dropped != nullptr)                         dropped->addIfNotAlreadyThere (action.substring (0, 60));
                }
                list.push_back (std::move (m));
            }
            return list;
        }

        void publish (const MacroList& list)
        {
            auto& listed = AerionActionCatalog::macros();
            listed.clear();
            for (auto& m : list)
                listed.push_back ({ m.id, "Macros", m.name, "", true, "" });
            ActionRegistry::catalogueChanged();
        }

        MacroList load (juce::PropertiesFile* settings)
        {
            MacroList list;
            if (settings != nullptr)
                if (const auto xml = settings->getXmlValue (settingsKey))
                    list = fromXml (*xml).value_or (MacroList {});
            publish (list);
            return list;
        }

        void save (const MacroList& list, juce::PropertiesFile* settings)
        {
            if (settings != nullptr)
                settings->setValue (settingsKey, toXml (list).get());
            publish (list);
        }

        void merge (MacroList& into, const MacroList& from)
        {
            for (auto& m : from)
            {
                const auto it = std::find_if (into.begin(), into.end(), [&] (auto& other) { return other.id == m.id; });
                if (it != into.end())                       *it = m;
                else if ((int) into.size() < maxMacros)     into.push_back (m);
            }
        }

        Outcome run (const Macro& macro, const ActionRegistry& registry, juce::UndoManager& um)
        {
            const auto steps = macro.steps;   // a copy: a step may change anything
            UndoStep::begin (um, macro.name);
            Outcome outcome;
            {
                const UndoStep::Hold oneStep;
                for (int i = 0; i < steps.size(); ++i)
                    if (! canBeStep (steps[i]) || ! registry.perform (steps[i]))
                    {
                        outcome = { i, nameOf (steps[i]) };
                        break;
                    }
            }
            UndoStep::begin (um);   // what follows is not part of it
            return outcome;
        }
    }
}
