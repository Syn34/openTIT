# Writes OUTPUT (opentit_commit.h) with the commit SOURCE_DIR is at, only when it changed.
# COMMIT overrides it, for builds from sources without their Git folder.
if(NOT COMMIT AND EXISTS "${SOURCE_DIR}/.git")
  execute_process(COMMAND git -C "${SOURCE_DIR}" rev-parse --short=12 HEAD
                  OUTPUT_VARIABLE COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  execute_process(COMMAND git -C "${SOURCE_DIR}" --no-optional-locks status --porcelain -- src third_party CMakeLists.txt
                  OUTPUT_VARIABLE CHANGES OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(COMMIT AND CHANGES)
    set(COMMIT "${COMMIT}+")
  endif()
endif()
if(NOT COMMIT)
  set(COMMIT "unknown")
endif()
set(text "#define OPENTIT_COMMIT \"${COMMIT}\"\n")
set(old "")
if(EXISTS "${OUTPUT}")
  file(READ "${OUTPUT}" old)
endif()
if(NOT text STREQUAL old)
  file(WRITE "${OUTPUT}" "${text}")
endif()
