# Self-test for UserTextStyleGuard.
#
# A textual tripwire that cannot fail is worse than no guard. This builds one-file
# fixture trees and asserts both directions:
#
#   MUST FAIL: an em dash in a literal (typed, "\xE2\x80\x94", "—"); a tooltip badge
#              that is not canonical ("(Del)", "(Ctrl + Z)", "(m)", a symbol); a shortcut
#              column that is not ("Del", "Ctrl+Z / Y", "Shift-Tab").
#   MUST PASS: the same dash in a comment, a log call or the continuation line of a
#              multi-line log call; canonical badges and shortcuts; ordinary parentheticals
#              ("(default)", "(1/64)", "(via Command)"); a lone en dash.
#
# Required -D args:
#   GUARD_SCRIPT  absolute path to the guard under test
#   WORK_DIR      scratch directory for fixtures

if(NOT GUARD_SCRIPT)
    message(FATAL_ERROR "GUARD_SCRIPT must be provided")
endif()
if(NOT WORK_DIR)
    message(FATAL_ERROR "WORK_DIR must be provided")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

string(ASCII 226 128 148 EM)
string(ASCII 226 128 147 EN)
string(ASCII 226 135 167 SHIFT_SYM)

set(failures 0)
set(checks 0)

# One fixture tree per case: Source/Foo.cpp holds the text.
function(expect_guard label expected body)
    math(EXPR n "${checks} + 1")
    set(checks ${n} PARENT_SCOPE)
    string(REPLACE "@EM@" "${EM}" body "${body}")
    string(REPLACE "@EN@" "${EN}" body "${body}")
    string(REPLACE "@SHIFT@" "${SHIFT_SYM}" body "${body}")
    set(root "${WORK_DIR}/case_${n}")
    file(MAKE_DIRECTORY "${root}/Source")
    file(WRITE "${root}/Source/Foo.cpp" "${body}\n")
    execute_process(
        COMMAND ${CMAKE_COMMAND} -DREPO_ROOT=${root} -P ${GUARD_SCRIPT}
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err)
    if(expected STREQUAL "fail")
        if(rc EQUAL 0)
            math(EXPR f "${failures} + 1")
            set(failures ${f} PARENT_SCOPE)
            message("FAIL  ${label}  -> passed, but it must fail")
        else()
            message("PASS  ${label}  -> fail")
        endif()
    else()
        if(NOT rc EQUAL 0)
            math(EXPR f "${failures} + 1")
            set(failures ${f} PARENT_SCOPE)
            message("FAIL  ${label}  -> failed, but it must pass")
            message("${out}${err}")
        else()
            message("PASS  ${label}  -> pass")
        endif()
    endif()
endfunction()

# ---- (a) em dash ----------------------------------------------------------------------
expect_guard("typed em dash in a literal" fail [=[showToast("No tracks @EM@ add one");]=])
expect_guard("em dash as \\xE2\\x80\\x94 escape" fail [=[std::string none("\xE2\x80\x94");]=])
expect_guard("em dash as \\u2014 escape" fail [=[label = "Position — click";]=])
expect_guard("em dash in a long line after other code" fail [=[auto x = foo(1, 2); drawText("A @EM@ B", p);]=])
expect_guard("em dash in a // comment" pass [=[// Position @EM@ click to swap
int x = 0;]=])
expect_guard("em dash in a block comment line" pass [=[/* the @EM@ here
 * and @EM@ here */
int x = 0;]=])
expect_guard("em dash after code, in a trailing // comment" pass [=[int x = 0; // "ok" @EM@ fine]=])
expect_guard("em dash in a Log:: call" pass [=[Log::info("loaded @EM@ ok");]=])
expect_guard("em dash on the continuation of a multi-line log call" pass [=[Log::warning(
    "[ProjectLoad] Failed to decode @EM@ skipping",
    "second");
int y = 0;]=])
expect_guard("em dash after the log call has ended" fail [=[Log::info("ok");
showToast("A @EM@ B");]=])
expect_guard("lone en dash as a no-value mark" pass [=[std::string none("@EN@");]=])

# ---- (b) tooltip badges ---------------------------------------------------------------
expect_guard("canonical badges" pass [=[a("Mixer (F3)"); b("Stop (Space)"); c("Mute track (M)"); d("Select (1)"); e("Redo (Ctrl+Shift+Z)");]=])
expect_guard("badge (Del)" fail [=[a("Remove (Del)");]=])
expect_guard("badge (Ctrl + Z) with spaces" fail [=[a("Undo (Ctrl + Z)");]=])
expect_guard("badge (Ctrl-Z) with a hyphen" fail [=[a("Undo (Ctrl-Z)");]=])
expect_guard("badge (m) lowercase letter" fail [=[a("Mute track (m)");]=])
expect_guard("badge (f6) lowercase F-key" fail [=[a("Arsenal (f6)");]=])
expect_guard("badge (Escape)" fail [=[a("Close (Escape)");]=])
expect_guard("badge with the shift symbol" fail [=[a("Next (@SHIFT@Tab)");]=])
expect_guard("badge (F13), no such key" fail [=[a("Thing (F13)");]=])
expect_guard("ordinary parentheticals are not keys" pass [=[a("High (Sinc64)"); b("Tight (1/64)"); c("Fast (Linear)"); d("ASIO (Aestra)"); e("Size (via Command)"); f("Tail (seconds)");]=])

# ---- (b) shortcut columns -------------------------------------------------------------
expect_guard("canonical setShortcut" pass [=[item->setShortcut("Ctrl+S"); item->setShortcut("Alt+Click"); item->setShortcut("Ctrl+Z / Ctrl+Y"); item->setShortcut("");]=])
expect_guard("setShortcut Del" fail [=[item->setShortcut("Del");]=])
expect_guard("setShortcut Ctrl+Z / Y" fail [=[item->setShortcut("Ctrl+Z / Y");]=])
expect_guard("setShortcut Shift-Tab" fail [=[item->setShortcut("Shift-Tab");]=])
expect_guard("setShortcut Cmd+S" fail [=[item->setShortcut("Cmd+S");]=])
expect_guard("keyed() row with Del" fail [=[keyed("Delete", "Del", [this]() {});]=])
expect_guard("keyed() row canonical" pass [=[keyed("Cut", "Ctrl+X", [this]() {});]=])
expect_guard("addAction() row with a bad key" fail [=[addAction("Open", "Return", [this]() {});]=])
expect_guard("addAction() row canonical" pass [=[addAction("Open", "Enter", [this]() {}); addAction("Make unique", "", [this]() {});]=])

# ---- review hardening (CodeRabbit on #1631) --------------------------------------------
expect_guard("Log:: inside user text does not exempt the literal" fail [=[showToast("Log::info @EM@ details");]=])
expect_guard("// inside a literal does not hide a later em dash" fail [=[showToast("Tip // note @EM@ next");]=])
expect_guard("shortcut text in a comment is ignored" pass [=[// item->setShortcut("Del");
/* keyed("Delete", "Del", f); */
int x = 0; // old: "Remove (Del)"]=])
expect_guard("setShortcut split over two lines is still checked" fail [=[item->setShortcut(
    "Del");]=])
expect_guard("keyed() split over two lines is still checked" fail [=[keyed("Delete",
      "Del", callback);]=])
expect_guard("empty trailing alternative" fail [=[item->setShortcut("Ctrl+S / ");]=])
expect_guard("empty leading alternative" fail [=[item->setShortcut(" / Ctrl+S");]=])
expect_guard("Double-click badge, canonical" pass [=[a("Edit (Double-click)");]=])
expect_guard("double-click badge, wrong case" fail [=[a("Edit (double-click)");]=])
expect_guard("semicolon inside a log argument does not end the log" pass [=[Log::info("phase; " "A @EM@ B");]=])
expect_guard("a log call after a literal is still a log" pass [=[if (mode == "debug") Log::info("A @EM@ B");]=])
expect_guard("an escaped quote does not hide the code after it" fail [=[showToast("Say \" // tip"); item->setShortcut("Del");]=])
expect_guard("checking resumes after a log's own terminator" fail [=[Log::info("x; y"); showToast("A @EM@ B");]=])

if(failures GREATER 0)
    message(FATAL_ERROR "UserTextStyleGuard self-test: ${failures} of ${checks} checks failed")
endif()
message(STATUS "UserTextStyleGuard self-test: ${checks} checks passed")
