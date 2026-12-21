# UserTextStyleGuard -- the words Aestra shows its user are written one way.
#
# The owner's 21 Dec 2026 request: "we lie about shortcuts somewhere; the text has
# em dashes and inconsistent writing; make it consistent". The shortcut half was
# fixed by hand (a tooltip that said "Mute Track (M)" for a key that adds a marker,
# a menu that said "Del" next to a "Delete" row). This guard is the half that stops
# the drift from coming back. It is a textual tripwire over Source/ and AestraUI/:
#
#   (a) NO EM DASH in a string literal. Spelled out (U+2014), as "\xE2\x80\x94", or
#       as "—". Use a colon, a comma, a full stop or " \xC2\xB7 " (the middle dot)
#       instead. Comment lines and log calls are ignored, including the continuation
#       lines of a log call that runs over several lines: a log is for us, not the user.
#       A lone en dash standing for "no value" is fine.
#
#   (b) EVERY KEY NAME IS SPELLED ONE WAY. A tooltip's trailing "(Key)" is drawn as a
#       key badge (NUIComponent::splitTooltipShortcut), and a context-menu row's
#       shortcut column is typed text. Both must be made of the canonical names:
#
#         Ctrl Shift Alt Space Tab Esc Enter Delete Backspace Home End Up Down Left Right
#         F1..F12, single capital letters and digits; chords joined by "+", no spaces
#         (Ctrl+Shift+G); in a shortcut column, alternatives in full with " / "
#         (Ctrl+Z / Ctrl+Y); mouse: Click Double-click Right-click Drag Right-drag Wheel,
#         combined as Alt+Click, Ctrl+Drag, Ctrl+Wheel.
#
#       Checked: a string literal that ends in a parenthesised group which LOOKS like a
#       key ("(Del)", "(Ctrl + Z)", "(m)", "(Shift-Tab)"), the shortcut argument of
#       setShortcut("..."), and the second literal of keyed(...) / addAction(...) menu
#       rows. An ordinary parenthetical ("(default)", "(Triad)") is not a key and is left
#       alone.
#
# Contract limits (deliberate): a literal text scan. It cannot see a string assembled at
# run time, a key written in prose ("press Del"), or a hint line; those are held by review
# and by the table in the PR that introduced this guard. A wrong-but-canonical claim ("(M)"
# on a control whose key is something else) is a behaviour question, not a spelling one.
#
# Required -D args:
#   REPO_ROOT  absolute path to the repository root

if(NOT REPO_ROOT)
    message(FATAL_ERROR "REPO_ROOT must be provided")
endif()

set(scan_dirs Source AestraUI)

# Bytes of U+2014 (EM DASH), built rather than typed so this file stays plain ASCII.
string(ASCII 226 128 148 EM)
# The key symbols the app must not use: shift, command, option.
string(ASCII 226 135 167 SYM_SHIFT)
string(ASCII 226 140 152 SYM_CMD)
string(ASCII 226 140 165 SYM_OPT)
# Placeholders: list-splitting a file's lines must not be confused by ; [ ] in the code.
string(ASCII 1 SEMI)
string(ASCII 2 LBRACK)
string(ASCII 3 RBRACK)

# --- canonical vocabulary --------------------------------------------------------------
set(key_words "Ctrl|Shift|Alt|Space|Tab|Esc|Enter|Delete|Backspace|Home|End|Up|Down|Left|Right")
set(mouse_words "Click|Double-click|Right-click|Drag|Right-drag|Wheel")
set(fkeys "F1|F2|F3|F4|F5|F6|F7|F8|F9|F10|F11|F12")
# One chord: modifiers joined by "+", then the key (a letter, a digit, a name, an F-key, a mouse word).
set(chord_re "^((Ctrl|Shift|Alt)[+])*([A-Z0-9]|${fkeys}|${key_words}|${mouse_words})$")

# A parenthesised group reads as "a key" when EVERY word in it is a key word, a letter, a digit or an
# F-number, in any spelling people reach for: "(Ctrl + Z)", "(Del)", "(Shift-Tab)", "(m)". Prose
# ("(via Command)", "(the same as dragging its right edge)") has a word that is not a key, so it is left alone.
set(keyish_word_re
    "^(ctrl|control|shift|alt|cmd|command|opt|option|space|spacebar|tab|esc|escape|enter|return|del|delete|backspace|home|end|pgup|pgdn|up|down|left|right|click|drag|wheel|scroll|doubleclick|rightclick|rightdrag)$")
set(keyish_single_re "^([a-z]|[0-9]|f[0-9]+)$")

function(is_canonical_chord text out_var)
    # "A / B": every alternative must itself be a canonical chord.
    string(REPLACE " / " ";" alts "${text}")
    set(ok TRUE)
    # foreach() drops empty list items, so "Ctrl+S / " and " / Ctrl+S" would pass: refuse them up front.
    if(text MATCHES "^ */| /$|^ / | / $|/ */ *$|^ */ ")
        set(ok FALSE)
    endif()
    set(any_modified FALSE)
    foreach(alt ${alts})
        if(NOT alt MATCHES "${chord_re}")
            set(ok FALSE)
        endif()
        if(alt MATCHES "[+]")
            set(any_modified TRUE)
        endif()
    endforeach()
    # "Ctrl+Z / Y" is two alternatives, the second without its modifier: spell it "Ctrl+Z / Ctrl+Y".
    list(LENGTH alts n_alts)
    if(n_alts GREATER 1 AND any_modified)
        foreach(alt ${alts})
            if(alt MATCHES "^[A-Z0-9]$")
                set(ok FALSE)
            endif()
        endforeach()
    endif()
    set(${out_var} ${ok} PARENT_SCOPE)
endfunction()

# Does the text inside "( )" look like a key at all?
function(looks_like_key text out_var)
    set(is_key FALSE)
    if(text MATCHES "${SYM_SHIFT}|${SYM_CMD}|${SYM_OPT}")
        set(is_key TRUE)                      # the key symbols
    else()
        string(TOLOWER "${text}" lower)
        string(REPLACE "double-click" "doubleclick" lower "${lower}")
        string(REPLACE "right-click" "rightclick" lower "${lower}")
        string(REPLACE "right-drag" "rightdrag" lower "${lower}")
        string(REGEX REPLACE "[+/ ,-]+" ";" words "${lower}")
        set(is_key TRUE)
        set(n_words 0)
        set(has_named FALSE)
        foreach(w ${words})
            math(EXPR n_words "${n_words} + 1")
            if(w MATCHES "${keyish_word_re}")
                set(has_named TRUE)
            elseif(NOT w MATCHES "${keyish_single_re}")
                set(is_key FALSE)
            endif()
        endforeach()
        # A lone letter, digit or F-number is a key ("(M)", "(4)", "(F6)"); several letters or digits joined
        # by a slash are a fraction or a range ("(1/64)"), so they need a named key beside them.
        if(n_words EQUAL 0 OR (n_words GREATER 1 AND NOT has_named))
            set(is_key FALSE)
        endif()
    endif()
    set(${out_var} ${is_key} PARENT_SCOPE)
endfunction()

# The first @needle@ in @text@ that is not inside a string literal, or -1. A backslash escapes the next character,
# so a \" inside a literal does not close it.
function(find_outside_strings text needle out_var)
    string(LENGTH "${text}" len)
    string(LENGTH "${needle}" nlen)
    set(i 0)
    set(in_string FALSE)
    set(escaped FALSE)
    set(found -1)
    while(i LESS len)
        string(SUBSTRING "${text}" ${i} 1 ch)
        if(in_string)
            if(escaped)
                set(escaped FALSE)
            elseif(ch STREQUAL "\\")
                set(escaped TRUE)
            elseif(ch STREQUAL "\"")
                set(in_string FALSE)
            endif()
        elseif(ch STREQUAL "\"")
            set(in_string TRUE)
        else()
            string(SUBSTRING "${text}" ${i} ${nlen} chunk)
            if(chunk STREQUAL needle)
                set(found ${i})
                break()
            endif()
        endif()
        math(EXPR i "${i} + 1")
    endwhile()
    set(${out_var} ${found} PARENT_SCOPE)
endfunction()

set(violations "")

foreach(dir ${scan_dirs})
    if(NOT EXISTS "${REPO_ROOT}/${dir}")
        continue()
    endif()
    file(GLOB_RECURSE files
        "${REPO_ROOT}/${dir}/*.h"
        "${REPO_ROOT}/${dir}/*.hpp"
        "${REPO_ROOT}/${dir}/*.cpp"
        "${REPO_ROOT}/${dir}/*.mm")
    foreach(f ${files})
        if(f MATCHES "/External/")
            continue()
        endif()
        file(READ "${f}" contents)
        string(REPLACE "${REPO_ROOT}/" "" rel "${f}")

        # Reduce the file to its CODE: no comment lines, no trailing "// note", no log statements (a log is for us,
        # not the user; a multi-line log call is skipped to its ';' and checking resumes after it). What is inside a
        # string literal is never code: a "//", ";" or "Log::" in user text is text, and an escaped \" does not close
        # a literal.
        set(string_literal_re "\"([^\"\\\\]|\\\\.)*\"")
        string(REPLACE ";" "${SEMI}" body "${contents}")
        string(REPLACE "[" "${LBRACK}" body "${body}")
        string(REPLACE "]" "${RBRACK}" body "${body}")
        string(REPLACE "\n" ";" body "${body}")
        set(in_log FALSE)
        set(code_lines "")
        set(line_no 0)
        set(line_nos "")
        foreach(line IN LISTS body)
            math(EXPR line_no "${line_no} + 1")
            if(line MATCHES "^[ \t]*(//|/[*]|[*])")
                continue()
            endif()
            set(code "${line}")
            if(in_log)
                find_outside_strings("${code}" "${SEMI}" cut)
                if(cut LESS 0)
                    continue()
                endif()
                math(EXPR cut "${cut} + 1")
                string(SUBSTRING "${code}" ${cut} -1 code)
                set(in_log FALSE)
            endif()
            # A log call ends at its own ';', wherever the call runs over lines. "Log::" inside a literal is text.
            set(masked "${code}")
            if(code MATCHES "\"")
                string(REGEX REPLACE "${string_literal_re}" "S" masked "${code}")
            endif()
            if(masked MATCHES "(Log::|LOG_|AESTRA_LOG|trace[(]|InputTrace)")
                find_outside_strings("${code}" "${SEMI}" cut)
                if(cut LESS 0)
                    set(in_log TRUE)
                    continue()
                endif()
                math(EXPR cut "${cut} + 1")
                string(SUBSTRING "${code}" ${cut} -1 code)
            endif()
            # A trailing "  // note" is a comment, but only the "//" outside every literal.
            if(code MATCHES "[ \t]//[ \t]")
                find_outside_strings("${code}" "//" cpos)
                if(cpos GREATER 0)
                    math(EXPR prev "${cpos} - 1")
                    math(EXPR next "${cpos} + 2")
                    string(SUBSTRING "${code}" ${prev} 1 before_ch)
                    string(SUBSTRING "${code}" ${next} 1 after_ch)
                    if((before_ch STREQUAL " " OR before_ch STREQUAL "\t") AND (after_ch STREQUAL " " OR after_ch STREQUAL "\t"))
                        string(SUBSTRING "${code}" 0 ${prev} before)
                        set(code "${before}")
                    endif()
                endif()
            endif()
            list(APPEND code_lines "${code}")
            list(APPEND line_nos ${line_no})
        endforeach()

        # ---- (a) em dash inside a string literal ---------------------------------------
        set(idx 0)
        foreach(code IN LISTS code_lines)
            if(code MATCHES "\"[^\"]*(${EM}|\\\\xE2\\\\x80\\\\x94|\\\\xe2\\\\x80\\\\x94|\\\\u2014)[^\"]*\"")
                list(GET line_nos ${idx} at)
                list(APPEND violations "${rel}:${at}: em dash in a user-facing string")
            endif()
            math(EXPR idx "${idx} + 1")
        endforeach()

        # ---- (b) key names ------------------------------------------------------------
        # Rejoin the code so a call split over lines ("setShortcut(\n  \"Del\")") is one statement.
        string(REPLACE ";" "\n" contents "${code_lines}")
        # A literal that ends in " (something)".
        string(REGEX MATCHALL "\"[^\"\n]* [(][^()\"\n]+[)]\"" badges "${contents}")
        foreach(lit ${badges})
            string(REGEX REPLACE "^.* [(]([^()\"\n]+)[)]\"$" "\\1" inner "${lit}")
            looks_like_key("${inner}" is_key)
            if(is_key)
                is_canonical_chord("${inner}" ok)
                if(NOT ok OR inner MATCHES " ")
                    list(APPEND violations "${rel}: tooltip badge (${inner}) is not a canonical key: ${lit}")
                endif()
            endif()
        endforeach()

        # setShortcut("...") and the shortcut literal of keyed("Label", "...") / addAction("Label", "...", ...).
        string(REGEX MATCHALL "setShortcut *[(][ \t\n]*\"[^\"\n]*\"" sc1 "${contents}")
        string(REGEX MATCHALL "(keyed|addAction) *[(][ \t\n]*\"[^\"\n]*\",[ \t\n]*\"[^\"\n]*\"" sc2 "${contents}")
        foreach(lit ${sc1} ${sc2})
            string(REGEX REPLACE "^.*\"([^\"\n]*)\"$" "\\1" shortcut "${lit}")
            if(shortcut STREQUAL "")
                continue()
            endif()
            is_canonical_chord("${shortcut}" ok)
            if(NOT ok)
                list(APPEND violations "${rel}: shortcut text \"${shortcut}\" is not canonical: ${lit}")
            endif()
        endforeach()
    endforeach()
endforeach()

if(violations)
    set(joined "")
    foreach(v ${violations})
        string(APPEND joined "  ${v}\n")
    endforeach()
    message("FAIL: user-facing text breaks the writing rules.")
    message("")
    message("${joined}")
    message("Rules: no em dash in a string the user can read (use a colon, a comma, a full")
    message("stop or the middle dot). Key names are Ctrl Shift Alt Space Tab Esc Enter Delete")
    message("Backspace Home End Up Down Left Right F1..F12, capital letters and digits, chords")
    message("joined with + and no spaces (Ctrl+Shift+G), alternatives in full with ' / '")
    message("(Ctrl+Z / Ctrl+Y), mouse words Click Double-click Right-click Drag Right-drag Wheel.")
    message(FATAL_ERROR "User-facing text breaks the writing rules.\n${joined}")
endif()

message(STATUS "UserTextStyleGuard: clean")
