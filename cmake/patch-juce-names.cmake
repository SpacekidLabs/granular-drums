# Run by FetchContent (PATCH_COMMAND) inside JUCE's source folder.
# An output is named after the pads it carries, so its name changes while the plugin is open. JUCE
# has no way to rename a bus or to tell the host: this adds both, for VST3 (cmake/patch-clap-names.cmake
# does CLAP).
function(insert_before file marker old new)
    file(READ "${file}" text)
    string(FIND "${text}" "${marker}" done)
    if(done EQUAL -1)
        string(FIND "${text}" "${old}" at)
        if(at EQUAL -1)
            message(FATAL_ERROR "patch-juce-names: the line to patch is not in ${file} (JUCE changed?)")
        endif()
        string(REPLACE "${old}" "${new}${old}" text "${text}")
        file(WRITE "${file}" "${text}")
    endif()
endfunction()
set(modules "${CMAKE_CURRENT_SOURCE_DIR}/modules")
insert_before("${modules}/juce_audio_processors_headless/processors/juce_AudioProcessor.h" "void setName (const String& newName)"
    "        /** Get the default layout of this bus.\n"
    "        void setName (const String& newName) { name = newName; } // SpaceKidLabs, message thread\n\n")
insert_before("${modules}/juce_audio_processors_headless/processors/juce_AudioProcessorListener.h" "busNamesChanged"
    "        /** @see withLatencyChanged */\n"
    "        bool busNamesChanged          = false; // SpaceKidLabs\n")
insert_before("${modules}/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp" "busNamesChanged"
    "        if (inSetupProcessing)\n            flags &= Vst::kLatencyChanged;"
    "        if (details.busNamesChanged) // SpaceKidLabs\n            flags |= Vst::kIoTitlesChanged;\n\n")
