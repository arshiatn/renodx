# The add-ons' Build Date for reproducible builds (R-1848), run at configure and on every build by the root
# CMakeLists.txt (its renodx_source_date_epoch target):
#   cmake -D GIT_EXECUTABLE=<git> -D RENODX_SOURCE_DIR=<tree> -D OUTPUT=<file> -P source-date-epoch.cmake
# Writes SOURCE_DATE_EPOCH from the environment, else the time of the last commit that touched the add-ons' inputs
# (empty without git or a repository: then __DATE__ is the compile time). A commit that touches none of them (HANDOFF.md,
# docs) keeps the value. The file is rewritten only when the value changes, so only a source commit recompiles the
# add-ons that depend on it.
if(DEFINED ENV{SOURCE_DATE_EPOCH})
  set(epoch "$ENV{SOURCE_DATE_EPOCH}")
elseif(GIT_EXECUTABLE)
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" log -1 --no-show-signature --format=%ct
      -- src include external cmake CMakeLists.txt CMakePresets.json
    WORKING_DIRECTORY "${RENODX_SOURCE_DIR}"
    OUTPUT_VARIABLE epoch
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
endif()
file(WRITE "${OUTPUT}.tmp" "${epoch}")
file(COPY_FILE "${OUTPUT}.tmp" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.tmp")
