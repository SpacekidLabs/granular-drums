# Run by FetchContent (PATCH_COMMAND) inside JUCE's source folder.
# JUCE's AU read inValue without a null check in kAudioUnitProperty_ParameterStringFromValue.
# A null inValue asks for the text of the parameter's current value; the plugin crashed the host.
# Now a null inValue reads the current value. Same fix as the clap-wrapper patch in the Rust plugins.
set(file "${CMAKE_CURRENT_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_AU_1.mm")
file(READ "${file}" text)
set(old "const float value = (float) *(pv->inValue);")
set(new "const float value = pv->inValue != nullptr ? (float) *(pv->inValue) : param->getValue() * getMaximumParameterValue (param); // SpaceKidLabs: null inValue = current value")
string(FIND "${text}" "${new}" done)
if(done EQUAL -1)
    string(FIND "${text}" "${old}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "patch-juce-au: the line to patch is not in ${file} (JUCE changed?)")
    endif()
    string(REPLACE "${old}" "${new}" text "${text}")
    file(WRITE "${file}" "${text}")
endif()
