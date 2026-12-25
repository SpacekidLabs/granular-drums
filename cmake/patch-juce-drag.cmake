# Run by FetchContent (PATCH_COMMAND) inside JUCE's source folder.
# On macOS a drag that starts in a JUCE window offers only a copy, and macOS takes even that away
# while Cmd is held: the drop is refused. Live puts files on a track each only with Cmd held, so
# the drag now keeps its offer whatever keys are down.
set(file "${CMAKE_CURRENT_SOURCE_DIR}/modules/juce_gui_basics/native/juce_Windowing_mac.mm")
file(READ "${file}" text)
set(old "        addMethod (@selector (draggingSession:endedAtPoint:operation:),")
set(new "        addMethod (@selector (ignoreModifierKeysForDraggingSession:), [] (id, SEL, NSDraggingSession*) -> BOOL { return YES; }); // SpaceKidLabs: Cmd-drag to Live\n\n")
string(FIND "${text}" "ignoreModifierKeysForDraggingSession" done)
if(done EQUAL -1)
    string(FIND "${text}" "${old}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "patch-juce-drag: the line to patch is not in ${file} (JUCE changed?)")
    endif()
    string(REPLACE "${old}" "${new}${old}" text "${text}")
    file(WRITE "${file}" "${text}")
endif()
